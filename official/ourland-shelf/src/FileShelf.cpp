#include "ShelfCompat.h"
#include "FileShelf.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <cstring>
#include <new>

#ifdef Q_OS_WIN
#  include <shlobj.h>
#  include <shlwapi.h>
#  include <shellapi.h>
#  include <shobjidl.h>
#  include <shlguid.h>
#  include <ole2.h>
#  include <commctrl.h>
#endif

namespace {

QString nativePath(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

QString expandEnv(const QString &raw)
{
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(raw);
    wchar_t buf[32768] = {};
    const DWORD n = ExpandEnvironmentStringsW(
        reinterpret_cast<LPCWSTR>(native.utf16()), buf, 32768);
    if (n > 0 && n < 32768)
        return QString::fromWCharArray(buf);
#endif
    return raw;
}

#ifdef Q_OS_WIN
QPixmap pixmapFromHIcon(HICON icon, int size)
{
    if (!icon)
        return {};
    QImage img = QImage::fromHICON(icon);
    DestroyIcon(icon);
    if (img.isNull())
        return {};
    if (img.width() != size || img.height() != size)
        img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return QPixmap::fromImage(img);
}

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

void freePidls(const QVector<PIDLIST_ABSOLUTE> &pidls)
{
    for (PIDLIST_ABSOLUTE pidl : pidls) {
        if (pidl)
            CoTaskMemFree(pidl);
    }
}
#endif

bool isLikelyImage(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    static const QStringList kExt = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("webp"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("ico"),
        QStringLiteral("jfif")
    };
    return kExt.contains(ext);
}

// Chinese names follow locale (pinyin) order rather than raw code points.
bool nameLess(const QString &a, const QString &b)
{
    return QString::localeAwareCompare(a, b) < 0;
}

} // namespace

FileShelf::FileShelf(QObject *parent)
    : QObject(parent)
{
    m_sweepTimer = new QTimer(this);
    m_sweepTimer->setSingleShot(true);
    m_sweepTimer->setInterval(1600);
    connect(m_sweepTimer, &QTimer::timeout, this, &FileShelf::clearInvalidItems);
}

QString FileShelf::dataDir()
{
#ifdef Q_OS_WIN
    const QString dir = nativePath(expandEnv(QStringLiteral("%LOCALAPPDATA%\\OurLand")));
#else
    const QString dir = nativePath(
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
#endif
    QDir().mkpath(dir);
    return dir;
}

QString FileShelf::storePath()
{
    return nativePath(QDir(dataDir()).filePath(QStringLiteral("shelf.json")));
}

QString FileShelf::normalizePath(const QString &raw)
{
    const QString local = QDir::fromNativeSeparators(raw.trimmed());
    if (local.isEmpty())
        return {};
    QFileInfo fi(local);
    const QString abs = fi.absoluteFilePath();
    if (abs.isEmpty())
        return {};
    return nativePath(abs);
}

bool FileShelf::pathExists(const QString &path)
{
    if (path.isEmpty())
        return false;
    return QFileInfo::exists(path);
}

int FileShelf::validCount() const
{
    int n = 0;
    for (const FileShelfItem &it : m_items) {
        if (!it.invalid)
            ++n;
    }
    return n;
}

void FileShelf::load()
{
    m_items.clear();
    invalidateVisibleOrder();
    const QString path = storePath();
    QFile f(path);
    if (!f.exists())
        return;
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        ourLandLogWarn(QStringLiteral("shelf load open fail path=%1 err=%2").arg(path, f.errorString()));
        return;
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        ourLandLogWarn(QStringLiteral("shelf load parse fail path=%1 err=%2").arg(path, pe.errorString()));
        return;
    }
    const QJsonObject root = doc.object();
    for (const QJsonValue &cv : root.value(QStringLiteral("categories")).toArray()) {
        const QString name = cv.toString().trimmed();
        if (!name.isEmpty() && !m_categories.contains(name, Qt::CaseInsensitive))
            m_categories.append(name);
    }
    const QJsonArray arr = root.value(QStringLiteral("items")).toArray();
    for (const QJsonValue &v : arr) {
        QString path;
        qint64 added = 0;
        bool pinned = false;
        QString category;
        if (v.isString()) {
            path = normalizePath(v.toString());
        } else if (v.isObject()) {
            const QJsonObject o = v.toObject();
            path = normalizePath(o.value(QStringLiteral("path")).toString());
            added = qint64(o.value(QStringLiteral("addedAtMs")).toDouble(0.0));
            pinned = o.value(QStringLiteral("pinned")).toBool(false);
            category = o.value(QStringLiteral("category")).toString().trimmed();
        }
        if (path.isEmpty())
            continue;
        bool dup = false;
        for (const FileShelfItem &it : m_items) {
            if (it.path.compare(path, Qt::CaseInsensitive) == 0) {
                dup = true;
                break;
            }
        }
        if (dup)
            continue;
        if (!category.isEmpty() && !m_categories.contains(category, Qt::CaseInsensitive))
            m_categories.append(category); // old file without categories array
        FileShelfItem item;
        item.path = path;
        item.addedAtMs = added > 0 ? added : QDateTime::currentMSecsSinceEpoch();
        item.invalid = !pathExists(path);
        item.pinned = pinned;
        item.category = category;
        m_items.append(item);
        if (m_items.size() >= kMaxItems)
            break;
    }
    sortItems();
    sortCategories();
    if (validCount() < m_items.size())
        scheduleInvalidSweep();
}

bool FileShelf::save() const
{
    const QString path = storePath();
    QFileInfo fi(path);
    if (!QDir().mkpath(fi.absolutePath()))
        return false;
    QJsonArray arr;
    for (const FileShelfItem &it : m_items) {
        if (it.invalid || it.path.isEmpty())
            continue;
        QJsonObject o;
        o.insert(QStringLiteral("path"), it.path);
        o.insert(QStringLiteral("addedAtMs"), qint64(it.addedAtMs));
        if (it.pinned)
            o.insert(QStringLiteral("pinned"), true);
        if (!it.category.isEmpty())
            o.insert(QStringLiteral("category"), it.category);
        arr.append(o);
    }
    QJsonArray cats;
    for (const QString &name : m_categories)
        cats.append(name);
    QJsonObject root;
    root.insert(QStringLiteral("categories"), cats);
    root.insert(QStringLiteral("items"), arr);
    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Indented);
    const QString tmp = path + QStringLiteral(".tmp");
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        ourLandLogWarn(QStringLiteral("shelf save open fail tmp=%1 err=%2").arg(tmp, f.errorString()));
        return false;
    }
    if (f.write(json) != json.size()) {
        ourLandLogWarn(QStringLiteral("shelf save write fail tmp=%1 err=%2").arg(tmp, f.errorString()));
        f.close();
        QFile::remove(tmp);
        return false;
    }
    f.close();
    QFile::remove(path);
    if (!QFile::rename(tmp, path)) {
        QFile::remove(tmp);
        return false;
    }
    return true;
}

void FileShelf::evictOldestIfNeeded()
{
    while (m_items.size() > kMaxItems)
        m_items.removeLast();
}

void FileShelf::sortItems()
{
    std::stable_sort(m_items.begin(), m_items.end(),
                     [](const FileShelfItem &a, const FileShelfItem &b) {
                         if (a.pinned != b.pinned)
                             return a.pinned;
                         return a.addedAtMs > b.addedAtMs;
                     });
}

namespace {
bool categoryMatches(const QString &itemCategory, const QString &active)
{
    if (active.isEmpty())
        return true;
    if (active == FileShelf::uncategorizedKey())
        return itemCategory.isEmpty();
    return itemCategory == active;
}
}

void FileShelf::sortCategories()
{
    std::sort(m_categories.begin(), m_categories.end(), nameLess);
}

void FileShelf::invalidateVisibleOrder() const
{
    m_visibleOrderDirty = true;
}

// Rebuild the visible view only when data changed. Order: pinned first,
// then file name ascending; equal names keep real-index order (stable).
void FileShelf::ensureVisibleOrder() const
{
    if (!m_visibleOrderDirty)
        return;
    struct Row { int real; QString name; bool pinned; };
    QVector<Row> rows;
    rows.reserve(m_items.size());
    for (int i = 0; i < m_items.size(); ++i) {
        const FileShelfItem &it = m_items.at(i);
        if (!categoryMatches(it.category, m_activeCategory))
            continue;
        rows.append({i, QFileInfo(it.path).fileName(), it.pinned});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.pinned != b.pinned)
            return a.pinned;
        const int cmp = QString::localeAwareCompare(a.name, b.name);
        return cmp != 0 ? cmp < 0 : a.real < b.real;
    });
    m_visibleOrder.clear();
    m_visibleOrder.reserve(rows.size());
    for (const Row &r : rows)
        m_visibleOrder.append(r.real);
    m_visibleOrderDirty = false;
}

bool FileShelf::togglePinAt(int index)
{
    if (index < 0 || index >= m_items.size())
        return false;
    m_items[index].pinned = !m_items[index].pinned;
    sortItems();
    invalidateVisibleOrder();
    save();
    emit changed();
    return true;
}

void FileShelf::setActiveCategory(const QString &category)
{
    if (m_activeCategory == category)
        return;
    m_activeCategory = category;
    invalidateVisibleOrder();
    emit changed();
}

int FileShelf::visibleCount() const
{
    ensureVisibleOrder();
    return m_visibleOrder.size();
}

int FileShelf::visibleToReal(int visibleIndex) const
{
    if (visibleIndex < 0)
        return -1;
    ensureVisibleOrder();
    if (visibleIndex >= m_visibleOrder.size())
        return -1;
    return m_visibleOrder.at(visibleIndex);
}

int FileShelf::createCategories(const QStringList &names)
{
    int created = 0;
    for (const QString &raw : names) {
        const QString n = raw.trimmed();
        if (n.isEmpty() || n == uncategorizedKey() || n == QStringLiteral("全部"))
            continue;
        bool dup = false;
        for (const QString &c : m_categories) {
            if (c.compare(n, Qt::CaseInsensitive) == 0) {
                dup = true;
                break;
            }
        }
        if (dup)
            continue;
        m_categories.append(n);
        ++created;
    }
    if (created > 0) {
        sortCategories();
        save();
        emit changed();
    }
    return created;
}

bool FileShelf::renameCategory(const QString &oldName, const QString &newName)
{
    const QString n = newName.trimmed();
    if (n.isEmpty() || oldName == n)
        return false;
    if (n == uncategorizedKey() || n == QStringLiteral("全部"))
        return false;
    for (const QString &c : m_categories) {
        if (c != oldName && c.compare(n, Qt::CaseInsensitive) == 0)
            return false;
    }
    int at = -1;
    for (int i = 0; i < m_categories.size(); ++i) {
        if (m_categories.at(i) == oldName) {
            at = i;
            break;
        }
    }
    if (at < 0)
        return false;
    m_categories[at] = n;
    for (FileShelfItem &it : m_items) {
        if (it.category == oldName)
            it.category = n;
    }
    if (m_activeCategory == oldName)
        m_activeCategory = n;
    sortCategories();
    invalidateVisibleOrder();
    save();
    emit changed();
    return true;
}

bool FileShelf::removeCategory(const QString &name)
{
    if (!m_categories.contains(name))
        return false;
    m_categories.removeAll(name);
    for (FileShelfItem &it : m_items) {
        if (it.category == name)
            it.category.clear();
    }
    if (m_activeCategory == name)
        m_activeCategory.clear();
    invalidateVisibleOrder();
    save();
    emit changed();
    return true;
}

bool FileShelf::setCategoryAt(int index, const QString &category)
{
    if (index < 0 || index >= m_items.size())
        return false;
    const QString c = category.trimmed();
    if (m_items.at(index).category == c)
        return false;
    if (!c.isEmpty() && !m_categories.contains(c, Qt::CaseInsensitive))
        return false;
    m_items[index].category = c;
    invalidateVisibleOrder();
    save();
    emit changed();
    return true;
}

int FileShelf::setCategoryBatch(const QVector<int> &indexes, const QString &category)
{
    const QString c = category.trimmed();
    if (!c.isEmpty() && !m_categories.contains(c, Qt::CaseInsensitive))
        return 0;
    int updated = 0;
    for (int index : indexes) {
        if (index < 0 || index >= m_items.size())
            continue;
        if (m_items.at(index).category == c)
            continue;
        m_items[index].category = c;
        ++updated;
    }
    if (updated > 0) {
        invalidateVisibleOrder();
        save();
        emit changed();
    }
    return updated;
}

bool FileShelf::addPaths(const QStringList &paths)
{
    bool updated = false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QString &raw : paths) {
        const QString path = normalizePath(raw);
        if (path.isEmpty() || !pathExists(path))
            continue;
        int found = -1;
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items.at(i).path.compare(path, Qt::CaseInsensitive) == 0) {
                found = i;
                break;
            }
        }
        if (found >= 0) {
            FileShelfItem item = m_items.takeAt(found);
            item.invalid = false;
            item.addedAtMs = now;
            m_items.prepend(item);
            updated = true;
            continue;
        }
        FileShelfItem item;
        item.path = path;
        item.addedAtMs = now;
        item.invalid = false;
        if (!m_activeCategory.isEmpty() && m_activeCategory != uncategorizedKey())
            item.category = m_activeCategory;
        m_items.prepend(item);
        updated = true;
    }
    if (!updated)
        return false;
    sortItems();
    evictOldestIfNeeded();
    invalidateVisibleOrder();
    save();
    emit changed();
    return true;
}

bool FileShelf::removeAt(int index)
{
    if (index < 0 || index >= m_items.size())
        return false;
    m_items.removeAt(index);
    m_iconCache.clear();
    invalidateVisibleOrder();
    save();
    emit changed();
    return true;
}

int FileShelf::removeAtBatch(const QVector<int> &indexes)
{
    if (indexes.isEmpty())
        return 0;
    // Sort descending so removing one index never shifts the others.
    QVector<int> order = indexes;
    std::sort(order.begin(), order.end(), [](int a, int b) { return a > b; });
    int removed = 0;
    int last = -1;
    for (int index : order) {
        if (index == last) // skip duplicates
            continue;
        last = index;
        if (index < 0 || index >= m_items.size())
            continue;
        m_items.removeAt(index);
        ++removed;
    }
    if (removed > 0) {
        m_iconCache.clear();
        invalidateVisibleOrder();
        save();
        emit changed();
    }
    return removed;
}

void FileShelf::scheduleInvalidSweep()
{
    if (m_sweepTimer && !m_sweepTimer->isActive())
        m_sweepTimer->start();
}

void FileShelf::checkMissing()
{
    bool marked = false;
    bool anyInvalid = false;
    for (FileShelfItem &it : m_items) {
        const bool missing = !pathExists(it.path);
        if (missing && !it.invalid) {
            it.invalid = true;
            marked = true;
        } else if (!missing && it.invalid) {
            it.invalid = false;
            marked = true;
        }
        if (it.invalid)
            anyInvalid = true;
    }
    if (marked)
        emit changed();
    if (anyInvalid)
        scheduleInvalidSweep();
}

void FileShelf::clearInvalidItems()
{
    const int before = m_items.size();
    QVector<FileShelfItem> kept;
    kept.reserve(m_items.size());
    for (const FileShelfItem &it : m_items) {
        if (it.invalid && !pathExists(it.path))
            continue;
        FileShelfItem copy = it;
        copy.invalid = !pathExists(it.path);
        if (copy.invalid)
            continue;
        kept.append(copy);
    }
    if (kept.size() == before)
        return;
    m_items = kept;
    invalidateVisibleOrder();
    save();
    emit changed();
}

QPixmap FileShelf::iconFor(const QString &path, int size) const
{
    const int sz = qMax(16, size);
    const QString key = path.toLower() + QLatin1Char('#') + QString::number(sz);
    const auto it = m_iconCache.constFind(key);
    if (it != m_iconCache.cend())
        return it.value();

    QPixmap pm;
#ifdef Q_OS_WIN
    SHFILEINFOW info{};
    const UINT flags = SHGFI_ICON | SHGFI_LARGEICON | SHGFI_USEFILEATTRIBUTES;
    const QFileInfo fi(path);
    const DWORD attr = fi.isDir() ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    // Prefer a live lookup so the system icon cache is used; fall back to
    // attribute-only if the path is already gone (invalid row).
    UINT ok = SHGetFileInfoW(reinterpret_cast<LPCWSTR>(path.utf16()), 0, &info,
                             sizeof(info), SHGFI_ICON | SHGFI_LARGEICON);
    if (!ok) {
        ok = SHGetFileInfoW(reinterpret_cast<LPCWSTR>(path.utf16()), attr, &info,
                            sizeof(info), flags);
    }
    if (ok && info.hIcon)
        pm = pixmapFromHIcon(info.hIcon, sz);
#else
    Q_UNUSED(path);
#endif
    if (pm.isNull()) {
        QPixmap blank(sz, sz);
        blank.fill(Qt::transparent);
        pm = blank;
    }
    if (m_iconCache.size() > 200)
        m_iconCache.clear();
    m_iconCache.insert(key, pm);
    return pm;
}

QPixmap FileShelf::thumbnailFor(const QString &path, int size) const
{
    const int sz = qMax(16, size);
    if (!isLikelyImage(path) || !pathExists(path))
        return iconFor(path, sz);

    const QFileInfo fi(path);
    const QString key = path.toLower() + QLatin1Char('#') + QString::number(sz)
                        + QLatin1Char('#') + QString::number(fi.size())
                        + QLatin1Char('#') + QString::number(fi.lastModified().toMSecsSinceEpoch());
    const auto it = m_thumbCache.constFind(key);
    if (it != m_thumbCache.cend())
        return it.value();

    QImageReader reader(path);
    reader.setAutoTransform(true);
    QSize src = reader.size();
    if (src.isValid())
        reader.setScaledSize(src.scaled(sz, sz, Qt::KeepAspectRatio));
    const QImage img = reader.read();
    QPixmap pm;
    if (!img.isNull())
        pm = QPixmap::fromImage(img);
    else
        pm = iconFor(path, sz);
    if (m_thumbCache.size() > 80)
        m_thumbCache.clear();
    m_thumbCache.insert(key, pm);
    return pm;
}

#ifdef Q_OS_WIN
bool FileShelf::ingestExplorerFiles(void *hwnd)
{
    if (!OpenClipboard(hwnd ? static_cast<HWND>(hwnd) : nullptr))
        return false;
    HDROP drop = nullptr;
    if (IsClipboardFormatAvailable(CF_HDROP))
        drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
    const QStringList paths = pathsFromHDrop(drop);
    CloseClipboard();
    if (!paths.isEmpty())
        addPaths(paths);
    return true;
}


#ifdef Q_OS_WIN

HGLOBAL duplicateHGlobal(HGLOBAL src)
{
    if (!src)
        return nullptr;
    const SIZE_T n = GlobalSize(src);
    if (!n)
        return nullptr;
    HGLOBAL dst = GlobalAlloc(GMEM_MOVEABLE, n);
    if (!dst)
        return nullptr;
    void *s = GlobalLock(src);
    void *d = GlobalLock(dst);
    if (!s || !d) {
        if (s)
            GlobalUnlock(src);
        if (d)
            GlobalUnlock(dst);
        GlobalFree(dst);
        return nullptr;
    }
    memcpy(d, s, n);
    GlobalUnlock(src);
    GlobalUnlock(dst);
    return dst;
}

HGLOBAL createHDrop(const QStringList &paths)
{
    QStringList natives;
    size_t chars = 1;
    for (const QString &raw : paths) {
        if (raw.isEmpty())
            continue;
        const QString n = QDir::toNativeSeparators(raw);
        natives.append(n);
        chars += size_t(n.size()) + 1;
    }
    if (natives.isEmpty())
        return nullptr;
    const size_t bytes = sizeof(DROPFILES) + chars * sizeof(wchar_t);
    HGLOBAL hg = GlobalAlloc(GHND, bytes);
    if (!hg)
        return nullptr;
    auto *df = static_cast<DROPFILES *>(GlobalLock(hg));
    if (!df) {
        GlobalFree(hg);
        return nullptr;
    }
    df->pFiles = sizeof(DROPFILES);
    df->pt.x = 0;
    df->pt.y = 0;
    df->fNC = FALSE;
    df->fWide = TRUE;
    wchar_t *dest = reinterpret_cast<wchar_t *>(df + 1);
    for (const QString &n : natives) {
        const int len = n.size();
        memcpy(dest, n.utf16(), size_t(len) * sizeof(wchar_t));
        dest += len;
        *dest++ = 0;
    }
    *dest = 0;
    GlobalUnlock(hg);
    return hg;
}

bool formatIsHDrop(const FORMATETC *fmt)
{
    if (!fmt || fmt->cfFormat != CF_HDROP)
        return false;
    if (!(fmt->tymed & TYMED_HGLOBAL))
        return false;
    if (fmt->dwAspect != DVASPECT_CONTENT && fmt->dwAspect != 0)
        return false;
    if (fmt->lindex != -1 && fmt->lindex != 0)
        return false;
    return true;
}

class ShelfFormatEnum final : public IEnumFORMATETC
{
public:
    ShelfFormatEnum(const QVector<FORMATETC> &fmts, ULONG pos = 0)
        : m_fmts(fmts)
        , m_pos(pos)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumFORMATETC) {
            *ppv = static_cast<IEnumFORMATETC *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ULONG(InterlockedIncrement(&m_ref));
    }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG n = InterlockedDecrement(&m_ref);
        if (n == 0)
            delete this;
        return ULONG(n);
    }
    HRESULT STDMETHODCALLTYPE Next(ULONG celt, FORMATETC *rgelt, ULONG *fetched) override
    {
        if (!rgelt)
            return E_POINTER;
        ULONG n = 0;
        while (n < celt && m_pos < ULONG(m_fmts.size()))
            rgelt[n++] = m_fmts.at(int(m_pos++));
        if (fetched)
            *fetched = n;
        return (n == celt) ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG celt) override
    {
        const ULONG remain = ULONG(m_fmts.size()) > m_pos ? ULONG(m_fmts.size()) - m_pos : 0;
        if (celt > remain) {
            m_pos = ULONG(m_fmts.size());
            return S_FALSE;
        }
        m_pos += celt;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override
    {
        m_pos = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IEnumFORMATETC **ppenum) override
    {
        if (!ppenum)
            return E_POINTER;
        *ppenum = new (std::nothrow) ShelfFormatEnum(m_fmts, m_pos);
        return *ppenum ? S_OK : E_OUTOFMEMORY;
    }

private:
    LONG m_ref = 1;
    QVector<FORMATETC> m_fmts;
    ULONG m_pos = 0;
};

// Wraps the shell IDataObject and serves an immediately GetData-able CF_HDROP.
// Chat windows (WeChat/QQ) often ignore CFSTR_SHELLIDLIST and delayed rendering.
// IDataObjectAsyncCapability is deliberately not exposed.
class ShelfDataObject final : public IDataObject
{
public:
    ShelfDataObject(IDataObject *inner, HGLOBAL hdrop, DWORD preferredEffect)
        : m_inner(inner)
        , m_hdrop(hdrop)
        , m_preferredEffect(preferredEffect)
    {
        if (m_inner)
            m_inner->AddRef();
        m_prefFormat = CLIPFORMAT(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT));
    }
    ~ShelfDataObject()
    {
        if (m_inner)
            m_inner->Release();
        if (m_hdrop)
            GlobalFree(m_hdrop);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *ppv = static_cast<IDataObject *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ULONG(InterlockedIncrement(&m_ref));
    }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG n = InterlockedDecrement(&m_ref);
        if (n == 0)
            delete this;
        return ULONG(n);
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *fmt, STGMEDIUM *med) override
    {
        if (!fmt || !med)
            return E_INVALIDARG;
        ZeroMemory(med, sizeof(*med));
        if (formatIsHDrop(fmt) && m_hdrop) {
            med->tymed = TYMED_HGLOBAL;
            med->pUnkForRelease = nullptr;
            med->hGlobal = duplicateHGlobal(m_hdrop);
            return med->hGlobal ? S_OK : E_OUTOFMEMORY;
        }
        if (m_prefFormat && fmt->cfFormat == m_prefFormat && (fmt->tymed & TYMED_HGLOBAL)
            && (fmt->lindex == -1 || fmt->lindex == 0)) {
            med->tymed = TYMED_HGLOBAL;
            med->pUnkForRelease = nullptr;
            med->hGlobal = GlobalAlloc(GHND, sizeof(DWORD));
            if (!med->hGlobal)
                return E_OUTOFMEMORY;
            if (DWORD *p = static_cast<DWORD *>(GlobalLock(med->hGlobal))) {
                *p = m_preferredEffect;
                GlobalUnlock(med->hGlobal);
                return S_OK;
            }
            GlobalFree(med->hGlobal);
            med->hGlobal = nullptr;
            return E_OUTOFMEMORY;
        }
        if (!m_inner)
            return DV_E_FORMATETC;
        return m_inner->GetData(fmt, med);
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *fmt, STGMEDIUM *med) override
    {
        if (formatIsHDrop(fmt) || (m_prefFormat && fmt && fmt->cfFormat == m_prefFormat))
            return E_NOTIMPL;
        return m_inner ? m_inner->GetDataHere(fmt, med) : E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *fmt) override
    {
        if (!fmt)
            return E_INVALIDARG;
        if (fmt->cfFormat == CF_HDROP)
            return (m_hdrop && (fmt->tymed & TYMED_HGLOBAL)) ? S_OK : DV_E_TYMED;
        if (m_prefFormat && fmt->cfFormat == m_prefFormat)
            return (fmt->tymed & TYMED_HGLOBAL) ? S_OK : DV_E_TYMED;
        return m_inner ? m_inner->QueryGetData(fmt) : DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *in, FORMATETC *out) override
    {
        if (!out)
            return E_INVALIDARG;
        if (in && (formatIsHDrop(in) || (m_prefFormat && in->cfFormat == m_prefFormat))) {
            *out = *in;
            out->ptd = nullptr;
            return DATA_S_SAMEFORMATETC;
        }
        return m_inner ? m_inner->GetCanonicalFormatEtc(in, out) : E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *fmt, STGMEDIUM *med, BOOL release) override
    {
        return m_inner ? m_inner->SetData(fmt, med, release) : E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC **ppenum) override
    {
        if (!ppenum)
            return E_POINTER;
        *ppenum = nullptr;
        if (direction != DATADIR_GET)
            return m_inner ? m_inner->EnumFormatEtc(direction, ppenum) : E_NOTIMPL;

        QVector<FORMATETC> fmts;
        if (m_hdrop) {
            FORMATETC drop{};
            drop.cfFormat = CF_HDROP;
            drop.dwAspect = DVASPECT_CONTENT;
            drop.lindex = -1;
            drop.tymed = TYMED_HGLOBAL;
            fmts.append(drop);
        }
        if (m_prefFormat) {
            FORMATETC pref{};
            pref.cfFormat = m_prefFormat;
            pref.dwAspect = DVASPECT_CONTENT;
            pref.lindex = -1;
            pref.tymed = TYMED_HGLOBAL;
            fmts.append(pref);
        }
        if (m_inner) {
            IEnumFORMATETC *innerEnum = nullptr;
            if (SUCCEEDED(m_inner->EnumFormatEtc(DATADIR_GET, &innerEnum)) && innerEnum) {
                FORMATETC fe{};
                while (innerEnum->Next(1, &fe, nullptr) == S_OK) {
                    if (fe.cfFormat == CF_HDROP)
                        continue;
                    if (m_prefFormat && fe.cfFormat == m_prefFormat)
                        continue;
                    fmts.append(fe);
                }
                innerEnum->Release();
            }
        }
        *ppenum = new (std::nothrow) ShelfFormatEnum(fmts);
        return *ppenum ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *conn) override
    {
        if (conn)
            *conn = 0;
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **ppenum) override
    {
        if (ppenum)
            *ppenum = nullptr;
        return OLE_E_ADVISENOTSUPPORTED;
    }

private:
    LONG m_ref = 1;
    IDataObject *m_inner = nullptr;
    HGLOBAL m_hdrop = nullptr;
    DWORD m_preferredEffect = DROPEFFECT_COPY;
    CLIPFORMAT m_prefFormat = 0;
};

#endif // Q_OS_WIN


bool FileShelf::beginCopyOrLinkDrag(const QStringList &paths, void *hwnd)
{
    QStringList existing;
    existing.reserve(paths.size());
    QVector<PIDLIST_ABSOLUTE> pidls;
    pidls.reserve(paths.size());
    for (const QString &raw : paths) {
        if (raw.isEmpty() || !QFileInfo::exists(raw))
            continue;
        existing.append(QDir::toNativeSeparators(raw));
        PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(reinterpret_cast<LPCWSTR>(raw.utf16()));
        if (!pidl) {
            const QString ext = QStringLiteral("\\\\?\\") + raw;
            pidl = ILCreateFromPathW(reinterpret_cast<LPCWSTR>(ext.utf16()));
        }
        if (pidl)
            pidls.append(pidl);
    }
    if (existing.isEmpty())
        return false;

    HGLOBAL hdrop = createHDrop(existing);
    if (!hdrop) {
        freePidls(pidls);
        return false;
    }

    IDataObject *inner = nullptr;
    if (!pidls.isEmpty()) {
        QVector<LPCITEMIDLIST> idViews;
        idViews.reserve(pidls.size());
        for (PIDLIST_ABSOLUTE pidl : pidls)
            idViews.append(pidl);

        HRESULT hr = SHCreateDataObject(
            nullptr,
            UINT(idViews.size()),
            idViews.data(),
            nullptr,
            IID_IDataObject,
            reinterpret_cast<void **>(&inner));
        if (FAILED(hr) || !inner) {
            IShellItemArray *array = nullptr;
            hr = SHCreateShellItemArrayFromIDLists(
                UINT(idViews.size()),
                idViews.data(),
                &array);
            if (SUCCEEDED(hr) && array) {
                hr = array->BindToHandler(nullptr, BHID_DataObject, IID_IDataObject,
                                          reinterpret_cast<void **>(&inner));
                array->Release();
            }
            if (FAILED(hr) || !inner)
                inner = nullptr;
        }
    }

    if (inner) {
        const UINT fmtPref = RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
        if (fmtPref) {
            STGMEDIUM medium{};
            medium.tymed = TYMED_HGLOBAL;
            medium.hGlobal = GlobalAlloc(GHND, sizeof(DWORD));
            if (medium.hGlobal) {
                if (DWORD *effect = static_cast<DWORD *>(GlobalLock(medium.hGlobal))) {
                    *effect = DROPEFFECT_COPY;
                    GlobalUnlock(medium.hGlobal);
                    FORMATETC fe{};
                    fe.cfFormat = CLIPFORMAT(fmtPref);
                    fe.dwAspect = DVASPECT_CONTENT;
                    fe.lindex = -1;
                    fe.tymed = TYMED_HGLOBAL;
                    if (FAILED(inner->SetData(&fe, &medium, TRUE)))
                        ReleaseStgMedium(&medium);
                } else {
                    GlobalFree(medium.hGlobal);
                }
            }
        }
    }

    IDataObject *data = new (std::nothrow) ShelfDataObject(inner, hdrop, DROPEFFECT_COPY);
    if (inner)
        inner->Release();
    if (!data) {
        GlobalFree(hdrop);
        freePidls(pidls);
        return false;
    }

    DWORD effect = 0;
    const HWND window = hwnd ? static_cast<HWND>(hwnd) : nullptr;
    const HRESULT hr = SHDoDragDrop(window, data, nullptr,
                                    DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);
    data->Release();
    freePidls(pidls);
    if (FAILED(hr) && hr != DRAGDROP_S_CANCEL) {
        ourLandLogWarn(QStringLiteral("shelf drag: SHDoDragDrop hr=0x%1")
                           .arg(quint32(hr), 8, 16, QLatin1Char('0')));
        return false;
    }
    return true;
}
#else
bool FileShelf::ingestExplorerFiles(void *)
{
    return true;
}

bool FileShelf::beginCopyOrLinkDrag(const QStringList &, void *)
{
    return false;
}
#endif
