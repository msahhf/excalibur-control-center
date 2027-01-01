#include "lightingpage.h"

#include "app/usersettings.h"
#include "components/actionbutton.h"
#include "components/emptystate.h"
#include "components/surfacepanel.h"
#include "pageutils.h"
#include "theme/theme.h"

#include <QAbstractButton>
#include <QConicalGradient>
#include <QFocusEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <cmath>
#include <functional>

namespace {

// Vendor LED page palette (Windows EXCALIBUR Control Center): graphite panels
// with an orange accent and orange corner notches — the "mechanical" look.
const QColor kOrange(0xFF, 0x60, 0x00);
const QColor kPanel(0x1C, 0x1F, 0x24);
const QColor kPanelHi(0x24, 0x28, 0x2E);
const QColor kPanelEdge(0x33, 0x38, 0x40);

QColor zoneAccent(Lighting::Zone z)
{
    switch (z) {
    case Lighting::Zone::ZoneA: return QColor(0xC5, 0x1B, 0x1B);
    case Lighting::Zone::ZoneB: return QColor(0xB7, 0xDA, 0x15);
    case Lighting::Zone::ZoneC: return QColor(0x16, 0x16, 0xBF);
    case Lighting::Zone::Logo:  return QColor(0xA4, 0x20, 0xAA);
    case Lighting::Zone::Trunk: return QColor(0x4A, 0xEC, 0x10);
    case Lighting::Zone::All:   return QColor(0x5B, 0x95, 0xFF);
    case Lighting::Zone::Keyboard: return QColor(0x3E, 0xCF, 0xE0);
    }
    return QColor(Qt::gray);
}

QColor a(const QColor &c, int alpha)
{
    QColor o = c;
    o.setAlpha(alpha);
    return o;
}

QString zoneLabel(Lighting::Zone z)
{
    switch (z) {
    case Lighting::Zone::ZoneA: return QCoreApplication::translate("LightingPage", "Zone A");
    case Lighting::Zone::ZoneB: return QCoreApplication::translate("LightingPage", "Zone B");
    case Lighting::Zone::ZoneC: return QCoreApplication::translate("LightingPage", "Zone C");
    case Lighting::Zone::Logo: return QCoreApplication::translate("LightingPage", "Logo");
    case Lighting::Zone::Trunk: return QCoreApplication::translate("LightingPage", "Trunk");
    case Lighting::Zone::All: return QCoreApplication::translate("LightingPage", "All zones");
    case Lighting::Zone::Keyboard: return QCoreApplication::translate("LightingPage", "Keyboard");
    }
    return QString();
}

QFont stencil(int pt, bool bold = true)
{
    QFont f = Theme::font(pt, bold ? QFont::Bold : QFont::Medium);
    f.setLetterSpacing(QFont::PercentageSpacing, 112);
    return f;
}

// Mechanical frame: dark panel, thin orange corner notches (vendor look).
void drawMechFrame(QPainter &p, const QRectF &r, bool hot)
{
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    g.setColorAt(0.0, kPanelHi);
    g.setColorAt(1.0, kPanel);
    p.setPen(QPen(hot ? kOrange : kPanelEdge, hot ? 1.4 : 1.0));
    p.setBrush(g);
    p.drawRoundedRect(r, 4.0, 4.0);

    // Corner notches (orange brackets).
    p.setPen(QPen(a(kOrange, hot ? 230 : 120), 1.6));
    const qreal L = 9.0;
    const QPointF tl = r.topLeft() + QPointF(5.0, 5.0);
    const QPointF tr = r.topRight() + QPointF(-5.0, 5.0);
    const QPointF bl = r.bottomLeft() + QPointF(5.0, -5.0);
    const QPointF br = r.bottomRight() + QPointF(-5.0, -5.0);
    p.drawLine(tl, tl + QPointF(L, 0));
    p.drawLine(tl, tl + QPointF(0, L));
    p.drawLine(tr, tr - QPointF(L, 0));
    p.drawLine(tr, tr + QPointF(0, L));
    p.drawLine(bl, bl + QPointF(L, 0));
    p.drawLine(bl, bl - QPointF(0, L));
    p.drawLine(br, br - QPointF(L, 0));
    p.drawLine(br, br - QPointF(0, L));
}

// Small vendor-style toggle switch (orange when on).
class MechSwitch : public QAbstractButton
{
public:
    explicit MechSwitch(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize(46, 22);
    }
    QSize sizeHint() const override { return size(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool on = isChecked();
        const bool en = isEnabled();
        const QRectF track = QRectF(rect()).adjusted(1.0, 3.0, -1.0, -3.0);
        QColor bg = on ? (en ? kOrange : a(kOrange, 110)) : QColor(0x2B, 0x30, 0x37);
        p.setPen(QPen(on ? QColor(0, 0, 0, 0) : kPanelEdge, 1.0));
        p.setBrush(bg);
        p.drawRoundedRect(track, 3.0, 3.0);
        const qreal d = track.height() - 6.0;
        const qreal x = on ? track.right() - d - 3.0 : track.left() + 3.0;
        p.setPen(Qt::NoPen);
        p.setBrush(en ? Qt::white : QColor(200, 200, 200, 120));
        p.drawRoundedRect(QRectF(x, track.top() + 3.0, d, d), 2.0, 2.0);
        if (hasFocus() && m_focus) {
            p.setPen(QPen(Theme::accent(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 4.0, 4.0);
        }
    }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason);
        QAbstractButton::focusInEvent(e);
        update();
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        m_focus = false;
        QAbstractButton::focusOutEvent(e);
        update();
    }

private:
    bool m_focus = false;
};

// Vendor-style zone tab: coloured accent bar under the label, orange frame when
// selected; text is the zone name.
class ZoneTab : public QAbstractButton
{
public:
    ZoneTab(Lighting::Zone zone, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_zone(zone), m_accent(zoneAccent(zone))
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setFixedHeight(34);
        setFont(stencil(9));
        setText(zoneLabel(zone));
        setAccessibleName(zoneLabel(zone));
    }
    Lighting::Zone zone() const { return m_zone; }
    QSize sizeHint() const override
    {
        const QFontMetrics fm(font());
        return QSize(fm.horizontalAdvance(text()) + 34, 34);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = isChecked();
        const bool en = isEnabled();
        const bool hov = underMouse() && en;

        p.setPen(Qt::NoPen);
        p.setBrush(on && en ? kPanelHi : (hov ? QColor(0x28, 0x2D, 0x34) : kPanel));
        p.drawRoundedRect(r, 3.0, 3.0);
        p.setPen(QPen(on && en ? kOrange : kPanelEdge, on && en ? 1.5 : 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 3.0, 3.0);

        // Zone colour strip along the bottom (vendor LED1/2/3 colours).
        p.setPen(Qt::NoPen);
        p.setBrush(en ? m_accent : a(m_accent, 80));
        p.drawRect(QRectF(r.left() + 5.0, r.bottom() - 3.0, r.width() - 10.0, 2.0));

        p.setPen(en ? (on ? Qt::white : QColor(0xB0, 0xB1, 0xB5)) : Theme::textMuted());
        p.setFont(font());
        p.drawText(r.adjusted(8.0, 0.0, -8.0, -2.0), Qt::AlignCenter, text());
        if (hasFocus() && m_focus) {
            p.setPen(QPen(kOrange, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(1.0, 1.0, -1.0, -1.0), 4.0, 4.0);
        }
    }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason);
        QAbstractButton::focusInEvent(e);
        update();
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        m_focus = false;
        QAbstractButton::focusOutEvent(e);
        update();
    }

private:
    Lighting::Zone m_zone;
    QColor m_accent;
    bool m_focus = false;
};

// Vendor effect tile (65x70 style): icon area on top, label centered.
class EffectTile : public QAbstractButton
{
public:
    enum class Kind { StaticK, BreathingK, CycleK, AmbilightK };
    EffectTile(Kind kind, const QString &label, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_kind(kind)
    {
        setText(label);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setFixedSize(66, 66);
        setFont(Theme::font(8, QFont::DemiBold));
        setAccessibleName(label);
    }
    QSize sizeHint() const override { return size(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = isChecked();
        const bool en = isEnabled();
        const bool hov = underMouse() && en;

        p.setPen(Qt::NoPen);
        p.setBrush(on && en ? kPanelHi : (hov ? QColor(0x28, 0x2D, 0x34) : kPanel));
        p.drawRoundedRect(r, 4.0, 4.0);
        p.setPen(QPen(on && en ? kOrange : kPanelEdge, on && en ? 1.6 : 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 4.0, 4.0);

        const QPointF c(r.center().x(), r.top() + 24.0);
        const QColor ic = en ? (on ? kOrange : QColor(0xB0, 0xB1, 0xB5)) : a(QColor(0x7F, 0x89, 0x9A), 130);
        QPen pen(ic, 1.6);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        switch (m_kind) {
        case Kind::StaticK:
            p.setPen(Qt::NoPen);
            p.setBrush(ic);
            p.drawEllipse(c, 5.5, 5.5);
            p.setPen(QPen(a(ic, 160), 1.2));
            p.drawEllipse(c, 10.5, 10.5);
            p.drawEllipse(c, 14.5, 14.5);
            break;
        case Kind::BreathingK:
            p.drawEllipse(c, 5.0, 5.0);
            p.drawEllipse(c, 9.0, 9.0);
            p.drawEllipse(c, 13.5, 13.5);
            break;
        case Kind::CycleK:
            p.drawArc(QRectF(c.x() - 12, c.y() - 12, 24, 24), 25 * 16, 130 * 16);
            p.drawArc(QRectF(c.x() - 12, c.y() - 12, 24, 24), 205 * 16, 130 * 16);
            p.setPen(Qt::NoPen);
            p.setBrush(ic);
            p.drawEllipse(QPointF(c.x() + 9, c.y() - 8), 2.2, 2.2);
            p.drawEllipse(QPointF(c.x() - 9, c.y() + 8), 2.2, 2.2);
            break;
        case Kind::AmbilightK:
            p.drawArc(QRectF(c.x() - 6, c.y() - 6, 12, 12), 20 * 16, 140 * 16);
            p.drawArc(QRectF(c.x() - 6, c.y() - 6, 12, 12), 200 * 16, 140 * 16);
            for (int i = 0; i < 5; ++i) {
                const qreal ang = -M_PI * 0.9 + M_PI * 0.8 * i / 4.0;
                const QPointF d(std::cos(ang), std::sin(ang));
                p.drawLine(c + d * 10.0, c + d * 15.0);
            }
            break;
        }
        p.setPen(en ? (on ? Qt::white : QColor(0xB0, 0xB1, 0xB5)) : Theme::textMuted());
        QFont f = font();
        f.setPointSize(7);
        p.setFont(f);
        p.drawText(QRectF(r.left() + 2.0, r.top() + 43.0, r.width() - 4.0, r.bottom() - 45.0),
                   Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, text());
        if (hasFocus() && m_focus) {
            p.setPen(QPen(kOrange, 2));
            p.drawRoundedRect(r.adjusted(1.0, 1.0, -1.0, -1.0), 4.0, 4.0);
        }
    }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason);
        QAbstractButton::focusInEvent(e);
        update();
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        m_focus = false;
        QAbstractButton::focusOutEvent(e);
        update();
    }

private:
    Kind m_kind;
    bool m_focus = false;
};

// Vendor profile tile (Office/Gaming/Performance/Custom) — icon + label.
class ProfileTile : public QAbstractButton
{
public:
    enum class Kind { OfficeK, GamingK, PerformanceK, CustomK };
    ProfileTile(Kind kind, const QString &label, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_kind(kind)
    {
        setText(label);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setMinimumHeight(84);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFont(Theme::font(9, QFont::DemiBold));
        setAccessibleName(label);
    }
    QSize sizeHint() const override { return QSize(190, 84); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = isChecked();
        const bool en = isEnabled();
        const bool hov = underMouse() && en;

        p.setPen(Qt::NoPen);
        p.setBrush(on && en ? kPanelHi : (hov ? QColor(0x28, 0x2D, 0x34) : kPanel));
        p.drawRoundedRect(r, 4.0, 4.0);
        p.setPen(QPen(on && en ? kOrange : kPanelEdge, on && en ? 1.6 : 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 4.0, 4.0);

        const QPointF c(r.center().x(), r.top() + 28.0);
        const QColor ic = en ? (on ? kOrange : QColor(0xB0, 0xB1, 0xB5)) : a(QColor(0x7F, 0x89, 0x9A), 130);
        QPen pen(ic, 1.7);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        const qreal R = 15.0;
        switch (m_kind) {
        case Kind::OfficeK:
            p.drawRoundedRect(QRectF(c.x() - R, c.y() - R * 0.72, R * 2.0, R * 1.25), 3.0, 3.0);
            p.drawLine(QPointF(c.x() - R * 0.5, c.y() + R * 0.72),
                       QPointF(c.x() + R * 0.5, c.y() + R * 0.72));
            p.drawLine(QPointF(c.x(), c.y() + R * 0.5), QPointF(c.x(), c.y() + R * 0.72));
            break;
        case Kind::GamingK:
            p.drawRoundedRect(QRectF(c.x() - R, c.y() - R * 0.55, R * 2.0, R * 1.1),
                              R * 0.5, R * 0.5);
            p.drawLine(QPointF(c.x() - R * 0.55, c.y()), QPointF(c.x() - R * 0.15, c.y()));
            p.drawLine(QPointF(c.x() - R * 0.35, c.y() - R * 0.2),
                       QPointF(c.x() - R * 0.35, c.y() + R * 0.2));
            p.setPen(Qt::NoPen);
            p.setBrush(ic);
            p.drawEllipse(QPointF(c.x() + R * 0.35, c.y() - R * 0.1), 2.2, 2.2);
            p.drawEllipse(QPointF(c.x() + R * 0.62, c.y() + R * 0.12), 2.2, 2.2);
            break;
        case Kind::PerformanceK:
            p.drawArc(QRectF(c.x() - R, c.y() - R * 0.75, R * 2.0, R * 2.0), 0, 180 * 16);
            p.drawLine(c, c + QPointF(R * 0.62, -R * 0.55));
            p.setPen(Qt::NoPen);
            p.setBrush(ic);
            p.drawEllipse(c, 2.4, 2.4);
            break;
        case Kind::CustomK:
            for (int i = 0; i < 3; ++i) {
                const qreal y = c.y() - R * 0.6 + R * 0.6 * i;
                p.drawLine(QPointF(c.x() - R * 0.8, y), QPointF(c.x() + R * 0.8, y));
                const qreal x = c.x() + R * (i == 1 ? 0.4 : (i == 0 ? -0.4 : 0.1));
                p.setPen(Qt::NoPen);
                p.setBrush(ic);
                p.drawEllipse(QPointF(x, y), 2.6, 2.6);
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
            }
            break;
        }
        p.setPen(en ? (on ? Qt::white : QColor(0xB0, 0xB1, 0xB5)) : Theme::textMuted());
        p.setFont(font());
        p.drawText(QRectF(r.left() + 4.0, r.top() + 52.0, r.width() - 8.0, 26.0),
                   Qt::AlignHCenter | Qt::AlignTop, text());
        if (hasFocus() && m_focus) {
            p.setPen(QPen(kOrange, 2));
            p.drawRoundedRect(r.adjusted(1.0, 1.0, -1.0, -1.0), 4.0, 4.0);
        }
    }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason);
        QAbstractButton::focusInEvent(e);
        update();
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        m_focus = false;
        QAbstractButton::focusOutEvent(e);
        update();
    }

private:
    Kind m_kind;
    bool m_focus = false;
};

// Vendor style rounded colour wheel (H=fill, S/L picker dot drawn inside).
class WheelWidget : public QWidget
{
public:
    explicit WheelWidget(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(150, 150);
        setCursor(Qt::CrossCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QCoreApplication::translate("LightingPage", "Colour wheel"));
    }
    std::function<void(const QColor &)> onPick;
    void setColor(const QColor &c) { m_color = c; update(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(4.0, 4.0, -4.0, -4.0);
        const QPointF c = r.center();
        const qreal rad = qMin(r.width(), r.height()) * 0.5;

        QConicalGradient hue(c, 0.0);
        for (int i = 0; i <= 6; ++i)
            hue.setColorAt(i / 6.0, QColor::fromHsv(((6 - i) * 60) % 360, 255, 255));
        p.setPen(Qt::NoPen);
        p.setBrush(hue);
        p.drawEllipse(c, rad, rad);
        QRadialGradient sat(c, rad);
        sat.setColorAt(0.0, QColor(255, 255, 255, 255));
        sat.setColorAt(0.75, QColor(255, 255, 255, 40));
        sat.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.setBrush(sat);
        p.drawEllipse(c, rad, rad);
        p.setPen(QPen(QColor(0x30, 0x35, 0x3C), 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, rad + 3.0, rad + 3.0);
        if (!isEnabled()) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(14, 16, 20, 160));
            p.drawEllipse(c, rad, rad);
        }
        // Picker marker (orange ring, like the vendor's picker icon).
        const int h = m_color.hsvHue();
        const qreal satF = m_color.valueF() < 0.02 ? 0.0 : m_color.hsvSaturationF();
        const qreal ang = (h < 0 ? 0.0 : h) * M_PI / 180.0;
        const QPointF m = c + QPointF(std::cos(ang), -std::sin(ang)) * (rad * satF);
        p.setPen(QPen(a(kOrange, 230), 2.4));
        p.setBrush(m_color);
        p.drawEllipse(m, 7.0, 7.0);
        p.setPen(QPen(Qt::white, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(m, 4.6, 4.6);
        if (hasFocus() && m_focus) {
            p.setPen(QPen(kOrange, 2));
            p.drawEllipse(c, rad + 4.5, rad + 4.5);
        }
    }
    void mousePressEvent(QMouseEvent *e) override { pick(e->position()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            pick(e->position());
    }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason);
        QWidget::focusInEvent(e);
        update();
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        m_focus = false;
        QWidget::focusOutEvent(e);
        update();
    }

private:
    void pick(const QPointF &pos)
    {
        if (!isEnabled())
            return;
        const QPointF c = QRectF(rect()).center();
        const qreal rad = qMin(width(), height()) * 0.5 - 4.0;
        const qreal dx = pos.x() - c.x();
        const qreal dy = pos.y() - c.y();
        qreal dist = std::hypot(dx, dy);
        const qreal sat = qBound(0.0, dist / rad, 1.0);
        qreal ang = std::atan2(-dy, dx) * 180.0 / M_PI;
        if (ang < 0.0)
            ang += 360.0;
        m_color = QColor::fromHsvF(ang / 360.0, sat, 1.0);
        update();
        if (onPick)
            onPick(m_color);
    }

    QColor m_color = QColor(255, 0, 0);
    bool m_focus = false;
};

// Vendor deck map: dark laptop top-case with the keyboard split into Zone A/B/C
// (the vendor colours each zone), a Logo dot and the Trunk light bar.
class DeckMap : public QWidget
{
public:
    explicit DeckMap(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(286);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(QCoreApplication::translate("LightingPage", "LED zone schematic"));
    }
    std::function<void(Lighting::Zone)> onZoneClicked;
    void setState(Lighting::Zone zone, bool selectAll, bool on)
    {
        m_zone = zone;
        m_selectAll = selectAll;
        m_on = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF caseR = QRectF(rect()).adjusted(6.0, 6.0, -6.0, -6.0);
        const bool en = isEnabled();

        // Laptop top-case.
        QLinearGradient body(caseR.topLeft(), caseR.bottomLeft());
        body.setColorAt(0.0, QColor(0x2B, 0x2F, 0x35));
        body.setColorAt(1.0, QColor(0x1E, 0x21, 0x26));
        p.setPen(QPen(a(kOrange, en ? 90 : 50), 1.2));
        p.setBrush(body);
        p.drawRoundedRect(caseR, 12.0, 12.0);

        // Hinge / bottom lip line (mechanical detail).
        p.setPen(QPen(QColor(0x3A, 0x3F, 0x47), 1.0));
        p.drawLine(QPointF(caseR.left() + 16.0, caseR.bottom() - 20.0),
                   QPointF(caseR.right() - 16.0, caseR.bottom() - 20.0));

        // Keyboard matrix.
        const QRectF kb(caseR.left() + 26.0, caseR.top() + 42.0, caseR.width() - 52.0,
                        caseR.height() - 112.0);
        const int rows = 5;
        const int cols = 15;
        const qreal gap = 3.0;
        const qreal kw = (kb.width() - gap * (cols - 1)) / cols;
        const qreal kh = (kb.height() - gap * (rows - 1)) / rows;

        const QColor accents[3] = {zoneAccent(Lighting::Zone::ZoneA),
                                   zoneAccent(Lighting::Zone::ZoneB),
                                   zoneAccent(Lighting::Zone::ZoneC)};
        const Lighting::Zone zs[3] = {Lighting::Zone::ZoneA, Lighting::Zone::ZoneB,
                                      Lighting::Zone::ZoneC};
        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < cols; ++col) {
                const int zi = col < 5 ? 0 : (col < 10 ? 1 : 2);
                const bool active = m_selectAll || m_zone == zs[zi];
                QColor fill = QColor(0x17, 0x1A, 0x1E);
                QColor border = QColor(0x34, 0x39, 0x41);
                if (en && m_on && active) {
                    fill = a(accents[zi], m_selectAll ? 150 : 200);
                    border = accents[zi].lighter(140);
                } else if (en && m_on) {
                    fill = a(accents[zi], 26);
                    border = a(accents[zi], 70);
                }
                const QRectF key(kb.left() + col * (kw + gap), kb.top() + row * (kh + gap), kw, kh);
                p.setPen(QPen(border, 1.0));
                p.setBrush(fill);
                p.drawRoundedRect(key, 2.2, 2.2);
            }
        }

        // Zone letters above the matrix (stencil style).
        p.setFont(stencil(8));
        const qreal zx[3] = {kb.left() + 5.0 * (kw + gap) / 2.0,
                             kb.left() + 10.0 * (kw + gap) - (kw + gap) / 2.0,
                             kb.left() + 15.0 * (kw + gap) - (kw + gap) / 2.0};
        const char *zl[3] = {"A", "B", "C"};
        for (int i = 0; i < 3; ++i) {
            const bool act = m_selectAll || m_zone == zs[i];
            p.setPen(en && m_on && act ? accents[i].lighter(150) : QColor(0x7F, 0x89, 0x9A));
            p.drawText(QRectF(zx[i] - 10.0, caseR.top() + 12.0, 20.0, 20.0), Qt::AlignCenter,
                       QString::fromLatin1(zl[i]));
        }

        // Logo mark (top-right, purple like vendor).
        const QPointF lc(caseR.right() - 30.0, caseR.top() + 22.0);
        const bool logoOn = en && m_on && (m_selectAll || m_zone == Lighting::Zone::Logo);
        p.setPen(QPen(logoOn ? zoneAccent(Lighting::Zone::Logo)
                             : a(zoneAccent(Lighting::Zone::Logo), en ? 120 : 60), 1.6));
        p.setBrush(logoOn ? a(zoneAccent(Lighting::Zone::Logo), 220)
                          : a(zoneAccent(Lighting::Zone::Logo), 30));
        p.drawEllipse(lc, 9.0, 9.0);

        // Trunk bar along the bottom (green like vendor).
        const QRectF trunk(caseR.center().x() - caseR.width() * 0.30, kb.bottom() + 22.0,
                           caseR.width() * 0.60, 10.0);
        const bool trunkOn = en && m_on && (m_selectAll || m_zone == Lighting::Zone::Trunk);
        p.setPen(Qt::NoPen);
        p.setBrush(trunkOn ? zoneAccent(Lighting::Zone::Trunk)
                           : a(zoneAccent(Lighting::Zone::Trunk), en ? 70 : 35));
        p.drawRoundedRect(trunk, 4.0, 4.0);
        p.setPen(QColor(0x7F, 0x89, 0x9A));
        p.setFont(Theme::font(8, QFont::DemiBold));
        p.drawText(QRectF(caseR.left() + 26.0, kb.bottom() + 16.0, trunk.left() - caseR.left() - 26.0, 22.0),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QCoreApplication::translate("LightingPage", "Trunk"));
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (!isEnabled() || e->button() != Qt::LeftButton)
            return;
        const QRectF caseR = QRectF(rect()).adjusted(6.0, 6.0, -6.0, -6.0);
        const QRectF kb(caseR.left() + 26.0, caseR.top() + 42.0, caseR.width() - 52.0,
                        caseR.height() - 112.0);
        const QRectF trunk(caseR.center().x() - caseR.width() * 0.30, kb.bottom() + 18.0,
                           caseR.width() * 0.60, 18.0);
        const QPointF lc(caseR.right() - 30.0, caseR.top() + 22.0);
        const QPointF pos = e->position();

        Lighting::Zone picked = m_zone;
        if (std::hypot(pos.x() - lc.x(), pos.y() - lc.y()) <= 15.0) {
            picked = Lighting::Zone::Logo;
        } else if (trunk.contains(pos)) {
            picked = Lighting::Zone::Trunk;
        } else if (kb.contains(pos)) {
            const int col = int((pos.x() - kb.left()) / (kb.width() / 15.0));
            picked = col < 5 ? Lighting::Zone::ZoneA
                             : (col < 10 ? Lighting::Zone::ZoneB : Lighting::Zone::ZoneC);
        } else {
            return;
        }
        if (onZoneClicked)
            onZoneClicked(picked);
    }

private:
    Lighting::Zone m_zone = Lighting::Zone::ZoneA;
    bool m_selectAll = false;
    bool m_on = true;
};

// Brightness: vendor slider 0..2 with a big percentage readout on the right.
class BrightSlider : public QWidget
{
public:
    explicit BrightSlider(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(54);
        setMinimumWidth(160);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QCoreApplication::translate("LightingPage", "Brightness level"));
    }
    std::function<void(int)> onPick;
    void setLevel(int l) { m_level = qBound(0, l, 2); update(); }
    int level() const { return m_level; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool en = isEnabled();
        p.setPen(en ? QColor(0xB0, 0xB1, 0xB5) : Theme::textMuted());
        p.setFont(stencil(8));
        p.drawText(QRectF(0.0, 0.0, width() - 60.0, 18.0), Qt::AlignLeft | Qt::AlignVCenter,
                   QCoreApplication::translate("LightingPage", "Brightness"));
        static const int pct[3] = {5, 50, 100};
        p.setPen(en ? Qt::white : Theme::textMuted());
        p.setFont(Theme::font(15, QFont::DemiBold));
        p.drawText(QRectF(width() - 62.0, 0.0, 62.0, 22.0), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1%").arg(pct[m_level]));

        const qreal left = 6.0;
        const qreal right = width() - 6.0;
        const qreal y = 38.0;
        const qreal xs[3] = {left, (left + right) / 2.0, right};
        p.setPen(QPen(QColor(0x30, 0x35, 0x3C), 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(left, y), QPointF(right, y));
        const QColor fill = en ? kOrange : a(kOrange, 110);
        p.setPen(QPen(fill, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(left, y), QPointF(xs[m_level], y));
        for (int i = 0; i < 3; ++i) {
            const bool sel = i == m_level;
            p.setPen(QPen(a(kOrange, 180), 1.0));
            p.setBrush(sel ? fill : QColor(0x30, 0x35, 0x3C));
            p.drawRoundedRect(QRectF(xs[i] - 4.0, y - 7.0, 8.0, 14.0), 2.0, 2.0);
        }
        if (hasFocus() && m_focus) {
            p.setPen(QPen(kOrange, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 3.0, 3.0);
        }
    }
    void mousePressEvent(QMouseEvent *e) override { pick(e->position().x()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            pick(e->position().x());
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (!isEnabled()) {
            QWidget::keyPressEvent(e);
            return;
        }
        if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Down) {
            setLevel(m_level - 1);
            if (onPick)
                onPick(m_level);
        } else if (e->key() == Qt::Key_Right || e->key() == Qt::Key_Up) {
            setLevel(m_level + 1);
            if (onPick)
                onPick(m_level);
        }
    }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason);
        QWidget::focusInEvent(e);
        update();
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        m_focus = false;
        QWidget::focusOutEvent(e);
        update();
    }

private:
    void pick(qreal x)
    {
        if (!isEnabled())
            return;
        const qreal left = 6.0;
        const qreal right = width() - 6.0;
        const qreal t = qBound(0.0, (x - left) / (right - left), 1.0);
        m_level = t < 0.25 ? 0 : (t < 0.75 ? 1 : 2);
        update();
        if (onPick)
            onPick(m_level);
    }
    int m_level = 1;
    bool m_focus = false;
};

// Card surface with the vendor's orange corner brackets.
class MechPanel : public QWidget
{
public:
    explicit MechPanel(QWidget *parent = nullptr) : QWidget(parent) {}
    bool hot = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        drawMechFrame(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), hot);
    }
};

// Small orange "chip" button (vendor "Reload"/"Select all" nav buttons).
class MiniButton : public QAbstractButton
{
public:
    explicit MiniButton(const QString &text, QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setText(text);
        setToolTip(text);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setFixedHeight(34);
        setFont(Theme::font(9, QFont::DemiBold));
        setAccessibleName(text);
    }
    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + 28, 34);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool en = isEnabled();
        const bool hov = underMouse() && en;
        p.setPen(QPen(hov ? kOrange : kPanelEdge, 1.0));
        p.setBrush(hov ? kPanelHi : kPanel);
        p.drawRoundedRect(r, 3.0, 3.0);
        p.setPen(en ? QColor(0xE2, 0xE2, 0xE2) : Theme::textMuted());
        p.setFont(font());
        p.drawText(r, Qt::AlignCenter, text());
        if (hasFocus() && m_focus) {
            p.setPen(QPen(kOrange, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(1.0, 1.0, -1.0, -1.0), 4.0, 4.0);
        }
    }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason);
        QAbstractButton::focusInEvent(e);
        update();
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        m_focus = false;
        QAbstractButton::focusOutEvent(e);
        update();
    }

private:
    bool m_focus = false;
};

} // namespace

LightingPage::LightingPage(QWidget *parent)
    : QWidget(parent)
{
    m_cmd.zone = Lighting::Zone::ZoneA;
    m_lastZone = Lighting::Zone::ZoneA;

    if (const QString saved = UserSettings::instance().lightingLastCommand(); !saved.isEmpty()) {
        Lighting::Command c;
        if (Lighting::fromSysfsLine(saved, &c)) {
            m_cmd = c;
            m_selectAll = (c.zone == Lighting::Zone::All);
            m_lastZone = m_selectAll ? Lighting::Zone::ZoneA : c.zone;
            m_ledOn = c.effect != Lighting::Effect::Off;
            m_profile = matchingProfile();
        }
    }

    auto *root = PageUtils::makeCenteredColumn(this);
    root->addWidget(PageUtils::pageHeader(
        tr("CONTROL"), tr("Lighting"),
        tr("LED control: pick a zone, an effect, a colour and a brightness level.")));

    m_gate = new QLabel;
    m_gate->setWordWrap(true);
    m_gate->setFont(Theme::font(10, QFont::Medium));
    root->addWidget(m_gate);

    m_stack = new QStackedWidget;

    m_content = new QWidget;
    auto *contentLay = new QVBoxLayout(m_content);
    contentLay->setContentsMargins(0, 0, 0, 0);
    contentLay->setSpacing(Theme::Space::M);

    // ---------------------------------------------------------------- main card
    auto *mainPanel = new MechPanel;
    mainPanel->hot = true;
    auto *mainLay = new QVBoxLayout(mainPanel);
    mainLay->setContentsMargins(16, 14, 16, 14);
    mainLay->setSpacing(10);

    // Top row: zone tabs + LED on/off switch (vendor: tabs left, switch right).
    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(6);
    m_zoneRow = new QWidget;
    auto *zr = new QHBoxLayout(m_zoneRow);
    zr->setContentsMargins(0, 0, 0, 0);
    zr->setSpacing(5);
    const Lighting::Zone zones[] = {Lighting::Zone::ZoneA, Lighting::Zone::ZoneB,
                                    Lighting::Zone::ZoneC, Lighting::Zone::Logo,
                                    Lighting::Zone::Trunk};
    for (Lighting::Zone z : zones) {
        auto *tab = new ZoneTab(z, m_zoneRow);
        tab->setChecked(!m_selectAll && z == m_lastZone);
        zr->addWidget(tab);
        m_zoneChips.append(tab);
        connect(tab, &QAbstractButton::clicked, this, [this, z]() { selectZone(z); });
    }
    zr->addStretch(1);
    topRow->addWidget(m_zoneRow, 1);

    auto *onLbl = new QLabel(tr("LED on/off"));
    onLbl->setFont(stencil(8));
    onLbl->setStyleSheet(QStringLiteral("color:#B0B1B5;"));
    auto *mechOn = new MechSwitch;
    mechOn->setChecked(m_ledOn);
    mechOn->setAccessibleName(tr("LED on/off"));
    m_onOffSwitch = mechOn;
    topRow->addWidget(onLbl, 0, Qt::AlignVCenter);
    topRow->addWidget(mechOn, 0, Qt::AlignVCenter);
    mainLay->addLayout(topRow);

    // Body row: deck left, control column right.
    auto *body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(12);

    // Left: deck map + readouts.
    auto *leftCol = new QVBoxLayout;
    leftCol->setContentsMargins(0, 0, 0, 0);
    leftCol->setSpacing(8);
    auto *deck = new DeckMap;
    m_deck = deck;
    m_deck->setEnabled(true);
    static_cast<DeckMap *>(deck)->onZoneClicked = [this](Lighting::Zone z) {
        if (!m_selectAll && m_connected && m_gateState > 0)
            selectZone(z);
    };
    leftCol->addWidget(deck);
    m_zoneCaption = new QLabel;
    m_zoneCaption->setFont(Theme::font(9, QFont::Normal));
    m_zoneCaption->setStyleSheet(QStringLiteral("color:#8B93A1;"));
    leftCol->addWidget(m_zoneCaption);
    m_hwBacklight = new QLabel;
    m_hwBacklight->setFont(Theme::font(9, QFont::Medium));
    m_hwBacklight->setStyleSheet(QStringLiteral("color:#8B93A1;"));
    leftCol->addWidget(m_hwBacklight);
    m_lastApplied = new QLabel;
    m_lastApplied->setWordWrap(true);
    m_lastApplied->setFont(Theme::font(8, QFont::Normal));
    m_lastApplied->setStyleSheet(QStringLiteral("color:#7F899A;"));
    m_lastApplied->setTextInteractionFlags(Qt::TextSelectableByMouse);
    leftCol->addWidget(m_lastApplied);
    leftCol->addStretch(1);
    body->addLayout(leftCol, 10);

    // Right: vendor control column (fixed width 286).
    auto *rightPanel = new MechPanel;
    rightPanel->setFixedWidth(272);
    auto *rv = new QVBoxLayout(rightPanel);
    rv->setContentsMargins(12, 12, 12, 12);
    rv->setSpacing(8);

    // Select all + Reload row.
    auto *selRow = new QHBoxLayout;
    selRow->setContentsMargins(0, 0, 0, 0);
    selRow->setSpacing(8);
    auto *mechSel = new MechSwitch;
    mechSel->setChecked(m_selectAll);
    mechSel->setAccessibleName(tr("Select all zones"));
    m_selectAllSwitch = mechSel;
    auto *selLbl = new QLabel(tr("Select all"));
    selLbl->setFont(stencil(8));
    selLbl->setStyleSheet(QStringLiteral("color:#B0B1B5;"));
    selRow->addWidget(mechSel);
    selRow->addWidget(selLbl);
    selRow->addStretch(1);
    auto *reload = new MiniButton(tr("Reset to preset"));
    m_resetDefaults = nullptr; // text button only resets the command builder
    connect(reload, &QAbstractButton::clicked, this, [this]() { setProfile(3); });
    selRow->addWidget(reload);
    rv->addLayout(selRow);

    // Effect tiles.
    m_effectRow = new QWidget;
    auto *er = new QHBoxLayout(m_effectRow);
    er->setContentsMargins(0, 0, 0, 0);
    er->setSpacing(5);
    const struct { Lighting::Effect e; EffectTile::Kind k; } effs[4] = {
        {Lighting::Effect::Static, EffectTile::Kind::StaticK},
        {Lighting::Effect::Breathing, EffectTile::Kind::BreathingK},
        {Lighting::Effect::ColorfulCycle, EffectTile::Kind::CycleK},
        {Lighting::Effect::Ambilight, EffectTile::Kind::AmbilightK},
    };
    const QString effNames[4] = {tr("Static"), tr("Breathing"), tr("Colorful cycle"), tr("Ambilight")};
    for (int i = 0; i < 4; ++i) {
        auto *t = new EffectTile(effs[i].k, effNames[i], m_effectRow);
        er->addWidget(t);
        m_effectTiles.append(t);
        connect(t, &QAbstractButton::clicked, this, [this, e = effs[i].e]() { setEffect(e); });
    }
    er->addStretch(1);
    rv->addWidget(m_effectRow);

    // Colour wheel + swatch/value.
    m_colorArea = new QWidget;
    auto *ca = new QHBoxLayout(m_colorArea);
    ca->setContentsMargins(0, 0, 0, 0);
    ca->setSpacing(10);
    auto *wheel = new WheelWidget;
    m_wheel = wheel;
    static_cast<WheelWidget *>(wheel)->onPick = [this](const QColor &c) { setColor(c); };
    ca->addWidget(wheel, 0, Qt::AlignTop);
    auto *cinfo = new QVBoxLayout;
    cinfo->setContentsMargins(0, 0, 0, 0);
    cinfo->setSpacing(4);
    cinfo->addSpacing(6);
    m_swatch = new QLabel;
    m_swatch->setFixedSize(40, 40);
    m_swatch->setAccessibleName(tr("Command preview colour"));
    cinfo->addWidget(m_swatch);
    m_hex = new QLabel;
    QFont monoF = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    monoF.setPointSize(10);
    m_hex->setFont(monoF);
    m_hex->setStyleSheet(QStringLiteral("color:#E8EAED;"));
    cinfo->addWidget(m_hex);
    m_rgbText = new QLabel;
    m_rgbText->setFont(Theme::font(8));
    m_rgbText->setStyleSheet(QStringLiteral("color:#8B93A1;"));
    cinfo->addWidget(m_rgbText);
    cinfo->addStretch(1);
    ca->addLayout(cinfo, 1);
    rv->addWidget(m_colorArea);

    // Brightness slider (vendor: label + 0..2 slider + big %).
    auto *bright = new BrightSlider;
    m_brightness = bright;
    m_brightRow = bright;
    static_cast<BrightSlider *>(bright)->onPick = [this](int l) { setBrightnessLevel(l); };
    rv->addWidget(bright);

    // Apply.
    auto *applyRow = new QHBoxLayout;
    applyRow->setContentsMargins(0, 0, 0, 0);
    applyRow->setSpacing(8);
    m_apply = new ActionButton(tr("Apply"));
    m_apply->setMinimumHeight(36);
    applyRow->addWidget(m_apply, 1);
    rv->addLayout(applyRow);
    body->addWidget(rightPanel, 0, Qt::AlignTop);
    mainLay->addLayout(body);

    contentLay->addWidget(mainPanel);

    // ------------------------------------------------------------- profiles row
    auto *profPanel = new MechPanel;
    auto *pv = new QVBoxLayout(profPanel);
    pv->setContentsMargins(16, 12, 16, 12);
    pv->setSpacing(8);
    auto *profHead = new QHBoxLayout;
    profHead->setContentsMargins(0, 0, 0, 0);
    auto *profCap = new QLabel(tr("PROFILE"));
    profCap->setFont(Theme::labelFont(8, QFont::DemiBold, 150));
    profCap->setStyleSheet(QStringLiteral("color:#7F899A;"));
    profHead->addWidget(profCap);
    profHead->addStretch(1);
    m_status = new QLabel;
    m_status->setWordWrap(true);
    m_status->setFont(Theme::font(9, QFont::Medium));
    m_status->hide();
    profHead->addWidget(m_status, 1);
    pv->addLayout(profHead);

    m_profileRow = new QWidget;
    auto *pr = new QHBoxLayout(m_profileRow);
    pr->setContentsMargins(0, 0, 0, 0);
    pr->setSpacing(8);
    const struct { ProfileTile::Kind k; QString label; } profs[4] = {
        {ProfileTile::Kind::OfficeK, tr("Office")},
        {ProfileTile::Kind::GamingK, tr("Gaming")},
        {ProfileTile::Kind::PerformanceK, tr("Performance")},
        {ProfileTile::Kind::CustomK, tr("Custom")},
    };
    for (int i = 0; i < 4; ++i) {
        auto *t = new ProfileTile(profs[i].k, profs[i].label, m_profileRow);
        t->setToolTip(tr("Profile preset — fills the controls above; nothing is sent until you press Apply."));
        pr->addWidget(t, 1);
        m_profileTiles.append(t);
        connect(t, &QAbstractButton::clicked, this, [this, i]() { setProfile(i); });
    }
    pv->addWidget(m_profileRow);
    contentLay->addWidget(profPanel);

    // --------------------------------------------------------------- footer note
    m_gateHint = new QLabel;
    m_gateHint->setWordWrap(true);
    m_gateHint->setTextFormat(Qt::PlainText);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(8);
    m_gateHint->setFont(mono);
    m_gateHint->setStyleSheet(QStringLiteral("color:#7F899A;"));
    contentLay->addWidget(m_gateHint);

    m_note = new QLabel(tr(
        "The preview shows the command, not the LED's current state (this protocol has no verified "
        "read-back). A refused or failed command is reported and nothing is retried automatically. "
        "To return to the previous lighting, switch LED off and Apply, or restore it from Windows."));
    m_note->setWordWrap(true);
    m_note->setFont(Theme::font(9, QFont::Normal));
    m_note->setStyleSheet(QStringLiteral("color:#7F899A;"));
    contentLay->addWidget(m_note);

    m_empty = new EmptyState;
    m_empty->setMessage(
        tr("Lighting unavailable"),
        tr("The EXCALIBUR hardware interface is not currently available. Lighting "
           "appears once the excalibur_wmi driver is loaded."));

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(m_content);
    m_content->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet(QStringLiteral("QScrollArea{background:transparent;} QScrollArea > QWidget > QWidget{background:transparent;}"));
    m_stack->addWidget(scroll);
    m_stack->addWidget(m_empty);
    root->addWidget(m_stack, 1);
    setFocusPolicy(Qt::StrongFocus);

    connect(m_apply, &ActionButton::clicked, this, [this]() {
        const Lighting::Command cmd = currentCommand();
        if (!Lighting::isValid(cmd)) {
            showRgbResult(ExcWriteResult::Invalid);
            return;
        }
        m_lastGate = m_gateState;
        emit rgbRequested(cmd);
    });
    connect(mechSel, &QAbstractButton::toggled, this, [this](bool on) { setSelectAll(on); });
    connect(mechOn, &QAbstractButton::toggled, this, [this](bool on) { setOn(on); });

    syncPreview();
    updateGateUi();
}

Lighting::Command LightingPage::currentCommand() const
{
    Lighting::Command c = m_cmd;
    if (m_selectAll)
        c.zone = Lighting::Zone::All;
    else if (c.zone == Lighting::Zone::All)
        c.zone = m_lastZone;
    return c;
}

void LightingPage::selectZone(Lighting::Zone zone)
{
    if (!m_selectAll) {
        m_cmd.zone = zone;
        m_lastZone = zone;
    }
    for (QWidget *w : m_zoneChips)
        static_cast<ZoneTab *>(w)->setChecked(!m_selectAll && static_cast<ZoneTab *>(w)->zone() == m_lastZone);
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setEffect(Lighting::Effect effect)
{
    m_cmd.effect = effect;
    if (effect == Lighting::Effect::Off) {
        m_cmd.brightness = 0;
    } else if (m_cmd.brightness == 0) {
        m_cmd.brightness = 1;
    }
    m_ledOn = effect != Lighting::Effect::Off;
    if (m_onOffSwitch) {
        const QSignalBlocker block(m_onOffSwitch);
        static_cast<MechSwitch *>(m_onOffSwitch)->setChecked(m_ledOn);
    }
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setBrightnessLevel(int level)
{
    m_cmd.brightness = qBound(Lighting::kBrightnessMin, level, Lighting::kBrightnessMax);
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setColor(const QColor &c)
{
    m_cmd.red = c.red();
    m_cmd.green = c.green();
    m_cmd.blue = c.blue();
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setOn(bool on)
{
    m_ledOn = on;
    if (!on) {
        m_cmdBeforeOff = m_cmd;
        m_cmd.effect = Lighting::Effect::Off;
        m_cmd.brightness = 0;
    } else {
        m_cmd = m_cmdBeforeOff;
        if (m_cmd.effect == Lighting::Effect::Off)
            m_cmd.effect = Lighting::Effect::Static;
        if (m_cmd.brightness == 0 && m_cmd.effect != Lighting::Effect::Off)
            m_cmd.brightness = 1;
    }
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setSelectAll(bool on)
{
    m_selectAll = on;
    if (on) {
        m_cmd.zone = Lighting::Zone::All;
    } else {
        m_cmd.zone = m_lastZone;
    }
    for (QWidget *w : m_zoneChips) {
        auto *tab = static_cast<ZoneTab *>(w);
        tab->setEnabled(on ? false : (m_connected && m_gateState > 0));
        tab->setChecked(!on && tab->zone() == m_lastZone);
    }
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setProfile(int profile)
{
    if (profile < 0 || profile > 3)
        return;
    if (profile == 3) {
        m_profile = 3;
        syncPreview();
        return;
    }
    Lighting::Command preset;
    if (profile == 0) {
        preset.effect = Lighting::Effect::Static;
        preset.brightness = 0;
        preset.red = 0;
        preset.green = 255;
        preset.blue = 255;
    } else if (profile == 1) {
        preset.effect = Lighting::Effect::ColorfulCycle;
        preset.brightness = 1;
        preset.red = 0xFF;
        preset.green = 0x00;
        preset.blue = 0x80;
    } else {
        preset.effect = Lighting::Effect::Static;
        preset.brightness = 2;
        preset.red = 255;
        preset.green = 0;
        preset.blue = 0;
    }
    m_cmd.effect = preset.effect;
    m_cmd.brightness = preset.brightness;
    m_cmd.red = preset.red;
    m_cmd.green = preset.green;
    m_cmd.blue = preset.blue;
    m_ledOn = true;
    if (m_onOffSwitch) {
        const QSignalBlocker block(m_onOffSwitch);
        static_cast<MechSwitch *>(m_onOffSwitch)->setChecked(true);
    }
    m_profile = profile;
    syncPreview();
}

int LightingPage::matchingProfile() const
{
    if (m_cmd.effect == Lighting::Effect::Static && m_cmd.brightness == 0
        && m_cmd.red == 0 && m_cmd.green == 255 && m_cmd.blue == 255)
        return 0;
    if (m_cmd.effect == Lighting::Effect::ColorfulCycle && m_cmd.brightness == 1
        && m_cmd.red == 0xFF && m_cmd.green == 0x00 && m_cmd.blue == 0x80)
        return 1;
    if (m_cmd.effect == Lighting::Effect::Static && m_cmd.brightness == 2
        && m_cmd.red == 255 && m_cmd.green == 0 && m_cmd.blue == 0)
        return 2;
    return 3;
}

QString LightingPage::brightnessLabel(int level)
{
    static const int pct[3] = {5, 50, 100};
    return tr("%1%").arg(pct[qBound(0, level, 2)]);
}

void LightingPage::updateLastApplied()
{
    const QString saved = UserSettings::instance().lightingLastCommand();
    Lighting::Command c;
    if (saved.isEmpty() || !Lighting::fromSysfsLine(saved, &c)) {
        m_lastApplied->setText(tr("Last applied: nothing yet (saved locally only)."));
        return;
    }
    m_lastApplied->setText(
        tr("Last applied: %1 · %2 · %3 · RGB %4 %5 %6 (saved locally; the firmware does not report LED state).")
            .arg(zoneLabel(c.zone), Lighting::effectToken(c.effect), brightnessLabel(c.brightness))
            .arg(c.red)
            .arg(c.green)
            .arg(c.blue));
}

void LightingPage::syncPreview()
{
    const Lighting::Command c = currentCommand();
    const QColor col(c.red, c.green, c.blue);

    for (QWidget *w : m_zoneChips)
        static_cast<ZoneTab *>(w)->setChecked(!m_selectAll && static_cast<ZoneTab *>(w)->zone() == m_lastZone);
    m_zoneCaption->setText(m_selectAll ? tr("Active zone: all zones (%1)").arg(c.zone == Lighting::Zone::All ? QStringLiteral("0") : QString())
                                       : tr("Active zone: %1").arg(zoneLabel(m_lastZone)));
    if (m_deck)
        static_cast<DeckMap *>(m_deck)->setState(m_lastZone, m_selectAll, m_ledOn);

    const Lighting::Effect effs[4] = {Lighting::Effect::Static, Lighting::Effect::Breathing,
                                      Lighting::Effect::ColorfulCycle, Lighting::Effect::Ambilight};
    for (int i = 0; i < m_effectTiles.size() && i < 4; ++i) {
        const QSignalBlocker block(m_effectTiles[i]);
        static_cast<EffectTile *>(m_effectTiles[i])->setChecked(effs[i] == c.effect);
    }

    static_cast<WheelWidget *>(m_wheel)->setColor(col);
    m_swatch->setStyleSheet(QStringLiteral("background:%1; border:1px solid #333840; border-radius:3px;")
                                .arg(col.name()));
    m_hex->setText(col.name().toUpper());
    m_rgbText->setText(tr("R %1 · G %2 · B %3").arg(c.red).arg(c.green).arg(c.blue));
    static_cast<BrightSlider *>(m_brightness)->setLevel(c.brightness);

    for (int i = 0; i < m_profileTiles.size(); ++i) {
        const QSignalBlocker block(m_profileTiles[i]);
        static_cast<ProfileTile *>(m_profileTiles[i])->setChecked(i == m_profile);
    }
    updateLastApplied();
}

void LightingPage::updateGateUi()
{
    const bool armed = m_connected && m_gateState > 0;
    if (!m_connected) {
        m_gate->setText(tr("Lighting control: unavailable."));
        PageUtils::colorLabel(m_gate, Theme::textMuted());
    } else if (m_gateState == 1) {
        m_gate->setText(tr("Lighting control: single-shot armed — one command is allowed, then it closes."));
        PageUtils::colorLabel(m_gate, Theme::warning());
    } else if (m_gateState == 2) {
        m_gate->setText(m_writable
            ? tr("Lighting control: enabled — commands are allowed.")
            : tr("Lighting control: enabled, but this account has no write access. Install driver/70-excalibur-wmi.rules or run as root."));
        PageUtils::colorLabel(m_gate, m_writable ? Theme::success() : Theme::warning());
    } else {
        m_gate->setText(tr("Lighting control: read-only — writes are disabled by the driver."));
        PageUtils::colorLabel(m_gate, Theme::textSecondary());
    }
    m_gateHint->setVisible(!armed);
    m_gateHint->setText(QStringLiteral("echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write"));
    setControlsEnabled(armed);
}

void LightingPage::setControlsEnabled(bool enabled)
{
    const bool editing = enabled && m_ledOn;
    m_effectRow->setEnabled(editing);
    m_colorArea->setEnabled(editing);
    m_wheel->setEnabled(editing);
    m_brightness->setEnabled(editing);
    m_profileRow->setEnabled(editing);
    m_onOffSwitch->setEnabled(enabled);
    m_selectAllSwitch->setEnabled(enabled);
    m_apply->setEnabled(enabled);
    m_deck->setEnabled(enabled);
    for (QWidget *w : m_zoneChips)
        static_cast<ZoneTab *>(w)->setEnabled(enabled && !m_selectAll);
    for (QWidget *w : m_effectTiles)
        static_cast<EffectTile *>(w)->setEnabled(editing);
    for (QWidget *w : m_profileTiles)
        static_cast<ProfileTile *>(w)->setEnabled(editing);
}

void LightingPage::setTelemetry(const TelemetrySnapshot &s, const QVector<HistorySample> &)
{
    m_connected = s.status != AppState::Status::Disconnected;
    m_stack->setCurrentWidget(m_connected ? m_content : m_empty);
    m_gateState = s.rgbGate;
    m_kbdBacklightValid = s.kbdBacklightValid;
    m_kbdBacklight = s.kbdBacklight;
    m_writable = s.rgbWritable;

    if (m_kbdBacklightValid)
        m_hwBacklight->setText(tr("Firmware keyboard backlight (Fn+Space): %1").arg(brightnessLabel(m_kbdBacklight)));
    else
        m_hwBacklight->setText(tr("Firmware keyboard backlight (Fn+Space): —"));

    const bool wasEnabled = m_apply->isEnabled();
    updateGateUi();
    syncPreview();
    if (m_apply->isEnabled() && !wasEnabled)
        setFocus(Qt::OtherFocusReason);
}

void LightingPage::showRgbResult(ExcWriteResult result)
{
    QString text;
    QColor color = Theme::textSecondary();
    switch (result) {
    case ExcWriteResult::Ok: {
        const Lighting::Command cmd = currentCommand();
        const QString line = Lighting::toSysfsLine(cmd);
        if (!line.isEmpty())
            UserSettings::instance().setLightingLastCommand(line.trimmed());
        updateLastApplied();
        if (m_lastGate == 1) {
            m_status->setText(tr("Command sent. The single-shot gate is now closed; re-arm it to send another command."));
            PageUtils::colorLabel(m_status, Theme::textSecondary());
            m_status->show();
        } else {
            m_status->hide();
        }
        return;
    }
    case ExcWriteResult::Invalid:
        text = tr("Not sent: the command is not valid.");
        color = Theme::critical();
        break;
    case ExcWriteResult::PermissionDenied:
        text = tr("Not sent: no write access. The driver gate is open, but this account cannot write the "
                  "driver attribute. Install driver/70-excalibur-wmi.rules or run the app as root.");
        color = Theme::warning();
        break;
    case ExcWriteResult::Unavailable:
        text = tr("Not sent: the EC interface is not available.");
        color = Theme::critical();
        break;
    case ExcWriteResult::Rejected:
        text = tr("Not sent: the controller rejected the command.");
        color = Theme::critical();
        break;
    case ExcWriteResult::Failed:
        text = tr("Not sent: the command failed; the lighting state is unknown.");
        color = Theme::critical();
        break;
    }
    m_status->setText(text);
    PageUtils::colorLabel(m_status, color);
    m_status->show();
}
