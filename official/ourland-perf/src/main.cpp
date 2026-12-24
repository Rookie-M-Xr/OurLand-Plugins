#include <ourland/NativePluginInterface.h>
#include "SystemMetrics.h"
#include "DeviceBattery.h"

#include <QCursor>
#include <QDir>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QMap>
#include <QMetaObject>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QThread>
#include <QTimer>
#include <QtMath>

#include <algorithm>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <mmsystem.h>
#endif

using namespace OurLandNative;

namespace {
inline bool &perfIsEnglish() { static bool s_en = false; return s_en; }
inline QString perfTr(const char *zh, const char *en) { return perfIsEnglish() ? QString::fromUtf8(en) : QString::fromUtf8(zh); }
}

namespace {

constexpr qreal kProcRowH = 22.0;
constexpr qreal kProcRowHCompact = 18.0;
constexpr qreal kSectionTitleH = 20.0;
constexpr qreal kSectionTitleHCompact = 18.0;
constexpr qreal kColGap = 16.0;
constexpr qreal kPaneGap = 8.0;
constexpr qreal kPaneGapCompact = 6.0;
constexpr qreal kStripBodyHMin = 48.0;
constexpr qreal kStripGap = 8.0;
constexpr qreal kStripCellMin = 72.0;
constexpr qreal kVerticalHwRowH = 58.0;
constexpr qreal kSparkW = 52.0;
constexpr qreal kSparkH = 14.0;
constexpr qreal kSortChipH = 16.0;
constexpr qreal kSortChipCpuW = 32.0;
constexpr qreal kSortChipMemW = 36.0;
constexpr qreal kSortChipGap = 4.0;
constexpr int kTopProcessCount = 5;

enum class SysIcon {
    Cpu,
    Mem,
    Gpu,
    Disk,
    Net,
    Battery,
    Headset,
    Speaker,
    Mouse,
    Keyboard,
    Gamepad,
    Bluetooth
};

SysIcon iconForDeviceName(const QString &name)
{
    const QString n = name.toLower();
    if (n.contains(QStringLiteral("buds")) || n.contains(QStringLiteral("airpods"))
        || n.contains(QStringLiteral("ear")) || n.contains(QStringLiteral("earbud"))
        || n.contains(QStringLiteral("耳")) || n.contains(QStringLiteral("headset"))
        || n.contains(QStringLiteral("headphone")))
        return SysIcon::Headset;
    if (n.contains(QStringLiteral("音箱")) || n.contains(QStringLiteral("speaker"))
        || n.contains(QStringLiteral("soundbar")))
        return SysIcon::Speaker;
    if (n.contains(QStringLiteral("mouse")) || n.contains(QStringLiteral("鼠标")))
        return SysIcon::Mouse;
    if (n.contains(QStringLiteral("keyboard")) || n.contains(QStringLiteral("键盘"))
        || n.contains(QStringLiteral("keychron")) || n.contains(QStringLiteral("keypad")))
        return SysIcon::Keyboard;
    if (n.contains(QStringLiteral("gamepad")) || n.contains(QStringLiteral("手柄"))
        || n.contains(QStringLiteral("xbox")) || n.contains(QStringLiteral("dualsense"))
        || n.contains(QStringLiteral("dualshock")) || n.contains(QStringLiteral("dual shock"))
        || n.contains(QStringLiteral("joystick")) || n.contains(QStringLiteral("game pad"))
        || n.contains(QStringLiteral("controller")))
        return SysIcon::Gamepad;
    return SysIcon::Bluetooth;
}

QColor withAlpha(const QColor &base, int alpha)
{
    QColor c = base;
    c.setAlpha(qBound(0, alpha, 255));
    return c;
}

QFont perfFont(const FullCardContext &ctx, qreal basePt, QFont::Weight weight = QFont::Normal)
{
    QFont f;
#ifdef Q_OS_WIN
    f.setFamily(ctx.fontFamily.isEmpty() ? QStringLiteral("Microsoft YaHei UI") : ctx.fontFamily);
#else
    if (!ctx.fontFamily.isEmpty())
        f.setFamily(ctx.fontFamily);
#endif
    f.setPointSizeF(qMax(6.5, basePt * qBound(0.75, ctx.fontScale, 1.5)));
    f.setWeight(weight);
    return f;
}

QString formatRate(qreal bps)
{
    if (bps < 0)
        return perfTr("暂不可用", "N/A");
    const qreal kb = bps / 1024.0;
    const qreal mb = kb / 1024.0;
    if (mb >= 10.0)
        return QStringLiteral("%1 MB/s").arg(mb, 0, 'f', 0);
    if (mb >= 1.0)
        return QStringLiteral("%1 MB/s").arg(mb, 0, 'f', 1);
    if (kb >= 1.0)
        return QStringLiteral("%1 KB/s").arg(kb, 0, 'f', 0);
    return QStringLiteral("%1 B/s").arg(qMax(0.0, bps), 0, 'f', 0);
}

QString formatPercent(bool ok, qreal value)
{
    if (!ok)
        return perfTr("暂不可用", "N/A");
    return QStringLiteral("%1%").arg(qBound(0, qRound(value), 100));
}

QString formatCapacity(quint64 used, quint64 total)
{
    auto one = [](quint64 bytes) {
        const qreal gb = qreal(bytes) / (1024.0 * 1024.0 * 1024.0);
        if (gb >= 10.0)
            return QStringLiteral("%1 GB").arg(gb, 0, 'f', 0);
        if (gb >= 1.0)
            return QStringLiteral("%1 GB").arg(gb, 0, 'f', 1);
        const qreal mb = qreal(bytes) / (1024.0 * 1024.0);
        return QStringLiteral("%1 MB").arg(qMax(0.0, mb), 0, 'f', 0);
    };
    return one(used) + QStringLiteral(" / ") + one(total);
}

QString formatSize(quint64 bytes)
{
    const qreal gb = qreal(bytes) / (1024.0 * 1024.0 * 1024.0);
    if (gb >= 10.0)
        return QStringLiteral("%1 GB").arg(gb, 0, 'f', 0);
    if (gb >= 1.0)
        return QStringLiteral("%1 GB").arg(gb, 0, 'f', 1);
    const qreal mb = qreal(bytes) / (1024.0 * 1024.0);
    if (mb >= 1.0)
        return QStringLiteral("%1 MB").arg(mb, 0, 'f', 0);
    const qreal kb = qreal(bytes) / 1024.0;
    return QStringLiteral("%1 KB").arg(qMax(0.0, kb), 0, 'f', 0);
}

void drawPercentRing(QPainter &p, const QRectF &box, bool ok, qreal percent,
                     const QColor &track, const QColor &fill, qreal pw = 2.2)
{
    const QRectF r = box.adjusted(pw * 0.5, pw * 0.5, -pw * 0.5, -pw * 0.5);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(track, pw, Qt::SolidLine, Qt::RoundCap));
    p.drawEllipse(r);
    if (!ok)
        return;
    const qreal frac = qBound(0.0, percent, 100.0) / 100.0;
    if (frac <= 0.0)
        return;
    p.setPen(QPen(fill, pw, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(r, 90 * 16, -int(qRound(frac * 360.0 * 16.0)));
}

void drawSysIcon(QPainter &p, const QRectF &box, SysIcon kind, const QColor &color)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    const QRectF r = box.adjusted(1.2, 1.2, -1.2, -1.2);
    switch (kind) {
    case SysIcon::Cpu: {
        const QRectF die = r.adjusted(r.width() * 0.22, r.height() * 0.22,
                                      -r.width() * 0.22, -r.height() * 0.22);
        p.drawRoundedRect(die, 1.5, 1.5);
        const QRectF core = die.adjusted(die.width() * 0.22, die.height() * 0.22,
                                         -die.width() * 0.22, -die.height() * 0.22);
        if (core.width() >= 2.0 && core.height() >= 2.0)
            p.drawRect(core);
        const qreal midX = r.center().x();
        const qreal midY = r.center().y();
        const qreal off = qMax(2.0, die.width() * 0.28);
        p.drawLine(QPointF(midX - off, r.top()), QPointF(midX - off, die.top()));
        p.drawLine(QPointF(midX + off, r.top()), QPointF(midX + off, die.top()));
        p.drawLine(QPointF(midX - off, die.bottom()), QPointF(midX - off, r.bottom()));
        p.drawLine(QPointF(midX + off, die.bottom()), QPointF(midX + off, r.bottom()));
        p.drawLine(QPointF(r.left(), midY - off), QPointF(die.left(), midY - off));
        p.drawLine(QPointF(r.left(), midY + off), QPointF(die.left(), midY + off));
        p.drawLine(QPointF(die.right(), midY - off), QPointF(r.right(), midY - off));
        p.drawLine(QPointF(die.right(), midY + off), QPointF(r.right(), midY + off));
        break;
    }
    case SysIcon::Gpu: {
        const qreal insetY = r.height() * 0.24;
        const QRectF card(r.left() + r.width() * 0.02, r.top() + insetY,
                          r.width() * 0.96, r.height() - insetY * 2.0);
        p.drawRoundedRect(card, 1.6, 1.6);
        const qreal fanD = qMin(card.height() * 0.72, card.width() * 0.42);
        const QRectF fan(card.left() + card.width() * 0.10,
                         card.center().y() - fanD * 0.5, fanD, fanD);
        p.drawEllipse(fan);
        const qreal hubD = qMax(1.6, fanD * 0.28);
        p.drawEllipse(QRectF(fan.center().x() - hubD * 0.5,
                             fan.center().y() - hubD * 0.5, hubD, hubD));
        const qreal portX = card.right() - card.width() * 0.18;
        p.drawLine(QPointF(portX, card.top() + 1.0), QPointF(portX, card.bottom() - 1.0));
        const qreal pw = qMax(1.6, card.width() * 0.10);
        const qreal ph = qMax(1.2, card.height() * 0.18);
        p.drawRect(QRectF(portX + 0.7, card.top() + card.height() * 0.20, pw, ph));
        p.drawRect(QRectF(portX + 0.7, card.bottom() - card.height() * 0.20 - ph, pw, ph));
        break;
    }
    case SysIcon::Mem: {
        const qreal h = r.height() / 3.4;
        for (int i = 0; i < 3; ++i) {
            const qreal y = r.top() + i * (h + 1.2);
            p.drawRoundedRect(QRectF(r.left(), y, r.width(), h), 1.2, 1.2);
        }
        break;
    }
    case SysIcon::Disk: {
        p.drawEllipse(QRectF(r.left(), r.top(), r.width(), r.height() * 0.38));
        p.drawLine(QPointF(r.left(), r.top() + r.height() * 0.19),
                   QPointF(r.left(), r.bottom() - r.height() * 0.19));
        p.drawLine(QPointF(r.right(), r.top() + r.height() * 0.19),
                   QPointF(r.right(), r.bottom() - r.height() * 0.19));
        p.drawArc(QRectF(r.left(), r.bottom() - r.height() * 0.38, r.width(), r.height() * 0.38),
                  180 * 16, 180 * 16);
        break;
    }
    case SysIcon::Net: {
        const QPointF c = r.center();
        p.drawLine(QPointF(c.x() - 2.4, r.bottom() - 1.0), QPointF(c.x() - 2.4, r.top() + 3.0));
        p.drawLine(QPointF(c.x() - 2.4, r.top() + 3.0), QPointF(c.x() - 5.0, r.top() + 6.0));
        p.drawLine(QPointF(c.x() + 2.4, r.top() + 1.0), QPointF(c.x() + 2.4, r.bottom() - 3.0));
        p.drawLine(QPointF(c.x() + 2.4, r.bottom() - 3.0), QPointF(c.x() + 5.0, r.bottom() - 6.0));
        break;
    }
    case SysIcon::Battery: {
        const QRectF body = r.adjusted(1.0, 3.0, -2.4, -3.0);
        p.drawRoundedRect(body, 1.6, 1.6);
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(body.right() + 0.6, body.center().y() - 2.0, 1.8, 4.0), 0.6, 0.6);
        break;
    }
    case SysIcon::Headset: {
        p.drawArc(r.adjusted(1.0, 0.5, -1.0, -r.height() * 0.15), 0, 180 * 16);
        const QRectF cupL(r.left(), r.center().y() - 1.0, 4.2, r.height() * 0.42);
        const QRectF cupR(r.right() - 4.2, r.center().y() - 1.0, 4.2, r.height() * 0.42);
        p.drawRoundedRect(cupL, 1.2, 1.2);
        p.drawRoundedRect(cupR, 1.2, 1.2);
        break;
    }
    case SysIcon::Speaker: {
        QPainterPath cone;
        cone.moveTo(r.left() + 1.0, r.center().y() - 2.2);
        cone.lineTo(r.center().x() - 0.4, r.top() + 1.4);
        cone.lineTo(r.center().x() - 0.4, r.bottom() - 1.4);
        cone.closeSubpath();
        p.drawPath(cone);
        p.drawArc(QRectF(r.center().x() - 1.0, r.top() + 2.2, r.width() * 0.55, r.height() - 4.4),
                  -70 * 16, 140 * 16);
        break;
    }
    case SysIcon::Mouse: {
        p.drawRoundedRect(r.adjusted(2.4, 0.6, -2.4, -0.6), r.width() * 0.35, r.width() * 0.35);
        p.drawLine(QPointF(r.center().x(), r.top() + 1.4), QPointF(r.center().x(), r.center().y()));
        break;
    }
    case SysIcon::Keyboard: {
        p.drawRoundedRect(r.adjusted(0.4, 3.0, -0.4, -3.0), 1.6, 1.6);
        const qreal kw = (r.width() - 4.0) / 5.0;
        const qreal ky1 = r.center().y() - 2.4;
        const qreal ky2 = r.center().y() + 0.8;
        for (int i = 0; i < 4; ++i)
            p.drawRect(QRectF(r.left() + 1.6 + qreal(i) * kw, ky1, qMax(1.0, kw - 0.8), 1.8));
        p.drawRect(QRectF(r.left() + 3.0, ky2, r.width() - 6.0, 1.8));
        break;
    }
    case SysIcon::Gamepad: {
        p.drawRoundedRect(r.adjusted(0.3, 3.4, -0.3, -2.0), 3.2, 3.2);
        p.drawEllipse(QRectF(r.left() + 1.8, r.center().y() - 0.2, 3.5, 3.5));
        p.drawEllipse(QRectF(r.right() - 5.3, r.center().y() - 0.2, 3.5, 3.5));
        p.drawLine(QPointF(r.center().x() - 2.2, r.center().y() - 1.4),
                   QPointF(r.center().x() + 2.2, r.center().y() - 1.4));
        p.drawLine(QPointF(r.center().x(), r.center().y() - 2.8),
                   QPointF(r.center().x(), r.center().y() + 0.2));
        break;
    }
    case SysIcon::Bluetooth: {
        const qreal cx = r.center().x();
        const qreal cy = r.center().y();
        const qreal top = r.top() + 1.2;
        const qreal bot = r.bottom() - 1.2;
        const qreal right = r.right() - 1.4;
        const qreal left = r.left() + 2.2;
        QPainterPath path;
        path.moveTo(left, top + 1.6);
        path.lineTo(right, cy - (cy - top) * 0.15);
        path.lineTo(cx, bot);
        path.lineTo(cx, top);
        path.lineTo(right, cy + (bot - cy) * 0.15);
        path.lineTo(left, bot - 1.6);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        break;
    }
    }
    p.restore();
}

void drawProcessPlaceholderIcon(QPainter &p, const QRectF &box, const QColor &fill, const QColor &stroke)
{
    p.setPen(QPen(stroke, 1.0));
    p.setBrush(fill);
    p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 3.0, 3.0);
    const QRectF inner = box.adjusted(box.width() * 0.28, box.height() * 0.28,
                                      -box.width() * 0.28, -box.height() * 0.28);
    p.setBrush(stroke);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(inner, 1.5, 1.5);
}

void drawSparkLine(QPainter &p, const QRectF &box, const QVector<qreal> &hist,
                   qreal minY, qreal maxY, const QColor &color, qreal width = 1.4)
{
    if (box.width() < 6.0 || box.height() < 4.0)
        return;
    if (hist.size() < 2) {
        p.setPen(QPen(color.lighter(160), 1.0));
        p.drawLine(QPointF(box.left(), box.center().y()), QPointF(box.right(), box.center().y()));
        return;
    }
    const qreal span = qMax(1e-6, maxY - minY);
    QPainterPath path;
    const int n = hist.size();
    for (int i = 0; i < n; ++i) {
        const qreal t = qreal(i) / qreal(n - 1);
        const qreal x = box.left() + t * box.width();
        const qreal u = qBound(0.0, (hist.at(i) - minY) / span, 1.0);
        const qreal y = box.bottom() - u * box.height();
        if (i == 0)
            path.moveTo(x, y);
        else
            path.lineTo(x, y);
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(path);
}

void pushSpark(QVector<qreal> &hist, bool ok, qreal value)
{
    if (!ok)
        return;
    hist.push_back(value);
    while (hist.size() > 32)
        hist.remove(0);
}

struct PerfPanes {
    QRectF left;
    QRectF proc;
    QRectF batt;
    qreal titleH = kSectionTitleH;
    qreal procRowH = kProcRowH;
    qreal battRowH = kStripBodyHMin;
    qreal paneGap = kPaneGap;
};

qreal processBlockHeight(const PerfPanes &panes)
{
    return panes.titleH + qreal(kTopProcessCount) * panes.procRowH;
}

struct BatteryStripGeom {
    QRectF body;
    qreal cellW = 96.0;
    qreal gap = kStripGap;
    qreal stride = 104.0;
    int visible = 3;

    qreal maxOffset(int n) const
    {
        if (n <= visible)
            return 0.0;
        return qMax(0.0, qreal(n) * stride - gap - body.width());
    }

    QRectF cell(int i, qreal offset) const
    {
        return QRectF(body.left() + qreal(i) * stride - offset,
                      body.top(), cellW, body.height());
    }
};

BatteryStripGeom makeBatteryStrip(const PerfPanes &panes)
{
    BatteryStripGeom g;
    g.body = QRectF(panes.batt.left(), panes.batt.top() + panes.titleH,
                    panes.batt.width(), qMax(0.0, panes.batt.height() - panes.titleH));
    g.gap = kStripGap;
    const qreal cell3 = (g.body.width() - g.gap * 2.0) / 3.0;
    if (cell3 >= kStripCellMin) {
        g.visible = 3;
        g.cellW = cell3;
    } else {
        g.visible = 2;
        g.cellW = (g.body.width() - g.gap) / 2.0;
    }
    g.stride = g.cellW + g.gap;
    return g;
}

void computePerfPanes(const QRectF &content, bool vertical, bool battery, PerfPanes *out)
{
    *out = PerfPanes{};
    if (content.isEmpty())
        return;

    if (battery && !vertical) {
        out->titleH = kSectionTitleHCompact;
        out->procRowH = kProcRowHCompact;
        out->battRowH = kStripBodyHMin;
        out->paneGap = kPaneGapCompact;
    }

    if (vertical) {
        const qreal gap = out->paneGap;
        const qreal hwH = 5.0 * kVerticalHwRowH;
        out->left = QRectF(content.left(), content.top(), content.width(),
                           qMin(hwH, qMax(0.0, content.height())));
        const qreal y = out->left.bottom();
        if (battery) {
            out->battRowH = kStripBodyHMin;
            const qreal battH = out->titleH + out->battRowH;
            const qreal procTop = y + (out->left.height() > 0.0 ? gap : 0.0);
            const qreal procH = processBlockHeight(*out);
            out->proc = QRectF(content.left(), procTop, content.width(),
                               qMin(procH, qMax(0.0, content.bottom() - battH - gap - procTop)));
            const qreal battTop = out->proc.bottom() + (out->proc.height() > 0.0 ? gap : 0.0);
            out->batt = QRectF(content.left(), battTop, content.width(),
                               qMin(battH, qMax(0.0, content.bottom() - battTop)));
        } else {
            const qreal procTop = y + (out->left.height() > 0.0 ? gap : 0.0);
            out->proc = QRectF(content.left(), procTop, content.width(),
                               qMax(0.0, content.bottom() - procTop));
            if (out->proc.height() > out->titleH) {
                out->procRowH = qBound(kProcRowHCompact,
                                       (out->proc.height() - out->titleH) / qreal(kTopProcessCount),
                                       28.0);
            }
        }
        return;
    }

    const qreal w = (content.width() - kColGap) * 0.5;
    out->left = QRectF(content.left(), content.top(), w, content.height());
    const QRectF right(content.left() + w + kColGap, content.top(),
                       content.width() - w - kColGap, content.height());
    if (battery) {
        const qreal procH = processBlockHeight(*out);
        out->proc = QRectF(right.left(), right.top(), right.width(), procH);
        const qreal battTop = out->proc.bottom() + out->paneGap;
        out->batt = QRectF(right.left(), battTop, right.width(),
                           qMax(0.0, right.bottom() - battTop));
    } else {
        out->proc = right;
        if (right.height() > out->titleH) {
            out->procRowH = qBound(kProcRowHCompact,
                                   (right.height() - out->titleH) / qreal(kTopProcessCount),
                                   28.0);
        }
    }
}

void sortChipRects(const QRectF &proc, qreal titleH, QRectF *cpu, QRectF *mem)
{
    const QRectF header(proc.left(), proc.top(), proc.width(), titleH);
    *mem = QRectF(header.right() - kSortChipMemW,
                  header.center().y() - kSortChipH * 0.5,
                  kSortChipMemW, kSortChipH);
    *cpu = QRectF(mem->left() - kSortChipGap - kSortChipCpuW,
                  mem->top(), kSortChipCpuW, kSortChipH);
}

QVector<ProcessEntry> topProcesses(const QVector<ProcessEntry> &all, bool sortCpu)
{
    QVector<ProcessEntry> rows;
    rows.reserve(all.size());
    for (const ProcessEntry &e : all) {
        if (sortCpu) {
            if (e.cpuValid)
                rows.append(e);
        } else if (e.memValid) {
            rows.append(e);
        }
    }
    std::sort(rows.begin(), rows.end(), [sortCpu](const ProcessEntry &a, const ProcessEntry &b) {
        if (sortCpu) {
            if (!qFuzzyCompare(a.cpuPercent + 1.0, b.cpuPercent + 1.0))
                return a.cpuPercent > b.cpuPercent;
        } else if (a.memBytes != b.memBytes) {
            return a.memBytes > b.memBytes;
        }
        return a.name.localeAwareCompare(b.name) < 0;
    });
    if (rows.size() > kTopProcessCount)
        rows.resize(kTopProcessCount);
    return rows;
}

class OurLandPerfPlugin final : public QObject, public INativePlugin
{
public:
    OurLandPerfPlugin() = default;
    ~OurLandPerfPlugin() override
    {
        stopBatteryTimers();
        stopBatteryThread();
        stopMetricsThread();
    }

    bool onLoad(INativePluginHost *host,
                const QString &pluginDir,
                const QVariantMap &settings) override
    {
        Q_UNUSED(pluginDir);
        m_host = host;
        if (m_host) {
            m_english = m_host->languageCode().startsWith(QLatin1String("en"), Qt::CaseInsensitive);
            perfIsEnglish() = m_english;
            m_darkTheme = m_host->isDarkTheme();
            m_accentColor = m_host->accentColor();
        }
        applySettings(settings, false);
        ensureMetricsThread();
        // Warm up PDH/CPU/Net/Process baselines once on load so the very first card open is instant.
        if (wantsSampling())
            QMetaObject::invokeMethod(m_metrics, "start", Qt::QueuedConnection);
        else
            QMetaObject::invokeMethod(m_metrics, "warmup", Qt::QueuedConnection);
        syncBatteryService();
        if (m_host) {
            m_host->log(NativeLogLevel::Info,
                        QStringLiteral("perf monitor loaded showBattery=%1 config=%2")
                            .arg(m_showBattery ? 1 : 0)
                            .arg(m_host->configFilePath()));
        }
        return true;
    }

    void onUnload() override
    {
        if (m_host)
            m_host->hideTooltip();
        m_fullCardVisible = false;
        stopBatteryTimers();
        stopBatteryThread();
        stopMetricsThread();
        m_processIconCache.clear();
        m_batteryDevices.clear();
        m_batteryAlerted.clear();
        if (m_host) {
            m_host->log(NativeLogLevel::Info, QStringLiteral("perf monitor unloaded"));
            m_host = nullptr;
        }
    }

    void onLanguageChanged(const QString &languageCode) override
    {
        const bool en = languageCode.startsWith(QLatin1String("en"), Qt::CaseInsensitive);
        if (m_english != en) {
            m_english = en;
            perfIsEnglish() = en;
            if (m_host) {
                m_host->requestRepaint();
                m_host->requestFullCardRepaint();
            }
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
        applySettings(settings, true);
        syncSamplingState();
        syncBatteryService();
        if (m_host) {
            m_host->requestLayoutUpdate();
            m_host->requestFullCardRepaint();
        }
    }

    bool wantsFullCardPage() const override
    {
        return true;
    }

    void onFullCardVisibilityChanged(bool visible) override
    {
        if (m_fullCardVisible == visible)
            return;
        m_fullCardVisible = visible;
        if (!visible) {
            m_hotProcessRow = -1;
            m_hotBatteryRow = -1;
            armBatteryStripEdge(0);
            if (m_host)
                m_host->hideTooltip();
        }
        syncSamplingState();
        if (visible && m_host)
            m_host->requestFullCardRepaint();
    }

    QVector<NativeInlineMetric> collapsedInlineMetrics() const override
    {
        QVector<NativeInlineMetric> out;
        auto appendIf = [&](bool on, const QString &key, const QString &label, bool ok, qreal pct) {
            if (!on)
                return;
            NativeInlineMetric m;
            m.key = key;
            m.label = label;
            m.valid = ok;
            m.percent = pct;
            out.append(m);
        };
        appendIf(m_pinCpu, QStringLiteral("CPU"), QStringLiteral("CPU"), m_snap.cpuValid, m_snap.cpuPercent);
        appendIf(m_pinGpu, QStringLiteral("GPU"), QStringLiteral("GPU"), m_snap.gpuValid, m_snap.gpuPercent);
        appendIf(m_pinMem, QStringLiteral("MEM"), QStringLiteral("MEM"), m_snap.memValid, m_snap.memPercent);
        return out;
    }

    void paintFullCard(QPainter &p, const FullCardContext &ctx) override
    {
        const QRectF content = ctx.contentRect;
        if (content.isEmpty())
            return;

        p.save();
        p.setOpacity(p.opacity() * ctx.opacity);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const QFont nameFont = perfFont(ctx, 10.0);
        const QFont sectionFont = perfFont(ctx, 9.0, QFont::DemiBold);
        const QFont netFont = perfFont(ctx, 10.5, QFont::DemiBold);
        const QFont muteFont = perfFont(ctx, 9.0);
        const QFont hwPctFont = perfFont(ctx, 11.0, QFont::DemiBold);
        const QFont procValueFont = perfFont(ctx, 10.5, QFont::DemiBold);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        QFont netDraw = netFont;
        netDraw.setFeature(QFont::Tag("tnum"), 1);
        QFont procValueDraw = procValueFont;
        procValueDraw.setFeature(QFont::Tag("tnum"), 1);
#else
        const QFont netDraw = netFont;
        const QFont procValueDraw = procValueFont;
#endif

        auto textCol = [&](int alpha) { return withAlpha(ctx.textColor, alpha); };
        auto mutedCol = [&](int alpha) { return withAlpha(ctx.mutedColor, alpha); };

        m_lastCardCtx = ctx;
        PerfPanes panes;
        computePerfPanes(content, ctx.vertical, m_showBattery, &panes);
        const QRectF leftCol = panes.left;
        const QRectF procCol = panes.proc;
        const QRectF battCol = panes.batt;
        const qreal iconS = 16.0;
        const qreal nameColW = 40.0;

        auto drawHairline = [&](const QRectF &col, qreal atY) {
            if (atY < col.top() - 0.5 || atY > col.bottom() + 0.5)
                return;
            p.setPen(QPen(mutedCol(22), 1.0));
            p.drawLine(QPointF(col.left(), atY), QPointF(col.right(), atY));
        };

        if (!leftCol.isEmpty() && !procCol.isEmpty()) {
            p.setPen(QPen(mutedCol(22), 1.0));
            if (ctx.vertical) {
                const qreal midY = (leftCol.bottom() + procCol.top()) * 0.5;
                p.drawLine(QPointF(content.left() + 2.0, midY),
                           QPointF(content.right() - 2.0, midY));
            } else {
                const qreal midX = (leftCol.right() + procCol.left()) * 0.5;
                p.drawLine(QPointF(midX, content.top() + 2.0),
                           QPointF(midX, content.bottom() - 2.0));
            }
        }

        if (!leftCol.isEmpty()) {
            p.save();
            p.setClipRect(leftCol, Qt::IntersectClip);
            const SystemSnapshot &s = m_snap;
            const qreal hwRingD = 30.0;
            const qreal hwIconIn = 16.0;
            const qreal hwStackW = hwRingD;
            const qreal pairGap = 8.0;
            const qreal rowH = leftCol.height() / (ctx.vertical ? 5.0 : 3.0);

            auto paintHwCell = [&](const QRectF &cell, SysIcon icon, const QString &name, bool ok,
                                   qreal percent, const QString &value, const QVector<qreal> *spark,
                                   qreal sparkMin, qreal sparkMax, const QString &hint) {
                if (cell.width() < 16.0 || cell.height() < 16.0)
                    return;
                p.save();
                p.setClipRect(cell, Qt::IntersectClip);
                const QRectF ringBox(cell.left(), cell.center().y() - hwRingD * 0.5, hwRingD, hwRingD);
                drawPercentRing(p, ringBox, ok, percent, mutedCol(90), textCol(210), 2.5);
                const QRectF iconBox(ringBox.center().x() - hwIconIn * 0.5,
                                     ringBox.center().y() - hwIconIn * 0.5, hwIconIn, hwIconIn);
                drawSysIcon(p, iconBox, icon, textCol(210));

                const qreal textLeft = ringBox.right() + 5.0;
                const qreal textW = qMax(8.0, cell.right() - textLeft);
                const QString miss = perfTr("暂不可用", "N/A");
                const qreal pctW = ok
                    ? QFontMetricsF(hwPctFont).horizontalAdvance(value) + 2.0
                    : QFontMetricsF(muteFont).horizontalAdvance(miss) + 2.0;
                const qreal nameW = QFontMetricsF(nameFont).horizontalAdvance(name) + 2.0;
                const qreal line1Used = pctW + 5.0 + nameW;
                const bool sparkOnLine1 = spark && hint.isEmpty()
                    && (textW - line1Used - 4.0) >= 28.0;
                const qreal line1H = qMax(QFontMetricsF(hwPctFont).height(),
                                          QFontMetricsF(nameFont).height());
                const qreal hintH = hint.isEmpty() ? 0.0 : QFontMetricsF(muteFont).height();
                const qreal sparkLineH = (spark && !sparkOnLine1) ? (kSparkH + 2.0) : 0.0;
                const qreal stackH = line1H + (hintH > 0.0 ? hintH + 1.0 : 0.0) + sparkLineH;
                const qreal stackTop = cell.top() + qMax(0.0, (cell.height() - stackH) * 0.5);

                qreal x = textLeft;
                if (ok) {
                    p.setFont(hwPctFont);
                    p.setPen(textCol(230));
                    p.drawText(QRectF(x, stackTop, pctW, line1H),
                               Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, value);
                } else {
                    p.setFont(muteFont);
                    p.setPen(mutedCol(160));
                    p.drawText(QRectF(x, stackTop, pctW, line1H),
                               Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, miss);
                }
                x += pctW + 5.0;
                p.setFont(nameFont);
                p.setPen(textCol(200));
                p.drawText(QRectF(x, stackTop, nameW, line1H),
                           Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, name);
                x += nameW + 5.0;
                if (!hint.isEmpty()) {
                    p.setFont(muteFont);
                    p.setPen(mutedCol(150));
                    p.drawText(QRectF(textLeft, stackTop + line1H + 1.0, textW, hintH),
                               Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                               QFontMetricsF(muteFont).elidedText(hint, Qt::ElideRight, textW));
                }
                if (spark) {
                    QRectF sparkBox;
                    if (sparkOnLine1) {
                        const qreal sw = qMin(kSparkW, qMax(28.0, cell.right() - x));
                        sparkBox = QRectF(x, stackTop + (line1H - kSparkH) * 0.5, sw, kSparkH);
                    } else {
                        const qreal sparkTop = stackTop + line1H + (hintH > 0.0 ? hintH + 1.0 : 0.0) + 1.0;
                        const qreal sw = qMin(kSparkW, textW);
                        if (sw >= 28.0)
                            sparkBox = QRectF(textLeft, sparkTop, sw, kSparkH);
                    }
                    if (sparkBox.width() >= 28.0)
                        drawSparkLine(p, sparkBox, *spark, sparkMin, sparkMax, textCol(200));
                }
                p.restore();
            };

            const QString memHint = (s.memValid && s.memTotalBytes > 0)
                ? formatCapacity(s.memUsedBytes, s.memTotalBytes) : QString();
            const QString diskHint = (s.diskValid && s.diskTotalBytes > 0)
                ? formatCapacity(s.diskUsedBytes, s.diskTotalBytes) : QString();

            auto paintNetRow = [&](const QRectF &row) {
                const QRectF iconBox(row.left() + (hwStackW - iconS) * 0.5,
                                     row.center().y() - iconS * 0.5, iconS, iconS);
                drawSysIcon(p, iconBox, SysIcon::Net, textCol(190));
                p.setFont(nameFont);
                p.setPen(textCol(200));
                p.drawText(QRectF(row.left() + hwStackW + 8.0, row.top(), nameColW, row.height()),
                           Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, perfTr("网络", "Network"));

                const QString downLine = s.netValid
                    ? (QStringLiteral("↓ ") + formatRate(s.netDownBps))
                    : perfTr("暂不可用", "N/A");
                const QString upLine = s.netValid ? (QStringLiteral("↑ ") + formatRate(s.netUpBps)) : QString();
                const qreal downW = QFontMetricsF(netDraw).horizontalAdvance(downLine);
                const qreal upW = upLine.isEmpty() ? 0.0 : QFontMetricsF(netDraw).horizontalAdvance(upLine);
                const qreal rightW = qMax(64.0, qMax(downW, upW) + 2.0);
                const QRectF rightBox(row.right() - rightW, row.top(), rightW, row.height());
                p.setFont(netDraw);
                p.setPen(s.netValid ? textCol(230) : mutedCol(160));
                if (upLine.isEmpty()) {
                    p.drawText(rightBox, Qt::AlignVCenter | Qt::AlignRight | Qt::TextSingleLine, downLine);
                } else {
                    p.drawText(QRectF(rightBox.left(), rightBox.top() + 3.0, rightBox.width(), rightBox.height() * 0.5 - 1.0),
                               Qt::AlignVCenter | Qt::AlignRight | Qt::TextSingleLine, downLine);
                    p.drawText(QRectF(rightBox.left(), rightBox.center().y() - 1.0, rightBox.width(), rightBox.height() * 0.5 - 1.0),
                               Qt::AlignVCenter | Qt::AlignRight | Qt::TextSingleLine, upLine);
                }

                const qreal midLeft = row.left() + hwStackW + 8.0 + nameColW + 8.0;
                const qreal midRight = rightBox.left() - 8.0;
                if (midRight - midLeft >= kSparkW) {
                    qreal netMax = 1024.0;
                    for (qreal v : m_netDownSpark)
                        netMax = qMax(netMax, v);
                    for (qreal v : m_netUpSpark)
                        netMax = qMax(netMax, v);
                    const QRectF box(midLeft, row.center().y() - kSparkH * 0.5, kSparkW, kSparkH);
                    drawSparkLine(p, box, m_netUpSpark, 0.0, netMax, textCol(150), 1.15);
                    drawSparkLine(p, box, m_netDownSpark, 0.0, netMax, textCol(210), 1.4);
                }
            };

            if (ctx.vertical) {
                auto fullRow = [&](int index) {
                    return QRectF(leftCol.left(), leftCol.top() + qreal(index) * rowH,
                                  leftCol.width(), rowH);
                };
                paintHwCell(fullRow(0), SysIcon::Cpu, QStringLiteral("CPU"), s.cpuValid, s.cpuPercent,
                            formatPercent(s.cpuValid, s.cpuPercent), &m_cpuSpark, 0.0, 100.0, QString());
                paintHwCell(fullRow(1), SysIcon::Gpu, QStringLiteral("GPU"), s.gpuValid, s.gpuPercent,
                            formatPercent(s.gpuValid, s.gpuPercent), &m_gpuSpark, 0.0, 100.0, QString());
                paintHwCell(fullRow(2), SysIcon::Mem, perfTr("内存", "Memory"), s.memValid, s.memPercent,
                            formatPercent(s.memValid, s.memPercent), &m_memSpark, 0.0, 100.0, memHint);
                paintHwCell(fullRow(3), SysIcon::Disk, perfTr("磁盘", "Disk"), s.diskValid, s.diskPercent,
                            formatPercent(s.diskValid, s.diskPercent), nullptr, 0.0, 100.0, diskHint);
                for (int i = 1; i < 5; ++i)
                    drawHairline(leftCol, leftCol.top() + rowH * qreal(i));
                paintNetRow(fullRow(4));
            } else {
                auto pairCells = [&](int index, QRectF *a, QRectF *b) {
                    const QRectF row(leftCol.left(), leftCol.top() + qreal(index) * rowH,
                                     leftCol.width(), rowH);
                    const qreal half = (row.width() - pairGap) * 0.5;
                    *a = QRectF(row.left(), row.top(), half, row.height());
                    *b = QRectF(row.left() + half + pairGap, row.top(), half, row.height());
                };
                {
                    QRectF cpuCell, gpuCell;
                    pairCells(0, &cpuCell, &gpuCell);
                    paintHwCell(cpuCell, SysIcon::Cpu, QStringLiteral("CPU"), s.cpuValid, s.cpuPercent,
                                formatPercent(s.cpuValid, s.cpuPercent), &m_cpuSpark, 0.0, 100.0, QString());
                    paintHwCell(gpuCell, SysIcon::Gpu, QStringLiteral("GPU"), s.gpuValid, s.gpuPercent,
                                formatPercent(s.gpuValid, s.gpuPercent), &m_gpuSpark, 0.0, 100.0, QString());
                    drawHairline(leftCol, leftCol.top() + rowH);
                }
                {
                    QRectF memCell, diskCell;
                    pairCells(1, &memCell, &diskCell);
                    paintHwCell(memCell, SysIcon::Mem, perfTr("内存", "Memory"), s.memValid, s.memPercent,
                                formatPercent(s.memValid, s.memPercent), &m_memSpark, 0.0, 100.0, memHint);
                    paintHwCell(diskCell, SysIcon::Disk, perfTr("磁盘", "Disk"), s.diskValid, s.diskPercent,
                                formatPercent(s.diskValid, s.diskPercent), nullptr, 0.0, 100.0, diskHint);
                    drawHairline(leftCol, leftCol.top() + rowH * 2.0);
                }
                paintNetRow(QRectF(leftCol.left(), leftCol.top() + rowH * 2.0, leftCol.width(), rowH));
            }
            p.restore();
        }

        if (!procCol.isEmpty()) {
            p.save();
            p.setClipRect(procCol, Qt::IntersectClip);
            const qreal procRowH = panes.procRowH;
            const qreal procIconS = qMin(iconS, qMax(12.0, procRowH - 2.0));
            const QRectF header(procCol.left(), procCol.top(), procCol.width(), panes.titleH);
            QRectF cpuChip, memChip;
            sortChipRects(procCol, panes.titleH, &cpuChip, &memChip);

            p.setFont(sectionFont);
            p.setPen(textCol(170));
            const qreal titleW = qMax(8.0, cpuChip.left() - header.left() - 6.0);
            p.drawText(QRectF(header.left(), header.top(), titleW, header.height()),
                       Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                       QFontMetricsF(sectionFont).elidedText(perfTr("进程", "Processes"), Qt::ElideRight, titleW));

            auto paintChip = [&](const QRectF &r, const QString &label, bool on) {
                p.setPen(Qt::NoPen);
                p.setBrush(on ? mutedCol(48) : mutedCol(22));
                p.drawRoundedRect(r, 8.0, 8.0);
                p.setFont(sectionFont);
                p.setPen(on ? textCol(230) : textCol(170));
                p.drawText(r, Qt::AlignCenter, label);
            };
            paintChip(cpuChip, QStringLiteral("CPU"), m_processSortCpu);
            paintChip(memChip, perfTr("内存", "Memory"), !m_processSortCpu);

            const QVector<ProcessEntry> rows = topProcesses(m_snap.processes, m_processSortCpu);
            qreal y = header.bottom();
            if (rows.isEmpty()) {
                p.setFont(muteFont);
                p.setPen(mutedCol(160));
                p.drawText(QRectF(procCol.left(), y, procCol.width(), procRowH),
                           Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                           perfTr("暂无法读取进程占用", "Unable to read processes"));
            } else {
                for (int i = 0; i < rows.size(); ++i) {
                    const ProcessEntry &e = rows.at(i);
                    const QRectF row(procCol.left(), y, procCol.width(), procRowH);
                    const QString value = m_processSortCpu
                        ? formatPercent(e.cpuValid, e.cpuPercent)
                        : formatSize(e.memBytes);
                    const qreal valueW = qMax(36.0, QFontMetricsF(procValueDraw).horizontalAdvance(value) + 2.0);
                    p.setFont(procValueDraw);
                    p.setPen(textCol(220));
                    p.drawText(QRectF(row.right() - valueW, row.top(), valueW, row.height()),
                               Qt::AlignVCenter | Qt::AlignRight | Qt::TextSingleLine, value);

                    const QRectF iconBox(row.left(), row.center().y() - procIconS * 0.5, procIconS, procIconS);
                    const QPixmap icon = processIconFor(e.iconPath, ctx.dpiScale);
                    if (!icon.isNull()) {
                        p.drawPixmap(iconBox.toRect(), icon);
                    } else {
                        drawProcessPlaceholderIcon(p, iconBox, mutedCol(36), textCol(160));
                    }

                    p.setFont(nameFont);
                    p.setPen(textCol(230));
                    const QRectF nameBox(iconBox.right() + 6.0, row.top(),
                                         qMax(8.0, row.right() - valueW - 8.0 - (iconBox.right() + 6.0)),
                                         row.height());
                    p.drawText(nameBox, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                               QFontMetricsF(nameFont).elidedText(e.name, Qt::ElideRight, nameBox.width()));
                    y += procRowH;
                    if (i + 1 < rows.size())
                        drawHairline(procCol, y);
                }
            }
            p.restore();
        }

        if (m_showBattery && !battCol.isEmpty()) {
            p.save();
            p.setClipRect(battCol, Qt::IntersectClip);
            p.setFont(sectionFont);
            p.setPen(textCol(170));
            p.drawText(QRectF(battCol.left(), battCol.top(), battCol.width(), panes.titleH),
                       Qt::AlignVCenter | Qt::AlignLeft, perfTr("设备电量", "Device Battery"));
            const QRectF battBody(battCol.left(), battCol.top() + panes.titleH,
                                  battCol.width(), qMax(0.0, battCol.height() - panes.titleH));
            if (m_batteryDevices.isEmpty()) {
                p.setClipRect(battBody, Qt::IntersectClip);
                p.setFont(muteFont);
                p.setPen(mutedCol(160));
                p.drawText(battBody, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap,
                           perfTr("当前没有能读到电量的已连接设备", "No connected battery devices"));
            } else {
                const BatteryStripGeom strip = makeBatteryStrip(panes);
                const qreal maxOff = strip.maxOffset(m_batteryDevices.size());
                const qreal offset = qBound(0.0, m_batteryStripOffset, maxOff);
                p.setClipRect(strip.body, Qt::IntersectClip);
                const QFont stripPctFont = perfFont(ctx, 10.0, QFont::DemiBold);
                for (int index = 0; index < m_batteryDevices.size(); ++index) {
                    const BatteryDevice &d = m_batteryDevices.at(index);
                    const QRectF cell = strip.cell(index, offset);
                    if (!cell.intersects(strip.body))
                        continue;
                    const bool hot = (index == m_hotBatteryRow);
                    const bool low = d.percent >= 0 && d.percent <= 10;
                    const QString pct = d.percent >= 0 ? QStringLiteral("%1%").arg(d.percent) : QString();
                    const qreal pctH = pct.isEmpty() ? 0.0 : qMax(12.0, QFontMetricsF(stripPctFont).height());
                    const qreal ringD = hot ? 34.0 : 30.0;
                    const qreal iconSz = hot ? 16.0 : 14.0;
                    const qreal stackH = ringD + (pctH > 0.0 ? (1.5 + pctH) : 0.0);
                    const qreal top = qBound(cell.top() + 1.0,
                                             cell.center().y() - stackH * 0.5,
                                             qMax(cell.top() + 1.0, cell.bottom() - stackH - 1.0));
                    const QRectF ringBox(cell.center().x() - ringD * 0.5, top, ringD, ringD);
                    drawPercentRing(p, ringBox, d.percent >= 0, qMax(0, d.percent),
                                    mutedCol(40), low ? textCol(230) : textCol(210), 2.5);
                    const QRectF iconBox(ringBox.center().x() - iconSz * 0.5,
                                         ringBox.center().y() - iconSz * 0.5, iconSz, iconSz);
                    drawSysIcon(p, iconBox, iconForDeviceName(d.name), textCol(hot ? 230 : 190));
                    if (!pct.isEmpty()) {
                        p.setFont(stripPctFont);
                        p.setPen(low ? textCol(230) : textCol(210));
                        p.drawText(QRectF(cell.left(), ringBox.bottom() + 1.0, cell.width(), pctH),
                                   Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine, pct);
                    }
                }
            }
            p.restore();
        }

        p.restore();
    }

    bool onFullCardMousePress(const QPointF &pos,
                              Qt::MouseButton button,
                              const FullCardContext &ctx) override
    {
        if (button != Qt::LeftButton)
            return false;
        const int hit = sortChipHitAt(pos, ctx);
        if (hit >= 0) {
            const bool wantCpu = (hit == 0);
            if (m_processSortCpu != wantCpu) {
                m_processSortCpu = wantCpu;
                m_hotProcessRow = -1;
                if (m_host) {
                    m_host->hideTooltip();
                    m_host->requestFullCardRepaint();
                }
            }
            return true;
        }
        return false;
    }

    bool onFullCardMouseMove(const QPointF &pos, const FullCardContext &ctx) override
    {
        m_lastCardCtx = ctx;
        const int proc = processRowAt(pos, ctx);
        const int batt = batteryCellAt(pos, ctx);
        int edgeDir = 0;
        QString tip;

        if (proc >= 0) {
            const QVector<ProcessEntry> rows = topProcesses(m_snap.processes, m_processSortCpu);
            if (proc < rows.size()) {
                const ProcessEntry &e = rows.at(proc);
                tip = perfTr("%1  CPU %2 · 内存 %3", "%1  CPU %2 · Mem %3")
                    .arg(e.name,
                         formatPercent(e.cpuValid, e.cpuPercent),
                         e.memValid ? formatSize(e.memBytes) : perfTr("暂不可用", "N/A"));
            }
        } else if (batt >= 0 && batt < m_batteryDevices.size()) {
            const BatteryDevice &d = m_batteryDevices.at(batt);
            tip = d.percent >= 0
                ? QStringLiteral("%1  %2%").arg(d.name).arg(d.percent)
                : d.name;
        }

        if (m_showBattery && !m_batteryDevices.isEmpty() && !ctx.contentRect.isEmpty()) {
            PerfPanes panes;
            computePerfPanes(ctx.contentRect, ctx.vertical, true, &panes);
            if (!panes.batt.isEmpty()) {
                const BatteryStripGeom strip = makeBatteryStrip(panes);
                const qreal maxOff = strip.maxOffset(m_batteryDevices.size());
                m_batteryStripOffset = qBound(0.0, m_batteryStripOffset, maxOff);
                m_batteryStripTarget = qBound(0.0, m_batteryStripTarget, maxOff);
                if (maxOff > 0.5 && batt >= 0) {
                    int leftVis = -1;
                    int rightVis = -1;
                    for (int i = 0; i < m_batteryDevices.size(); ++i) {
                        if (strip.cell(i, m_batteryStripOffset).intersects(strip.body)) {
                            if (leftVis < 0)
                                leftVis = i;
                            rightVis = i;
                        }
                    }
                    if (batt == leftVis && m_batteryStripOffset > 0.5)
                        edgeDir = -1;
                    else if (batt == rightVis && m_batteryStripOffset < maxOff - 0.5)
                        edgeDir = 1;
                }
            }
        }
        armBatteryStripEdge(edgeDir);

        const bool changed = (proc != m_hotProcessRow || batt != m_hotBatteryRow);
        m_hotProcessRow = proc;
        m_hotBatteryRow = batt;
        if (m_host) {
            if (tip.isEmpty())
                m_host->hideTooltip();
            else
                m_host->showTooltip(QCursor::pos(), tip);
            if (changed)
                m_host->requestFullCardRepaint();
        }
        return false;
    }

    void onFullCardHoverLeave() override
    {
        armBatteryStripEdge(0);
        const bool changed = (m_hotProcessRow != -1 || m_hotBatteryRow != -1);
        m_hotProcessRow = -1;
        m_hotBatteryRow = -1;
        if (m_host) {
            m_host->hideTooltip();
            if (changed)
                m_host->requestFullCardRepaint();
        }
    }

    Qt::CursorShape fullCardCursorAt(const QPointF &pos, const FullCardContext &ctx) const override
    {
        if (sortChipHitAt(pos, ctx) >= 0)
            return Qt::PointingHandCursor;
        return Qt::ArrowCursor;
    }

    bool onFullCardWheel(const QPointF &pos, int angleDeltaY, const FullCardContext &ctx) override
    {
        Q_UNUSED(pos);
        Q_UNUSED(angleDeltaY);
        Q_UNUSED(ctx);
        // Top-5 process list fits without internal scroll; return false so host switches pages seamlessly.
        return false;
    }

private:
    void applySettings(const QVariantMap &settings, bool isReload)
    {
        m_showBattery = settings.value(QStringLiteral("showBattery"), true).toBool();
        m_pinCpu = settings.value(QStringLiteral("pinCpu"), false).toBool();
        m_pinGpu = settings.value(QStringLiteral("pinGpu"), false).toBool();
        m_pinMem = settings.value(QStringLiteral("pinMem"), false).toBool();
        const QString defSort = settings.value(QStringLiteral("defaultSort"), QStringLiteral("cpu"))
                                    .toString().trimmed().toLower();
        if (!m_initializedSort || (isReload && defSort != m_lastDefaultSort)) {
            m_processSortCpu = (defSort != QStringLiteral("mem"));
            m_initializedSort = true;
        }
        m_lastDefaultSort = defSort;
    }

    bool wantsSampling() const
    {
        return m_fullCardVisible || m_pinCpu || m_pinGpu || m_pinMem;
    }

    void ensureMetricsThread()
    {
        if (m_metrics)
            return;
        m_metrics = new SystemMetrics;
        m_thread = new QThread;
        m_metrics->moveToThread(m_thread);
        QObject::connect(m_metrics, &SystemMetrics::warningOccurred, this, [this](const QString &msg) {
            if (m_host)
                m_host->log(NativeLogLevel::Warn, msg);
        }, Qt::QueuedConnection);
        QObject::connect(m_metrics, &SystemMetrics::updated, this, [this]() {
            onMetricsUpdated();
        }, Qt::QueuedConnection);
        QObject::connect(m_thread, &QThread::finished, m_metrics, &QObject::deleteLater);
        m_thread->start();
    }

    void syncSamplingState()
    {
        if (wantsSampling()) {
            ensureMetricsThread();
            QMetaObject::invokeMethod(m_metrics, "start", Qt::QueuedConnection);
        } else if (m_metrics) {
            // Pause timer only: keep PDH query, baselines, and last snapshot warm for instant re-open.
            QMetaObject::invokeMethod(m_metrics, "pause", Qt::QueuedConnection);
        }
    }

    void syncBatteryService()
    {
        if (m_showBattery) {
            if (!m_battery) {
                m_battery = new DeviceBatteryMonitor;
                m_batteryThread = new QThread;
                m_battery->moveToThread(m_batteryThread);
                QObject::connect(m_battery, &DeviceBatteryMonitor::updated, this, [this]() {
                    onDeviceBatteryUpdated();
                }, Qt::QueuedConnection);
                QObject::connect(m_batteryThread, &QThread::finished, m_battery, &QObject::deleteLater);
                m_batteryThread->start();
            }
            QMetaObject::invokeMethod(m_battery, "start", Qt::QueuedConnection);
        } else {
            stopBatteryTimers();
            if (m_battery)
                QMetaObject::invokeMethod(m_battery, "stop", Qt::QueuedConnection);
            m_batteryDevices.clear();
            m_hotBatteryRow = -1;
            m_batteryStripOffset = 0.0;
            m_batteryStripTarget = 0.0;
        }
    }

    void stopBatteryTimers()
    {
        m_batteryEdgeDir = 0;
        if (m_batteryEdgeTimer) {
            m_batteryEdgeTimer->stop();
            delete m_batteryEdgeTimer;
            m_batteryEdgeTimer = nullptr;
        }
        if (m_batteryStripAnimTimer) {
            m_batteryStripAnimTimer->stop();
            delete m_batteryStripAnimTimer;
            m_batteryStripAnimTimer = nullptr;
        }
    }

    void stopBatteryThread()
    {
        if (!m_batteryThread)
            return;
        if (m_battery && m_batteryThread->isRunning())
            QMetaObject::invokeMethod(m_battery, "stop", Qt::BlockingQueuedConnection);
        m_batteryThread->quit();
        m_batteryThread->wait(2000);
        delete m_batteryThread;
        m_batteryThread = nullptr;
        m_battery = nullptr;
    }

    void onDeviceBatteryUpdated()
    {
        if (!m_battery)
            return;
        m_batteryDevices = m_battery->devices();
        for (const BatteryDevice &d : m_batteryDevices) {
            if (d.percent < 0)
                continue;
            if (d.percent >= 15)
                m_batteryAlerted.insert(d.id, false);
            if (d.percent <= 10 && !m_batteryAlerted.value(d.id, false)) {
                m_batteryAlerted.insert(d.id, true);
#ifdef Q_OS_WIN
                if (!PlaySoundW(L"SystemNotification", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT))
                    MessageBeep(MB_ICONWARNING);
#endif
                if (m_host) {
                    const QString name = d.name.isEmpty() ? perfTr("设备", "Device") : d.name;
                    m_host->showCapsuleToast(name + perfTr(" 电量不足", " low battery"), 4000);
                }
            }
        }
        if (m_host && m_fullCardVisible)
            m_host->requestFullCardRepaint();
    }

    void armBatteryStripEdge(int dir)
    {
        if (dir == 0) {
            m_batteryEdgeDir = 0;
            if (m_batteryEdgeTimer)
                m_batteryEdgeTimer->stop();
            return;
        }
        if (m_batteryEdgeDir == dir && m_batteryEdgeTimer && m_batteryEdgeTimer->isActive())
            return;
        m_batteryEdgeDir = dir;
        if (!m_batteryEdgeTimer) {
            m_batteryEdgeTimer = new QTimer(this);
            m_batteryEdgeTimer->setSingleShot(true);
            QObject::connect(m_batteryEdgeTimer, &QTimer::timeout, this, [this]() {
                stepBatteryStripEdge();
            });
        }
        m_batteryEdgeTimer->start(380);
    }

    void stepBatteryStripEdge()
    {
        if (!m_fullCardVisible || !m_showBattery || m_batteryEdgeDir == 0 || m_lastCardCtx.contentRect.isEmpty())
            return;
        PerfPanes panes;
        computePerfPanes(m_lastCardCtx.contentRect, m_lastCardCtx.vertical, true, &panes);
        if (panes.batt.isEmpty())
            return;
        const BatteryStripGeom strip = makeBatteryStrip(panes);
        const qreal maxOff = strip.maxOffset(m_batteryDevices.size());
        if (maxOff <= 0.5)
            return;
        if (m_batteryEdgeDir < 0)
            m_batteryStripTarget = qMax(0.0, m_batteryStripTarget - strip.stride);
        else
            m_batteryStripTarget = qMin(maxOff, m_batteryStripTarget + strip.stride);
        m_batteryStripTarget = qBound(0.0, m_batteryStripTarget, maxOff);
        if (!m_batteryStripAnimTimer) {
            m_batteryStripAnimTimer = new QTimer(this);
            m_batteryStripAnimTimer->setInterval(16);
            QObject::connect(m_batteryStripAnimTimer, &QTimer::timeout, this, [this]() {
                tickBatteryStripAnim();
            });
        }
        if (!m_batteryStripAnimTimer->isActive())
            m_batteryStripAnimTimer->start();
    }

    void tickBatteryStripAnim()
    {
        if (!m_showBattery || m_lastCardCtx.contentRect.isEmpty()) {
            if (m_batteryStripAnimTimer)
                m_batteryStripAnimTimer->stop();
            return;
        }
        PerfPanes panes;
        computePerfPanes(m_lastCardCtx.contentRect, m_lastCardCtx.vertical, true, &panes);
        const BatteryStripGeom strip = makeBatteryStrip(panes);
        const qreal maxOff = strip.maxOffset(m_batteryDevices.size());
        m_batteryStripTarget = qBound(0.0, m_batteryStripTarget, maxOff);
        const qreal d = m_batteryStripTarget - m_batteryStripOffset;
        if (qAbs(d) < 0.5) {
            m_batteryStripOffset = m_batteryStripTarget;
            if (m_batteryStripAnimTimer)
                m_batteryStripAnimTimer->stop();
            if (m_host && m_fullCardVisible)
                m_host->requestFullCardRepaint();
            if (m_batteryEdgeDir != 0)
                armBatteryStripEdge(m_batteryEdgeDir);
            return;
        }
        m_batteryStripOffset += d * 0.28;
        if (m_host && m_fullCardVisible)
            m_host->requestFullCardRepaint();
    }

    void stopMetricsThread()
    {
        if (!m_thread)
            return;
        if (m_metrics && m_thread->isRunning())
            QMetaObject::invokeMethod(m_metrics, "stop", Qt::BlockingQueuedConnection);
        m_thread->quit();
        m_thread->wait(2000);
        delete m_thread;
        m_thread = nullptr;
        m_metrics = nullptr;
    }

    void onMetricsUpdated()
    {
        if (!m_metrics)
            return;
        m_snap = m_metrics->snapshot();
        pushSpark(m_cpuSpark, m_snap.cpuValid, m_snap.cpuPercent);
        pushSpark(m_gpuSpark, m_snap.gpuValid, m_snap.gpuPercent);
        pushSpark(m_memSpark, m_snap.memValid, m_snap.memPercent);
        pushSpark(m_netUpSpark, m_snap.netValid, m_snap.netUpBps);
        pushSpark(m_netDownSpark, m_snap.netValid, m_snap.netDownBps);
        if (m_host) {
            if (m_fullCardVisible)
                m_host->requestFullCardRepaint();
            else if (m_pinCpu || m_pinGpu || m_pinMem)
                m_host->requestRepaint();
        }
    }

    int sortChipHitAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (ctx.contentRect.isEmpty())
            return -1;
        PerfPanes panes;
        computePerfPanes(ctx.contentRect, ctx.vertical, m_showBattery, &panes);
        if (panes.proc.isEmpty())
            return -1;
        QRectF cpuChip, memChip;
        sortChipRects(panes.proc, panes.titleH, &cpuChip, &memChip);
        if (cpuChip.adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos))
            return 0;
        if (memChip.adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos))
            return 1;
        return -1;
    }

    int processRowAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (ctx.contentRect.isEmpty())
            return -1;
        PerfPanes panes;
        computePerfPanes(ctx.contentRect, ctx.vertical, m_showBattery, &panes);
        if (panes.proc.isEmpty() || !panes.proc.contains(pos))
            return -1;
        const qreal y = panes.proc.top() + panes.titleH;
        if (pos.y() < y)
            return -1;
        const int index = int((pos.y() - y) / panes.procRowH);
        const QVector<ProcessEntry> rows = topProcesses(m_snap.processes, m_processSortCpu);
        if (index < 0 || index >= rows.size())
            return -1;
        return index;
    }

    int batteryCellAt(const QPointF &pos, const FullCardContext &ctx) const
    {
        if (!m_showBattery || m_batteryDevices.isEmpty() || ctx.contentRect.isEmpty())
            return -1;
        PerfPanes panes;
        computePerfPanes(ctx.contentRect, ctx.vertical, true, &panes);
        if (panes.batt.isEmpty() || !panes.batt.contains(pos))
            return -1;
        const BatteryStripGeom strip = makeBatteryStrip(panes);
        if (!strip.body.contains(pos))
            return -1;
        const qreal offset = qBound(0.0, m_batteryStripOffset, strip.maxOffset(m_batteryDevices.size()));
        for (int i = 0; i < m_batteryDevices.size(); ++i) {
            if (strip.cell(i, offset).contains(pos))
                return i;
        }
        return -1;
    }

    QPixmap processIconFor(const QString &path, qreal dpiScale) const
    {
        const qreal dpr = qMax(1.0, dpiScale);
        const QString key = (path.isEmpty() ? QStringLiteral("#") : QDir::toNativeSeparators(path).toLower())
                            + QLatin1Char('@') + QString::number(int(qRound(dpr * 100)));
        const auto it = m_processIconCache.constFind(key);
        if (it != m_processIconCache.cend())
            return it.value();

        QPixmap pix;
        if (!path.isEmpty()) {
            const QFileInfo info(path);
            if (info.exists()) {
                QFileIconProvider provider;
                const QIcon icon = provider.icon(info);
                const int px = qMax(16, qRound(16.0 * dpr));
                pix = icon.pixmap(QSize(px, px));
                if (!pix.isNull())
                    pix.setDevicePixelRatio(dpr);
            }
        }
        m_processIconCache.insert(key, pix);
        return pix;
    }

    INativePluginHost *m_host = nullptr;
    bool m_english = false;
    bool m_darkTheme = true;
    QColor m_accentColor = QColor(255, 140, 40);
    SystemMetrics *m_metrics = nullptr;
    QThread *m_thread = nullptr;
    SystemSnapshot m_snap;

    QVector<qreal> m_cpuSpark;
    QVector<qreal> m_gpuSpark;
    QVector<qreal> m_memSpark;
    QVector<qreal> m_netUpSpark;
    QVector<qreal> m_netDownSpark;

    DeviceBatteryMonitor *m_battery = nullptr;
    QThread *m_batteryThread = nullptr;
    QVector<BatteryDevice> m_batteryDevices;
    QMap<QString, bool> m_batteryAlerted;
    qreal m_batteryStripOffset = 0.0;
    qreal m_batteryStripTarget = 0.0;
    int m_batteryEdgeDir = 0;
    QTimer *m_batteryEdgeTimer = nullptr;
    QTimer *m_batteryStripAnimTimer = nullptr;
    FullCardContext m_lastCardCtx;

    bool m_showBattery = true;
    bool m_fullCardVisible = false;
    bool m_processSortCpu = true;
    bool m_initializedSort = false;
    QString m_lastDefaultSort;
    bool m_pinCpu = false;
    bool m_pinGpu = false;
    bool m_pinMem = false;
    int m_hotProcessRow = -1;
    int m_hotBatteryRow = -1;
    mutable QHash<QString, QPixmap> m_processIconCache;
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
    return new OurLandPerfPlugin();
}

OURLAND_D3_EXPORT void ourland_d3_destroy_plugin(OurLandNative::INativePlugin *plugin)
{
    delete plugin;
}

} // extern "C"
