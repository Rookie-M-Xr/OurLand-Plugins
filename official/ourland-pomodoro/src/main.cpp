#include "ourland/NativePluginInterface.h"

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QVector>
#include <QtGlobal>

#include <cmath>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace {

inline constexpr int kMinFocusMinutes = 1;
inline constexpr int kMaxFocusMinutes = 120;
inline constexpr int kDefaultFocusMinutes = 25;

qreal lerpVal(qreal a, qreal b, qreal t)
{
    return a + (b - a) * t;
}

QRectF lerpRect(const QRectF &a, const QRectF &b, qreal t)
{
    t = qBound(0.0, t, 1.0);
    return QRectF(lerpVal(a.x(), b.x(), t),
                  lerpVal(a.y(), b.y(), t),
                  lerpVal(a.width(), b.width(), t),
                  lerpVal(a.height(), b.height(), t));
}

qreal staggerT(qreal t, qreal delay)
{
    return qBound(0.0, (t - delay) / qMax(0.001, 1.0 - delay), 1.0);
}

void addStadium(QPainterPath &path, const QRectF &r)
{
    if (r.width() < 3.0 || r.height() < 3.0)
        return;
    QPainterPath c;
    const qreal rad = qMin(r.width(), r.height()) * 0.5;
    c.addRoundedRect(r, rad, rad);
    path = path.isEmpty() ? c : path.united(c);
}

// Cinching neck between sibling pills so a split reads as liquid, not a pop.
void addLiquidBridge(QPainterPath &path, const QRectF &a, const QRectF &b)
{
    if (a.width() < 3.0 || b.width() < 3.0)
        return;
    const QPointF ca = a.center();
    const QPointF cb = b.center();
    const QPointF d = cb - ca;
    const qreal dist = std::hypot(d.x(), d.y());
    if (dist < 1.0)
        return;
    const qreal ra = qMin(a.width(), a.height()) * 0.5;
    const qreal rb = qMin(b.width(), b.height()) * 0.5;
    const qreal gap = dist - ra - rb;
    if (gap > 14.0 || gap < -8.0)
        return;
    const QPointF u(d.x() / dist, d.y() / dist);
    const QPointF n(-u.y(), u.x());
    const QPointF from = ca + u * ra * 0.88;
    const QPointF to = cb - u * rb * 0.88;
    const qreal t = qBound(0.0, (gap + 6.0) / 20.0, 1.0);
    const qreal waist = lerpVal(qMin(ra, rb) * 0.90, 1.1, t);
    const QPointF mid = (from + to) * 0.5;
    QPainterPath bridge;
    bridge.moveTo(from + n * ra * 0.72);
    bridge.quadTo(mid + n * waist, to + n * rb * 0.72);
    bridge.lineTo(to - n * rb * 0.72);
    bridge.quadTo(mid - n * waist, from - n * ra * 0.72);
    bridge.closeSubpath();
    path = path.united(bridge);
}

struct Spring {
    qreal x = 0.0;
    qreal v = 0.0;
    qreal target = 0.0;
    qreal k = 300.0;
    qreal c = 0.0;
    qreal eps = 0.05;

    Spring() { tune(300.0, 0.8); }

    Spring(qreal value, qreal stiffness, qreal ratio, qreal epsilon = 0.05)
        : x(value)
        , target(value)
        , k(stiffness)
        , eps(epsilon)
    {
        tune(stiffness, ratio);
    }

    void tune(qreal stiffness, qreal ratio)
    {
        k = stiffness;
        c = 2.0 * ratio * std::sqrt(stiffness);
    }

    void to(qreal t, qreal stiffness = -1.0, qreal ratio = -1.0)
    {
        target = t;
        if (stiffness > 0.0)
            tune(stiffness, ratio > 0.0 ? ratio : (c / (2.0 * std::sqrt(k))));
    }

    void snap(qreal value)
    {
        x = target = value;
        v = 0.0;
    }

    bool rest() const
    {
        return std::abs(x - target) < eps && std::abs(v) < eps * 8.0;
    }

    void step(qreal dt)
    {
        if (rest()) {
            x = target;
            v = 0.0;
            return;
        }
        const int n = qMax(1, int(std::ceil(dt / (1.0 / 240.0))));
        const qreal h = dt / n;
        for (int i = 0; i < n; ++i) {
            const qreal a = -k * (x - target) - c * v;
            v += a * h;
            x += v * h;
        }
    }
};

void paintQuotaRing(QPainter &p, const QRectF &box, qreal quota, bool darkTheme)
{
    const qreal s = qMin(box.width(), box.height());
    if (s < 8.0)
        return;
    const qreal pad = qBound(2.0, s * 0.14, 5.0);
    const qreal penW = qBound(2.0, s * 0.12, 7.0);
    const QRectF ring = box.adjusted(pad, pad, -pad, -pad);
    const QColor trackColor = darkTheme ? QColor(255, 255, 255, 48)
                                        : QColor(40, 36, 32, 55);
    QPen track(trackColor, penW);
    track.setCapStyle(Qt::RoundCap);
    p.setPen(track);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(ring);

    QPen arc(QColor(255, 122, 61), penW);
    arc.setCapStyle(Qt::RoundCap);
    p.setPen(arc);
    const qreal q = qBound(0.0, quota, 1.0);
    const int span = qRound(-360.0 * 16.0 * q);
    p.drawArc(ring, 90 * 16, span);
}

QColor withAlpha(const QColor &base, int alpha)
{
    QColor c = base;
    c.setAlpha(qBound(0, alpha, 255));
    return c;
}

QFont makeFont(const QString &family, qreal pt, QFont::Weight weight)
{
    QFont f;
    if (!family.isEmpty())
        f.setFamily(family);
    f.setPointSizeF(pt);
    f.setWeight(weight);
    return f;
}

class PomodoroNativePlugin final : public OurLandNative::INativePlugin
{
public:
    PomodoroNativePlugin()
        : m_splitSpring(0.0, 240.0, 0.58, 0.02)
        , m_pauseSpring(0.0, 320.0, 0.58, 0.02)
        , m_doneSpring(0.0, 360.0, 0.55, 0.02)
        , m_pressSpring(1.0, 480.0, 0.55, 0.02)
        , m_quotaSpring(0.0, 220.0, 0.90, 0.01)
    {
        m_totalMs = qint64(m_focusMinutes) * 60 * 1000;
        m_remainMs = m_totalMs;
    }

    ~PomodoroNativePlugin() override
    {
        onUnload();
    }

    bool onLoad(OurLandNative::INativePluginHost *host,
                const QString &pluginDir,
                const QVariantMap &settings) override
    {
        Q_UNUSED(pluginDir);
        m_host = host;
        if (m_host) {
            m_english = m_host->languageCode().startsWith(QLatin1String("en"), Qt::CaseInsensitive);
            m_darkTheme = m_host->isDarkTheme();
            m_accentColor = m_host->accentColor();
        }
        applySettings(settings);
        if (m_host) {
            m_host->log(OurLandNative::NativeLogLevel::Info,
                        QStringLiteral("pomodoro loaded focus=%1m config=%2")
                            .arg(m_focusMinutes)
                            .arg(m_host->configFilePath()));
        }

        m_timer = new QTimer();
        m_timer->setInterval(100);
        QObject::connect(m_timer, &QTimer::timeout, [this]() { tickSession(); });
        return true;
    }

    void onUnload() override
    {
        if (m_timer) {
            m_timer->stop();
            delete m_timer;
            m_timer = nullptr;
        }
        m_running = false;
        m_paused = false;
        m_ready = false;
        m_done = false;
        if (m_host) {
            m_host->log(OurLandNative::NativeLogLevel::Info, QStringLiteral("pomodoro unloaded"));
            m_host = nullptr;
        }
    }

    void onLanguageChanged(const QString &languageCode) override
    {
        const bool en = languageCode.startsWith(QLatin1String("en"), Qt::CaseInsensitive);
        if (m_english != en) {
            m_english = en;
            if (m_host)
                m_host->requestRepaint();
        }
    }

    void onThemeChanged(bool darkTheme, const QColor &accentColor) override
    {
        m_darkTheme = darkTheme;
        if (accentColor.isValid())
            m_accentColor = accentColor;
        if (m_host)
            m_host->requestRepaint();
    }

    void onSettingsChanged(const QVariantMap &settings) override
    {
        applySettings(settings);
    }

    void onTriggerPrimary() override
    {
        if (m_ready || m_done || sessionActive()) {
            if (m_host) {
                m_host->suppressHoverUntilLeave();
                m_host->collapseIsland();
                m_host->requestRepaint();
            }
            return;
        }
        enterFocusReady();
    }

    bool wantsCollapsedCapsule() const override
    {
        return m_ready || m_done || sessionActive()
            || m_splitSpring.x > 0.02
            || m_doneSpring.x > 0.02;
    }

    bool blocksAutoExpand() const override
    {
        return wantsCollapsedCapsule();
    }

    void tickAnimation(double dtSec, bool *stillBusy) override
    {
        const qreal dt = qBound(0.001, qreal(dtSec), 0.08);
        m_splitSpring.step(dt);
        m_pauseSpring.step(dt);
        m_doneSpring.step(dt);
        m_pressSpring.step(dt);
        m_quotaSpring.to(focusQuota(), 220.0, 0.90);
        m_quotaSpring.step(dt);

        if (m_done && m_doneClock.isValid() && m_doneClock.elapsed() > 1600
            && m_doneSpring.rest()) {
            m_done = false;
            m_ready = true;
            m_remainMs = m_totalMs;
            m_doneSpring.to(0.0, 260.0, 0.78);
            m_splitSpring.snap(0.0);
            m_pauseSpring.snap(0.0);
        }

        const bool busy = !m_splitSpring.rest()
            || !m_pauseSpring.rest()
            || !m_doneSpring.rest()
            || !m_pressSpring.rest()
            || !m_quotaSpring.rest()
            || m_running
            || m_done;
        if (stillBusy)
            *stillBusy = busy;
    }

    QSizeF collapsedCapsuleSize(const OurLandNative::CollapsedCapsuleContext &ctx) const override
    {
        const FocusLayout L = computeLayout(ctx.bodyRect, ctx.vertical);
        QRectF b = L.time.united(L.ring).united(L.pause).united(L.unified);
        if (m_pauseSpring.x > 0.05)
            b = b.united(L.stop);
        const qreal span = qMax(96.0, std::ceil((ctx.vertical ? b.height() : b.width()) + 8.0));
        return ctx.vertical ? QSizeF(ctx.shortSide, span) : QSizeF(span, ctx.shortSide);
    }

    QPainterPath collapsedCapsuleShape(const OurLandNative::CollapsedCapsuleContext &ctx) const override
    {
        const FocusLayout L = computeLayout(ctx.bodyRect, ctx.vertical);
        QPainterPath pills;
        addStadium(pills, L.time);
        addStadium(pills, L.ring);
        if (m_splitSpring.x > 0.12)
            addStadium(pills, L.pause);
        if (m_pauseSpring.x > 0.10)
            addStadium(pills, L.stop);
        addLiquidBridge(pills, L.ring, L.time);
        if (m_splitSpring.x > 0.12)
            addLiquidBridge(pills, L.time, L.pause);
        if (m_pauseSpring.x > 0.10)
            addLiquidBridge(pills, L.pause, L.stop);
        return pills;
    }

    void paintCollapsedCapsule(QPainter &p, const OurLandNative::CollapsedCapsuleContext &ctx) override
    {
        p.save();
        p.setOpacity(ctx.opacity);
        p.setRenderHint(QPainter::Antialiasing, true);

        const FocusLayout L = computeLayout(ctx.bodyRect, ctx.vertical);
        const qreal split = qBound(0.0, m_splitSpring.x, 1.2);
        const qreal pauseT = qBound(0.0, m_pauseSpring.x, 1.2);
        const qreal doneT = qBound(0.0, m_doneSpring.x, 1.0);
        const qreal press = qBound(0.82, m_pressSpring.x, 1.12);
        const qreal quota = qBound(0.0, m_quotaSpring.x, 1.0);

        // Shared-element fades: orange clock -> ring, "开始专注" -> mm:ss, pause peels later.
        const qreal clockFade = (1.0 - staggerT(split, 0.0)) * (1.0 - doneT);
        const qreal ringFade = staggerT(split, 0.0) * (1.0 - doneT);
        const qreal startFade = (1.0 - staggerT(split, 0.04)) * (1.0 - doneT);
        const qreal timeFade = staggerT(split, 0.08) * (1.0 - doneT);
        const qreal pauseFade = staggerT(split, 0.18) * (1.0 - doneT);
        const qreal stopFade = staggerT(pauseT, 0.10) * (1.0 - doneT);

        auto drawPauseGlyph = [&](const QRectF &r, bool playingIcon) {
            const QPointF c = r.center();
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(ctx.textColor, 230));
            if (playingIcon) {
                QPainterPath g;
                g.moveTo(c.x() - 4.0, c.y() - 6.0);
                g.lineTo(c.x() + 6.5, c.y());
                g.lineTo(c.x() - 4.0, c.y() + 6.0);
                g.closeSubpath();
                p.drawPath(g);
            } else {
                p.drawRoundedRect(QRectF(c.x() - 5.0, c.y() - 6.0, 3.4, 12.0), 1.0, 1.0);
                p.drawRoundedRect(QRectF(c.x() + 1.6, c.y() - 6.0, 3.4, 12.0), 1.0, 1.0);
            }
        };

        auto paintClock = [&](const QRectF &r, qreal op) {
            if (r.width() < 6.0 || op < 0.03)
                return;
            p.save();
            p.setOpacity(ctx.opacity * op);
            p.translate(r.center());
            p.scale(press, press);
            p.translate(-r.center());
            const QRectF face = r.adjusted(1.5, 1.5, -1.5, -1.5);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 140, 40));
            p.drawEllipse(face);
            const QPointF c = face.center();
            const qreal rr = face.width() * 0.5;
            const QColor ink(255, 255, 255, 240);
            p.setBrush(ink);
            p.drawRoundedRect(QRectF(c.x() - 1.8, face.top() - 1.0, 3.6, 3.8), 1.0, 1.0);
            p.setPen(QPen(ink, qBound(1.5, rr * 0.14, 2.2), Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            const QRectF dial = face.adjusted(rr * 0.28, rr * 0.28, -rr * 0.28, -rr * 0.28);
            p.drawEllipse(dial);
            p.drawLine(c, QPointF(c.x(), dial.top() + 1.4));
            p.drawLine(c, QPointF(c.x() + dial.width() * 0.24, c.y() + 0.6));
            p.restore();
        };

        if (doneT > 0.08) {
            p.save();
            p.setOpacity(ctx.opacity * doneT);
            const QRectF check = ctx.vertical
                ? QRectF(L.unified.center().x() - 8.0, L.unified.top() + 8.0, 16.0, 16.0)
                : QRectF(L.unified.left() + 10.0, L.unified.center().y() - 8.0, 16.0, 16.0);
            p.setPen(QPen(QColor(80, 210, 130), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            QPainterPath tick;
            tick.moveTo(check.left() + 3.0, check.center().y());
            tick.lineTo(check.center().x() - 1.0, check.bottom() - 3.5);
            tick.lineTo(check.right() - 2.5, check.top() + 3.5);
            p.drawPath(tick);
            p.setFont(makeFont(ctx.fontFamily, 10.5, QFont::DemiBold));
            p.setPen(withAlpha(ctx.textColor, 235));
            const int usedSec = qMax(0, int((m_totalMs - m_remainMs + 500) / 1000));
            const QString label = trText("已专注 %1s", "Focused %1s").arg(usedSec);
            if (ctx.vertical) {
                p.drawText(L.unified.adjusted(4.0, 28.0, -4.0, -8.0),
                           Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, label);
            } else {
                p.drawText(L.unified.adjusted(30.0, 0.0, -10.0, 0.0),
                           Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, label);
            }
            p.restore();
        }

        paintClock(L.ring, clockFade);

        if (ringFade > 0.04) {
            p.save();
            p.setOpacity(ctx.opacity * ringFade);
            p.translate(L.ring.center());
            p.scale(press, press);
            p.translate(-L.ring.center());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 168, 110, 70));
            p.drawEllipse(L.ring.adjusted(1.0, 1.0, -1.0, -1.0));
            paintQuotaRing(p, L.ring, quota, ctx.darkTheme);
            p.restore();
        }

        if (startFade > 0.04) {
            p.save();
            p.setOpacity(ctx.opacity * startFade);
            p.setFont(makeFont(ctx.fontFamily, 10.5, QFont::DemiBold));
            p.setPen(withAlpha(ctx.textColor, 235));
            const QRectF labelBox = ctx.vertical
                ? L.time.adjusted(2.0, L.ring.height() * 0.15, -2.0, -4.0)
                : QRectF(L.ring.right() + 6.0, L.time.top(),
                         qMax(0.0, L.time.right() - 8.0 - (L.ring.right() + 6.0)),
                         L.time.height());
            p.drawText(labelBox, Qt::AlignCenter | Qt::TextSingleLine,
                       trText("开始专注", "Start Focus"));
            p.restore();
        }

        if (timeFade > 0.04) {
            p.save();
            p.setOpacity(ctx.opacity * timeFade);
            p.setFont(makeFont(ctx.fontFamily, 11.0, QFont::DemiBold));
            p.setPen(withAlpha(ctx.textColor, 235));
            p.drawText(L.time, Qt::AlignCenter | Qt::TextSingleLine, remainText());
            p.restore();
        }

        if (pauseFade > 0.04) {
            p.save();
            p.setOpacity(ctx.opacity * pauseFade);
            const bool pressed = (m_pressedPart == Part::Pause);
            const bool hot = (m_hotPart == Part::Pause);
            const qreal scale = pressed ? press : (hot ? 1.04 : 1.0);
            p.translate(L.pause.center());
            p.scale(scale, scale);
            p.translate(-L.pause.center());
            if (pauseT > 0.45 && (ctx.vertical ? L.pause.height() : L.pause.width()) > 48.0) {
                p.setFont(makeFont(ctx.fontFamily, 9.0, QFont::DemiBold));
                p.setPen(withAlpha(ctx.textColor, 235));
                if (ctx.vertical) {
                    drawPauseGlyph(QRectF(L.pause.left(), L.pause.top() + 4.0, L.pause.width(), 18.0), true);
                    p.drawText(L.pause.adjusted(2.0, 20.0, -2.0, -4.0),
                               Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine,
                               trText("继续", "Resume"));
                } else {
                    p.drawText(L.pause.adjusted(22.0, 0.0, -6.0, 0.0),
                               Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                               trText("继续", "Resume"));
                    drawPauseGlyph(QRectF(L.pause.left() + 4.0, L.pause.top(), 18.0, L.pause.height()), true);
                }
            } else {
                drawPauseGlyph(L.pause, m_paused || pauseT > 0.5);
            }
            p.restore();
        }

        if (stopFade > 0.04 && qMin(L.stop.width(), L.stop.height()) > 8.0) {
            p.save();
            p.setOpacity(ctx.opacity * stopFade);
            const bool hot = (m_hotPart == Part::Stop);
            const bool pressed = (m_pressedPart == Part::Stop);
            const qreal scale = pressed ? press : (hot ? 1.04 : 1.0);
            p.translate(L.stop.center());
            p.scale(scale, scale);
            p.translate(-L.stop.center());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(232, 56, 56, pressed ? 245 : (hot ? 230 : 220)));
            const QPointF c = L.stop.center();
            p.drawRoundedRect(QRectF(c.x() - 5.0, c.y() - 5.0, 10.0, 10.0), 2.0, 2.0);
            p.restore();
        }

        p.restore();
    }

    bool onCollapsedMousePress(const QPointF &pos,
                               const OurLandNative::CollapsedCapsuleContext &ctx) override
    {
        const Part hit = hitTest(pos, ctx);
        if (hit == Part::None)
            return false;
        m_pressedPart = hit;
        m_hotPart = hit;
        m_pressSpring.to(hit == Part::Start ? 0.90 : 0.88, 520.0, 0.70);
        if (m_host)
            m_host->requestAnimationTick();
        return true;
    }

    bool onCollapsedMouseMove(const QPointF &pos,
                              const OurLandNative::CollapsedCapsuleContext &ctx) override
    {
        const Part hit = hitTest(pos, ctx);
        if (hit != m_hotPart) {
            m_hotPart = hit;
            if (m_host)
                m_host->requestRepaint();
        }
        return hit != Part::None;
    }

    bool onCollapsedMouseRelease(const QPointF &pos,
                                 const OurLandNative::CollapsedCapsuleContext &ctx) override
    {
        const Part pressed = m_pressedPart;
        m_pressedPart = Part::None;
        m_pressSpring.to(1.0, 420.0, 0.65);
        if (m_host)
            m_host->requestAnimationTick();

        if (pressed == Part::None)
            return false;

        const Part hit = hitTest(pos, ctx);
        if (pressed == Part::Pause && hit == Part::Pause) {
            togglePause();
            return true;
        }
        if (pressed == Part::Stop && hit == Part::Stop) {
            completeSession(false);
            return true;
        }
        if (pressed == Part::Start && hit == Part::Start) {
            if (m_done) {
                m_done = false;
                m_ready = true;
                m_remainMs = m_totalMs;
                m_doneSpring.to(0.0, 220.0, 0.78);
                m_splitSpring.snap(0.0);
                m_pauseSpring.snap(0.0);
                notifyMotionAndLayout();
            } else {
                startSession();
            }
            return true;
        }
        return true;
    }

    void onCollapsedHoverLeave() override
    {
        const bool hadHot = (m_hotPart != Part::None || m_pressedPart != Part::None);
        m_hotPart = Part::None;
        m_pressedPart = Part::None;
        if (m_pressSpring.target < 0.99) {
            m_pressSpring.to(1.0, 420.0, 0.65);
            if (m_host)
                m_host->requestAnimationTick();
        } else if (hadHot && m_host) {
            m_host->requestRepaint();
        }
    }

    Qt::CursorShape collapsedCursorAt(const QPointF &pos,
                                      const OurLandNative::CollapsedCapsuleContext &ctx) const override
    {
        return hitTest(pos, ctx) != Part::None ? Qt::PointingHandCursor : Qt::ArrowCursor;
    }

    QVector<OurLandNative::NativeMenuAction> contextMenuActions() const override
    {
        QVector<OurLandNative::NativeMenuAction> out;
        if (m_running) {
            out.append({QStringLiteral("toggle_pause"), trText("暂停专注", "Pause Focus")});
            out.append({QStringLiteral("stop"), trText("结束专注", "End Focus")});
        } else if (m_paused) {
            out.append({QStringLiteral("toggle_pause"), trText("继续专注", "Resume Focus")});
            out.append({QStringLiteral("complete"), trText("完成本次专注", "Complete Focus")});
            out.append({QStringLiteral("stop"), trText("退出专注", "Exit Focus")});
        } else if (m_ready) {
            out.append({QStringLiteral("start"), trText("开始专注", "Start Focus")});
            out.append({QStringLiteral("stop"), trText("退出专注", "Exit Focus")});
        } else if (m_done) {
            out.append({QStringLiteral("enter_ready"), trText("再来一轮", "Start Another")});
            out.append({QStringLiteral("stop"), trText("退出专注", "Exit Focus")});
        } else {
            out.append({QStringLiteral("enter_ready"), trText("专注模式", "Focus Mode")});
        }
        return out;
    }

    void onContextMenuAction(const QString &actionId) override
    {
        if (actionId == QStringLiteral("enter_ready")) {
            m_done = false;
            m_running = false;
            m_paused = false;
            if (m_timer)
                m_timer->stop();
            enterFocusReady();
        } else if (actionId == QStringLiteral("start")) {
            startSession();
        } else if (actionId == QStringLiteral("toggle_pause")) {
            togglePause();
        } else if (actionId == QStringLiteral("complete")) {
            completeSession(false);
        } else if (actionId == QStringLiteral("stop")) {
            stopSession();
        }
    }

private:
    enum class Part {
        None,
        Start,
        Pause,
        Stop
    };

    struct FocusLayout {
        QRectF unified;
        QRectF ring;
        QRectF time;
        QRectF pause;
        QRectF stop;
        QRectF start;
    };

    bool sessionActive() const { return m_running || m_paused; }

    qreal focusQuota() const
    {
        if (m_totalMs <= 0)
            return 0.0;
        return qBound(0.0, 1.0 - (qreal(m_remainMs) / qreal(m_totalMs)), 1.0);
    }

    QString remainText() const
    {
        const int totalSec = qMax(0, int((m_remainMs + 999) / 1000));
        const int mm = totalSec / 60;
        const int ss = totalSec % 60;
        return QStringLiteral("%1:%2")
            .arg(mm, 2, 10, QLatin1Char('0'))
            .arg(ss, 2, 10, QLatin1Char('0'));
    }

    void applySettings(const QVariantMap &settings)
    {
        const QVariant v = settings.value(QStringLiteral("focusMinutes"));
        if (!v.isValid())
            return;
        bool ok = false;
        const int mins = qBound(kMinFocusMinutes, qRound(v.toDouble(&ok)), kMaxFocusMinutes);
        if (!ok || mins == m_focusMinutes)
            return;
        m_focusMinutes = mins;
        if (!sessionActive() && !m_done) {
            m_totalMs = qint64(m_focusMinutes) * 60 * 1000;
            m_remainMs = m_totalMs;
            if (m_host && wantsCollapsedCapsule())
                m_host->requestLayoutUpdate();
        }
    }

    void notifyMotionAndLayout()
    {
        if (!m_host)
            return;
        m_host->requestAnimationTick();
        m_host->requestLayoutUpdate();
    }

    void enterFocusReady()
    {
        if (sessionActive() || m_done)
            return;
        m_ready = true;
        m_done = false;
        m_totalMs = qint64(m_focusMinutes) * 60 * 1000;
        m_remainMs = m_totalMs;
        m_splitSpring.to(0.0, 320.0, 0.78);
        m_pauseSpring.snap(0.0);
        m_doneSpring.snap(0.0);
        m_quotaSpring.snap(0.0);
        if (m_host) {
            m_host->suppressHoverUntilLeave();
            m_host->collapseIsland();
        }
        notifyMotionAndLayout();
    }

    void startSession()
    {
        m_ready = false;
        m_done = false;
        m_totalMs = qint64(m_focusMinutes) * 60 * 1000;
        m_remainMs = m_totalMs;
        m_running = true;
        m_paused = false;
        m_clock.restart();
        m_splitSpring.snap(0.0);
        m_splitSpring.to(1.0, 280.0, 0.62);
        m_pauseSpring.snap(0.0);
        m_doneSpring.snap(0.0);
        m_quotaSpring.snap(0.0);
        if (m_timer && !m_timer->isActive())
            m_timer->start();
        if (m_host) {
            m_host->suppressHoverUntilLeave();
            m_host->collapseIsland();
        }
        notifyMotionAndLayout();
    }

    void togglePause()
    {
        if (!sessionActive())
            return;
        if (m_paused) {
            m_paused = false;
            m_running = true;
            m_clock.restart();
            if (m_timer && !m_timer->isActive())
                m_timer->start();
            m_pauseSpring.to(0.0, 340.0, 0.70);
        } else {
            if (m_running && m_clock.isValid()) {
                const qint64 elapsed = m_clock.elapsed();
                m_remainMs = qMax(qint64(0), m_remainMs - elapsed);
            }
            m_paused = true;
            m_running = false;
            if (m_timer)
                m_timer->stop();
            m_pauseSpring.to(1.0, 300.0, 0.58);
        }
        notifyMotionAndLayout();
    }

    void stopSession()
    {
        m_running = false;
        m_paused = false;
        m_ready = false;
        m_done = false;
        m_remainMs = 0;
        m_hotPart = Part::None;
        m_pressedPart = Part::None;
        m_splitSpring.to(0.0, 360.0, 0.80);
        m_pauseSpring.to(0.0, 360.0, 0.80);
        m_doneSpring.to(0.0, 360.0, 0.80);
        if (m_timer)
            m_timer->stop();
        notifyMotionAndLayout();
    }

    void completeSession(bool playSound)
    {
        if (m_host) {
            m_host->log(OurLandNative::NativeLogLevel::Info,
                        QStringLiteral("pomodoro session completed focus=%1m playSound=%2")
                            .arg(m_focusMinutes)
                            .arg(playSound ? 1 : 0));
        }
        if (m_running && m_clock.isValid()) {
            const qint64 elapsed = m_clock.elapsed();
            m_remainMs = qMax(qint64(0), m_remainMs - elapsed);
        }
        m_running = false;
        m_paused = false;
        m_ready = false;
        m_done = true;
        m_doneClock.restart();
        m_splitSpring.to(0.0, 320.0, 0.62);
        m_pauseSpring.to(0.0, 320.0, 0.70);
        m_doneSpring.to(1.0, 340.0, 0.52);
        if (m_timer)
            m_timer->stop();
#ifdef _WIN32
        if (playSound)
            MessageBeep(MB_ICONASTERISK);
#else
        Q_UNUSED(playSound);
#endif
        notifyMotionAndLayout();
    }

    void tickSession()
    {
        if (!m_running || m_paused)
            return;
        const qint64 elapsed = m_clock.restart();
        m_remainMs = qMax(qint64(0), m_remainMs - elapsed);
        if (m_remainMs <= 0) {
            completeSession(true);
            return;
        }
        if (m_host) {
            m_host->requestAnimationTick();
            m_host->requestRepaint();
        }
    }

    FocusLayout computeLayout(const QRectF &body, bool vertical) const
    {
        FocusLayout L;
        const qreal split = qBound(0.0, m_splitSpring.x, 1.0);
        const qreal pauseT = qBound(0.0, m_pauseSpring.x, 1.0);
        const qreal doneT = qBound(0.0, m_doneSpring.x, 1.0);
        const qreal pauseSplit = staggerT(split, 0.22);
        const qreal thick = qBound(22.0, (vertical ? body.width() : body.height()) - 4.0, 34.0);
        const qreal gap = 8.0;
        const qreal clockD = qBound(18.0, thick - 4.0, 28.0);
        const qreal readyLen = 6.0 + clockD + 10.0 + 84.0 + 14.0;
        const qreal timeLen = 76.0;
        const qreal resumeLen = lerpVal(thick, 108.0, pauseT);
        const qreal doneLen = 168.0;
        const qreal runLen = thick + gap + timeLen + gap + resumeLen + pauseT * (gap + thick);

        if (vertical) {
            const qreal x = body.center().x() - thick * 0.5;
            const qreal yReady = body.center().y() - readyLen * 0.5;
            const qreal yRun = body.center().y() - runLen * 0.5;
            const qreal yDone = body.center().y() - doneLen * 0.5;
            const QRectF unifiedReady(x, yReady, thick, readyLen);
            const QRectF unifiedDone(x, yDone, thick, doneLen);
            L.unified = lerpRect(unifiedReady, unifiedDone, doneT);
            const QRectF clock0(x + (thick - clockD) * 0.5, unifiedReady.top() + 4.0, clockD, clockD);
            const QRectF ring1(x, yRun, thick, thick);
            const QRectF time1(x, ring1.bottom() + gap, thick, timeLen);
            L.ring = lerpRect(clock0, ring1, split);
            L.time = lerpRect(unifiedReady, time1, split);
            const QRectF pauseSeed(x, L.time.bottom() - thick + 2.0, thick, thick);
            const QRectF pauseOut(x, L.time.bottom() + gap, thick, thick);
            const QRectF pauseCircle = lerpRect(pauseSeed, pauseOut, pauseSplit);
            L.pause = QRectF(pauseCircle.left(), pauseCircle.top(), thick,
                             lerpVal(thick, resumeLen, pauseT));
            const QRectF stopSeed(x, L.pause.bottom() - thick + 2.0, thick, thick);
            const QRectF stopOut(x, L.pause.bottom() + gap, thick, thick);
            L.stop = lerpRect(stopSeed, stopOut, pauseT);
        } else {
            const qreal y = body.center().y() - thick * 0.5;
            const qreal xReady = body.center().x() - readyLen * 0.5;
            const qreal xRun = body.center().x() - runLen * 0.5;
            const qreal xDone = body.center().x() - doneLen * 0.5;
            const QRectF unifiedReady(xReady, y, readyLen, thick);
            const QRectF unifiedDone(xDone, y, doneLen, thick);
            L.unified = lerpRect(unifiedReady, unifiedDone, doneT);
            const QRectF clock0(unifiedReady.left() + 4.0, y + (thick - clockD) * 0.5, clockD, clockD);
            const QRectF ring1(xRun, y, thick, thick);
            const QRectF time1(ring1.right() + gap, y, timeLen, thick);
            L.ring = lerpRect(clock0, ring1, split);
            L.time = lerpRect(unifiedReady, time1, split);
            const QRectF pauseSeed(L.time.right() - thick + 2.0, y, thick, thick);
            const QRectF pauseOut(L.time.right() + gap, y, thick, thick);
            const QRectF pauseCircle = lerpRect(pauseSeed, pauseOut, pauseSplit);
            L.pause = QRectF(pauseCircle.left(), y, lerpVal(thick, resumeLen, pauseT), thick);
            const QRectF stopSeed(L.pause.right() - thick + 2.0, y, thick, thick);
            const QRectF stopOut(L.pause.right() + gap, y, thick, thick);
            L.stop = lerpRect(stopSeed, stopOut, pauseT);
        }

        if (doneT > 0.02) {
            L.ring = lerpRect(L.ring, L.unified, doneT);
            L.time = lerpRect(L.time, L.unified, doneT);
            L.pause = lerpRect(L.pause, L.unified, doneT);
            L.stop = lerpRect(L.stop, L.unified, doneT);
        }

        L.start = L.time;
        return L;
    }

    Part hitTest(const QPointF &pos, const OurLandNative::CollapsedCapsuleContext &ctx) const
    {
        const FocusLayout L = computeLayout(ctx.bodyRect, ctx.vertical);
        if (sessionActive() && !m_done && m_splitSpring.x >= 0.35) {
            if (L.pause.adjusted(-3.0, -3.0, 3.0, 3.0).contains(pos))
                return Part::Pause;
        }
        if (m_paused && !m_done && m_pauseSpring.x >= 0.35) {
            if (L.stop.adjusted(-3.0, -3.0, 3.0, 3.0).contains(pos))
                return Part::Stop;
        }
        if (m_done) {
            if (L.unified.adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos))
                return Part::Start;
        } else if (m_ready && !sessionActive()) {
            if (L.start.adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos))
                return Part::Start;
        }
        return Part::None;
    }

    QString trText(const char *zh, const char *en) const
    {
        return m_english ? QString::fromUtf8(en) : QString::fromUtf8(zh);
    }

    OurLandNative::INativePluginHost *m_host = nullptr;
    bool m_english = false;
    bool m_darkTheme = true;
    QColor m_accentColor = QColor(255, 140, 40);
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;
    QElapsedTimer m_doneClock;

    int m_focusMinutes = kDefaultFocusMinutes;
    qint64 m_totalMs = 0;
    qint64 m_remainMs = 0;
    bool m_running = false;
    bool m_paused = false;
    bool m_ready = false;
    bool m_done = false;

    Spring m_splitSpring;
    Spring m_pauseSpring;
    Spring m_doneSpring;
    Spring m_pressSpring;
    Spring m_quotaSpring;

    Part m_hotPart = Part::None;
    Part m_pressedPart = Part::None;
};

} // namespace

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
    return new PomodoroNativePlugin();
}

OURLAND_D3_EXPORT void ourland_d3_destroy_plugin(OurLandNative::INativePlugin *instance)
{
    delete instance;
}

} // extern "C"
