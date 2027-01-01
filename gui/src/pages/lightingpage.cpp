#include "lightingpage.h"

#include "components/actionbutton.h"
#include "components/emptystate.h"
#include "app/usersettings.h"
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
#include <QSignalBlocker>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QVector>

#include <cmath>
#include <functional>

namespace {

// Vendor zone accents (Windows EXCALIBUR Control Center LED page): used only
// for the identity dot / schematic tint, never as a text-only status cue.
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

QColor withAlpha(const QColor &c, int alpha)
{
    QColor out = c;
    out.setAlpha(alpha);
    return out;
}

// Small uppercase section caption used inside the Lighting control panel.
QLabel *sectionCaption(const QString &text)
{
    auto *l = new QLabel(text);
    l->setFont(Theme::labelFont(8, QFont::DemiBold, 160));
    QPalette p = l->palette();
    p.setColor(QPalette::WindowText, Theme::textMuted());
    l->setPalette(p);
    return l;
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

} // namespace

// ---------------------------------------------------------------------------
// Zone chip (vendor-style underlined tab with a colour identity dot)
// ---------------------------------------------------------------------------
class LedChip : public QAbstractButton
{
public:
    LedChip(Lighting::Zone zone, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_zone(zone), m_accent(zoneAccent(zone))
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setFont(Theme::font(10, QFont::DemiBold));
        setAccessibleName(zoneLabel(zone));
    }

    Lighting::Zone zone() const { return m_zone; }

    QSize sizeHint() const override
    {
        const QFontMetrics fm(font());
        return QSize(fm.horizontalAdvance(text()) + 38, 32);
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

        QColor bg = on ? Theme::surfaceElevated() : (hov ? withAlpha(Theme::surfaceHover(), 140)
                                                         : QColor(0, 0, 0, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(r, Theme::RadiusSmall, Theme::RadiusSmall);

        QPen pen(on ? m_accent : Theme::border(), on ? 1.5 : 1.0);
        if (isFocusVisible())
            pen = QPen(Theme::accent(), 2);
        if (!en)
            pen.setColor(withAlpha(Theme::border(), 110));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, Theme::RadiusSmall, Theme::RadiusSmall);

        const QColor dot = en ? m_accent : withAlpha(m_accent, 80);
        p.setPen(Qt::NoPen);
        p.setBrush(dot);
        p.drawEllipse(QPointF(15.0, r.center().y()), 4.0, 4.0);

        QColor fg = on ? Theme::textPrimary() : Theme::textSecondary();
        if (!en)
            fg = Theme::textMuted();
        p.setPen(fg);
        p.setFont(font());
        p.drawText(r.adjusted(26.0, 0.0, -8.0, 0.0), Qt::AlignLeft | Qt::AlignVCenter, text());
    }

    bool isFocusVisible() const { return hasFocus() && m_focus; }

    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason
                   || e->reason() == Qt::ShortcutFocusReason);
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

// ---------------------------------------------------------------------------
// Tile button (effect / profile) with a small painted glyph
// ---------------------------------------------------------------------------
class LedTile : public QAbstractButton
{
public:
    enum class Glyph { Static, Breathing, Cycle, Ambilight, Off, Office, Gaming, Performance, Custom };

    LedTile(Glyph glyph, const QString &text, const QColor &accent, QSize size,
            QWidget *parent = nullptr)
        : QAbstractButton(parent), m_glyph(glyph), m_accent(accent)
    {
        setText(text);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setFixedSize(size);
        setFont(Theme::font(9, QFont::DemiBold));
        setAccessibleName(text);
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
        p.setBrush(on ? Theme::surfaceElevated() : (hov ? Theme::surfaceHover() : Theme::surface()));
        p.drawRoundedRect(r, Theme::RadiusSmall, Theme::RadiusSmall);

        QColor border = on ? m_accent : Theme::border();
        if (!en)
            border = withAlpha(Theme::border(), 120);
        QPen pen(border, on ? 1.6 : 1.0);
        if (hasFocus() && m_focus)
            pen = QPen(Theme::accent(), 2);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, Theme::RadiusSmall, Theme::RadiusSmall);

        const bool tall = height() >= 72;
        const qreal iconH = height() * (tall ? 0.40 : 0.42);
        const QRectF iconBox(r.center().x() - iconH * 0.5, r.top() + 7.0, iconH, iconH);
        const QColor fg = en ? (on ? Theme::textPrimary() : Theme::textSecondary())
                             : Theme::textMuted();
        drawGlyph(p, iconBox, on && en ? m_accent : fg, en);

        QColor textColor = en ? (on ? Theme::textPrimary() : Theme::textSecondary())
                              : Theme::textMuted();
        p.setPen(textColor);
        QFont f = font();
        f.setPointSize(8);
        p.setFont(f);
        const QRectF textRect(r.left() + 3.0, iconBox.bottom() + 3.0, r.width() - 6.0,
                              r.bottom() - iconBox.bottom() - 4.0);
        p.drawText(textRect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, text());
    }

    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason
                   || e->reason() == Qt::ShortcutFocusReason);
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
    void drawGlyph(QPainter &p, const QRectF &b, const QColor &c, bool en)
    {
        QPen pen(c, 1.6);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        const QPointF ctr = b.center();
        const qreal r = qMin(b.width(), b.height()) * 0.5;
        const QColor fill = en ? c : withAlpha(c, 120);

        switch (m_glyph) {
        case Glyph::Static: {
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawEllipse(ctr, r * 0.55, r * 0.55);
            p.setPen(QPen(withAlpha(c, 90), 1.3));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(ctr, r * 0.95, r * 0.95);
            break;
        }
        case Glyph::Breathing: {
            p.setPen(QPen(withAlpha(c, 70), 1.3));
            p.drawEllipse(ctr, r * 0.42, r * 0.42);
            p.setPen(QPen(withAlpha(c, 150), 1.4));
            p.drawEllipse(ctr, r * 0.70, r * 0.70);
            p.setPen(pen);
            p.drawEllipse(ctr, r * 0.95, r * 0.95);
            break;
        }
        case Glyph::Cycle: {
            p.drawArc(QRectF(ctr.x() - r * 0.85, ctr.y() - r * 0.85, r * 1.7, r * 1.7),
                      30 * 16, 130 * 16);
            p.drawArc(QRectF(ctr.x() - r * 0.85, ctr.y() - r * 0.85, r * 1.7, r * 1.7),
                      210 * 16, 130 * 16);
            p.setBrush(fill);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(ctr.x() + r * 0.62, ctr.y() - r * 0.58), 2.2, 2.2);
            p.drawEllipse(QPointF(ctr.x() - r * 0.62, ctr.y() + r * 0.58), 2.2, 2.2);
            break;
        }
        case Glyph::Ambilight: {
            p.drawArc(QRectF(ctr.x() - r * 0.45, ctr.y() - r * 0.45, r * 0.9, r * 0.9),
                      20 * 16, 140 * 16);
            p.drawArc(QRectF(ctr.x() - r * 0.45, ctr.y() - r * 0.45, r * 0.9, r * 0.9),
                      200 * 16, 140 * 16);
            for (int i = 0; i < 5; ++i) {
                const qreal a = -M_PI * 0.9 + M_PI * 0.8 * i / 4.0;
                const QPointF d(std::cos(a), std::sin(a));
                p.drawLine(ctr + d * (r * 0.72), ctr + d * (r * 0.98));
            }
            break;
        }
        case Glyph::Off: {
            p.setPen(QPen(c, 1.5));
            p.drawEllipse(ctr, r * 0.75, r * 0.75);
            p.drawLine(ctr + QPointF(-r * 0.5, -r * 0.5), ctr + QPointF(r * 0.5, r * 0.5));
            break;
        }
        case Glyph::Office: {
            p.drawRoundedRect(QRectF(ctr.x() - r * 0.8, ctr.y() - r * 0.6, r * 1.6, r * 1.05),
                              2.0, 2.0);
            p.drawLine(QPointF(ctr.x() - r * 0.45, ctr.y() + r * 0.72),
                       QPointF(ctr.x() + r * 0.45, ctr.y() + r * 0.72));
            p.drawLine(QPointF(ctr.x(), ctr.y() + r * 0.45), QPointF(ctr.x(), ctr.y() + r * 0.72));
            break;
        }
        case Glyph::Gaming: {
            const QRectF body(ctr.x() - r * 0.85, ctr.y() - r * 0.45, r * 1.7, r * 0.9);
            p.drawRoundedRect(body, r * 0.42, r * 0.42);
            p.drawLine(QPointF(ctr.x() - r * 0.5, ctr.y()),
                       QPointF(ctr.x() - r * 0.18, ctr.y()));
            p.drawLine(QPointF(ctr.x() - r * 0.34, ctr.y() - r * 0.16),
                       QPointF(ctr.x() - r * 0.34, ctr.y() + r * 0.16));
            p.setBrush(fill);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(ctr.x() + r * 0.32, ctr.y() - r * 0.12), 1.8, 1.8);
            p.drawEllipse(QPointF(ctr.x() + r * 0.55, ctr.y() + r * 0.10), 1.8, 1.8);
            break;
        }
        case Glyph::Performance: {
            p.drawArc(QRectF(ctr.x() - r * 0.85, ctr.y() - r * 0.6, r * 1.7, r * 1.7),
                      0, 180 * 16);
            p.drawLine(ctr, ctr + QPointF(r * 0.55, -r * 0.45));
            p.setBrush(fill);
            p.setPen(Qt::NoPen);
            p.drawEllipse(ctr, 2.1, 2.1);
            break;
        }
        case Glyph::Custom: {
            for (int i = 0; i < 3; ++i) {
                const qreal y = ctr.y() - r * 0.55 + r * 0.55 * i;
                p.drawLine(QPointF(ctr.x() - r * 0.75, y), QPointF(ctr.x() + r * 0.75, y));
                const qreal x = ctr.x() + r * (i == 1 ? 0.35 : (i == 0 ? -0.35 : 0.1));
                p.setBrush(fill);
                p.setPen(Qt::NoPen);
                p.drawEllipse(QPointF(x, y), 2.3, 2.3);
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
            }
            break;
        }
        }
    }

    Glyph m_glyph;
    QColor m_accent;
    bool m_focus = false;
};

// ---------------------------------------------------------------------------
// Small toggle switch (vendor "Select all" / "LED on/off" switches)
// ---------------------------------------------------------------------------
class LedSwitch : public QAbstractButton
{
public:
    explicit LedSwitch(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize(42, 22);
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

        QColor bg = on ? (en ? Theme::accent() : withAlpha(Theme::accent(), 110))
                       : Theme::surfaceElevated();
        p.setPen(QPen(on ? Qt::NoPen : QPen(Theme::border(), 1)));
        p.setBrush(bg);
        p.drawRoundedRect(track, track.height() / 2.0, track.height() / 2.0);

        if (hasFocus() && m_focus) {
            p.setPen(QPen(Theme::accent(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 10, 10);
        }

        const qreal d = track.height() - 4.0;
        const qreal x = on ? track.right() - d - 2.0 : track.left() + 2.0;
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::textPrimary());
        p.drawEllipse(QRectF(x, track.top() + 2.0, d, d));
    }

    void focusInEvent(QFocusEvent *e) override
    {
        m_focus = (e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason
                   || e->reason() == Qt::ShortcutFocusReason);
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

// ---------------------------------------------------------------------------
// Colour wheel (HSV wheel, V=1; click / drag to pick)
// ---------------------------------------------------------------------------
class ColorWheel : public QWidget
{
public:
    explicit ColorWheel(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(138, 138);
        setCursor(Qt::CrossCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QCoreApplication::translate("LightingPage", "Colour wheel"));
    }

    std::function<void(const QColor &)> onPick;

    void setColor(const QColor &c)
    {
        m_color = c;
        update();
    }

    QSize sizeHint() const override { return size(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        const QPointF c = r.center();
        const qreal rad = qMin(r.width(), r.height()) * 0.5 - 1.0;

        // Hue ring: conical gradient starts at 3 o'clock and goes CCW.
        QConicalGradient hue(c, 0.0);
        hue.setColorAt(0.0, QColor::fromHsv(0, 255, 255));
        hue.setColorAt(1.0 / 6.0, QColor::fromHsv(60, 255, 255));
        hue.setColorAt(2.0 / 6.0, QColor::fromHsv(120, 255, 255));
        hue.setColorAt(3.0 / 6.0, QColor::fromHsv(180, 255, 255));
        hue.setColorAt(4.0 / 6.0, QColor::fromHsv(240, 255, 255));
        hue.setColorAt(5.0 / 6.0, QColor::fromHsv(300, 255, 255));
        hue.setColorAt(1.0, QColor::fromHsv(360, 255, 255));
        p.setPen(Qt::NoPen);
        p.setBrush(hue);
        p.drawEllipse(c, rad, rad);

        // Saturation: white at the centre, transparent at the rim.
        QRadialGradient sat(c, rad);
        sat.setColorAt(0.0, QColor(255, 255, 255, 255));
        sat.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.setBrush(sat);
        p.drawEllipse(c, rad, rad);

        QColor ring = Theme::border();
        ring.setAlpha(200);
        p.setPen(QPen(isEnabled() ? ring : withAlpha(ring, 90), 1));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, rad, rad);

        if (!isEnabled()) {
            p.setBrush(withAlpha(Theme::surface(), 150));
            p.setPen(Qt::NoPen);
            p.drawEllipse(c, rad, rad);
        }

        // Marker from the current colour.
        const int h = m_color.hsvHue();
        const qreal s = m_color.hsvSaturationF() * (m_color.valueF() < 0.02 ? 0.0 : 1.0);
        const qreal a = (h < 0 ? 0.0 : h) * M_PI / 180.0;
        const QPointF m = c + QPointF(std::cos(a), -std::sin(a)) * (rad * s);
        p.setPen(QPen(QColor(0, 0, 0, 170), 3.0));
        p.setBrush(QColor(255, 255, 255));
        p.drawEllipse(m, 5.5, 5.5);
        p.setPen(QPen(QColor(255, 255, 255, 230), 1.0));
        p.setBrush(m_color);
        p.drawEllipse(m, 3.6, 3.6);

        if (hasFocus() && m_focus) {
            p.setPen(QPen(Theme::accent(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, rad + 0.5, rad + 0.5);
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
        const qreal rad = qMin(width(), height()) * 0.5 - 1.0;
        const qreal dx = pos.x() - c.x();
        const qreal dy = pos.y() - c.y();
        qreal dist = std::hypot(dx, dy);
        const qreal s = qBound(0.0, dist / rad, 1.0);
        qreal ang = std::atan2(-dy, dx) * 180.0 / M_PI;
        if (ang < 0.0)
            ang += 360.0;
        const QColor c2 = QColor::fromHsvF(ang / 360.0, s, 1.0);
        m_color = c2;
        update();
        if (onPick)
            onPick(c2);
    }

    QColor m_color = QColor(255, 0, 0);
    bool m_focus = false;
};

// ---------------------------------------------------------------------------
// Laptop deck schematic: keyboard split into Zone A/B/C + Logo + Trunk
// ---------------------------------------------------------------------------
class DeckSchematic : public QWidget
{
public:
    explicit DeckSchematic(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(252);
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
        const QRectF deck = QRectF(rect()).adjusted(6.0, 6.0, -6.0, -6.0);
        const bool en = isEnabled();

        QColor deckFill = Theme::surfaceElevated();
        QColor deckBorder = Theme::border();
        if (!en) {
            deckFill = withAlpha(deckFill, 140);
            deckBorder = withAlpha(deckBorder, 120);
        }
        p.setPen(QPen(deckBorder, 1.0));
        p.setBrush(deckFill);
        p.drawRoundedRect(deck, 14.0, 14.0);

        // Keyboard area.
        const QRectF kb(deck.left() + 18.0, deck.top() + 34.0, deck.width() - 36.0,
                        deck.height() - 112.0);
        const int rows = 5;
        const int cols = 14;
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
                QColor fill = Theme::surface();
                QColor border = Theme::border();
                if (!en) {
                    fill = withAlpha(Theme::surface(), 120);
                    border = withAlpha(Theme::border(), 100);
                } else if (m_on && active) {
                    fill = withAlpha(accents[zi], m_selectAll ? 150 : 195);
                    border = accents[zi].lighter(135);
                } else if (m_on) {
                    fill = withAlpha(accents[zi], 28);
                    border = withAlpha(accents[zi], 80);
                }
                const QRectF key(kb.left() + col * (kw + gap), kb.top() + row * (kh + gap), kw, kh);
                p.setPen(QPen(border, 1.0));
                p.setBrush(fill);
                p.drawRoundedRect(key, 2.6, 2.6);
            }
        }

        // Zone letters at the top edge of the keyboard.
        QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        mono.setPointSize(8);
        mono.setBold(true);
        p.setFont(mono);
        const qreal zoneCols[3] = {2.4, 7.0, 11.6};
        const char *labels[3] = {"A", "B", "C"};
        for (int i = 0; i < 3; ++i) {
            const bool active = m_selectAll || m_zone == zs[i];
            QColor c = en && m_on && active ? accents[i].lighter(150) : Theme::textMuted();
            p.setPen(c);
            const qreal x = kb.left() + zoneCols[i] * (kw + gap);
            p.drawText(QRectF(x - 10.0, deck.top() + 8.0, 20.0, 18.0), Qt::AlignCenter,
                       QString::fromLatin1(labels[i]));
        }

        // Logo mark (top-right of the deck).
        const QPointF logoC(deck.right() - 26.0, deck.top() + 18.0);
        const bool logoOn = en && m_on && (m_selectAll || m_zone == Lighting::Zone::Logo);
        p.setPen(QPen(logoOn ? zoneAccent(Lighting::Zone::Logo)
                             : withAlpha(zoneAccent(Lighting::Zone::Logo), en ? 120 : 60), 1.4));
        p.setBrush(logoOn ? withAlpha(zoneAccent(Lighting::Zone::Logo), 200)
                          : withAlpha(zoneAccent(Lighting::Zone::Logo), 35));
        p.drawEllipse(logoC, 8.5, 8.5);
        // (the Logo value is already in the zone chips; no extra label here to
        // avoid colliding with the Zone C letter at the top-right)

        // Trunk light bar along the front edge.
        const QRectF trunk(deck.center().x() - deck.width() * 0.28, kb.bottom() + 20.0,
                           deck.width() * 0.56, 9.0);
        const bool trunkOn = en && m_on && (m_selectAll || m_zone == Lighting::Zone::Trunk);
        p.setPen(Qt::NoPen);
        p.setBrush(trunkOn ? withAlpha(zoneAccent(Lighting::Zone::Trunk), 220)
                           : withAlpha(zoneAccent(Lighting::Zone::Trunk), en ? 70 : 35));
        p.drawRoundedRect(trunk, 4.5, 4.5);
        p.setPen(Theme::textMuted());
        p.setFont(Theme::font(8, QFont::DemiBold));
        p.drawText(QRectF(deck.left() + 18.0, kb.bottom() + 14.0, trunk.left() - deck.left() - 18.0, 22.0),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QCoreApplication::translate("LightingPage", "Trunk"));
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (!isEnabled() || e->button() != Qt::LeftButton)
            return;
        const QRectF deck = QRectF(rect()).adjusted(6.0, 6.0, -6.0, -6.0);
        const QRectF kb(deck.left() + 18.0, deck.top() + 34.0, deck.width() - 36.0,
                        deck.height() - 112.0);
        const QRectF trunk(deck.center().x() - deck.width() * 0.28, kb.bottom() + 16.0,
                           deck.width() * 0.56, 18.0);
        const QPointF logoC(deck.right() - 26.0, deck.top() + 18.0);
        const QPointF pos = e->position();

        Lighting::Zone picked = m_zone;
        if (std::hypot(pos.x() - logoC.x(), pos.y() - logoC.y()) <= 14.0) {
            picked = Lighting::Zone::Logo;
        } else if (trunk.contains(pos)) {
            picked = Lighting::Zone::Trunk;
        } else if (kb.contains(pos)) {
            const int col = int((pos.x() - kb.left()) / (kb.width() / 14.0));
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

// ---------------------------------------------------------------------------
// 3-level brightness bar (vendor: 5% / 50% / 100%)
// ---------------------------------------------------------------------------
class BrightnessBar : public QWidget
{
public:
    explicit BrightnessBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(64);
        setMinimumWidth(150);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QCoreApplication::translate("LightingPage", "Brightness level"));
    }

    std::function<void(int)> onPick;

    void setLevel(int level)
    {
        m_level = qBound(0, level, 2);
        update();
    }
    int level() const { return m_level; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool en = isEnabled();

        p.setPen(en ? Theme::textSecondary() : Theme::textMuted());
        p.setFont(Theme::font(9, QFont::DemiBold));
        p.drawText(QRectF(0.0, 0.0, width() * 0.6, 20.0), Qt::AlignLeft | Qt::AlignVCenter,
                   QCoreApplication::translate("LightingPage", "Brightness"));

        static const int pct[3] = {5, 50, 100};
        p.setPen(en ? Theme::textPrimary() : Theme::textMuted());
        p.setFont(Theme::font(14, QFont::DemiBold));
        p.drawText(QRectF(width() * 0.4, 0.0, width() * 0.6, 22.0), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1%").arg(pct[m_level]));

        const qreal left = 12.0;
        const qreal right = width() - 12.0;
        const qreal y = 38.0;
        const qreal xs[3] = {left, (left + right) / 2.0, right};

        QColor track = en ? Theme::border() : withAlpha(Theme::border(), 110);
        p.setPen(QPen(track, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(left, y), QPointF(right, y));

        const QColor fill = en ? Theme::accent() : withAlpha(Theme::accent(), 110);
        p.setPen(QPen(fill, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(left, y), QPointF(xs[m_level], y));

        for (int i = 0; i < 3; ++i) {
            const bool sel = i == m_level;
            p.setPen(Qt::NoPen);
            p.setBrush(sel ? fill : (en ? Theme::surface() : Theme::surface()));
            if (!sel && en) {
                p.setPen(QPen(track, 1.5));
                p.drawEllipse(QPointF(xs[i], y), 6.0, 6.0);
                p.setPen(Qt::NoPen);
            }
            p.setBrush(sel ? fill : track);
            p.drawEllipse(QPointF(xs[i], y), sel ? 7.5 : 5.0, sel ? 7.5 : 5.0);
        }

        QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        mono.setPointSize(7);
        p.setFont(mono);
        p.setPen(en ? Theme::textMuted() : withAlpha(Theme::textMuted(), 140));
        for (int i = 0; i < 3; ++i) {
            const Qt::Alignment al = i == 0 ? Qt::AlignLeft : (i == 1 ? Qt::AlignHCenter : Qt::AlignRight);
            p.drawText(QRectF(xs[i] - (i == 0 ? 0.0 : (i == 1 ? 32.0 : 64.0)), y + 11.0, 64.0, 14.0),
                       al | Qt::AlignVCenter, QStringLiteral("%1%").arg(pct[i]));
        }

        if (hasFocus() && m_focus) {
            p.setPen(QPen(Theme::accent(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 5.0, 5.0);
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
        const qreal left = 12.0;
        const qreal right = width() - 12.0;
        const qreal t = qBound(0.0, (x - left) / (right - left), 1.0);
        const int level = t < 0.25 ? 0 : (t < 0.75 ? 1 : 2);
        if (level != m_level) {
            m_level = level;
            update();
        }
        if (onPick)
            onPick(m_level);
    }

    int m_level = 1;
    bool m_focus = false;
};

void LightingPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    applyResponsive();
}

void LightingPage::applyResponsive()
{
    // At the minimum window size (1000 px, 240 px sidebar) the two columns get
    // about 700 px: switch to compact tiles/chips so nothing is clipped.
    const bool compact = width() < 840;
    if (compact == m_compact)
        return;
    m_compact = compact;

    const QSize effSize = compact ? QSize(62, 70) : QSize(78, 74);
    for (LedTile *t : m_effectTiles)
        t->setFixedSize(effSize);
    const QSize profSize = compact ? QSize(78, 64) : QSize(94, 66);
    for (LedTile *t : m_profileTiles)
        t->setFixedSize(profSize);

    // Zone chips: "Zone A" normally, just "A" when space is tight.
    for (LedChip *chip : m_zoneChips) {
        static const char *shortNames[] = {"A", "B", "C", "Logo", "Trunk"};
        const int idx = m_zoneChips.indexOf(chip);
        const QString full = zoneLabel(chip->zone());
        if (compact && idx >= 0 && idx < 5)
            chip->setText(QString::fromLatin1(shortNames[idx]));
        else
            chip->setText(full);
        chip->setAccessibleName(full);
        chip->updateGeometry();
    }
}

// ===========================================================================
// LightingPage
// ===========================================================================

LightingPage::LightingPage(QWidget *parent)
    : QWidget(parent)
{
    m_cmd.zone = Lighting::Zone::ZoneA;
    m_lastZone = Lighting::Zone::ZoneA;

    // Restore the last command THIS app applied (saved locally). The firmware
    // does not report LED state, so this is a convenience memory, clearly
    // labelled as such — never presented as a hardware reading.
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

    auto *root = PageUtils::makeCenteredColumn(this, 980);

    root->addWidget(PageUtils::pageHeader(
        tr("CONTROL"), tr("Lighting"),
        tr("LED control: pick a zone, an effect, a colour and a brightness level.")));

    m_gate = new QLabel;
    m_gate->setWordWrap(true);
    m_gate->setFont(Theme::font(10, QFont::Medium));
    root->addWidget(m_gate);

    m_stack = new QStackedWidget;

    m_content = new QWidget;
    auto *cols = new QHBoxLayout(m_content);
    cols->setContentsMargins(0, 0, 0, 0);
    cols->setSpacing(Theme::Space::L);

    // ------------------------------------------------------------------ left
    {
        auto *panel = new SurfacePanel;
        auto *lv = new QVBoxLayout(panel);
        lv->setContentsMargins(Theme::Space::L, Theme::Space::L, Theme::Space::L, Theme::Space::L);
        lv->setSpacing(Theme::Space::S);

        m_zoneRow = new QWidget;
        auto *zr = new QHBoxLayout(m_zoneRow);
        zr->setContentsMargins(0, 0, 0, 0);
        zr->setSpacing(6);

        const Lighting::Zone zones[] = {Lighting::Zone::ZoneA, Lighting::Zone::ZoneB,
                                        Lighting::Zone::ZoneC, Lighting::Zone::Logo,
                                        Lighting::Zone::Trunk};
        for (Lighting::Zone z : zones) {
            auto *chip = new LedChip(z, m_zoneRow);
            chip->setText(zoneLabel(z));
            chip->setChecked(z == m_cmd.zone);
            zr->addWidget(chip);
            m_zoneChips.append(chip);
            connect(chip, &QAbstractButton::clicked, this, [this, z]() { selectZone(z); });
        }
        zr->addStretch(1);
        lv->addWidget(m_zoneRow);

        m_deck = new DeckSchematic;
        m_deck->onZoneClicked = [this](Lighting::Zone z) {
            if (!m_selectAll && m_connected && m_gateState > 0)
                selectZone(z);
        };
        lv->addWidget(m_deck);

        m_zoneCaption = new QLabel;
        m_zoneCaption->setWordWrap(true);
        m_zoneCaption->setFont(Theme::font(9, QFont::Normal));
        PageUtils::colorLabel(m_zoneCaption, Theme::textMuted());
        lv->addWidget(m_zoneCaption);

        m_hwBacklight = new QLabel;
        m_hwBacklight->setWordWrap(true);
        m_hwBacklight->setFont(Theme::font(9, QFont::Medium));
        PageUtils::colorLabel(m_hwBacklight, Theme::textSecondary());
        lv->addWidget(m_hwBacklight);

        m_gateHint = new QLabel;
        m_gateHint->setWordWrap(true);
        m_gateHint->setTextFormat(Qt::PlainText);
        QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        mono.setPointSize(8);
        m_gateHint->setFont(mono);
        PageUtils::colorLabel(m_gateHint, Theme::textMuted());
        lv->addWidget(m_gateHint);

        lv->addStretch(1);
        cols->addWidget(panel, 10);
    }

    // ----------------------------------------------------------------- right
    {
        auto *panel = new SurfacePanel;
        auto *rv = new QVBoxLayout(panel);
        rv->setContentsMargins(Theme::Space::L, Theme::Space::L, Theme::Space::L, Theme::Space::L);
        rv->setSpacing(Theme::Space::S);

        // Top row: Select all + LED on/off switches.
        auto *top = new QHBoxLayout;
        top->setContentsMargins(0, 0, 0, 0);
        top->setSpacing(Theme::Space::S);
        m_selectAllSwitch = new LedSwitch;
        m_selectAllSwitch->setChecked(m_selectAll);
        m_selectAllSwitch->setAccessibleName(tr("Select all zones"));
        auto *selLbl = new QLabel(tr("Select all"));
        selLbl->setFont(Theme::font(9, QFont::Medium));
        PageUtils::colorLabel(selLbl, Theme::textSecondary());
        top->addWidget(m_selectAllSwitch);
        top->addWidget(selLbl);
        top->addStretch(1);
        m_onOff = new LedSwitch;
        m_onOff->setChecked(m_ledOn);
        m_onOff->setAccessibleName(tr("LED on/off"));
        auto *onLbl = new QLabel(tr("LED on/off"));
        onLbl->setFont(Theme::font(9, QFont::Medium));
        PageUtils::colorLabel(onLbl, Theme::textSecondary());
        top->addWidget(onLbl);
        top->addWidget(m_onOff);
        rv->addLayout(top);

        // Effect tiles.
        m_effectRow = new QWidget;
        auto *er = new QHBoxLayout(m_effectRow);
        er->setContentsMargins(0, 0, 0, 0);
        er->setSpacing(7);
        struct EffDef {
            Lighting::Effect e;
            LedTile::Glyph g;
            QString label;
        };
        const EffDef effs[] = {
            {Lighting::Effect::Static, LedTile::Glyph::Static, tr("Static")},
            {Lighting::Effect::Breathing, LedTile::Glyph::Breathing, tr("Breathing")},
            {Lighting::Effect::ColorfulCycle, LedTile::Glyph::Cycle, tr("Colorful cycle")},
            {Lighting::Effect::Ambilight, LedTile::Glyph::Ambilight, tr("Ambilight")},
            {Lighting::Effect::Off, LedTile::Glyph::Off, tr("Off")},
        };
        const QColor tileAccent = QColor(0x5B, 0x95, 0xFF);
        for (const EffDef &d : effs) {
            auto *t = new LedTile(d.g, d.label, tileAccent, QSize(78, 74), m_effectRow);
            er->addWidget(t);
            m_effectTiles.append(t);
            connect(t, &QAbstractButton::clicked, this, [this, e = d.e]() { setEffect(e); });
        }
        er->addStretch(1);
        rv->addWidget(sectionCaption(tr("EFFECT")));
        rv->addWidget(m_effectRow);

        // Colour wheel + swatch / values.
        m_colorArea = new QWidget;
        auto *ca = new QHBoxLayout(m_colorArea);
        ca->setContentsMargins(0, 0, 0, 0);
        ca->setSpacing(Theme::Space::M);

        m_wheel = new ColorWheel;
        m_wheel->onPick = [this](const QColor &c) { setColor(c); };
        ca->addWidget(m_wheel, 0, Qt::AlignLeft | Qt::AlignVCenter);

        auto *info = new QVBoxLayout;
        info->setContentsMargins(0, 0, 0, 0);
        info->setSpacing(4);
        info->addStretch(1);
        m_swatch = new QLabel;
        m_swatch->setFixedSize(46, 46);
        m_swatch->setAccessibleName(tr("Command preview colour"));
        info->addWidget(m_swatch, 0, Qt::AlignLeft);
        m_hex = new QLabel;
        QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        monoFont.setPointSize(10);
        m_hex->setFont(monoFont);
        PageUtils::colorLabel(m_hex, Theme::textPrimary());
        info->addWidget(m_hex);
        m_rgbText = new QLabel;
        m_rgbText->setFont(Theme::font(9, QFont::Normal));
        PageUtils::colorLabel(m_rgbText, Theme::textSecondary());
        info->addWidget(m_rgbText);
        info->addStretch(1);
        ca->addLayout(info);
        ca->addStretch(1);
        rv->addWidget(sectionCaption(tr("COLOUR")));
        rv->addWidget(m_colorArea);

        // Brightness.
        m_brightness = new BrightnessBar;
        m_brightness->onPick = [this](int lvl) { setBrightnessLevel(lvl); };
        rv->addWidget(m_brightness);

        // Profile tiles (presets — they only fill the controls, nothing is sent).
        m_profileRow = new QWidget;
        auto *pr = new QHBoxLayout(m_profileRow);
        pr->setContentsMargins(0, 0, 0, 0);
        pr->setSpacing(7);
        struct ProfDef {
            LedTile::Glyph g;
            QString label;
        };
        const ProfDef profs[] = {
            {LedTile::Glyph::Office, tr("Office")},
            {LedTile::Glyph::Gaming, tr("Gaming")},
            {LedTile::Glyph::Performance, tr("Performance")},
            {LedTile::Glyph::Custom, tr("Custom")},
        };
        for (int i = 0; i < 4; ++i) {
            auto *t = new LedTile(profs[i].g, profs[i].label,
                                  QColor(0x3E, 0xCF, 0xE0), QSize(94, 66), m_profileRow);
            t->setToolTip(tr("Profile preset — fills the controls above; nothing is sent until you press Apply."));
            pr->addWidget(t);
            m_profileTiles.append(t);
            connect(t, &QAbstractButton::clicked, this, [this, i]() { setProfile(i); });
        }
        pr->addStretch(1);
        rv->addWidget(sectionCaption(tr("PROFILE")));
        rv->addWidget(m_profileRow);

        // Apply + status.
        auto *applyRow = new QHBoxLayout;
        applyRow->setContentsMargins(0, 0, 0, 0);
        applyRow->setSpacing(Theme::Space::M);
        m_apply = new ActionButton(tr("Apply"));
        m_apply->setMinimumHeight(36);
        applyRow->addWidget(m_apply);
        m_status = new QLabel;
        m_status->setWordWrap(true);
        m_status->setFont(Theme::font(10, QFont::Medium));
        m_status->hide();
        applyRow->addWidget(m_status, 1);
        rv->addLayout(applyRow);

        m_lastApplied = new QLabel;
        m_lastApplied->setWordWrap(true);
        m_lastApplied->setFont(Theme::font(9, QFont::Normal));
        PageUtils::colorLabel(m_lastApplied, Theme::textMuted());
        m_lastApplied->setTextInteractionFlags(Qt::TextSelectableByMouse);
        rv->addWidget(m_lastApplied);

        cols->addWidget(panel, 12);
    }

    cols->setAlignment(Qt::AlignTop);
    auto *contentWrap = new QWidget;
    auto *wrapLay = new QVBoxLayout(contentWrap);
    wrapLay->setContentsMargins(0, 0, 0, 0);
    wrapLay->setSpacing(Theme::Space::S);
    wrapLay->addWidget(m_content);
    m_note = new QLabel(tr(
        "The preview shows the command, not the LED's current state (this protocol has no verified "
        "read-back). A refused or failed command is reported and nothing is retried automatically. "
        "To return to the previous lighting, choose Off and Apply, or restore it from Windows."));
    m_note->setWordWrap(true);
    m_note->setFont(Theme::font(9, QFont::Normal));
    PageUtils::colorLabel(m_note, Theme::textMuted());
    wrapLay->addWidget(m_note);

    m_empty = new EmptyState;
    m_empty->setMessage(
        tr("Lighting unavailable"),
        tr("The EXCALIBUR hardware interface is not currently available. Lighting "
           "appears once the excalibur_wmi driver is loaded."));

    m_stack->addWidget(contentWrap);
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
    connect(m_selectAllSwitch, &QAbstractButton::toggled, this, [this](bool on) { setSelectAll(on); });
    connect(m_onOff, &QAbstractButton::toggled, this, [this](bool on) { setOn(on); });

    buildPresets();
    applyResponsive();
    syncPreview();
    updateGateUi();
}

void LightingPage::buildPresets()
{
    // Presets are pure command-builder helpers; kept in code so they are easy
    // to audit against the vendor defaults (see docs/vendor-protocol-audit.md).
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
    // Exclusive checked state on the chips.
    for (LedChip *chip : m_zoneChips)
        chip->setChecked(!m_selectAll && chip->zone() == m_lastZone);
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setEffect(Lighting::Effect effect)
{
    m_cmd.effect = effect;
    if (effect == Lighting::Effect::Off) {
        // Vendor off frame keeps RGB unchanged and sets brightness to 0.
        m_cmd.brightness = 0;
    } else if (m_cmd.brightness == 0) {
        m_cmd.brightness = 1;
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
    updateGateUi();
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
    for (LedChip *chip : m_zoneChips) {
        chip->setEnabled(on ? false : (m_connected && m_gateState > 0));
        chip->setChecked(!on && chip->zone() == m_lastZone);
    }
    m_profile = matchingProfile();
    syncPreview();
}

void LightingPage::setProfile(int profile)
{
    if (profile < 0 || profile > 3)
        return;
    if (profile == 3) {
        // Custom: keep the current command as-is.
        m_profile = 3;
        syncPreview();
        return;
    }
    Lighting::Command preset;
    if (profile == 0) { // Office (vendor Audio/PowerSaving default)
        preset.effect = Lighting::Effect::Static;
        preset.brightness = 0;
        preset.red = 0;
        preset.green = 255;
        preset.blue = 255;
    } else if (profile == 1) { // Gaming
        preset.effect = Lighting::Effect::ColorfulCycle;
        preset.brightness = 1;
        preset.red = 0xFF;
        preset.green = 0x00;
        preset.blue = 0x80;
    } else { // Performance (vendor HighPerformance)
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
    if (m_onOff) {
        const QSignalBlocker block(m_onOff);
        m_onOff->setChecked(true);
    }
    m_profile = profile;
    updateGateUi();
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

void LightingPage::syncPreview()
{
    const Lighting::Command c = currentCommand();
    const QColor col(c.red, c.green, c.blue);

    // Chips / caption / deck.
    for (LedChip *chip : m_zoneChips)
        chip->setChecked(!m_selectAll && chip->zone() == m_lastZone);
    m_zoneCaption->setText(
        m_selectAll ? tr("Active zone: all zones (%1)").arg(c.zone == Lighting::Zone::All ? QStringLiteral("0") : QString())
                    : tr("Active zone: %1").arg(zoneLabel(m_lastZone)));
    m_deck->setState(m_lastZone, m_selectAll, m_ledOn);

    // Effect tiles (exclusive, only valid when the LED is on).
    const Lighting::Effect effs[] = {Lighting::Effect::Static, Lighting::Effect::Breathing,
                                     Lighting::Effect::ColorfulCycle, Lighting::Effect::Ambilight,
                                     Lighting::Effect::Off};
    for (int i = 0; i < m_effectTiles.size() && i < 5; ++i) {
        const QSignalBlocker block(m_effectTiles[i]);
        m_effectTiles[i]->setChecked(effs[i] == c.effect);
    }
    m_effectTiles[4]->setEnabled(m_effectRow->isEnabled() && m_connected && m_gateState > 0);

    // Wheel / swatch / values.
    m_wheel->setColor(col);
    m_swatch->setStyleSheet(QStringLiteral("background:%1; border:1px solid %2; border-radius:5px;")
                                .arg(col.name(), Theme::border().name()));
    m_hex->setText(col.name().toUpper());
    m_rgbText->setText(tr("R %1 · G %2 · B %3").arg(c.red).arg(c.green).arg(c.blue));

    // Brightness.
    m_brightness->setLevel(c.brightness);

    // Profile tiles.
    for (int i = 0; i < m_profileTiles.size(); ++i) {
        const QSignalBlocker block(m_profileTiles[i]);
        m_profileTiles[i]->setChecked(i == m_profile);
    }

    updateLastApplied();
}

void LightingPage::updateLastApplied()
{
    const QString saved = UserSettings::instance().lightingLastCommand();
    Lighting::Command c;
    if (saved.isEmpty() || !Lighting::fromSysfsLine(saved, &c)) {
        m_lastApplied->setText(tr("Last applied: nothing yet (saved locally only)."));
        m_lastApplied->setToolTip(QString());
        return;
    }
    m_lastApplied->setText(
        tr("Last applied: %1 · %2 · %3 · RGB %4 %5 %6 (saved locally; the firmware does not report LED state).")
            .arg(zoneLabel(c.zone), Lighting::effectToken(c.effect),
                 brightnessLabel(c.brightness))
            .arg(c.red)
            .arg(c.green)
            .arg(c.blue));
}

QString LightingPage::brightnessLabel(int level)
{
    static const int pct[3] = {5, 50, 100};
    const int l = qBound(0, level, 2);
    return tr("%1%").arg(pct[l]);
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
            : tr("Lighting control: enabled, but this account has no write access. "
                 "Install driver/70-excalibur-wmi.rules or run as root."));
        PageUtils::colorLabel(m_gate, m_writable ? Theme::success() : Theme::warning());
    } else {
        m_gate->setText(tr("Lighting control: read-only — writes are disabled by the driver."));
        PageUtils::colorLabel(m_gate, Theme::textSecondary());
    }

    m_gateHint->setVisible(!armed);
    m_gateHint->setText(QStringLiteral(
        "echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write"));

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
    m_onOff->setEnabled(enabled);
    m_selectAllSwitch->setEnabled(enabled);
    m_apply->setEnabled(enabled);
    m_deck->setEnabled(enabled);
    for (LedChip *chip : m_zoneChips) {
        chip->setEnabled(enabled && !m_selectAll);
    }
    for (LedTile *t : m_effectTiles)
        t->setEnabled(editing);
    for (LedTile *t : m_profileTiles)
        t->setEnabled(editing);
}

void LightingPage::setTelemetry(const TelemetrySnapshot &s, const QVector<HistorySample> &)
{
    m_connected = s.status != AppState::Status::Disconnected;
    m_stack->setCurrentWidget(m_connected ? m_content : m_empty);
    m_gateState = s.rgbGate;
    m_kbdBacklightValid = s.kbdBacklightValid;
    m_kbdBacklight = s.kbdBacklight;
    m_writable = s.rgbWritable;

    if (m_kbdBacklightValid) {
        m_hwBacklight->setText(
            tr("Firmware keyboard backlight (Fn+Space): %1").arg(brightnessLabel(m_kbdBacklight)));
    } else {
        m_hwBacklight->setText(tr("Firmware keyboard backlight (Fn+Space): —"));
    }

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
