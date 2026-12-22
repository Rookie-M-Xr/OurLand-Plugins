#pragma once

#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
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

inline constexpr uint32_t kNativePluginAbiVersion = 1;

struct NativeMenuAction {
    QString id;
    QString label;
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

    // Generic context-menu extension point
    virtual QVector<NativeMenuAction> contextMenuActions() const { return {}; }
    virtual void onContextMenuAction(const QString &actionId) { Q_UNUSED(actionId); }

    // Reserved generic expanded fullCard extension point (for future D3 fullCard plugins)
    virtual QWidget *createFullCardWidget(QWidget *parent)
    {
        Q_UNUSED(parent);
        return nullptr;
    }
};

using AbiVersionFn = uint32_t (*)();
using QtVersionFn = const char *(*)();
using CreatePluginFn = INativePlugin *(*)();
using DestroyPluginFn = void (*)(INativePlugin *);

} // namespace OurLandNative
