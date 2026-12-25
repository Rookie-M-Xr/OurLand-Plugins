#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>

// #41: clipboard history with local persistence. The in-memory ring keeps
// kMaxEntries items; clipboard.json accumulates up to kPersistMax items on
// disk and only the newest kLoadLimit items are restored at startup.
class ClipboardHistory : public QObject
{
    Q_OBJECT

public:
    static constexpr int kMaxEntries = 40;
    static constexpr int kMaxImages = 8;
    static constexpr int kMaxTextBytes = 2 * 1024 * 1024;
    // Disk accumulates more than the in-memory ring; only the newest few are
    // read back on startup so image loading stays cheap.
    static constexpr int kPersistMax = 50;
    static constexpr int kLoadLimit = 20;
    // Images are stored as compressed PNG bytes, never as a resident QImage.
    static constexpr int kMaxImageBytes = 16 * 1024 * 1024;   // compressed byte cap
    static constexpr int kMaxImagePixels = 16 * 1024 * 1024;  // decode guard (16MP = 64MiB)
    static constexpr int kThumbEdge = 128;                    // thumbnail max edge

    enum class Kind { Text, Image };

    struct Entry {
        quint64 id = 0;
        Kind kind = Kind::Text;
        QString text;
        QByteArray imageData;   // full PNG bytes, the source of truth
        QByteArray thumbData;   // thumbnail PNG bytes (edge <= kThumbEdge)
        QByteArray contentHash; // MD5(imageData), used for dedup
        int imageWidth = 0;
        int imageHeight = 0;
        QString imageFile;      // "<id>.png"
        QString thumbFile;      // "<id>.thumb.png"
        bool pinned = false;
        qint64 addedAtMs = 0;
    };

    // Single guarded entry point for every explicit image decode. Reads the
    // PNG header first and rejects anything above kMaxImagePixels before the
    // full image is allocated. Used by copyEntryById and the preview.
    static QImage decodeImageBytes(const QByteArray &bytes);

    explicit ClipboardHistory(QObject *parent = nullptr);

    // Restore the newest `limit` entries from clipboard.json. Missing or
    // damaged files are ignored; no changed() is emitted here.
    void load(int limit = kLoadLimit);

    void setEnabled(bool on);
    bool isEnabled() const { return m_enabled; }

    // Open the clipboard and ingest. hwnd is an HWND on Windows (may be null).
    // Returns false only when OpenClipboard failed (caller may retry).
    bool ingest(void *hwnd);

    const QVector<Entry> &entries() const { return m_entries; }
    // Pinned first (newest pinned first), then unpinned newest first.
    QVector<Entry> visibleEntries() const;
    int count() const { return m_entries.size(); }

    bool copyEntryById(quint64 id);
    bool togglePinById(quint64 id);
    bool removeById(quint64 id);
    const Entry *entryById(quint64 id) const;

signals:
    void changed();

private:
    bool evictForNew(Kind kind);
    bool ingestImage(const QImage &image);
    void rememberOwnSequence();
    bool isOwnSequence(quint32 seq) const;
    // Merge the in-memory ring with everything already on disk and flush the
    // result. Connected to changed(), so every state change is persisted.
    void save();

    QVector<Entry> m_entries;
    bool m_enabled = false;
    quint64 m_nextId = 1;
    quint32 m_ownSeq = 0;
    bool m_hasOwnSeq = false;
    // Explicitly removed ids must not be merged back from disk on next save.
    QSet<quint64> m_removedIds;
};
