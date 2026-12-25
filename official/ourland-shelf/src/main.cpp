#include <ourland/NativePluginInterface.h>

#include "ClipboardHistory.h"
#include "FileShelf.h"
#include "ShelfCompat.h"
#include "ShelfPopups.h"

#include <QApplication>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QScreen>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QWidget>
#include <cmath>

#ifdef Q_OS_WIN
#  include <windows.h>
#  include <shellapi.h>
#endif

using namespace OurLandNative;
using namespace OurLandShelfUi;

namespace {

constexpr qreal kTileW = 104.0;
constexpr qreal kTileH = 88.0;
constexpr qreal kTileGap = 10.0;
constexpr qreal kTileIcon = 48.0;
constexpr qreal kRowH = 30.0;
constexpr qreal kTitleH = 22.0;
constexpr qreal kDotsBand = 16.0;
constexpr qreal kCompactClipH = 44.0;
constexpr qreal kScrollReserve = 8.0;
constexpr qreal kCategoryTabW = 54.0;
constexpr qreal kCategoryFade = 18.0;

struct ShelfTitleTools {
    QRectF category;
    QRectF batch;
    QRectF search;
};

struct ShelfMetrics {
    qreal titleH = kTitleH;
    qreal tileW = kTileW;
    qreal tileH = kTileH;
    qreal gapX = kTileGap;
    qreal gapY = kTileGap;
    qreal icon = kTileIcon;
    int cols = 1;
    QRectF content;
    QRectF shelfPane;
    QRectF clipPane;
    QRectF tiles;
    QRectF clipList;
    QRectF tabsViewport;
    QRectF scrollTrack;
    ShelfTitleTools tools;
};

ShelfMetrics computeShelfMetrics(const QRectF &body, bool vertical, bool compact)
{
    ShelfMetrics m;
    const qreal padX = 22.0;
    const qreal padTop = 10.0;
    const QRectF header(body.left() + padX, body.top() + padTop,
                        qMax(0.0, body.width() - 2.0 * padX), 32.0);
    const qreal ruleY = header.bottom() + 2.0;
    const QRectF c(header.left(), ruleY + 10.0, header.width(),
                   qMax(0.0, body.bottom() - kDotsBand - (ruleY + 10.0)));
    m.content = c;

    if (vertical) {
        const qreal splitGap = 10.0;
        const qreal usable = qMax(0.0, c.height() - splitGap);
        const qreal shelfH = usable * 0.70;
        m.titleH = 2.0 * kTitleH;
        m.tileW = 96.0;
        m.tileH = 76.0;
        m.icon = 40.0;
        m.gapX = 8.0;
        m.gapY = 8.0;
        m.shelfPane = QRectF(c.left(), c.top(), c.width(), shelfH);
        m.clipPane = QRectF(c.left(), c.top() + shelfH + splitGap,
                            c.width(), qMax(0.0, c.height() - shelfH - splitGap));
    } else {
        m.titleH = kTitleH;
        if (compact) {
            m.tileW = kTileW;
            m.tileH = kTileH;
            m.icon = kTileIcon;
            m.gapX = kTileGap;
            m.gapY = kTileGap;
            m.shelfPane = QRectF(c.left(), c.top(), c.width(),
                                 qMax(0.0, c.height() - kCompactClipH));
            m.clipPane = QRectF(c.left(), c.bottom() - kCompactClipH + 4.0,
                                c.width(), kCompactClipH - 4.0);
        } else {
            m.tileW = 80.0;
            m.tileH = 76.0;
            m.icon = 34.0;
            m.gapX = 8.0;
            m.gapY = 8.0;
            const qreal gap = 16.0;
            const qreal sw = qMax(0.0, (c.width() - gap) * 0.58);
            m.shelfPane = QRectF(c.left(), c.top(), sw, c.height());
            m.clipPane = QRectF(c.left() + sw + gap, c.top(),
                                qMax(0.0, c.width() - sw - gap), c.height());
        }
    }

    m.tiles = QRectF(m.shelfPane.left(), m.shelfPane.top() + m.titleH,
                     m.shelfPane.width(), qMax(0.0, m.shelfPane.height() - m.titleH));
    m.clipList = QRectF(m.clipPane.left(), m.clipPane.top() + kTitleH,
                        m.clipPane.width(), qMax(0.0, m.clipPane.height() - kTitleH));

    const qreal avail = qMax(0.0, m.tiles.width() - kScrollReserve);
    m.cols = qMax(1, int((avail + m.gapX) / (m.tileW + m.gapX)));

    const qreal d = 16.0;
    const qreal toolGap = 20.0;
    const qreal toolY = m.shelfPane.top() + (kTitleH - d) * 0.5;
    m.tools.search = QRectF(m.shelfPane.right() - d - 2.0, toolY, d, d);
    m.tools.batch = QRectF(m.tools.search.left() - toolGap - d, toolY, d, d);
    m.tools.category = QRectF(m.tools.batch.left() - toolGap - d, toolY, d, d);

    if (vertical) {
        m.tabsViewport = QRectF(m.shelfPane.left() + 2.0,
                                m.shelfPane.top() + kTitleH + (kTitleH - 18.0) * 0.5,
                                qMax(0.0, m.shelfPane.width() - 4.0), 18.0);
    } else {
        const qreal left = m.shelfPane.left() + 56.0;
        const qreal right = m.tools.category.left() - 2.0;
        m.tabsViewport = QRectF(left, m.shelfPane.top() + (kTitleH - 18.0) * 0.5,
                                qMax(0.0, right - left), 18.0);
    }

    m.scrollTrack = QRectF(m.tiles.right() - 4.0, m.tiles.top(), 3.0, m.tiles.height());
    return m;
}

struct ShelfGrid {
    int cols = 1;
    qreal tileW = 0.0;
    qreal tileH = 0.0;
    qreal gapX = 0.0;
    qreal gapY = 0.0;
    qreal icon = 0.0;
};

ShelfGrid gridFromMetrics(const ShelfMetrics &m)
{
    ShelfGrid g;
    g.cols = m.cols;
    g.tileW = m.tileW;
    g.tileH = m.tileH;
    g.gapX = m.gapX;
    g.gapY = m.gapY;
    g.icon = m.icon;
    return g;
}

qreal shelfContentHeight(int count, const ShelfGrid &g)
{
    if (count <= 0)
        return 0.0;
    const int rows = (count + g.cols - 1) / g.cols;
    return rows * g.tileH + (rows - 1) * g.gapY;
}

QRectF shelfTitleToolHitRect(const QRectF &icon, const QRectF &pane)
{
    const qreal hitW = 36.0;
    return QRectF(icon.center().x() - hitW * 0.5, pane.top(), hitW, kTitleH);
}

// Lightweight hidden top-level widget that registers AddClipboardFormatListener
// so the D3 shelf plugin receives WM_CLIPBOARDUPDATE without any host hooks.
class ClipboardListenerWidget final : public QWidget
{
public:
    explicit ClipboardListenerWidget(std::function<void()> onUpdate)
        : QWidget(nullptr)
        , m_onUpdate(std::move(onUpdate))
    {
        setAttribute(Qt::WA_DontShowOnScreen, true);
        setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
        resize(1, 1);
#ifdef Q_OS_WIN
        const HWND hwnd = reinterpret_cast<HWND>(winId());
        if (hwnd && AddClipboardFormatListener(hwnd))
            m_listening = true;
#endif
    }

    ~ClipboardListenerWidget() override
    {
#ifdef Q_OS_WIN
        if (m_listening) {
            const HWND hwnd = reinterpret_cast<HWND>(internalWinId());
            if (hwnd)
                RemoveClipboardFormatListener(hwnd);
            m_listening = false;
        }
#endif
    }

protected:
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override
    {
#ifdef Q_OS_WIN
        Q_UNUSED(eventType);
        const MSG *msg = static_cast<const MSG *>(message);
        if (msg && msg->message == WM_CLIPBOARDUPDATE) {
            if (m_onUpdate)
                m_onUpdate();
            if (result)
                *result = 0;
            return true;
        }
#else
        Q_UNUSED(eventType);
        Q_UNUSED(message);
        Q_UNUSED(result);
#endif
        return QWidget::nativeEvent(eventType, message, result);
    }

private:
    std::function<void()> m_onUpdate;
    bool m_listening = false;
};

} // namespace

class OurLandShelfPlugin final : public QObject,
                                 public INativePlugin,
                                 public IShelfPopupOwner
{
public:
    OurLandShelfPlugin() = default;
    ~OurLandShelfPlugin() override { onUnload(); }

    bool onLoad(INativePluginHost *host,
                const QString &pluginDir,
                const QVariantMap &settings) override
    {
        Q_UNUSED(pluginDir);
        m_host = host;
        ourLandSetShelfLogHost(host);

        m_shelf = new FileShelf(this);
        m_shelf->load();
        connect(m_shelf, &FileShelf::changed, this, [this]() {
            if (m_host)
                m_host->requestFullCardRepaint();
        });

        m_clipHistory = new ClipboardHistory(this);
        m_clipHistory->load();
        connect(m_clipHistory, &ClipboardHistory::changed, this, [this]() {
            m_clipThumbCache.clear();
            if (m_host)
                m_host->requestFullCardRepaint();
        });

        m_shelfWatch = new QTimer(this);
        m_shelfWatch->setInterval(5000);
        connect(m_shelfWatch, &QTimer::timeout, this, [this]() {
            if (m_shelf)
                m_shelf->checkMissing();
        });
        m_shelfWatch->start();

        m_clipboardReadTimer = new QTimer(this);
        m_clipboardReadTimer->setSingleShot(true);
        connect(m_clipboardReadTimer, &QTimer::timeout, this, [this]() {
            readClipboardFiles();
        });

        m_clipboardListener = new ClipboardListenerWidget([this]() {
            armClipboardFileRead();
        });

        if (m_host) {
            ourLandSetShelfLanguage(m_host->languageCode());
            m_darkTheme = m_host->isDarkTheme();
            m_accentColor = m_host->accentColor();
        }
        onSettingsChanged(settings);
        if (m_host) {
            m_host->log(NativeLogLevel::Info,
                        QStringLiteral("shelf loaded items=%1 clipboard=%2 config=%3")
                            .arg(m_shelf ? m_shelf->count() : 0)
                            .arg(m_clipHistory ? m_clipHistory->count() : 0)
                            .arg(m_host->configFilePath()));
        }
        return true;
    }

    void onUnload() override
    {
        closeAllPopups();
        if (m_host && m_interactionLocked) {
            m_host->setHostInteractionLock(false);
            m_interactionLocked = false;
        }
        if (m_shelfWatch) {
            m_shelfWatch->stop();
            delete m_shelfWatch;
            m_shelfWatch = nullptr;
        }
        if (m_clipboardReadTimer) {
            m_clipboardReadTimer->stop();
            delete m_clipboardReadTimer;
            m_clipboardReadTimer = nullptr;
        }
        if (m_clipboardListener) {
            delete m_clipboardListener;
            m_clipboardListener = nullptr;
        }
        if (m_clipHistory) {
            delete m_clipHistory;
            m_clipHistory = nullptr;
        }
        if (m_shelf) {
            delete m_shelf;
            m_shelf = nullptr;
        }
        if (m_host) {
            m_host->log(NativeLogLevel::Info, QStringLiteral("shelf unloaded"));
            m_host = nullptr;
        }
        ourLandSetShelfLogHost(nullptr);
    }

    void onLanguageChanged(const QString &languageCode) override
    {
        ourLandSetShelfLanguage(languageCode);
        if (m_host) {
            m_host->requestRepaint();
            m_host->requestFullCardRepaint();
        }
    }

    void onThemeChanged(bool darkTheme, const QColor &accentColor) override
    {
        m_darkTheme = darkTheme;
        if (accentColor.isValid())
            m_accentColor = accentColor;
        if (m_host) {
            m_host->requestRepaint();
            m_host->requestFullCardRepaint();
        }
    }

    void onSettingsChanged(const QVariantMap &settings) override
    {
        if (settings.contains(QStringLiteral("clipboardHistory"))) {
            const bool on = settings.value(QStringLiteral("clipboardHistory")).toBool();
            if (m_clipHistory)
                m_clipHistory->setEnabled(on);
            if (m_host)
                m_host->requestFullCardRepaint();
        }
    }

    bool wantsFullCardPage() const override { return true; }
    bool wantsGlobalDropTarget() const override { return true; }

    void onFullCardVisibilityChanged(bool visible) override
    {
        m_activeVisible = visible;
        if (!visible) {
            clearHoverAndPress();
            if (m_host)
                m_host->hideTooltip();
        }
    }

    void paintFullCard(QPainter &p, const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        paintExpandedTrayImpl(p, ctx);
    }

    bool onFullCardMousePress(const QPointF &pos,
                              Qt::MouseButton button,
                              const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        if (button != Qt::LeftButton)
            return false;

        m_pressPos = pos;

        if (shelfSearchAt(pos, ctx)) {
            m_pressedShelfSearch = true;
            m_hotShelfSearch = true;
            requestRepaint();
            return true;
        }
        if (shelfFileBatchAt(pos, ctx)) {
            m_pressedShelfFileBatch = true;
            m_hotShelfFileBatch = true;
            requestRepaint();
            return true;
        }
        if (shelfCategoryManageAt(pos, ctx)) {
            m_pressedShelfCategoryBtn = true;
            m_hotShelfCategoryBtn = true;
            requestRepaint();
            return true;
        }
        const int catTab = shelfCategoryTabAt(pos, ctx);
        if (catTab >= 0) {
            m_pressedShelfCategory = catTab;
            m_hotShelfCategory = catTab;
            requestRepaint();
            return true;
        }
        if (shelfScrollBarAt(pos, ctx)) {
            m_shelfScrollDragging = true;
            setShelfScrollFromY(pos.y(), ctx);
            return true;
        }
        if (clipboardSettingsAt(pos, ctx)) {
            m_pressedClipSettings = true;
            m_hotClipSettings = true;
            requestRepaint();
            return true;
        }
        const int clipDel = clipboardDeleteAt(pos, ctx);
        const int clipPin = clipboardPinAt(pos, ctx);
        const int clipHit = (clipDel >= 0) ? clipDel
                            : ((clipPin >= 0) ? clipPin : clipboardItemAt(pos, ctx));
        if (clipHit >= 0) {
            m_pressedClip = clipHit;
            m_pressedClipPin = (clipPin == clipHit);
            m_pressedClipDelete = (clipDel == clipHit);
            m_hotClip = clipHit;
            requestRepaint();
            return true;
        }
        const int shelfX = shelfRemoveAt(pos, ctx);
        const int shelfHit = (shelfX >= 0) ? shelfX : shelfItemAt(pos, ctx);
        if (shelfHit >= 0) {
            m_pressedShelf = shelfHit;
            m_pressedShelfRemove = (shelfX == shelfHit);
            m_hotShelf = shelfHit;
            requestRepaint();
            return true;
        }
        return false;
    }

    bool onFullCardMouseMove(const QPointF &pos, const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        if (m_shelfScrollDragging) {
            setShelfScrollFromY(pos.y(), ctx);
            return true;
        }
        if (m_pressedShelf >= 0 && !m_pressedShelfRemove
            && (pos - m_pressPos).manhattanLength() > 6.0) {
            startShelfDrag(m_pressedShelf);
            return true;
        }

        bool dirty = false;
        const int shelfHover = shelfItemAt(pos, ctx);
        if (shelfHover != m_hotShelf) {
            m_hotShelf = shelfHover;
            if (shelfHover >= 0)
                showShelfItemTip(shelfHover, QCursor::pos());
            else if (m_host)
                m_host->hideTooltip();
            dirty = true;
        }
        const bool searchHot = shelfSearchAt(pos, ctx);
        if (searchHot != m_hotShelfSearch) {
            m_hotShelfSearch = searchHot;
            dirty = true;
        }
        const bool batchHot = shelfFileBatchAt(pos, ctx);
        if (batchHot != m_hotShelfFileBatch) {
            m_hotShelfFileBatch = batchHot;
            dirty = true;
        }
        const bool catBtnHot = shelfCategoryManageAt(pos, ctx);
        if (catBtnHot != m_hotShelfCategoryBtn) {
            m_hotShelfCategoryBtn = catBtnHot;
            dirty = true;
        }
        const int catTab = shelfCategoryTabAt(pos, ctx);
        if (catTab != m_hotShelfCategory) {
            m_hotShelfCategory = catTab;
            dirty = true;
        }
        const bool clipSetHot = clipboardSettingsAt(pos, ctx);
        if (clipSetHot != m_hotClipSettings) {
            m_hotClipSettings = clipSetHot;
            dirty = true;
        }
        const int clipHover = clipboardItemAt(pos, ctx);
        if (clipHover != m_hotClip) {
            m_hotClip = clipHover;
            if (clipHover >= 0)
                showClipboardItemTip(clipHover, QCursor::pos());
            else if (shelfHover < 0 && m_host)
                m_host->hideTooltip();
            dirty = true;
        }

        if (dirty)
            requestRepaint();
        return true;
    }

    bool onFullCardMouseRelease(const QPointF &pos,
                                Qt::MouseButton button,
                                const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        if (button != Qt::LeftButton)
            return false;

        if (m_pressedClipSettings) {
            const bool fire = clipboardSettingsAt(pos, ctx);
            m_pressedClipSettings = false;
            if (fire && m_clipHistory) {
                m_clipHistory->setEnabled(true);
                if (m_host)
                    m_host->showCapsuleToast(shelfTr("已开启剪贴板历史（可在插件设置中关闭）", "Clipboard history enabled (can be disabled in plugin settings)"), 3500);
            }
            requestRepaint();
            return true;
        }
        if (m_pressedClip >= 0) {
            const int pin = clipboardPinAt(pos, ctx);
            const int hit = clipboardItemAt(pos, ctx);
            const int del = clipboardDeleteAt(pos, ctx);
            if (m_pressedClipDelete && del == m_pressedClip)
                removeClipboardItemAt(del);
            else if (!m_pressedClipDelete && m_pressedClipPin && pin == m_pressedClip)
                toggleClipboardPin(pin);
            else if (!m_pressedClipDelete && !m_pressedClipPin && hit == m_pressedClip)
                activateClipboardItem(hit);
            m_pressedClip = -1;
            m_pressedClipPin = false;
            m_pressedClipDelete = false;
            requestRepaint();
            return true;
        }
        if (m_pressedShelfCategory >= 0) {
            const int tab = shelfCategoryTabAt(pos, ctx);
            const int pressed = m_pressedShelfCategory;
            m_pressedShelfCategory = -1;
            if (tab == pressed && m_shelf) {
                const QString cat = (pressed == 0) ? QString()
                                    : (pressed == 1) ? FileShelf::uncategorizedKey()
                                                     : m_shelf->categories().at(pressed - 2);
                m_shelf->setActiveCategory(cat);
                m_shelfScroll = 0;
                scrollCategoryTabIntoView(pressed, ctx);
            }
            requestRepaint();
            return true;
        }
        if (m_pressedShelfSearch) {
            const bool fire = shelfSearchAt(pos, ctx);
            m_pressedShelfSearch = false;
            requestRepaint();
            if (fire)
                openShelfSearch();
            return true;
        }
        if (m_pressedShelfFileBatch) {
            const bool fire = shelfFileBatchAt(pos, ctx);
            m_pressedShelfFileBatch = false;
            requestRepaint();
            if (fire)
                openShelfFileBatch();
            return true;
        }
        if (m_pressedShelfCategoryBtn) {
            const bool fire = shelfCategoryManageAt(pos, ctx);
            m_pressedShelfCategoryBtn = false;
            requestRepaint();
            if (fire)
                openShelfCategories();
            return true;
        }
        if (m_shelfScrollDragging) {
            m_shelfScrollDragging = false;
            requestRepaint();
            return true;
        }
        if (m_pressedShelf >= 0 && !m_shelfDragging) {
            const int rem = shelfRemoveAt(pos, ctx);
            const int hit = shelfItemAt(pos, ctx);
            if (m_pressedShelfRemove && rem == m_pressedShelf)
                removeShelfItemAt(rem);
            else if (!m_pressedShelfRemove && hit == m_pressedShelf)
                openShelfItemAt(hit);
            m_pressedShelf = -1;
            m_pressedShelfRemove = false;
            requestRepaint();
            return true;
        }
        return false;
    }

    void onFullCardHoverLeave() override
    {
        if (!m_shelfScrollDragging)
            clearHoverAndPress();
        if (m_host)
            m_host->hideTooltip();
        requestRepaint();
    }

    Qt::CursorShape fullCardCursorAt(const QPointF &pos, const FullCardContext &ctx) const override
    {
        if (shelfSearchAt(pos, ctx) || shelfFileBatchAt(pos, ctx)
            || shelfCategoryManageAt(pos, ctx) || shelfCategoryTabAt(pos, ctx) >= 0
            || clipboardSettingsAt(pos, ctx) || shelfItemAt(pos, ctx) >= 0
            || clipboardItemAt(pos, ctx) >= 0) {
            return Qt::PointingHandCursor;
        }
        return Qt::ArrowCursor;
    }

    bool onFullCardWheel(const QPointF &pos,
                         int angleDeltaY,
                         const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        const QRectF body = ctx.cardRect;
        const ShelfMetrics m = computeShelfMetrics(body, ctx.vertical, clipboardColumnCompact());
        const QRectF catView = m.tabsViewport;
        if (!catView.isEmpty() && catView.adjusted(0.0, -6.0, 0.0, 6.0).contains(pos) && m_shelf) {
            const qreal maxScroll = qMax(0.0, qreal(shelfCategoryTabCount()) * kCategoryTabW - catView.width());
            if (maxScroll > 0.5) {
                const qreal base = qBound(0.0, m_categoryTabScroll, maxScroll);
                const qreal next = qBound(0.0, base - qreal(angleDeltaY) * 0.4, maxScroll);
                if (qAbs(next - base) > 0.01) {
                    m_categoryTabScroll = next;
                    requestRepaint();
                    return true;
                }
            }
        }
        const QRectF list = m.clipList;
        if (!clipboardColumnCompact() && !list.isEmpty()
            && list.adjusted(-4.0, -4.0, 4.0, 4.0).contains(pos)
            && m_clipHistory && m_clipHistory->count() > 0) {
            const qreal content = qreal(m_clipHistory->count()) * kRowH;
            const qreal maxScroll = qMax(0.0, content - list.height());
            if (maxScroll > 0.5) {
                const qreal base = qBound(0.0, m_clipScroll, maxScroll);
                const qreal next = qBound(0.0, base - qreal(angleDeltaY) * 0.4, maxScroll);
                if (qAbs(next - base) > 0.01) {
                    m_clipScroll = next;
                    requestRepaint();
                    return true;
                }
            }
        }
        const QRectF tiles = m.tiles;
        if (!tiles.isEmpty() && tiles.adjusted(-4.0, -4.0, 4.0, 4.0).contains(pos)
            && m_shelf && m_shelf->visibleCount() > 0) {
            const ShelfGrid g = gridFromMetrics(m);
            const qreal content = shelfContentHeight(m_shelf->visibleCount(), g);
            const qreal maxScroll = qMax(0.0, content - m.tiles.height());
            if (maxScroll > 0.5) {
                const qreal base = qBound(0.0, m_shelfScroll, maxScroll);
                const qreal next = qBound(0.0, base - qreal(angleDeltaY) * 0.4, maxScroll);
                if (qAbs(next - base) > 0.01) {
                    m_shelfScroll = next;
                    requestRepaint();
                    return true;
                }
            }
        }
        return false;
    }

    bool onFullCardContextMenu(const QPointF &pos,
                               const QPoint &globalPos,
                               const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        const int shelfHit = shelfItemAt(pos, ctx);
        if (shelfHit >= 0 && m_shelf) {
            QMenu menu(m_host ? m_host->hostWidget() : nullptr);
            const bool pinned = shelfHit < m_shelf->count() && m_shelf->items().at(shelfHit).pinned;
            menu.addAction(pinned ? shelfTr("取消置顶", "Unpin") : shelfTr("置顶", "Pin"),
                           this, [this, shelfHit]() { toggleShelfPinAt(shelfHit); });
            QMenu *catMenu = menu.addMenu(shelfTr("归类到", "Move to Category"));
            catMenu->addAction(shelfTr("未分类", "Uncategorized"), this, [this, shelfHit]() {
                if (m_shelf) m_shelf->setCategoryAt(shelfHit, QString());
            });
            for (const QString &c : m_shelf->categories()) {
                catMenu->addAction(c, this, [this, shelfHit, c]() {
                    if (m_shelf) m_shelf->setCategoryAt(shelfHit, c);
                });
            }
            menu.addAction(shelfTr("管理分类…", "Manage Categories..."), this, [this]() { openShelfCategories(); });
            menu.addAction(shelfTr("批量处理文件…", "Batch Manage Files..."), this, [this]() { openShelfFileBatch(); });
            menu.addAction(shelfTr("从置物架移除", "Remove from Shelf"), this, [this, shelfHit]() { removeShelfItemAt(shelfHit); });
            menu.exec(globalPos);
            return true;
        }

        const int clipHit = clipboardItemAt(pos, ctx);
        if (clipHit >= 0 && m_clipHistory) {
            QMenu menu(m_host ? m_host->hostWidget() : nullptr);
            bool isImage = false;
            const auto clipItems = m_clipHistory->visibleEntries();
            if (clipHit < clipItems.size())
                isImage = (clipItems.at(clipHit).kind == ClipboardHistory::Kind::Image);
            if (isImage) {
                menu.addAction(shelfTr("预览", "Preview"), this, [this, clipHit]() {
                    openClipboardImagePreview(clipHit);
                });
            }
            menu.addAction(shelfTr("复制", "Copy"), this, [this, clipHit]() { copyClipboardItemAt(clipHit); });
            menu.addAction(shelfTr("置顶", "Pin"), this, [this, clipHit]() { toggleClipboardPin(clipHit); });
            menu.addAction(shelfTr("删除", "Delete"), this, [this, clipHit]() { removeClipboardItemAt(clipHit); });
            menu.exec(globalPos);
            return true;
        }
        return false;
    }

    bool onFullCardDragEnter(FullCardDragEvent &ev, const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        if (ev.urls.isEmpty()) {
            m_shelfDropHover = false;
            ev.accepted = false;
            return false;
        }
        ev.accepted = true;
        m_shelfDropHover = ctx.activeVisible;
        requestRepaint();
        return true;
    }

    bool onFullCardDragMove(FullCardDragEvent &ev, const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        if (ev.urls.isEmpty()) {
            ev.accepted = false;
            return false;
        }
        ev.accepted = true;
        if (m_shelfDropHover != ctx.activeVisible) {
            m_shelfDropHover = ctx.activeVisible;
            requestRepaint();
        }
        return true;
    }

    void onFullCardDragLeave() override
    {
        if (m_shelfDropHover) {
            m_shelfDropHover = false;
            requestRepaint();
        }
    }

    bool onFullCardDrop(FullCardDragEvent &ev, const FullCardContext &ctx) override
    {
        m_lastCtx = ctx;
        m_shelfDropHover = false;
        if (ev.urls.isEmpty() || !m_shelf) {
            ev.accepted = false;
            requestRepaint();
            return false;
        }
        ev.accepted = true;
        m_shelf->addPaths(ev.urls);
        requestRepaint();
        return true;
    }

    // IShelfPopupOwner
    QScreen *ownerScreen() const override
    {
        if (m_host && m_host->hostWidget() && m_host->hostWidget()->screen())
            return m_host->hostWidget()->screen();
        return QGuiApplication::primaryScreen();
    }
    FileShelf *ownerShelf() const override { return m_shelf; }

    bool copyClipboardPreview(quint64 entryId) override
    {
        if (m_clipHistory && entryId != 0)
            return m_clipHistory->copyEntryById(entryId);
        return false;
    }

    void onClipboardPreviewClosed(QWidget *preview) override
    {
        if (m_clipPreview == preview)
            m_clipPreview = nullptr;
        syncPopupInteractionLock();
        requestRepaint();
    }

    void onShelfSearchClosed(QWidget *popup) override
    {
        if (m_shelfSearch == popup)
            m_shelfSearch = nullptr;
        syncPopupInteractionLock();
        requestRepaint();
    }

    void onShelfCategoryClosed(QWidget *popup) override
    {
        if (m_shelfCategory == popup)
            m_shelfCategory = nullptr;
        syncPopupInteractionLock();
        requestRepaint();
    }

    void onShelfFileBatchClosed(QWidget *popup) override
    {
        if (m_shelfFileBatch == popup)
            m_shelfFileBatch = nullptr;
        syncPopupInteractionLock();
        requestRepaint();
    }

private:
    void requestRepaint()
    {
        if (m_host)
            m_host->requestFullCardRepaint();
    }

    void setInteractionLocked(bool locked)
    {
        if (m_interactionLocked == locked)
            return;
        m_interactionLocked = locked;
        if (m_host)
            m_host->setHostInteractionLock(locked);
    }

    void syncPopupInteractionLock()
    {
        const bool anyOpen = m_shelfDragging || m_shelfSearch || m_shelfCategory
                             || m_shelfFileBatch || m_clipPreview;
        setInteractionLocked(anyOpen);
    }

    void clearHoverAndPress()
    {
        m_hotShelf = -1;
        m_pressedShelf = -1;
        m_pressedShelfRemove = false;
        m_hotClip = -1;
        m_pressedClip = -1;
        m_pressedClipPin = false;
        m_pressedClipDelete = false;
        m_hotShelfSearch = false;
        m_pressedShelfSearch = false;
        m_hotShelfFileBatch = false;
        m_pressedShelfFileBatch = false;
        m_hotShelfCategoryBtn = false;
        m_pressedShelfCategoryBtn = false;
        m_hotShelfCategory = -1;
        m_pressedShelfCategory = -1;
        m_hotClipSettings = false;
        m_pressedClipSettings = false;
    }

    void closeAllPopups()
    {
        if (m_shelfSearch) { m_shelfSearch->close(); m_shelfSearch = nullptr; }
        if (m_shelfCategory) { m_shelfCategory->close(); m_shelfCategory = nullptr; }
        if (m_shelfFileBatch) { m_shelfFileBatch->close(); m_shelfFileBatch = nullptr; }
        if (m_clipPreview) { m_clipPreview->close(); m_clipPreview = nullptr; }
    }

    // Context-aware color/font helpers matching original IslandWindow helpers
    QColor islandText(int alpha) const
    {
        QColor c = m_lastCtx.textColor;
        c.setAlpha(qBound(0, alpha, 255));
        return c;
    }
    QColor islandMuted(int alpha) const
    {
        QColor c = m_lastCtx.mutedColor;
        c.setAlpha(qBound(0, alpha, 255));
        return c;
    }
    QColor islandAccent() const { return m_lastCtx.accentColor; }
    bool islandBodyDark() const { return m_lastCtx.darkTheme; }
    bool verticalLayout() const { return m_lastCtx.vertical; }
    qreal devicePixelRatioF() const { return m_lastCtx.dpiScale > 0.1 ? m_lastCtx.dpiScale : 1.0; }
    qreal scaledFont(qreal pt) const { return pt * (m_lastCtx.fontScale > 0.1 ? m_lastCtx.fontScale : 1.0); }
    QFont baseFont() const
    {
        QFont f;
        if (!m_lastCtx.fontFamily.isEmpty())
            f.setFamily(m_lastCtx.fontFamily);
        return f;
    }

    bool clipboardColumnCompact() const
    {
        return !m_clipHistory || !m_clipHistory->isEnabled() || m_clipHistory->count() == 0;
    }

    QRectF shelfPaneRect(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).shelfPane;
    }
    QRectF clipPaneRect(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).clipPane;
    }
    QRectF shelfTilesRect(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).tiles;
    }
    QRectF shelfSearchRect(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).tools.search;
    }
    QRectF shelfFileBatchRect(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).tools.batch;
    }
    QRectF shelfCategoryManageRect(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).tools.category;
    }
    QRectF shelfCategoryTabsViewport(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).tabsViewport;
    }
    QRectF clipboardListRect(const QRectF &body) const
    {
        return computeShelfMetrics(body, verticalLayout(), clipboardColumnCompact()).clipList;
    }

    QRectF shelfItemRect(int visibleIndex, const QRectF &tiles) const
    {
        if (visibleIndex < 0)
            return {};
        const ShelfMetrics m = computeShelfMetrics(m_lastCtx.cardRect, verticalLayout(), clipboardColumnCompact());
        const ShelfGrid g = gridFromMetrics(m);
        const int row = visibleIndex / g.cols;
        const int col = visibleIndex % g.cols;
        const qreal x = tiles.left() + col * (g.tileW + g.gapX);
        const qreal y = tiles.top() + row * (g.tileH + g.gapY) - m_shelfScroll;
        const QRectF r(x, y, g.tileW, g.tileH);
        if (r.bottom() < tiles.top() + 2.0 || r.top() > tiles.bottom() - 2.0)
            return {};
        return r;
    }

    QRectF shelfRemoveRect(const QRectF &item) const
    {
        const qreal d = 14.0;
        return QRectF(item.right() - d - 2.0, item.top() + 2.0, d, d);
    }

    int shelfCategoryTabCount() const
    {
        return m_shelf ? (2 + m_shelf->categories().size()) : 0;
    }

    QRectF shelfCategoryTabRect(int index, const QRectF &body) const
    {
        if (index < 0 || index >= shelfCategoryTabCount())
            return {};
        const QRectF view = shelfCategoryTabsViewport(body);
        const qreal maxScroll = qMax(0.0, qreal(shelfCategoryTabCount()) * kCategoryTabW - view.width());
        const qreal scroll = qBound(0.0, m_categoryTabScroll, maxScroll);
        return QRectF(view.left() + qreal(index) * kCategoryTabW - scroll, view.top(),
                      kCategoryTabW - 4.0, view.height());
    }

    bool shelfSearchAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        const ShelfMetrics m = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact());
        return shelfTitleToolHitRect(m.tools.search, m.shelfPane).contains(pos);
    }
    bool shelfFileBatchAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        const ShelfMetrics m = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact());
        return shelfTitleToolHitRect(m.tools.batch, m.shelfPane).contains(pos);
    }
    bool shelfCategoryManageAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        const ShelfMetrics m = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact());
        return shelfTitleToolHitRect(m.tools.category, m.shelfPane).contains(pos);
    }
    int shelfCategoryTabAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        const ShelfMetrics m = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact());
        const QRectF view = m.tabsViewport.adjusted(0.0, -3.0, 0.0, 3.0);
        if (!view.contains(pos))
            return -1;
        const int n = shelfCategoryTabCount();
        for (int i = 0; i < n; ++i) {
            if (shelfCategoryTabRect(i, ctx.cardRect).adjusted(-2.0, 0.0, 2.0, 0.0).contains(pos))
                return i;
        }
        return -1;
    }

    void scrollCategoryTabIntoView(int index, const FullCardContext &ctx)
    {
        const QRectF view = shelfCategoryTabsViewport(ctx.cardRect);
        const qreal maxScroll = qMax(0.0, qreal(shelfCategoryTabCount()) * kCategoryTabW - view.width());
        if (maxScroll <= 0.5) {
            m_categoryTabScroll = 0.0;
            return;
        }
        const qreal left = qreal(index) * kCategoryTabW;
        const qreal right = left + kCategoryTabW;
        if (left < m_categoryTabScroll)
            m_categoryTabScroll = left;
        else if (right > m_categoryTabScroll + view.width())
            m_categoryTabScroll = right - view.width();
        m_categoryTabScroll = qBound(0.0, m_categoryTabScroll, maxScroll);
    }

    bool shelfScrollBarAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (!m_shelf || m_shelf->visibleCount() <= 0)
            return false;
        const ShelfMetrics m = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact());
        const ShelfGrid g = gridFromMetrics(m);
        if (shelfContentHeight(m_shelf->visibleCount(), g) <= m.tiles.height() + 0.5)
            return false;
        return m.scrollTrack.adjusted(-5.0, 0.0, 4.0, 0.0).contains(pos);
    }

    void setShelfScrollFromY(qreal y, const FullCardContext &ctx)
    {
        if (!m_shelf)
            return;
        const ShelfMetrics m = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact());
        const ShelfGrid g = gridFromMetrics(m);
        const qreal content = shelfContentHeight(m_shelf->visibleCount(), g);
        const qreal maxScroll = qMax(0.0, content - m.tiles.height());
        if (maxScroll <= 0.5)
            return;
        const qreal ratio = qBound(0.0, (y - m.tiles.top()) / qMax(1.0, m.tiles.height()), 1.0);
        m_shelfScroll = ratio * maxScroll;
        requestRepaint();
    }

    int shelfItemAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (!m_shelf)
            return -1;
        const QRectF tiles = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact()).tiles;
        if (!tiles.contains(pos))
            return -1;
        const int n = m_shelf->visibleCount();
        for (int vi = 0; vi < n; ++vi) {
            const QRectF r = shelfItemRect(vi, tiles);
            if (!r.isEmpty() && r.contains(pos))
                return m_shelf->visibleToReal(vi);
        }
        return -1;
    }

    int shelfRemoveAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (!m_shelf)
            return -1;
        const QRectF tiles = computeShelfMetrics(ctx.cardRect, ctx.vertical, clipboardColumnCompact()).tiles;
        const int n = m_shelf->visibleCount();
        for (int vi = 0; vi < n; ++vi) {
            const int realIdx = m_shelf->visibleToReal(vi);
            if (realIdx != m_hotShelf && realIdx != m_pressedShelf)
                continue;
            const QRectF r = shelfItemRect(vi, tiles);
            if (!r.isEmpty() && shelfRemoveRect(r).adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos))
                return realIdx;
        }
        return -1;
    }

    QRectF clipboardItemRect(int index, const QRectF &list) const
    {
        const qreal y = list.top() + qreal(index) * kRowH - m_clipScroll;
        const QRectF r(list.left(), y, list.width(), kRowH);
        if (r.bottom() < list.top() + 2.0 || r.top() > list.bottom() - 2.0)
            return {};
        return r;
    }
    QRectF clipboardPinRect(const QRectF &row) const
    {
        return QRectF(row.left() + 42.0, row.center().y() - 7.0, 14.0, 14.0);
    }
    QRectF clipboardThumbRect(const QRectF &row) const
    {
        const qreal s = 22.0;
        return QRectF(clipboardPinRect(row).right() + 6.0,
                      row.center().y() - s * 0.5, s, s);
    }
    QRectF clipboardDeleteRect(const QRectF &row) const
    {
        return QRectF(row.right() - 20.0, row.center().y() - 7.0, 14.0, 14.0);
    }
    QRectF clipboardSettingsRect(const QRectF &body) const
    {
        if (m_clipHistory && m_clipHistory->isEnabled())
            return {};
        return clipPaneRect(body);
    }

    int clipboardItemAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (clipboardColumnCompact() || !m_clipHistory)
            return -1;
        const QRectF list = computeShelfMetrics(ctx.cardRect, ctx.vertical, false).clipList;
        const int n = m_clipHistory->visibleEntries().size();
        for (int i = 0; i < n; ++i) {
            const QRectF r = clipboardItemRect(i, list);
            if (!r.isEmpty() && r.adjusted(0.0, -1.0, 0.0, 1.0).contains(pos))
                return i;
        }
        return -1;
    }
    int clipboardPinAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (clipboardColumnCompact() || !m_clipHistory)
            return -1;
        const QRectF list = computeShelfMetrics(ctx.cardRect, ctx.vertical, false).clipList;
        const int n = m_clipHistory->visibleEntries().size();
        for (int i = 0; i < n; ++i) {
            const QRectF r = clipboardItemRect(i, list);
            if (!r.isEmpty() && clipboardPinRect(r).adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos))
                return i;
        }
        return -1;
    }
    int clipboardDeleteAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (clipboardColumnCompact() || !m_clipHistory)
            return -1;
        const QRectF list = computeShelfMetrics(ctx.cardRect, ctx.vertical, false).clipList;
        const int n = m_clipHistory->visibleEntries().size();
        for (int i = 0; i < n; ++i) {
            if (m_hotClip != i && m_pressedClip != i)
                continue;
            const QRectF r = clipboardItemRect(i, list);
            if (!r.isEmpty() && clipboardDeleteRect(r).adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos))
                return i;
        }
        return -1;
    }
    bool clipboardSettingsAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (m_clipHistory && m_clipHistory->isEnabled())
            return false;
        const QRectF r = computeShelfMetrics(ctx.cardRect, ctx.vertical, true).clipPane;
        return !r.isEmpty() && r.contains(pos);
    }

    // Actions
    void startShelfDrag(int index)
    {
        if (!m_shelf || index < 0 || index >= m_shelf->count() || m_shelfDragging)
            return;
        const FileShelfItem it = m_shelf->items().at(index);
        if (it.invalid || it.path.isEmpty())
            return;
        m_shelfDragging = true;
        syncPopupInteractionLock();
        void *hwnd = (m_host && m_host->hostWidget())
                         ? reinterpret_cast<void *>(m_host->hostWidget()->winId())
                         : nullptr;
        FileShelf::beginCopyOrLinkDrag(QStringList{it.path}, hwnd);
        m_shelfDragging = false;
        m_pressedShelf = -1;
        syncPopupInteractionLock();
        requestRepaint();
    }

    void removeShelfItemAt(int index)
    {
        if (m_shelf)
            m_shelf->removeAt(index);
    }

    void toggleShelfPinAt(int index)
    {
        if (m_shelf)
            m_shelf->togglePinAt(index);
    }

    void openShelfItemAt(int index)
    {
        if (!m_shelf || index < 0 || index >= m_shelf->count())
            return;
        const FileShelfItem it = m_shelf->items().at(index);
        if (it.invalid || it.path.isEmpty())
            return;
        QDesktopServices::openUrl(QUrl::fromLocalFile(it.path));
    }

    void openShelfSearch()
    {
        if (!m_shelf)
            return;
        if (m_shelfSearch) { m_shelfSearch->close(); m_shelfSearch = nullptr; }
        QSet<int> allowed;
        for (int vi = 0; vi < m_shelf->visibleCount(); ++vi)
            allowed.insert(m_shelf->visibleToReal(vi));
        auto *popup = new ShelfSearchPopup(m_shelf->items(), [this](int idx) { openShelfItemAt(idx); }, this, allowed, !m_shelf->activeCategory().isEmpty());
        m_shelfSearch = popup;
        syncPopupInteractionLock();
        popup->show();
        popup->raise();
        popup->activateWindow();
    }

    void openShelfCategories()
    {
        if (!m_shelf)
            return;
        if (m_shelfCategory) { m_shelfCategory->close(); m_shelfCategory = nullptr; }
        auto *popup = new ShelfCategoryPopup(
            m_shelf->categories(), m_shelf->activeCategory(),
            [this](const QString &cat) {
                if (m_shelf) { m_shelf->setActiveCategory(cat); m_shelfScroll = 0; requestRepaint(); }
            },
            [this](const QStringList &names) { if (m_shelf) m_shelf->createCategories(names); },
            [this](const QString &o, const QString &n) { if (m_shelf) m_shelf->renameCategory(o, n); },
            [this](const QString &n) { if (m_shelf) m_shelf->removeCategory(n); },
            this);
        m_shelfCategory = popup;
        syncPopupInteractionLock();
        popup->show();
        popup->raise();
        popup->activateWindow();
    }

    void openShelfFileBatch()
    {
        if (!m_shelf)
            return;
        if (m_shelfFileBatch) { m_shelfFileBatch->close(); m_shelfFileBatch = nullptr; }
        auto *popup = new ShelfFileBatchPopup(
            m_shelf->items(), m_shelf->categories(),
            [this](const QVector<int> &idxs, const QString &cat) { if (m_shelf) m_shelf->setCategoryBatch(idxs, cat); },
            [this](const QVector<int> &idxs) { if (m_shelf) m_shelf->removeAtBatch(idxs); },
            this);
        m_shelfFileBatch = popup;
        syncPopupInteractionLock();
        popup->show();
        popup->raise();
        popup->activateWindow();
    }

    void openClipboardImagePreview(int index)
    {
        if (!m_clipHistory)
            return;
        const auto items = m_clipHistory->visibleEntries();
        if (index < 0 || index >= items.size())
            return;
        const auto &it = items.at(index);
        if (it.kind != ClipboardHistory::Kind::Image || it.imageData.isEmpty())
            return;
        const QImage full = ClipboardHistory::decodeImageBytes(it.imageData);
        if (full.isNull())
            return;
        // Keep only a display-sized image in the preview widget. The full decode
        // is a local that dies here; the preview needs no pixel data beyond what
        // fits on screen.
        QScreen *screen = ownerScreen();
        const QRect geometry = screen ? screen->geometry() : QRect(0, 0, 960, 720);
        const QRectF area = QRectF(geometry).adjusted(24.0, 24.0, -24.0, -24.0);
        const qreal capH = 32.0, btnH = 36.0, gap = 12.0, pad = 18.0;
        QSize maxImage(int(area.width() - pad * 2.0),
                       int(area.height() - pad * 2.0 - capH - btnH - gap * 2.0));
        if (maxImage.width() < 160)
            maxImage.setWidth(160);
        if (maxImage.height() < 120)
            maxImage.setHeight(120);
        QImage display = full;
        if (full.width() > maxImage.width() || full.height() > maxImage.height())
            display = full.scaled(maxImage, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (m_clipPreview) { m_clipPreview->close(); m_clipPreview = nullptr; }
        auto *preview = new ClipboardImagePreview(display, it.imageWidth, it.imageHeight, it.id, this);
        m_clipPreview = preview;
        syncPopupInteractionLock();
        preview->show();
        preview->raise();
        preview->activateWindow();
    }

    void activateClipboardItem(int index)
    {
        if (!m_clipHistory)
            return;
        const auto items = m_clipHistory->visibleEntries();
        if (index < 0 || index >= items.size())
            return;
        if (items.at(index).kind == ClipboardHistory::Kind::Image)
            openClipboardImagePreview(index);
        else
            copyClipboardItemAt(index);
    }

    void copyClipboardItemAt(int index)
    {
        if (!m_clipHistory)
            return;
        const auto items = m_clipHistory->visibleEntries();
        if (index < 0 || index >= items.size())
            return;
        m_clipHistory->copyEntryById(items.at(index).id);
    }

    void toggleClipboardPin(int index)
    {
        if (!m_clipHistory)
            return;
        const auto items = m_clipHistory->visibleEntries();
        if (index < 0 || index >= items.size())
            return;
        m_clipHistory->togglePinById(items.at(index).id);
    }

    void removeClipboardItemAt(int index)
    {
        if (!m_clipHistory)
            return;
        const auto items = m_clipHistory->visibleEntries();
        if (index < 0 || index >= items.size())
            return;
        m_clipHistory->removeById(items.at(index).id);
    }

    void armClipboardFileRead()
    {
        m_clipboardRetries = 0;
        if (m_clipboardReadTimer)
            m_clipboardReadTimer->start(50);
    }

    void readClipboardFiles()
    {
#ifdef Q_OS_WIN
        void *hwnd = m_clipboardListener
                         ? reinterpret_cast<void *>(m_clipboardListener->winId())
                         : nullptr;
        if (m_clipHistory) {
            if (m_clipHistory->ingest(hwnd))
                return;
        } else if (m_shelf) {
            if (m_shelf->ingestExplorerFiles(hwnd))
                return;
        } else {
            return;
        }
        if (m_clipboardRetries < 5) {
            ++m_clipboardRetries;
            if (m_clipboardReadTimer)
                m_clipboardReadTimer->start(40);
        }
#endif
    }

    void showShelfItemTip(int index, const QPoint &globalPos)
    {
        if (!m_host || !m_shelf || index < 0 || index >= m_shelf->count()) {
            if (m_host) m_host->hideTooltip();
            return;
        }
        const FileShelfItem &it = m_shelf->items().at(index);
        QString tip = QFileInfo(it.path).fileName();
        if (tip.isEmpty())
            tip = it.path;
        if (it.invalid)
            tip += shelfTr("（已失效）", " (Missing)");
        m_host->showTooltip(globalPos, tip);
    }

    void showClipboardItemTip(int index, const QPoint &globalPos)
    {
        if (!m_host || !m_clipHistory) {
            if (m_host) m_host->hideTooltip();
            return;
        }
        const auto items = m_clipHistory->visibleEntries();
        if (index < 0 || index >= items.size()) {
            m_host->hideTooltip();
            return;
        }
        const auto &it = items.at(index);
        QString tip;
        if (it.kind == ClipboardHistory::Kind::Image) {
            tip = shelfTr("图片 %1×%2（点击预览）", "Image %1x%2 (click to preview)").arg(it.imageWidth).arg(it.imageHeight);
        } else {
            tip = it.text.left(240);
            if (it.text.size() > 240)
                tip += QStringLiteral("…");
        }
        m_host->showTooltip(globalPos, tip);
    }

    void paintExpandedTrayImpl(QPainter &p, const FullCardContext &ctx) const;

    INativePluginHost *m_host = nullptr;
    bool m_darkTheme = true;
    QColor m_accentColor = QColor(255, 140, 40);
    FileShelf *m_shelf = nullptr;
    ClipboardHistory *m_clipHistory = nullptr;
    QTimer *m_shelfWatch = nullptr;
    QTimer *m_clipboardReadTimer = nullptr;
    ClipboardListenerWidget *m_clipboardListener = nullptr;
    int m_clipboardRetries = 0;

    QPointer<QWidget> m_shelfSearch;
    QPointer<QWidget> m_shelfCategory;
    QPointer<QWidget> m_shelfFileBatch;
    QPointer<QWidget> m_clipPreview;
    // Decoded thumbnails are keyed by entry id; cleared on every changed().
    // mutable: populated lazily from the const paint path.
    mutable QHash<quint64, QPixmap> m_clipThumbCache;

    FullCardContext m_lastCtx;
    bool m_activeVisible = false;
    bool m_interactionLocked = false;
    bool m_shelfDragging = false;
    bool m_shelfDropHover = false;

    qreal m_shelfScroll = 0.0;
    qreal m_clipScroll = 0.0;
    qreal m_categoryTabScroll = 0.0;
    bool m_shelfScrollDragging = false;

    QPointF m_pressPos;
    int m_hotShelf = -1;
    int m_pressedShelf = -1;
    bool m_pressedShelfRemove = false;
    int m_hotClip = -1;
    int m_pressedClip = -1;
    bool m_pressedClipPin = false;
    bool m_pressedClipDelete = false;
    bool m_hotShelfSearch = false;
    bool m_pressedShelfSearch = false;
    bool m_hotShelfFileBatch = false;
    bool m_pressedShelfFileBatch = false;
    bool m_hotShelfCategoryBtn = false;
    bool m_pressedShelfCategoryBtn = false;
    int m_hotShelfCategory = -1;
    int m_pressedShelfCategory = -1;
    bool m_hotClipSettings = false;
    bool m_pressedClipSettings = false;
};

// --- Verbatim paintExpandedTray body adapted to OurLandShelfPlugin ---
void OurLandShelfPlugin::paintExpandedTrayImpl(QPainter &p, const FullCardContext &ctx) const
{
    const QRectF body = ctx.cardRect;
    const qreal opacity = ctx.opacity;
    p.save();
    p.setOpacity(opacity);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QFont titleFont = yahei(baseFont(), scaledFont(10.0), QFont::DemiBold);
    const QFont nameFont = yahei(baseFont(), scaledFont(8.0));
    const QFont rowFont = yahei(baseFont(), scaledFont(8.5));
    const QFont timeFont = yahei(baseFont(), scaledFont(8.0));

    const QRectF shelfPane = shelfPaneRect(body);
    const QRectF tiles = shelfTilesRect(body);
    p.setFont(titleFont);
    p.setPen(islandText(230));
    p.drawText(QRectF(shelfPane.left(), shelfPane.top(), shelfPane.width(), kTitleH),
               Qt::AlignVCenter | Qt::AlignLeft, shelfTr("置物架", "Shelf"));

    // Search magnifier at the right end of the shelf title row.
    {
        const QRectF sr = shelfSearchRect(body);
        const bool hot = m_hotShelfSearch;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, hot ? 34 : 16));
        p.drawEllipse(sr);
        const QPointF c = sr.center();
        QPen stroke(islandText(hot ? 240 : 190), 1.4);
        p.setPen(stroke);
        p.setBrush(Qt::NoBrush);
        const qreal r = sr.width() * 0.24;
        p.drawEllipse(c + QPointF(-1.0, -1.0), r, r);
        p.drawLine(c + QPointF(-1.0 + r * 0.72, -1.0 + r * 0.72),
                   c + QPointF(sr.width() * 0.30, sr.height() * 0.30));
    }

    // Category-batch icon (tag) left of the file-batch icon.
    {
        const QRectF cr = shelfCategoryManageRect(body);
        const bool hot = m_hotShelfCategoryBtn;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, hot ? 34 : 16));
        p.drawRoundedRect(cr, 5.0, 5.0);
        QPen stroke(islandText(hot ? 240 : 190), 1.3);
        p.setPen(stroke);
        p.setBrush(Qt::NoBrush);
        const QPointF c = cr.center();
        QPainterPath tag;
        tag.moveTo(c.x() - 5.0, c.y() - 1.5);
        tag.lineTo(c.x() - 5.0, c.y() - 4.5);
        tag.lineTo(c.x() - 1.0, c.y() - 4.5);
        tag.lineTo(c.x() + 5.0, c.y() + 1.5);
        tag.lineTo(c.x() + 1.0, c.y() + 5.0);
        tag.lineTo(c.x() - 5.0, c.y() - 1.5);
        tag.closeSubpath();
        p.drawPath(tag);
        p.drawEllipse(c + QPointF(-2.5, -2.0), 1.0, 1.0);
    }

    // File-batch icon (stacked lines with a check mark) left of the magnifier.
    {
        const QRectF br = shelfFileBatchRect(body);
        const bool hot = m_hotShelfFileBatch;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, hot ? 34 : 16));
        p.drawRoundedRect(br, 5.0, 5.0);
        QPen stroke(islandText(hot ? 240 : 190), 1.3);
        p.setPen(stroke);
        p.setBrush(Qt::NoBrush);
        const QPointF c = br.center();
        const qreal lx = c.x() - br.width() * 0.24;
        const qreal rx = c.x() + br.width() * 0.16;
        for (int i = 0; i < 2; ++i) {
            const qreal ly = c.y() - 3.5 + qreal(i) * 4.0;
            p.drawLine(QPointF(lx, ly), QPointF(rx, ly));
        }
        p.drawLine(QPointF(c.x() + 1.0, c.y() + 3.5),
                   QPointF(c.x() + 3.0, c.y() + 5.5));
        p.drawLine(QPointF(c.x() + 3.0, c.y() + 5.5),
                   QPointF(c.x() + 6.0, c.y() + 0.5));
    }

    // Category tabs in the middle of the title row. The row scrolls
    // horizontally when it overflows; labels fade out at both viewport edges.
    if (m_shelf) {
        const QRectF view = shelfCategoryTabsViewport(body);
        const int n = shelfCategoryTabCount();
        const qreal maxScroll = qMax(0.0, qreal(n) * kCategoryTabW - view.width());
        const bool scrollable = maxScroll > 0.5;
        const QString active = m_shelf->activeCategory();
        QFont tabFont = yahei(baseFont(), scaledFont(8.0));
        const QFontMetricsF fm(tabFont);
        p.save();
        p.setClipRect(view);
        for (int i = 0; i < n; ++i) {
            const QRectF tr = shelfCategoryTabRect(i, body);
            if (tr.right() < view.left() || tr.left() > view.right())
                continue;
            const bool hot = (m_hotShelfCategory == i);
            const QString cat = (i == 0) ? QString()
                                : (i == 1) ? FileShelf::uncategorizedKey()
                                           : m_shelf->categories().at(i - 2);
            const bool selected = cat == active;
            const QString label = (i == 0) ? QStringLiteral("全部")
                                  : (i == 1) ? QStringLiteral("未分类")
                                             : cat;
            qreal fade = 1.0;
            if (scrollable) {
                const qreal cx = tr.center().x();
                if (cx < view.left() + kCategoryFade)
                    fade = qMin(fade, (cx - view.left()) / kCategoryFade);
                if (cx > view.right() - kCategoryFade)
                    fade = qMin(fade, (view.right() - cx) / kCategoryFade);
                fade = qBound(0.0, fade, 1.0);
            }
            if (fade <= 0.01)
                continue;
            QPainterPath bg;
            bg.addRoundedRect(tr, 6.0, 6.0);
            p.setPen(hot ? QPen(QColor(255, 255, 255, int(210 * fade)), 1.15)
                         : Qt::NoPen);
            const int bgAlpha = selected ? 52 : (hot ? 30 : 12);
            p.setBrush(QColor(255, 255, 255, int(bgAlpha * fade)));
            p.drawPath(bg);
            p.setFont(tabFont);
            const int textAlpha = selected ? 250 : (hot ? 225 : 175);
            p.setPen(islandText(int(textAlpha * fade)));
            p.drawText(tr, Qt::AlignCenter,
                       fm.elidedText(label, Qt::ElideMiddle, tr.width() - 4.0));
        }
        p.restore();
    }

    const bool emptyShelf = !m_shelf || m_shelf->visibleCount() == 0;
    if (emptyShelf) {
        // Previous empty state stroked a dashed rounded rect with NoBrush.
        // The well then showed whatever was behind it. On a layered island
        // that is often the Source-cleared transparent-black backing store,
        // which reads as a solid black rounded rectangle. islandMuted text
        // on a light island is dark navy, so the hint became unreadable.
        const QRectF well = tiles.adjusted(0.0, 2.0, 0.0, -2.0);
        QPainterPath dash;
        dash.addRoundedRect(well, 12.0, 12.0);
        const bool hover = m_shelfDropHover;
        if (islandBodyDark()) {
            // Subtle lifted well on a dark island, never a solid black block.
            p.setBrush(QColor(255, 255, 255, hover ? 52 : 36));
            QPen pen(islandMuted(hover ? 200 : 140));
            pen.setWidthF(1.2);
            pen.setStyle(Qt::DashLine);
            pen.setDashPattern({3.5, 3.0});
            p.setPen(pen);
        } else {
            // Opaque-enough light fill so a punched black hole cannot show.
            p.setBrush(hover ? QColor(0xF4, 0xF6, 0xFA, 245)
                             : QColor(0xFF, 0xFF, 0xFF, 230));
            QPen pen(QColor(0xC5, 0xCA, 0xD3, hover ? 220 : 180));
            pen.setWidthF(1.2);
            pen.setStyle(Qt::DashLine);
            pen.setDashPattern({3.5, 3.0});
            p.setPen(pen);
        }
        p.drawPath(dash);
        p.setFont(nameFont);
        if (islandBodyDark())
            p.setPen(islandText(230));
        else
            p.setPen(QColor(0x1A, 0x1D, 0x22, 230));
        p.drawText(tiles, Qt::AlignCenter, shelfTr("把文件拖到这儿，只记位置", "Drop files here (links only)"));
    } else {
        if (m_shelfDropHover) {
            QPainterPath glow;
            glow.addRoundedRect(tiles, 12.0, 12.0);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 22));
            p.drawPath(glow);
        }
        const ShelfMetrics m = computeShelfMetrics(body, verticalLayout(),
                                                   clipboardColumnCompact());
        const ShelfGrid g = gridFromMetrics(m);
        p.setClipRect(tiles.adjusted(-2.0, -2.0, 2.0, 2.0));
        for (int vi = 0; vi < m_shelf->visibleCount(); ++vi) {
            const int real = m_shelf->visibleToReal(vi);
            const QRectF r = shelfItemRect(vi, tiles);
            if (r.bottom() < tiles.top() - 2.0 || r.top() > tiles.bottom() + 2.0)
                continue;
            const FileShelfItem &it = m_shelf->items().at(real);
            const bool hot = (m_hotShelf == real);
            QPainterPath chip;
            chip.addRoundedRect(r, 12.0, 12.0);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, hot ? 36 : 16));
            p.drawPath(chip);

            p.setOpacity(opacity * (it.invalid ? 0.38 : 1.0));
            const QRectF iconBox(r.center().x() - g.icon * 0.5,
                                 r.top() + 6.0, g.icon, g.icon);
            const QPixmap icon = m_shelf->thumbnailFor(
                it.path, int(g.icon * devicePixelRatioF()));
            if (!icon.isNull())
                p.drawPixmap(iconBox.toRect(), icon);

            p.setFont(nameFont);
            p.setPen(islandText(it.invalid ? 160 : 230));
            const QString name = QFileInfo(it.path).fileName();
            const QString full = name.isEmpty() ? it.path : name;
            const QFontMetricsF fm(nameFont);
            const qreal textW = r.width() - 10.0;
            const QRectF textBox(r.left() + 5.0, iconBox.bottom() + 2.0,
                                 textW, r.bottom() - iconBox.bottom() - 4.0);
            const qreal lineH = fm.height();
            if (fm.horizontalAdvance(full) <= textW || textBox.height() < lineH * 1.5) {
                p.drawText(textBox, Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine,
                           fm.elidedText(full, Qt::ElideMiddle, textW));
            } else {
                // Two lines: longest prefix that fits, then elide the remainder.
                int cut = 1;
                while (cut < full.size()
                       && fm.horizontalAdvance(full.left(cut)) <= textW)
                    ++cut;
                const QString first = fm.elidedText(full.left(cut), Qt::ElideMiddle, textW);
                const QString second = fm.elidedText(full.mid(cut), Qt::ElideMiddle, textW);
                p.drawText(QRectF(textBox.left(), textBox.top(), textW, lineH),
                           Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine, first);
                p.drawText(QRectF(textBox.left(), textBox.top() + lineH, textW, lineH),
                           Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine, second);
            }
            p.setOpacity(opacity);

            if (it.pinned) {
                const QPointF pin(r.left() + 11.0, r.top() + 11.0);
                QPen pinPen(QColor(255, 205, 90, 235), 1.6);
                p.setPen(pinPen);
                p.setBrush(QColor(255, 205, 90, 220));
                p.drawEllipse(pin + QPointF(0.0, -2.5), 3.0, 3.0);
                p.drawLine(pin + QPointF(0.0, -0.5), pin + QPointF(0.0, 4.5));
            }

            if (hot) {
                const QRectF x = shelfRemoveRect(r);
                QPainterPath xb;
                xb.addEllipse(x);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(20, 20, 24, 210));
                p.drawPath(xb);
                QPen xp(QColor(240, 240, 245));
                xp.setWidthF(1.4);
                p.setPen(xp);
                const QPointF c = x.center();
                const qreal o = 3.0;
                p.drawLine(c + QPointF(-o, -o), c + QPointF(o, o));
                p.drawLine(c + QPointF(o, -o), c + QPointF(-o, o));
            }
        }
        p.setClipping(false);

        // Vertical scroll indicator at the right edge when the shelf overflows.
        const qreal content = shelfContentHeight(m_shelf->visibleCount(), g);
        if (content > tiles.height() + 0.5) {
            const qreal barH = qMin(m.tiles.height() * 0.35, 120.0);
            const qreal trackX = m.scrollTrack.left();
            const qreal trackY = m.scrollTrack.top();
            const qreal trackH = m.scrollTrack.height();
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 30));
            p.drawRoundedRect(QRectF(trackX, trackY, 3.0, trackH), 1.5, 1.5);
            const qreal maxScroll = qMax(0.0, content - tiles.height());
            const qreal frac = maxScroll > 0.0 ? qBound(0.0, m_shelfScroll / maxScroll, 1.0) : 0.0;
            const qreal knobY = trackY + frac * (trackH - barH);
            p.setBrush(QColor(255, 255, 255, m_shelfScrollDragging ? 230 : 120));
            p.drawRoundedRect(QRectF(trackX, knobY, 3.0, barH), 1.5, 1.5);
        }
    }

    const QRectF clipPane = clipPaneRect(body);
    p.setFont(titleFont);
    p.setPen(islandText(230));
    const bool compact = clipboardColumnCompact();
    if (!compact) {
        p.drawText(QRectF(clipPane.left(), clipPane.top(), clipPane.width(), kTitleH),
                   Qt::AlignVCenter | Qt::AlignLeft, shelfTr("剪贴板", "Clipboard"));
        const QRectF list = clipboardListRect(body);
        p.setClipRect(list.adjusted(0.0, -1.0, 0.0, 1.0));
        const auto items = m_clipHistory->visibleEntries();
        for (int i = 0; i < items.size(); ++i) {
            const QRectF row = clipboardItemRect(i, list);
            if (row.bottom() < list.top() - 2.0 || row.top() > list.bottom() + 2.0)
                continue;
            const auto &it = items.at(i);
            const bool hot = (m_hotClip == i);
            if (hot) {
                QPainterPath bg;
                bg.addRoundedRect(row.adjusted(0.0, 1.0, 0.0, -1.0), 8.0, 8.0);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(255, 255, 255, 28));
                p.drawPath(bg);
            }
            const QString time = QDateTime::fromMSecsSinceEpoch(it.addedAtMs)
                                     .toString(QStringLiteral("HH:mm"));
            p.setFont(timeFont);
            p.setPen(islandMuted(200));
            p.drawText(QRectF(row.left(), row.top(), 40.0, row.height()),
                       Qt::AlignVCenter | Qt::AlignLeft, time);

            const QRectF pin = clipboardPinRect(row);
            p.setPen(QPen(it.pinned ? QColor(255, 200, 80, 230)
                                    : islandMuted(hot ? 200 : 120), 1.2));
            p.setBrush(it.pinned ? QColor(255, 200, 80, 220) : Qt::NoBrush);
            const QPointF pc = pin.center();
            QPainterPath pinMark;
            pinMark.moveTo(pc + QPointF(0.0, 4.2));
            pinMark.lineTo(pc + QPointF(0.0, 0.4));
            p.drawEllipse(QRectF(pc.x() - 3.0, pin.top() + 1.0, 6.0, 6.0));
            p.drawLine(pc + QPointF(0.0, 2.2), pc + QPointF(0.0, 5.0));

            const bool isImage = (it.kind == ClipboardHistory::Kind::Image
                                  && !it.imageData.isEmpty());
            if (isImage) {
                const QRectF thumb = clipboardThumbRect(row);
                QPainterPath tclip;
                tclip.addRoundedRect(thumb, 4.0, 4.0);
                p.setClipPath(tclip, Qt::IntersectClip);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, 80));
                p.drawRect(thumb);
                // Decode only the small thumbnail bytes; never the full PNG.
                auto cached = m_clipThumbCache.constFind(it.id);
                QPixmap pm;
                if (cached != m_clipThumbCache.constEnd()) {
                    pm = cached.value();
                } else if (!it.thumbData.isEmpty()) {
                    QImage img = QImage::fromData(it.thumbData, "PNG");
                    if (!img.isNull()) {
                        const qreal dpr = devicePixelRatioF();
                        const QSize box = thumb.size().toSize() * dpr;
                        if (img.size() != box)
                            img = img.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                        img.setDevicePixelRatio(dpr);
                        pm = QPixmap::fromImage(img);
                        if (m_clipThumbCache.size() >= ClipboardHistory::kMaxEntries)
                            m_clipThumbCache.clear();
                        m_clipThumbCache.insert(it.id, pm);
                    }
                }
                if (!pm.isNull()) {
                    const QSizeF logical(pm.width() / pm.devicePixelRatio(),
                                         pm.height() / pm.devicePixelRatio());
                    const QRectF dest(thumb.center().x() - logical.width() * 0.5,
                                      thumb.center().y() - logical.height() * 0.5,
                                      logical.width(), logical.height());
                    p.drawPixmap(dest, pm, QRectF(QPointF(0.0, 0.0), logical));
                }
                p.setClipRect(clipboardListRect(body).adjusted(0.0, -1.0, 0.0, 1.0));
            }

            QString preview;
            if (it.kind == ClipboardHistory::Kind::Image)
                preview = shelfTr("图片 %1×%2", "Image %1x%2").arg(it.imageWidth).arg(it.imageHeight);
            else
                preview = it.text.simplified();
            if (preview.isEmpty())
                preview = shelfTr("（空白）", "(Empty)");
            const qreal textLeft = isImage ? (clipboardThumbRect(row).right() + 6.0)
                                           : (pin.right() + 6.0);
            const QRectF textBox(textLeft, row.top(),
                                 qMax(0.0, clipboardDeleteRect(row).left() - 8.0 - textLeft),
                                 row.height());
            p.setFont(rowFont);
            p.setPen(islandText(230));
            p.drawText(textBox, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                       QFontMetricsF(rowFont).elidedText(preview, Qt::ElideRight, textBox.width()));

            if (hot) {
                const QRectF x = clipboardDeleteRect(row);
                QPen xp(islandMuted(220));
                xp.setWidthF(1.3);
                p.setPen(xp);
                const QPointF c = x.center();
                const qreal o = 3.0;
                p.drawLine(c + QPointF(-o, -o), c + QPointF(o, o));
                p.drawLine(c + QPointF(o, -o), c + QPointF(-o, o));
            }
        }
        p.setClipping(false);
    } else {
        p.setFont(rowFont);
        p.setPen(islandMuted(190));
        const bool enabled = m_clipHistory && m_clipHistory->isEnabled();
        if (enabled) {
            p.drawText(clipPane, Qt::AlignVCenter | Qt::AlignLeft,
                       shelfTr("剪贴板  暂无记录", "Clipboard  Empty"));
        } else {
            const bool hot = m_hotClipSettings;
            QString left = shelfTr("剪贴板  ", "Clipboard  ");
            QString link = shelfTr("已关闭 · 点击立即开启", "Disabled · Click to enable");
            const QFontMetricsF fm(rowFont);
            const qreal leftW = fm.horizontalAdvance(left);
            p.drawText(clipPane, Qt::AlignVCenter | Qt::AlignLeft, left);
            p.setPen(hot ? islandAccent() : islandText(210));
            QFont linkFont = rowFont;
            linkFont.setUnderline(hot);
            p.setFont(linkFont);
            p.drawText(QRectF(clipPane.left() + leftW, clipPane.top(),
                              qMax(0.0, clipPane.width() - leftW), clipPane.height()),
                       Qt::AlignVCenter | Qt::AlignLeft, link);
        }
    }

    p.restore();
}


extern "C" {

OURLAND_D3_EXPORT uint32_t ourland_d3_abi_version()
{
    return OurLandNative::kNativePluginAbiVersion;
}

OURLAND_D3_EXPORT const char *ourland_d3_qt_version()
{
    return QT_VERSION_STR;
}

OURLAND_D3_EXPORT OurLandNative::INativePlugin *ourland_d3_create_plugin()
{
    return new OurLandShelfPlugin();
}

OURLAND_D3_EXPORT void ourland_d3_destroy_plugin(OurLandNative::INativePlugin *plugin)
{
    delete plugin;
}

} // extern "C"
