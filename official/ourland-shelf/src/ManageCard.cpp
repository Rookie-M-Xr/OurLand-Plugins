#include "ManageCard.h"

#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPen>

ManageCard::ManageCard(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("ManageCard"));
    setFrameShape(QFrame::NoFrame);
    setAutoFillBackground(false);
    // Keep QSS from filling a rectangular backdrop under the rounded stroke.
    setAttribute(Qt::WA_StyledBackground, false);
}

void ManageCard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Page color in the four corners, outside the 14px rounded rect.
    // Do not use WA_TranslucentBackground — that would punch through to the desktop.
    p.fillRect(rect(), QColor(QStringLiteral("#EEF1F6")));

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(r, 14.0, 14.0);
    p.setPen(QPen(QColor(QStringLiteral("#E4E8EF")), 1.0));
    p.setBrush(QColor(QStringLiteral("#FFFFFF")));
    p.drawPath(path);
}
