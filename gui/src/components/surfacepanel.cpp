#include "surfacepanel.h"

#include "theme/theme.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPaintEvent>

SurfacePanel::SurfacePanel(QWidget *parent)
    : QWidget(parent)
{
}

void SurfacePanel::paintOverlay(QPainter &, const QRectF &)
{
}

void SurfacePanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QColor border = Theme::border();
    border.setAlpha(190);

    // Very subtle top-to-bottom tonal shift so cards read as physical panels
    // instead of flat rectangles (4 % is enough to notice, not to colour).
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    g.setColorAt(0.0, Theme::isDark() ? Theme::surface().lighter(105) : Theme::surface());
    g.setColorAt(1.0, Theme::isDark() ? Theme::surface() : Theme::surface().darker(101));
    p.setPen(QPen(border, 1.0));
    p.setBrush(g);
    p.drawRoundedRect(r, Theme::Radius, Theme::Radius);

    // A 1 px inner highlight on the top edge (hairline, instrument chrome).
    QColor highlight = Theme::isDark() ? QColor(255, 255, 255, 10) : QColor(255, 255, 255, 140);
    p.setPen(QPen(highlight, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(r.left() + Theme::Radius, r.top() + 1.0),
               QPointF(r.right() - Theme::Radius, r.top() + 1.0));

    paintOverlay(p, r);
}
