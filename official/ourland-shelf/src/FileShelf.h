#pragma once

#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QVector>

class QTimer;

// #40: path-only file shelf. Records absolute paths under
// %LOCALAPPDATA%\OurLand\shelf.json. Does not copy file contents or
// preload bytes into memory / a temp directory.
struct FileShelfItem {
    QString path;
    qint64 addedAtMs = 0;
    bool invalid = false;
    bool pinned = false;
    QString category; // empty = uncategorized
};

class FileShelf : public QObject
{
    Q_OBJECT

public:
    static constexpr int kMaxItems = 60;

    explicit FileShelf(QObject *parent = nullptr);

    static QString dataDir();
    static QString storePath();

    void load();
    bool save() const;

    const QVector<FileShelfItem> &items() const { return m_items; }
    int count() const { return m_items.size(); }
    int validCount() const;

    // Add existing local files or folders. Duplicates move to the front.
    // Missing paths are ignored. Returns true if the list changed.
    bool addPaths(const QStringList &paths);
    bool removeAt(int index);
    int removeAtBatch(const QVector<int> &indexes); // real indexes; returns count removed

    // Mark missing items invalid, then clear them after a short delay so
    // the island can show the broken state first.
    void checkMissing();

    // Pin/unpin an item. Pinned items always sort to the front; order within
    // each group follows addedAtMs (newest first). Returns true if changed.
    bool togglePinAt(int index);

    // Categories are a view filter over the same m_items. m_items order is
    // never changed by category operations, so every existing real index stays
    // valid. The active category is view state and is not persisted.
    // Sentinel used to filter uncategorized items (whose stored category is empty).
    static QString uncategorizedKey() { return QStringLiteral("\u672a\u5206\u7c7b"); }

    const QStringList &categories() const { return m_categories; }
    const QString &activeCategory() const { return m_activeCategory; }
    void setActiveCategory(const QString &category);
    int visibleCount() const;
    int visibleToReal(int visibleIndex) const;

    // Create several categories in one pass (skips empty/duplicate/reserved names).
    // Returns the number actually created. Saves and notifies only once.
    int createCategories(const QStringList &names);
    bool renameCategory(const QString &oldName, const QString &newName);
    bool removeCategory(const QString &name);
    bool setCategoryAt(int index, const QString &category);
    // Apply one category to many items in a single save/notification.
    // Empty category means uncategorized. Returns the number of changed items.
    int setCategoryBatch(const QVector<int> &indexes, const QString &category);

    QPixmap iconFor(const QString &path, int size) const;
    // Decoded only when a visible cell asks for it. Never preloaded on add.
    QPixmap thumbnailFor(const QString &path, int size) const;

    // Open the clipboard and, if it holds CF_HDROP, add those paths.
    // hwnd is an HWND on Windows (may be null). Returns false only when
    // OpenClipboard failed (caller may retry).
    bool ingestExplorerFiles(void *hwnd);

    // Shell drag: SHCreateDataObject + SHDoDragDrop, COPY|LINK only.
    static bool beginCopyOrLinkDrag(const QStringList &paths, void *hwnd);

signals:
    void changed();

private:
    static QString normalizePath(const QString &raw);
    static bool pathExists(const QString &path);
    void scheduleInvalidSweep();
    void clearInvalidItems();
    void evictOldestIfNeeded();
    void sortItems();
    void sortCategories();
    void invalidateVisibleOrder() const;
    void ensureVisibleOrder() const;

    QVector<FileShelfItem> m_items;
    QStringList m_categories;
    QString m_activeCategory; // empty = all
    QTimer *m_sweepTimer = nullptr;
    // Cached visible order (real indexes), sorted by name with pinned first.
    // Rebuilt lazily only after data changes; cheap to read every frame.
    mutable QVector<int> m_visibleOrder;
    mutable bool m_visibleOrderDirty = true;
    mutable QHash<QString, QPixmap> m_iconCache;
    mutable QHash<QString, QPixmap> m_thumbCache;
};
