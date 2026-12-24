#pragma once

/*
 * OurLand D3 Native Plugin ABI (Major.Minor)
 *
 * ==========================================================================
 * D3 ABI 演进铁律（严格遵守，确保老插件向后兼容不闪退）：
 *   1. 严禁重排、删除或修改已有虚函数的声明顺序、参数列表与返回值签名。
 *   2. 新增非破坏性能力时，只允许在接口类定义【末尾】追加带默认实现的虚函数，
 *      并递增 OURLAND_D3_ABI_MINOR（插件可通过 host->hostAbiMinor() 探测能力）。
 *   3. 仅在发生破坏性接口变更、编译器/ABI 切换或 Qt 主次版本升级时，
 *      才递增 OURLAND_D3_ABI_MAJOR 并将 OURLAND_D3_ABI_MINOR 重置为 0。
 *   4. 兼容性判定规则：
 *      - 同 Major 且 插件 Minor <= 宿主 Minor：完全兼容，老插件免重编直接运行。
 *      - 同 Major 且 插件 Minor >  宿主 Minor：宿主过旧，禁止实例化并在管理页提示升级。
 *      - 不同 Major：主版本不兼容，禁止实例化并在管理页提示更新插件或主程序。
 * ==========================================================================
 */

#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <QtGlobal>

#include <cstdint>

class QWidget;

#if defined(OURLAND_D3_PLUGIN_BUILD)
#  if defined(_WIN32)
#    define OURLAND_D3_EXPORT __declspec(dllexport)
#  else
#    define OURLAND_D3_EXPORT __attribute__((visibility("default")))
#  endif
#else
#  define OURLAND_D3_EXPORT
#endif

namespace OurLandNative {

#define OURLAND_D3_ABI_MAJOR 4
#define OURLAND_D3_ABI_MINOR 1
#define OURLAND_D3_MAKE_ABI(major, minor) (((major) * 1000) + (minor))
#define OURLAND_D3_ABI_VERSION OURLAND_D3_MAKE_ABI(OURLAND_D3_ABI_MAJOR, OURLAND_D3_ABI_MINOR)

inline constexpr int kNativePluginAbiMajor = OURLAND_D3_ABI_MAJOR;
inline constexpr int kNativePluginAbiMinor = OURLAND_D3_ABI_MINOR;
inline constexpr uint32_t kNativePluginAbiVersion = OURLAND_D3_ABI_VERSION;

// Decodes both legacy single-integer ABI values (e.g. 3 -> 3.0, 4 -> 4.0)
// and Major.Minor encoded values (e.g. 4000 -> 4.0, 4001 -> 4.1).
inline constexpr int nativeAbiMajor(int encoded)
{
    return encoded >= 1000 ? (encoded / 1000) : encoded;
}

inline constexpr int nativeAbiMinor(int encoded)
{
    return encoded >= 1000 ? (encoded % 1000) : 0;
}

enum class NativeLogLevel : int {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3
};

struct NativeMenuAction {
    QString id;
    QString label;
};

struct NativeInlineMetric {
    QString key;
    QString label;
    qreal percent = 0.0;
    bool valid = false;
};

struct CollapsedCapsuleContext {
    QRectF bodyRect;
    qreal opacity = 1.0;
    bool vertical = false;
    bool darkTheme = true;
    QColor textColor = QColor(255, 255, 255, 235);
    QColor accentColor = QColor(255, 140, 40);
    qreal dpiScale = 1.0;
    qreal shortSide = 32.0;
    QString fontFamily;
};

struct FullCardContext {
    QRectF cardRect;
    QRectF contentRect;
    qreal opacity = 1.0;
    bool vertical = false;
    bool darkTheme = true;
    QColor textColor = QColor(255, 255, 255, 235);
    QColor mutedColor = QColor(255, 255, 255, 160);
    QColor accentColor = QColor(255, 140, 40);
    qreal dpiScale = 1.0;
    qreal fontScale = 1.0;
    QString fontFamily;
    bool activeVisible = false;
};

struct FullCardDragEvent {
    QPointF pos;
    QStringList urls;
    QString text;
    bool hasImage = false;
    bool accepted = false;
};

class INativePluginHost {
public:
    virtual ~INativePluginHost() = default;

    virtual void requestRepaint() = 0;
    virtual void requestAnimationTick() = 0;
    virtual void requestLayoutUpdate() = 0;
    virtual void showCapsuleToast(const QString &text, int durationMs = 4000) = 0;

    virtual bool isDarkTheme() const = 0;
    virtual bool isHorizontalLayout() const = 0;
    virtual QColor accentColor() const = 0;
    virtual qreal dpiScale() const = 0;

    virtual void collapseIsland() = 0;
    virtual void suppressHoverUntilLeave() = 0;

    // Extended generic helpers (ABI v2)
    virtual void requestFullCardRepaint() { requestRepaint(); }
    virtual void showTooltip(const QPoint &globalPos,
                             const QString &text,
                             const QRect &anchorRect = QRect()) = 0;
    virtual void hideTooltip() = 0;
    virtual QWidget *hostWidget() const { return nullptr; }
    // Extended generic helpers (ABI v3): prevent host auto-collapse while a plugin
    // shows child popups or runs an OS modal drag-out loop.
    virtual void setHostInteractionLock(bool locked) { Q_UNUSED(locked); }

    // Extended generic helpers (ABI v4): unified host log entry & per-plugin config file.
    virtual void log(NativeLogLevel level, const QString &message) = 0;
    virtual QString configFilePath() const = 0;

    // Extended generic helpers (ABI v4.0+): query host minor version for optional capability probing.
    virtual int hostAbiMinor() const { return kNativePluginAbiMinor; }

    // Extended generic helpers (ABI v4.1+): current host UI language code (e.g. "zh-CN", "en-US").
    virtual QString languageCode() const { return QStringLiteral("zh-CN"); }
};

class INativePlugin {
public:
    virtual ~INativePlugin() = default;

    // Lifecycle
    virtual bool onLoad(INativePluginHost *host,
                        const QString &pluginDir,
                        const QVariantMap &settings)
    {
        Q_UNUSED(host);
        Q_UNUSED(pluginDir);
        Q_UNUSED(settings);
        return true;
    }
    virtual void onUnload() {}
    virtual void onSettingsChanged(const QVariantMap &settings) { Q_UNUSED(settings); }
    virtual void onTriggerPrimary() {}

    // Generic collapsed-capsule takeover extension point
    virtual bool wantsCollapsedCapsule() const { return false; }
    virtual bool blocksAutoExpand() const { return false; }
    virtual void tickAnimation(double dtSec, bool *stillBusy)
    {
        Q_UNUSED(dtSec);
        if (stillBusy)
            *stillBusy = false;
    }
    virtual QSizeF collapsedCapsuleSize(const CollapsedCapsuleContext &ctx) const
    {
        Q_UNUSED(ctx);
        return {};
    }
    virtual QPainterPath collapsedCapsuleShape(const CollapsedCapsuleContext &ctx) const
    {
        Q_UNUSED(ctx);
        return {};
    }
    virtual void paintCollapsedCapsule(QPainter &p, const CollapsedCapsuleContext &ctx)
    {
        Q_UNUSED(p);
        Q_UNUSED(ctx);
    }
    virtual bool onCollapsedMousePress(const QPointF &pos, const CollapsedCapsuleContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(ctx);
        return false;
    }
    virtual bool onCollapsedMouseMove(const QPointF &pos, const CollapsedCapsuleContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(ctx);
        return false;
    }
    virtual bool onCollapsedMouseRelease(const QPointF &pos, const CollapsedCapsuleContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(ctx);
        return false;
    }
    virtual void onCollapsedHoverLeave() {}
    virtual Qt::CursorShape collapsedCursorAt(const QPointF &pos,
                                              const CollapsedCapsuleContext &ctx) const
    {
        Q_UNUSED(pos);
        Q_UNUSED(ctx);
        return Qt::ArrowCursor;
    }

    // Generic collapsed-capsule inline metric rings (ABI v2)
    virtual QVector<NativeInlineMetric> collapsedInlineMetrics() const { return {}; }

    // Generic context-menu extension point
    virtual QVector<NativeMenuAction> contextMenuActions() const { return {}; }
    virtual void onContextMenuAction(const QString &actionId) { Q_UNUSED(actionId); }

    // Generic expanded fullCard painter & interaction extension point (ABI v2)
    virtual bool wantsFullCardPage() const { return false; }
    // Generic global drop-target capability (ABI v3): allows the host to route
    // OS drag-and-drop events to this fullCard plugin even when collapsed or on
    // another expanded page (switching to this plugin page while expanded).
    virtual bool wantsGlobalDropTarget() const { return false; }
    virtual void onFullCardVisibilityChanged(bool visible) { Q_UNUSED(visible); }
    virtual void paintFullCard(QPainter &p, const FullCardContext &ctx)
    {
        Q_UNUSED(p);
        Q_UNUSED(ctx);
    }
    virtual bool onFullCardMousePress(const QPointF &pos,
                                      Qt::MouseButton button,
                                      const FullCardContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(button);
        Q_UNUSED(ctx);
        return false;
    }
    virtual bool onFullCardMouseMove(const QPointF &pos, const FullCardContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(ctx);
        return false;
    }
    virtual bool onFullCardMouseRelease(const QPointF &pos,
                                        Qt::MouseButton button,
                                        const FullCardContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(button);
        Q_UNUSED(ctx);
        return false;
    }
    virtual bool onFullCardDoubleClick(const QPointF &pos, const FullCardContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(ctx);
        return false;
    }
    virtual void onFullCardHoverLeave() {}
    virtual Qt::CursorShape fullCardCursorAt(const QPointF &pos,
                                             const FullCardContext &ctx) const
    {
        Q_UNUSED(pos);
        Q_UNUSED(ctx);
        return Qt::ArrowCursor;
    }
    // Return true if the wheel event was consumed by internal scrolling; return false
    // at scroll boundaries so the host seamlessly switches expanded pages.
    virtual bool onFullCardWheel(const QPointF &pos,
                                 int angleDeltaY,
                                 const FullCardContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(angleDeltaY);
        Q_UNUSED(ctx);
        return false;
    }
    virtual bool onFullCardContextMenu(const QPointF &pos,
                                       const QPoint &globalPos,
                                       const FullCardContext &ctx)
    {
        Q_UNUSED(pos);
        Q_UNUSED(globalPos);
        Q_UNUSED(ctx);
        return false;
    }

    // Generic fullCard drag-and-drop extension point (ABI v2, for shelf and file plugins)
    virtual bool onFullCardDragEnter(FullCardDragEvent &ev, const FullCardContext &ctx)
    {
        Q_UNUSED(ev);
        Q_UNUSED(ctx);
        return false;
    }
    virtual bool onFullCardDragMove(FullCardDragEvent &ev, const FullCardContext &ctx)
    {
        Q_UNUSED(ev);
        Q_UNUSED(ctx);
        return false;
    }
    virtual void onFullCardDragLeave() {}
    virtual bool onFullCardDrop(FullCardDragEvent &ev, const FullCardContext &ctx)
    {
        Q_UNUSED(ev);
        Q_UNUSED(ctx);
        return false;
    }

    // Optional QWidget-based fullCard factory (fallback for non-painted cards)
    virtual QWidget *createFullCardWidget(QWidget *parent)
    {
        Q_UNUSED(parent);
        return nullptr;
    }

    // Extended generic callbacks (ABI v4.1+): live host language & theme synchronization.
    virtual void onLanguageChanged(const QString &languageCode) { Q_UNUSED(languageCode); }
    virtual void onThemeChanged(bool darkTheme, const QColor &accentColor)
    {
        Q_UNUSED(darkTheme);
        Q_UNUSED(accentColor);
    }
};

using AbiVersionFn = uint32_t (*)();
using QtVersionFn = const char *(*)();
using CreatePluginFn = INativePlugin *(*)();
using DestroyPluginFn = void (*)(INativePlugin *);

} // namespace OurLandNative
