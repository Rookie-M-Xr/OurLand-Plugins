#include "ShelfCompat.h"
#include "ClipboardHistory.h"

#include <QClipboard>
#include <QBuffer>
#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMimeData>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cstring>

#ifdef Q_OS_WIN
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace {

#ifdef Q_OS_WIN
QStringList pathsFromHDrop(HDROP drop)
{
    QStringList out;
    if (!drop)
        return out;
    const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    wchar_t buf[32768];
    for (UINT i = 0; i < n; ++i) {
        const UINT len = DragQueryFileW(drop, i, buf, 32768);
        if (len == 0 || len >= 32768)
            continue;
        out.append(QString::fromWCharArray(buf, int(len)));
    }
    return out;
}

bool clipboardIsExcluded()
{
    const UINT exclude = RegisterClipboardFormatW(
        L"ExcludeClipboardContentFromMonitorProcessing");
    if (exclude && IsClipboardFormatAvailable(exclude))
        return true;

    const UINT canInclude = RegisterClipboardFormatW(
        L"CanIncludeInClipboardHistory");
    if (!canInclude || !IsClipboardFormatAvailable(canInclude))
        return false;
    HANDLE data = GetClipboardData(canInclude);
    if (!data)
        return false;
    const SIZE_T sz = GlobalSize(data);
    if (sz < sizeof(DWORD))
        return false;
    if (const void *p = GlobalLock(data)) {
        DWORD value = 0;
        memcpy(&value, p, sizeof(DWORD));
        GlobalUnlock(data);
        return value == 0;
    }
    return false;
}

QString readUnicodeText(int *byteSize)
{
    if (byteSize)
        *byteSize = 0;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT))
        return {};
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (!data)
        return {};
    const SIZE_T sz = GlobalSize(data);
    if (byteSize)
        *byteSize = int(qMin<qint64>(sz, 0x7fffffff));
    if (sz == 0 || sz > ClipboardHistory::kMaxTextBytes)
        return {};
    const wchar_t *w = static_cast<const wchar_t *>(GlobalLock(data));
    if (!w)
        return {};
    const int chars = int(sz / sizeof(wchar_t));
    QString text = QString::fromWCharArray(w, chars);
    GlobalUnlock(data);
    if (text.endsWith(QChar(QChar::Null)))
        text.chop(1);
    return text;
}

// Offset from the start of a packed DIB (CF_DIB / CF_DIBV5) to the pixel bits.
// BITMAPV4/V5 keep masks inside the header; a 40-byte BI_BITFIELDS header is
// followed by three mask DWORDs. Color tables follow when present.
int packedDibBitsOffset(const BITMAPINFOHEADER *h, size_t size)
{
    if (!h || h->biSize < sizeof(BITMAPINFOHEADER) || size_t(h->biSize) > size)
        return -1;
    qint64 off = qint64(h->biSize);
    if (h->biBitCount <= 8) {
        const int colors = h->biClrUsed ? int(h->biClrUsed) : (1 << h->biBitCount);
        if (colors < 0 || colors > 256)
            return -1;
        off += qint64(colors) * 4;
    } else if (h->biCompression == BI_BITFIELDS && h->biSize == sizeof(BITMAPINFOHEADER)) {
        off += 12;
    } else if (h->biClrUsed > 0) {
        off += qint64(h->biClrUsed) * 4;
    }
    if (off < 0 || size_t(off) > size)
        return -1;
    return int(off);
}

// Fallback for 24/32-bit BI_RGB (and 32-bit BI_BITFIELDS) when the BMP reader
// cannot decode a clipboard DIB. biHeight > 0 is bottom-up and is flipped
// once into a top-down QImage; biHeight < 0 is already top-down.
QImage imageFromPackedDibManual(const void *data, size_t size)
{
    const auto *h = static_cast<const BITMAPINFOHEADER *>(data);
    const int bitsOff = packedDibBitsOffset(h, size);
    if (bitsOff < 0)
        return {};
    const int width = int(h->biWidth);
    const int height = qAbs(int(h->biHeight));
    if (width <= 0 || height <= 0)
        return {};
    const bool bottomUp = h->biHeight > 0;
    if (h->biCompression != BI_RGB && h->biCompression != BI_BITFIELDS)
        return {};
    const int depth = int(h->biBitCount);
    if (depth != 24 && depth != 32)
        return {};
    const int srcStride = ((width * depth + 31) / 32) * 4;
    const size_t need = size_t(bitsOff) + size_t(srcStride) * size_t(height);
    if (need > size)
        return {};
    const uchar *bits = static_cast<const uchar *>(data) + bitsOff;
    QImage img(width, height, QImage::Format_ARGB32);
    if (img.isNull())
        return {};
    for (int y = 0; y < height; ++y) {
        const int srcY = bottomUp ? (height - 1 - y) : y;
        const uchar *src = bits + srcY * srcStride;
        auto *dst = reinterpret_cast<QRgb *>(img.scanLine(y));
        if (depth == 32) {
            for (int x = 0; x < width; ++x) {
                const uchar b = src[x * 4 + 0];
                const uchar g = src[x * 4 + 1];
                const uchar r = src[x * 4 + 2];
                const uchar a = src[x * 4 + 3];
                dst[x] = qRgba(r, g, b, a);
            }
        } else {
            for (int x = 0; x < width; ++x) {
                const uchar b = src[x * 3 + 0];
                const uchar g = src[x * 3 + 1];
                const uchar r = src[x * 3 + 2];
                dst[x] = qRgb(r, g, b);
            }
        }
    }
    return img;
}

// Let Qt's BMP decoder honor biHeight (bottom-up vs top-down). The clipboard
// packed DIB has no BITMAPFILEHEADER; we only prepend one, and never flip again.
QImage imageFromPackedDib(const void *data, size_t size)
{
    const int bitsOff = packedDibBitsOffset(
        static_cast<const BITMAPINFOHEADER *>(data), size);
    if (bitsOff < 0)
        return {};
    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42; // 'BM'
    fh.bfSize = DWORD(sizeof(BITMAPFILEHEADER) + size);
    fh.bfOffBits = DWORD(sizeof(BITMAPFILEHEADER) + bitsOff);
    QByteArray bmp;
    bmp.resize(int(sizeof(BITMAPFILEHEADER) + size));
    memcpy(bmp.data(), &fh, sizeof(fh));
    memcpy(bmp.data() + sizeof(BITMAPFILEHEADER), data, size);
    QImage img;
    if (img.loadFromData(bmp, "BMP") && !img.isNull())
        return img;
    return imageFromPackedDibManual(data, size);
}

QImage imageFromClipboardHandle(HANDLE data)
{
    if (!data)
        return {};
    const SIZE_T sz = GlobalSize(data);
    if (sz < sizeof(BITMAPINFOHEADER))
        return {};
    const void *p = GlobalLock(data);
    if (!p)
        return {};
    const QImage img = imageFromPackedDib(p, size_t(sz));
    GlobalUnlock(data);
    return img;
}

QImage imageFromPngHandle(HANDLE data)
{
    if (!data)
        return {};
    const SIZE_T sz = GlobalSize(data);
    if (sz == 0 || sz > SIZE_T(64 * 1024 * 1024))
        return {};
    const void *p = GlobalLock(data);
    if (!p)
        return {};
    QImage img;
    img.loadFromData(static_cast<const uchar *>(p),
                     int(qMin<SIZE_T>(sz, SIZE_T(0x7fffffff))), "PNG");
    GlobalUnlock(data);
    return img;
}

QImage imageFromHBitmap(HBITMAP hbmp)
{
    if (!hbmp)
        return {};
    BITMAP bm{};
    if (!GetObjectW(hbmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0)
        return {};
    const int width = int(bm.bmWidth);
    const int height = qAbs(int(bm.bmHeight));

    DIBSECTION ds{};
    if (GetObjectW(hbmp, sizeof(ds), &ds) == sizeof(DIBSECTION) && ds.dsBm.bmBits
        && ds.dsBmih.biBitCount >= 16 && ds.dsBmih.biWidth == width) {
        BITMAPINFOHEADER hdr = ds.dsBmih;
        if (hdr.biSize < sizeof(BITMAPINFOHEADER))
            hdr.biSize = sizeof(BITMAPINFOHEADER);
        const int dibHeight = qAbs(int(hdr.biHeight));
        const int stride = ((width * int(hdr.biBitCount) + 31) / 32) * 4;
        if (dibHeight > 0 && stride > 0) {
            const int extra = (hdr.biCompression == BI_BITFIELDS
                               && hdr.biSize == sizeof(BITMAPINFOHEADER))
                                  ? 12
                                  : 0;
            const size_t bitsBytes = size_t(stride) * size_t(dibHeight);
            QByteArray dib;
            dib.resize(int(hdr.biSize) + extra + int(bitsBytes));
            memset(dib.data(), 0, dib.size());
            memcpy(dib.data(), &hdr, sizeof(BITMAPINFOHEADER));
            if (extra)
                memcpy(dib.data() + hdr.biSize, ds.dsBitfields, 12);
            memcpy(dib.data() + hdr.biSize + extra, ds.dsBm.bmBits, bitsBytes);
            const QImage img = imageFromPackedDib(dib.constData(), size_t(dib.size()));
            if (!img.isNull())
                return img;
        }
    }

    // Device-dependent bitmap: ask GDI for a 32-bit bottom-up DIB, then let
    // the same packed-DIB path flip once according to biHeight > 0.
    BITMAPINFOHEADER hdr{};
    hdr.biSize = sizeof(BITMAPINFOHEADER);
    hdr.biWidth = width;
    hdr.biHeight = height; // positive = bottom-up
    hdr.biPlanes = 1;
    hdr.biBitCount = 32;
    hdr.biCompression = BI_RGB;
    const int stride = width * 4;
    QByteArray dib;
    dib.resize(int(sizeof(BITMAPINFOHEADER)) + stride * height);
    memset(dib.data(), 0, dib.size());
    memcpy(dib.data(), &hdr, sizeof(hdr));
    auto *info = reinterpret_cast<BITMAPINFO *>(dib.data());
    HDC hdc = GetDC(nullptr);
    const int lines = GetDIBits(hdc, hbmp, 0, UINT(height),
                                dib.data() + sizeof(BITMAPINFOHEADER),
                                info, DIB_RGB_COLORS);
    ReleaseDC(nullptr, hdc);
    if (lines <= 0)
        return {};
    return imageFromPackedDib(dib.constData(), size_t(dib.size()));
}

QImage copyClipboardImage()
{
    // Prefer PNG: it is already top-down and avoids DIB orientation mistakes.
    // WeChat/QQ/Chrome typically offer "PNG" alongside CF_DIB/CF_BITMAP.
    const wchar_t *pngNames[] = { L"PNG", L"image/png" };
    for (const wchar_t *name : pngNames) {
        const UINT fmt = RegisterClipboardFormatW(name);
        if (!fmt || !IsClipboardFormatAvailable(fmt))
            continue;
        const QImage img = imageFromPngHandle(GetClipboardData(fmt));
        if (!img.isNull())
            return img;
    }

    if (IsClipboardFormatAvailable(CF_DIBV5)) {
        const QImage img = imageFromClipboardHandle(GetClipboardData(CF_DIBV5));
        if (!img.isNull())
            return img;
    }
    if (IsClipboardFormatAvailable(CF_DIB)) {
        const QImage img = imageFromClipboardHandle(GetClipboardData(CF_DIB));
        if (!img.isNull())
            return img;
    }

    if (IsClipboardFormatAvailable(CF_BITMAP)) {
        auto *src = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
        const QImage img = imageFromHBitmap(src);
        if (!img.isNull())
            return img;
    }
    return {};
}

// QQ/WeChat paste HTML with <img src="file:///..."> for every picture in a
// message, while CF_HDROP only carries the first one. Extract all of them.
QStringList imagePathsFromHtmlFormat()
{
    QStringList out;
    const UINT fmt = RegisterClipboardFormatW(L"HTML Format");
    if (!fmt || !IsClipboardFormatAvailable(fmt))
        return out;
    HANDLE data = GetClipboardData(fmt);
    if (!data)
        return out;
    const SIZE_T sz = GlobalSize(data);
    if (sz == 0 || sz > SIZE_T(64 * 1024 * 1024))
        return out;
    const char *p = static_cast<const char *>(GlobalLock(data));
    if (!p)
        return out;
    const QString html = QString::fromUtf8(
        p, int(qMin<SIZE_T>(sz, SIZE_T(0x7fffffff))));
    GlobalUnlock(data);

    static const QRegularExpression imgRe(
        QStringLiteral(R"(<img\b[^>]*\bsrc\s*=\s*["']file:///([^"']+)["'])"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator it = imgRe.globalMatch(html);
    while (it.hasNext()) {
        QString path = QUrl::fromPercentEncoding(it.next().captured(1).toUtf8());
        path.replace(QLatin1Char('/'), QLatin1Char('\\'));
        if (!path.isEmpty())
            out.append(path);
    }
    return out;
}

void appendUniquePaths(QStringList &out, const QStringList &candidates)
{
    // Windows paths are case-insensitive; lower-cased keys preserve order.
    QSet<QString> seen;
    for (const QString &path : out)
        seen.insert(path.toLower());
    for (const QString &path : candidates) {
        const QString key = path.toLower();
        if (seen.contains(key))
            continue;
        seen.insert(key);
        out.append(path);
    }
}
#endif

// Encode an image into PNG bytes. On failure the output is cleared so callers
// can treat "empty bytes" as the single error signal.
bool encodePng(const QImage &image, QByteArray *out)
{
    if (image.isNull() || !out)
        return false;
    out->clear();
    QBuffer buffer(out);
    if (!buffer.open(QIODevice::WriteOnly))
        return false;
    const bool ok = image.save(&buffer, "PNG");
    buffer.close();
    if (!ok || out->isEmpty()) {
        out->clear();
        return false;
    }
    return true;
}

QString clipboardDataDir()
{
    QString dir;
#ifdef Q_OS_WIN
    const QByteArray local = qgetenv("LOCALAPPDATA");
    if (!local.isEmpty())
        dir = QDir::fromNativeSeparators(QString::fromLocal8Bit(local.constData()))
              + QStringLiteral("/OurLand");
#endif
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty())
        return {};
    dir = QDir::toNativeSeparators(dir);
    QDir().mkpath(dir);
    return dir;
}

QString clipboardStorePath()
{
    const QString dir = clipboardDataDir();
    return dir.isEmpty() ? QString() : QDir(dir).filePath(QStringLiteral("clipboard.json"));
}

QString clipboardImagesDir()
{
    const QString dir = clipboardDataDir();
    if (dir.isEmpty())
        return {};
    const QString images = QDir(dir).filePath(QStringLiteral("clipboard_images"));
    QDir().mkpath(images);
    return images;
}

QString imageFileNameFor(quint64 id)
{
    return QString::number(id) + QStringLiteral(".png");
}

QString thumbFileNameFor(quint64 id)
{
    return QString::number(id) + QStringLiteral(".thumb.png");
}

QString safeImageFileName(const QString &raw)
{
    // The JSON is only written by us, but a damaged file must never make
    // load()/save() touch anything outside clipboard_images.
    if (raw.isEmpty() || raw.contains(QLatin1Char('/')) || raw.contains(QLatin1Char('\\'))
        || raw.contains(QStringLiteral("..")))
        return {};
    return raw;
}

// Read only metadata from clipboard.json. Image bytes stay on disk until
// load() decides to restore an entry; this keeps the merge in save() cheap.
QVector<ClipboardHistory::Entry> readAllPersisted()
{
    QVector<ClipboardHistory::Entry> out;
    const QString path = clipboardStorePath();
    if (path.isEmpty())
        return out;
    QFile f(path);
    if (!f.exists() || !f.open(QIODevice::ReadOnly | QIODevice::Text))
        return out;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject())
        return out;
    const QJsonArray arr = doc.object().value(QStringLiteral("entries")).toArray();
    out.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        bool ok = false;
        const quint64 id = o.value(QStringLiteral("id")).toString().toULongLong(&ok);
        if (!ok || id == 0)
            continue;
        const int kind = o.value(QStringLiteral("kind")).toInt(-1);
        if (kind != 0 && kind != 1)
            continue;
        ClipboardHistory::Entry e;
        e.id = id;
        e.kind = (kind == 1) ? ClipboardHistory::Kind::Image
                             : ClipboardHistory::Kind::Text;
        e.pinned = o.value(QStringLiteral("pinned")).toBool(false);
        e.addedAtMs = o.value(QStringLiteral("addedAtMs")).toString().toLongLong(&ok);
        if (!ok)
            continue;
        if (e.kind == ClipboardHistory::Kind::Text) {
            e.text = o.value(QStringLiteral("text")).toString();
            if (e.text.isEmpty())
                continue;
        } else {
            e.imageFile = safeImageFileName(o.value(QStringLiteral("imageFile")).toString());
            if (e.imageFile.isEmpty())
                continue;
            // The JSON schema is unchanged (no thumbFile field): derive it
            // from the id so legacy entries remain fully compatible.
            e.thumbFile = thumbFileNameFor(id);
        }
        out.append(e);
    }
    return out;
}

} // namespace

ClipboardHistory::ClipboardHistory(QObject *parent)
    : QObject(parent)
{
    load();
    // Every existing state change emits changed(); persist it synchronously.
    connect(this, &ClipboardHistory::changed, this, &ClipboardHistory::save);
}

void ClipboardHistory::load(int limit)
{
    m_entries.clear();
    m_removedIds.clear();
    if (limit <= 0) {
        m_nextId = 1;
        return;
    }

    const QVector<Entry> persisted = readAllPersisted();
    const QString imagesDir = clipboardImagesDir();

    // Consider every id on disk (not just restored ones) so a new entry can
    // never collide with an older item that is still persisted but unloaded.
    quint64 maxId = 0;
    for (const Entry &e : persisted)
        maxId = qMax(maxId, e.id);
    m_nextId = maxId + 1;

    for (const Entry &diskEntry : persisted) {
        if (m_entries.size() >= limit)
            break;
        Entry e = diskEntry;
        if (e.kind == Kind::Image) {
            QFile f(QDir(imagesDir).filePath(e.imageFile));
            if (!f.open(QIODevice::ReadOnly))
                continue; // Missing/corrupt PNG: skip this item only.
            e.imageData = f.readAll();
            f.close();
            if (e.imageData.isEmpty())
                continue;

            // Dimensions come from the PNG header only; no full decode here.
            QBuffer buffer(const_cast<QByteArray *>(&e.imageData));
            if (buffer.open(QIODevice::ReadOnly)) {
                QImageReader reader(&buffer, "PNG");
                const QSize size = reader.size();
                if (size.isValid() && !size.isEmpty()) {
                    e.imageWidth = size.width();
                    e.imageHeight = size.height();
                }
                buffer.close();
            }
            if (e.imageWidth <= 0 || e.imageHeight <= 0)
                continue;
            e.contentHash = QCryptographicHash::hash(e.imageData, QCryptographicHash::Md5);

            QFile tf(QDir(imagesDir).filePath(e.thumbFile));
            if (tf.open(QIODevice::ReadOnly)) {
                e.thumbData = tf.readAll();
                tf.close();
            }
            if (e.thumbData.isEmpty()) {
                // Legacy entry with no sidecar: synthesize once in memory.
                // save() persists the sidecar, so subsequent loads are cheap.
                const QImage full = decodeImageBytes(e.imageData);
                if (!full.isNull()) {
                    const QImage thumb = full.scaled(
                        QSize(kThumbEdge, kThumbEdge),
                        Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    QByteArray thumbBytes;
                    if (encodePng(thumb, &thumbBytes))
                        e.thumbData = thumbBytes;
                }
            }
        }
        m_entries.append(e);
    }
    ourLandLogDebug(QStringLiteral("clipboard loaded n=%1 of=%2 path=%3")
                    .arg(m_entries.size()).arg(persisted.size())
                    .arg(clipboardStorePath()));
}

void ClipboardHistory::save()
{
    const QString store = clipboardStorePath();
    const QString imagesDir = clipboardImagesDir();
    if (store.isEmpty() || imagesDir.isEmpty())
        return;

    // Merge disk (which holds items evicted from memory) with the live ring.
    const QVector<Entry> disk = readAllPersisted();
    QHash<quint64, Entry> byId;
    QStringList orphanImages;
    for (const Entry &e : disk) {
        if (m_removedIds.contains(e.id)) {
            if (e.kind == Kind::Image) {
                orphanImages.append(e.imageFile);
                orphanImages.append(e.thumbFile);
            }
            continue;
        }
        byId.insert(e.id, e);
    }
    for (const Entry &e : m_entries) {
        Entry p = e;
        if (e.kind == Kind::Image) {
            p.imageFile = imageFileNameFor(e.id);
            p.thumbFile = thumbFileNameFor(e.id);
        }
        byId.insert(e.id, p); // In-memory copy wins: pin/time may have changed.
    }

    QVector<Entry> merged;
    merged.reserve(byId.size());
    for (auto it = byId.constBegin(); it != byId.constEnd(); ++it)
        merged.append(it.value());
    std::sort(merged.begin(), merged.end(),
              [](const Entry &a, const Entry &b) {
                  return a.addedAtMs > b.addedAtMs;
              });
    if (merged.size() > kPersistMax) {
        for (int i = kPersistMax; i < merged.size(); ++i) {
            const Entry &p = merged.at(i);
            if (p.kind == Kind::Image) {
                if (!p.imageFile.isEmpty())
                    orphanImages.append(p.imageFile);
                if (!p.thumbFile.isEmpty())
                    orphanImages.append(p.thumbFile);
            }
        }
        merged.resize(kPersistMax);
    }

    // Images first: a kill between the two writes leaves at worst an
    // unreferenced PNG, never a JSON entry pointing at a missing image.
    // Write via .tmp + rename so a kill mid-write never leaves a half PNG on
    // the real path (which QFile::exists would then treat as complete).
    for (const Entry &p : merged) {
        if (p.kind != Kind::Image || p.imageData.isEmpty() || p.imageFile.isEmpty())
            continue;
        const QString path = QDir(imagesDir).filePath(p.imageFile);
        if (!QFile::exists(path)) {
            const QString tmp = path + QStringLiteral(".tmp");
            if (!ourLandWriteFileFlushed(tmp, p.imageData)) {
                QFile::remove(tmp);
                continue;
            }
            QFile::remove(path);
            if (!QFile::rename(tmp, path))
                QFile::remove(tmp);
        }
        if (p.thumbData.isEmpty() || p.thumbFile.isEmpty())
            continue;
        const QString thumbPath = QDir(imagesDir).filePath(p.thumbFile);
        if (QFile::exists(thumbPath))
            continue;
        const QString thumbTmp = thumbPath + QStringLiteral(".tmp");
        if (!ourLandWriteFileFlushed(thumbTmp, p.thumbData)) {
            QFile::remove(thumbTmp);
            continue;
        }
        QFile::remove(thumbPath);
        if (!QFile::rename(thumbTmp, thumbPath))
            QFile::remove(thumbTmp);
    }

    QJsonArray arr;
    for (const Entry &p : merged) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), QString::number(p.id));
        o.insert(QStringLiteral("kind"), p.kind == Kind::Image ? 1 : 0);
        o.insert(QStringLiteral("text"), p.text);
        o.insert(QStringLiteral("imageFile"), p.imageFile);
        o.insert(QStringLiteral("pinned"), p.pinned);
        o.insert(QStringLiteral("addedAtMs"), QString::number(p.addedAtMs));
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("entries"), arr);
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    // Atomic replace: write a flushed .tmp first (ourLandWriteFileFlushed does
    // FlushFileBuffers), then rename over the store. A kill during either step
    // leaves the previous complete JSON intact, never a truncated store.
    const QString storeTmp = store + QStringLiteral(".tmp");
    if (!ourLandWriteFileFlushed(storeTmp, payload)) {
        ourLandLogWarn(QStringLiteral("clipboard save fail tmp=%1").arg(storeTmp));
        QFile::remove(storeTmp);
        return;
    }
    QFile::remove(store);
    if (!QFile::rename(storeTmp, store)) {
        ourLandLogWarn(QStringLiteral("clipboard rename fail tmp=%1 store=%2")
                       .arg(storeTmp).arg(store));
        QFile::remove(storeTmp);
        return;
    }

    for (const QString &name : orphanImages) {
        if (!name.isEmpty())
            QFile::remove(QDir(imagesDir).filePath(name));
    }
    m_removedIds.clear();
    ourLandLogDebug(QStringLiteral("clipboard saved n=%1 path=%2").arg(merged.size()).arg(store));
}

QImage ClipboardHistory::decodeImageBytes(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return {};
    // QBuffer needs a non-const QByteArray pointer but ReadOnly mode never
    // modifies it; const_cast keeps the public API const-correct.
    QBuffer buffer(const_cast<QByteArray *>(&bytes));
    if (!buffer.open(QIODevice::ReadOnly))
        return {};
    QImageReader reader(&buffer, "PNG");
    const QSize size = reader.size();
    if (!size.isValid() || size.isEmpty())
        return {};
    const qint64 pixels = qint64(size.width()) * qint64(size.height());
    if (pixels <= 0 || pixels > kMaxImagePixels)
        return {};
    const QImage image = reader.read();
    buffer.close();
    return image;
}

void ClipboardHistory::setEnabled(bool on)
{
    if (m_enabled == on)
        return;
    m_enabled = on;
    emit changed();
}

void ClipboardHistory::rememberOwnSequence()
{
#ifdef Q_OS_WIN
    m_ownSeq = GetClipboardSequenceNumber();
    m_hasOwnSeq = true;
#endif
}

bool ClipboardHistory::isOwnSequence(quint32 seq) const
{
    return m_hasOwnSeq && seq == m_ownSeq;
}

const ClipboardHistory::Entry *ClipboardHistory::entryById(quint64 id) const
{
    for (const Entry &e : m_entries) {
        if (e.id == id)
            return &e;
    }
    return nullptr;
}

QVector<ClipboardHistory::Entry> ClipboardHistory::visibleEntries() const
{
    QVector<Entry> pinned;
    QVector<Entry> rest;
    pinned.reserve(m_entries.size());
    rest.reserve(m_entries.size());
    for (const Entry &e : m_entries) {
        if (e.pinned)
            pinned.append(e);
        else
            rest.append(e);
    }
    return pinned + rest;
}

bool ClipboardHistory::evictForNew(Kind kind)
{
    auto evictLastUnpinnedMatching = [this](bool imagesOnly) -> bool {
        for (int i = m_entries.size() - 1; i >= 0; --i) {
            if (m_entries.at(i).pinned)
                continue;
            if (imagesOnly && m_entries.at(i).kind != Kind::Image)
                continue;
            m_entries.removeAt(i);
            return true;
        }
        return false;
    };

    if (kind == Kind::Image) {
        int images = 0;
        for (const Entry &e : m_entries) {
            if (e.kind == Kind::Image)
                ++images;
        }
        if (images >= kMaxImages && !evictLastUnpinnedMatching(true))
            return false;
    }
    while (m_entries.size() >= kMaxEntries) {
        if (!evictLastUnpinnedMatching(false))
            return false;
    }
    return true;
}

bool ClipboardHistory::ingestImage(const QImage &image)
{
    if (image.isNull())
        return false;
    const qint64 pixels = qint64(image.width()) * qint64(image.height());
    if (pixels <= 0 || pixels > kMaxImagePixels)
        return false;

    // The decoded QImage lives only in the caller's stack frame. From here on
    // the entry holds compressed bytes exclusively.
    QByteArray bytes;
    if (!encodePng(image, &bytes))
        return false;
    if (bytes.size() > kMaxImageBytes)
        return false;
    const QByteArray hash = QCryptographicHash::hash(bytes, QCryptographicHash::Md5);

    // Same content: move existing to front, keep pin.
    for (int i = 0; i < m_entries.size(); ++i) {
        const Entry &cur = m_entries.at(i);
        if (cur.kind != Kind::Image || cur.contentHash != hash)
            continue;
        Entry moved = m_entries.takeAt(i);
        moved.addedAtMs = QDateTime::currentMSecsSinceEpoch();
        m_entries.prepend(moved);
        emit changed();
        return true;
    }

    if (!evictForNew(Kind::Image))
        return false;

    const QImage thumb = image.scaled(QSize(kThumbEdge, kThumbEdge),
                                      Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray thumbBytes;
    encodePng(thumb, &thumbBytes); // failure leaves empty; paint shows a placeholder

    Entry e;
    e.id = m_nextId++;
    e.kind = Kind::Image;
    e.imageData = bytes;
    e.thumbData = thumbBytes;
    e.contentHash = hash;
    e.imageWidth = image.width();
    e.imageHeight = image.height();
    e.imageFile = imageFileNameFor(e.id);
    e.thumbFile = thumbFileNameFor(e.id);
    e.pinned = false;
    e.addedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_entries.prepend(e);
    emit changed();
    return true;
}

bool ClipboardHistory::copyEntryById(quint64 id)
{
    const Entry *e = entryById(id);
    if (!e)
        return false;
    QClipboard *cb = QGuiApplication::clipboard();
    if (!cb)
        return false;
    if (e->kind == Kind::Text) {
        cb->setText(e->text);
    } else if (!e->imageData.isEmpty()) {
        // Take a byte copy before decoding; the decoded image is a local that
        // dies as soon as this function returns.
        const QByteArray bytes = e->imageData;
        QImage image = decodeImageBytes(bytes);
        if (image.isNull())
            return false;
        cb->setImage(image);
    } else {
        return false;
    }
    rememberOwnSequence();
    return true;
}

bool ClipboardHistory::togglePinById(quint64 id)
{
    for (Entry &e : m_entries) {
        if (e.id != id)
            continue;
        e.pinned = !e.pinned;
        emit changed();
        return true;
    }
    return false;
}

bool ClipboardHistory::removeById(quint64 id)
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).id != id)
            continue;
        m_entries.removeAt(i);
        m_removedIds.insert(id); // Do not merge this id back from disk.
        emit changed();
        return true;
    }
    return false;
}

bool ClipboardHistory::ingest(void *hwnd)
{
#ifdef Q_OS_WIN
    const HWND window = hwnd ? static_cast<HWND>(hwnd) : nullptr;
    if (!OpenClipboard(window))
        return false;

    const quint32 seq = GetClipboardSequenceNumber();
    const bool own = isOwnSequence(seq);
    const bool excluded = clipboardIsExcluded();
    const bool historyOk = m_enabled && !own && !excluded;

    // All clipboard reads happen while OpenClipboard is held. HTML Format
    // carries every picture in a QQ/WeChat message; CF_HDROP is only a
    // fallback for image files and never adds anything to the shelf.
    QStringList imgPaths;
    QImage image;
    int textBytes = 0;
    QString text;
    if (historyOk) {
        appendUniquePaths(imgPaths, imagePathsFromHtmlFormat());
        if (imgPaths.isEmpty() && IsClipboardFormatAvailable(CF_HDROP)) {
            auto *drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
            const QList<QByteArray> supported = QImageReader::supportedImageFormats();
            QStringList candidates;
            for (const QString &path : pathsFromHDrop(drop)) {
                if (supported.contains(QFileInfo(path).suffix().toLower().toUtf8()))
                    candidates.append(path);
            }
            appendUniquePaths(imgPaths, candidates);
        }
        if (imgPaths.isEmpty()) {
            text = readUnicodeText(&textBytes);
            if (textBytes > kMaxTextBytes)
                text.clear();
            else if (text.isEmpty())
                image = copyClipboardImage();
        }
    }
    CloseClipboard();

    if (!historyOk)
        return true;

    if (!imgPaths.isEmpty()) {
        // ingestImage() prepends: reverse order keeps the first picture first.
        for (int i = imgPaths.size() - 1; i >= 0; --i) {
            QImage img;
            if (!img.load(imgPaths.at(i)) || img.isNull())
                continue;
            ingestImage(img);
        }
        return true;
    }

    if (textBytes > kMaxTextBytes)
        return true;
    if (!text.isEmpty()) {
        // Same content: move existing to front, keep pin.
        for (int i = 0; i < m_entries.size(); ++i) {
            const Entry &cur = m_entries.at(i);
            if (cur.kind != Kind::Text || cur.text != text)
                continue;
            Entry moved = m_entries.takeAt(i);
            moved.addedAtMs = QDateTime::currentMSecsSinceEpoch();
            m_entries.prepend(moved);
            emit changed();
            return true;
        }
        if (!evictForNew(Kind::Text))
            return true;
        Entry e;
        e.id = m_nextId++;
        e.kind = Kind::Text;
        e.text = text;
        e.pinned = false;
        e.addedAtMs = QDateTime::currentMSecsSinceEpoch();
        m_entries.prepend(e);
        emit changed();
    } else if (!image.isNull()) {
        ingestImage(image);
    }
    return true;
#else
    Q_UNUSED(hwnd);
    return true;
#endif
}
