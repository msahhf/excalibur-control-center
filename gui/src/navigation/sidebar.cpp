#include "sidebar.h"

#include "app/version.h"
#include "theme/theme.h"

#if QT_CONFIG(accessibility)
#include <QAccessible>
#include <QAccessibleWidget>
#endif

#include <QEnterEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>

namespace {

QColor mixColor(const QColor &a, const QColor &b, qreal t)
{
    return QColor(qRound(a.red() + (b.red() - a.red()) * t),
                  qRound(a.green() + (b.green() - a.green()) * t),
                  qRound(a.blue() + (b.blue() - a.blue()) * t),
                  qRound(a.alpha() + (b.alpha() - a.alpha()) * t));
}

// One navigation entry: icon + label, painted (no stylesheet) so it stays
// consistent across palettes. Active state = filled pill + accent marker.
class NavButton : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal hoverProgress READ hoverProgress WRITE setHoverProgress)

public:
    NavButton(const QString &label, Sidebar::Icon icon, int index, QWidget *parent)
        : QWidget(parent), m_label(label), m_icon(icon), m_index(index)
    {
        setFixedHeight(44);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setFocusPolicy(Qt::StrongFocus);
        setFont(Theme::font(11, QFont::Medium));
        setToolTip(label);
        // The widget is painted by hand, so Qt cannot derive a name or a role
        // from a child label: assistive tech only sees what we tell it here
        // (role + checked state come from NavButtonAccessible below).
        setAccessibleName(label);
        setAccessibleDescription(tr(
            "Navigation entry. Press Enter or Space to open the page, "
            "use the arrow keys to move between entries."));
        m_hoverAnim = new QPropertyAnimation(this, "hoverProgress", this);
        m_hoverAnim->setDuration(120);
        m_hoverAnim->setEasingCurve(QEasingCurve::OutCubic);
    }

    int navIndex() const { return m_index; }
    bool isActive() const { return m_active; }
    // Activation entry point for assistive technology (the "press" action),
    // mirroring a mouse click / Enter key.
    void press()
    {
        setFocus(Qt::OtherFocusReason);
        emit clicked(m_index);
    }
    qreal hoverProgress() const { return m_hover; }
    void setHoverProgress(qreal v)
    {
        m_hover = v;
        update();
    }
    void setActive(bool active)
    {
        if (m_active == active)
            return;
        m_active = active;
        update();
#if QT_CONFIG(accessibility)
        // Tell screen readers that this entry's "checked" (current page)
        // state flipped. changedStates() reports WHICH state changed, not the
        // full state, so only that one bit is set; the guard avoids the
        // notification cost when no AT is listening (recommended by Qt docs).
        if (QAccessible::isActive()) {
            QAccessible::State changed;
            changed.checked = 1;
            QAccessibleStateChangeEvent event(this, changed);
            QAccessible::updateAccessibility(&event);
        }
#endif
    }

signals:
    void clicked(int index);
    void navigate(int delta);

protected:
    void enterEvent(QEnterEvent *) override { animateTo(1.0); }
    void leaveEvent(QEvent *) override { animateTo(0.0); }
    void focusInEvent(QFocusEvent *e) override
    {
        m_focusVisible = (e->reason() == Qt::TabFocusReason
                          || e->reason() == Qt::BacktabFocusReason
                          || e->reason() == Qt::ShortcutFocusReason);
        update();
    }
    void focusOutEvent(QFocusEvent *) override
    {
        m_focusVisible = false;
        update();
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        switch (e->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            emit clicked(m_index);
            e->accept();
            break;
        case Qt::Key_Down:
            emit navigate(1);
            e->accept();
            break;
        case Qt::Key_Up:
            emit navigate(-1);
            e->accept();
            break;
        default:
            QWidget::keyPressEvent(e);
        }
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) {
            setFocus(Qt::MouseFocusReason);
            emit clicked(m_index);
        }
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.5, 1.5, -0.5, -1.5);

        // The active pill is drawn by the Sidebar (so it can slide between
        // items); here we only draw the hover wash for inactive entries.
        if (!m_active && m_hover > 0.0) {
            p.setPen(Qt::NoPen);
            p.setBrush(mixColor(QColor(Theme::surfaceHover().red(), Theme::surfaceHover().green(),
                                       Theme::surfaceHover().blue(), 0),
                                Theme::surfaceHover(), m_hover));
            p.drawRoundedRect(r, Theme::RadiusSmall + 2, Theme::RadiusSmall + 2);
        }

        const QColor baseFg = m_active ? Theme::textPrimary() : Theme::textSecondary();
        const QColor fg = mixColor(baseFg, Theme::textPrimary(), m_active ? 1.0 : m_hover);
        const QColor iconColor = m_active ? Theme::accent() : fg;

        drawIcon(p, QRectF(18.0, (height() - 20.0) / 2.0, 20.0, 20.0), iconColor);

        p.setPen(fg);
        p.setFont(font());
        p.drawText(r.adjusted(50.0, 0.0, -12.0, 0.0), Qt::AlignLeft | Qt::AlignVCenter, m_label);

        // Keyboard focus ring (only when focus came from the keyboard).
        if (m_focusVisible) {
            p.setPen(QPen(Theme::accent(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(1.0, 1.0, -1.0, -1.0),
                              Theme::RadiusSmall + 2, Theme::RadiusSmall + 2);
        }
    }

private:
    void animateTo(qreal target)
    {
        m_hoverAnim->stop();
        m_hoverAnim->setStartValue(m_hover);
        m_hoverAnim->setEndValue(target);
        m_hoverAnim->start();
    }

    void drawIcon(QPainter &p, const QRectF &box, const QColor &c)
    {
        QPen pen(c, 1.6);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        const qreal x = box.left();
        const qreal y = box.top();
        const qreal s = box.width();

        switch (m_icon) {
        case Sidebar::Icon::Dashboard: {
            const qreal g = s * 0.13;
            const qreal t = (s - g) / 2.0;
            p.drawRoundedRect(QRectF(x, y, t, t), 2.5, 2.5);
            p.drawRoundedRect(QRectF(x + t + g, y, t, t), 2.5, 2.5);
            p.drawRoundedRect(QRectF(x, y + t + g, t, t), 2.5, 2.5);
            p.drawRoundedRect(QRectF(x + t + g, y + t + g, t, t), 2.5, 2.5);
            break;
        }
        case Sidebar::Icon::Cooling: {
            const QPointF ctr = box.center();
            const qreal rad = s * 0.44;
            for (int i = 0; i < 3; ++i) {
                const qreal a = static_cast<qreal>(M_PI) * i / 3.0;
                const QPointF d(std::cos(a), std::sin(a));
                p.drawLine(ctr - d * rad, ctr + d * rad);
            }
            const qreal tip = s * 0.15;
            for (int i = 0; i < 6; ++i) {
                const qreal a = static_cast<qreal>(M_PI) * i / 3.0 + static_cast<qreal>(M_PI) / 6.0;
                const QPointF d(std::cos(a), std::sin(a));
                const QPointF base = ctr + d * (rad * 0.6);
                p.drawLine(base, base + QPointF(-d.y(), d.x()) * tip);
            }
            break;
        }
        case Sidebar::Icon::Power: {
            // Power mark: an open ring with a stem through the top.
            const QPointF ctr = box.center();
            const qreal rad = s * 0.34;
            QRectF ring(ctr.x() - rad, ctr.y() - rad * 0.82, rad * 2.0, rad * 2.0);
            p.drawArc(ring, 55 * 16, 250 * 16);
            p.drawLine(QPointF(ctr.x(), y + s * 0.06), QPointF(ctr.x(), ctr.y() + s * 0.06));
            break;
        }
        case Sidebar::Icon::Lighting: {
            // Lighting mark: a small led dot with three rays.
            const QPointF ctr = box.center();
            const qreal rad = s * 0.22;
            p.drawEllipse(ctr, rad, rad);
            for (int i = 0; i < 5; ++i) {
                const qreal a = -static_cast<qreal>(M_PI) * 0.9
                                + static_cast<qreal>(M_PI) * 0.8 * i / 4.0;
                const QPointF d(std::cos(a), std::sin(a));
                p.drawLine(ctr + d * (rad + s * 0.12), ctr + d * (rad + s * 0.26));
            }
            break;
        }
        case Sidebar::Icon::Device: {
            const QRectF body = box.adjusted(s * 0.24, s * 0.24, -s * 0.24, -s * 0.24);
            p.drawRoundedRect(body, 3.0, 3.0);
            for (int i = 0; i < 3; ++i) {
                const qreal f = (i + 1.0) / 4.0;
                const qreal yy = body.top() + body.height() * f;
                const qreal xx = body.left() + body.width() * f;
                p.drawLine(QPointF(x, yy), QPointF(body.left(), yy));
                p.drawLine(QPointF(body.right(), yy), QPointF(x + s, yy));
                p.drawLine(QPointF(xx, y), QPointF(xx, body.top()));
                p.drawLine(QPointF(xx, body.bottom()), QPointF(xx, y + s));
            }
            break;
        }
        case Sidebar::Icon::Diagnostics: {
            // A small "pulse" line — the diagnostics / monitor mark.
            const qreal mid = y + s * 0.5;
            QPainterPath path;
            path.moveTo(x + s * 0.06, mid);
            path.lineTo(x + s * 0.34, mid);
            path.lineTo(x + s * 0.44, mid - s * 0.28);
            path.lineTo(x + s * 0.56, mid + s * 0.30);
            path.lineTo(x + s * 0.66, mid);
            path.lineTo(x + s * 0.94, mid);
            p.drawPath(path);
            break;
        }
        case Sidebar::Icon::About: {
            p.drawEllipse(box.adjusted(s * 0.08, s * 0.08, -s * 0.08, -s * 0.08));
            const QPointF ctr = box.center();
            p.setBrush(c);
            p.setPen(Qt::NoPen);
            p.drawEllipse(ctr - QPointF(0.0, s * 0.22), 1.3, 1.3);
            QPen dot(c, 1.7);
            dot.setCapStyle(Qt::RoundCap);
            p.setPen(dot);
            p.drawLine(ctr + QPointF(0.0, -s * 0.04), ctr + QPointF(0.0, s * 0.24));
            break;
        }
        case Sidebar::Icon::Settings: {
            // Three "slider" rails with knobs — a plain, readable settings mark.
            const qreal ys[3] = { y + s * 0.28, y + s * 0.50, y + s * 0.72 };
            const qreal kx[3] = { x + s * 0.66, x + s * 0.34, x + s * 0.60 };
            for (int i = 0; i < 3; ++i)
                p.drawLine(QPointF(x + s * 0.14, ys[i]), QPointF(x + s * 0.86, ys[i]));
            p.setBrush(c);
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 3; ++i)
                p.drawEllipse(QPointF(kx[i], ys[i]), s * 0.085, s * 0.085);
            break;
        }
        }
    }

    QString m_label;
    Sidebar::Icon m_icon;
    int m_index;
    bool m_active = false;
    qreal m_hover = 0.0;
    bool m_focusVisible = false;
    QPropertyAnimation *m_hoverAnim = nullptr;
};

#if QT_CONFIG(accessibility)
// NavButton is a hand-painted QWidget, not a QPushButton: without an explicit
// interface Qt exposes it as a generic "client" object - no button role, no
// action to trigger it, no indication of which entry is the current page. This
// small interface lives in this file (no new source file, no new dependency)
// and adds exactly those three things. setAccessibleName()/Description() are
// already set in the NavButton constructor and are read by QAccessibleWidget.
class NavButtonAccessible : public QAccessibleWidget
{
public:
    explicit NavButtonAccessible(NavButton *button)
        : QAccessibleWidget(button, QAccessible::Button)
    {
    }

    QAccessible::State state() const override
    {
        QAccessible::State s = QAccessibleWidget::state();
        // "Checked" = this entry is the page currently shown; checkable so
        // ATs treat it as a toggle-like (tab-like) button rather than a
        // plain, stateless button.
        s.checkable = 1;
        s.checked = static_cast<NavButton *>(object())->isActive() ? 1 : 0;
        return s;
    }

    QStringList actionNames() const override
    {
        return QStringList() << QAccessibleActionInterface::pressAction();
    }

    void doAction(const QString &actionName) override
    {
        if (actionName != QAccessibleActionInterface::pressAction())
            return;
        static_cast<NavButton *>(object())->press();
    }
};

QAccessibleInterface *navButtonFactory(const QString &interfaceName, QObject *object)
{
    Q_UNUSED(interfaceName);
    // Only NavButton; every other object falls through to the Qt default.
    if (auto *button = qobject_cast<NavButton *>(object))
        return new NavButtonAccessible(button);
    return nullptr;
}

// The sidebar is rebuilt on every theme switch, so install the factory once
// for the process instead of stacking duplicates.
void installNavButtonFactory()
{
    static const bool installed = [] {
        QAccessible::installFactory(&navButtonFactory);
        return true;
    }();
    Q_UNUSED(installed);
}
#endif // QT_CONFIG(accessibility)

} // namespace

namespace {

// Move keyboard focus to the neighbouring navigation entry.
void focusNeighbor(QWidget *container, NavButton *from, int delta)
{
    auto buttons = container->findChildren<NavButton *>();
    std::sort(buttons.begin(), buttons.end(), [](NavButton *a, NavButton *b) {
        return a->navIndex() < b->navIndex();
    });
    const int pos = buttons.indexOf(from);
    if (pos < 0 || buttons.isEmpty())
        return;
    int next = pos + delta;
    next = qBound(0, next, buttons.size() - 1);
    buttons.at(next)->setFocus(Qt::TabFocusReason);
}

} // namespace

// Small live status row at the bottom of the sidebar: a coloured dot (with a
// text label, so state is never colour-only) and the driver name/state.
class DriverStatusLine : public QWidget
{
public:
    explicit DriverStatusLine(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(24);
        setFont(Theme::font(9, QFont::Medium));
    }

    void setState(bool connected, const QString &text)
    {
        m_connected = connected;
        m_text = text;
        setAccessibleName(text);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal cy = height() / 2.0;
        const QColor dot = m_connected ? Theme::success() : Theme::textMuted();
        p.setPen(Qt::NoPen);
        p.setBrush(dot);
        p.drawEllipse(QPointF(9.0, cy), 4.0, 4.0);
        p.setPen(m_connected ? Theme::textSecondary() : Theme::textMuted());
        p.setFont(font());
        p.drawText(QRectF(20.0, 0.0, width() - 20.0, height()), Qt::AlignLeft | Qt::AlignVCenter,
                   m_text);
    }

private:
    bool m_connected = false;
    QString m_text;
};

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("Sidebar"));
    setFixedWidth(244);

#if QT_CONFIG(accessibility)
    installNavButtonFactory();
#endif

    m_indicatorAnim = new QVariantAnimation(this);
    m_indicatorAnim->setDuration(200);
    m_indicatorAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_indicatorAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_indicator = v.toRectF();
        update();
    });

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 24, 14, 18);
    root->setSpacing(0);

    auto *brand = new QWidget;
    auto *bl = new QVBoxLayout(brand);
    bl->setContentsMargins(10, 0, 10, 0);
    bl->setSpacing(2);

    auto *word = new QLabel(QStringLiteral("EXCALIBUR"));
    word->setFont(Theme::font(15, QFont::Bold, 106));
    auto *sub = new QLabel(QStringLiteral("CONTROL CENTER"));
    sub->setFont(Theme::labelFont(9, QFont::DemiBold, 150));
    for (QLabel *l : {word, sub}) {
        QPalette p = l->palette();
        p.setColor(QPalette::WindowText, l == word ? Theme::textPrimary() : Theme::textMuted());
        l->setPalette(p);
    }
    bl->addWidget(word);
    bl->addWidget(sub);

    root->addWidget(brand);
    root->addSpacing(28);

    m_itemsLayout = new QVBoxLayout;
    m_itemsLayout->setContentsMargins(0, 0, 0, 0);
    m_itemsLayout->setSpacing(6);
    root->addLayout(m_itemsLayout);

    root->addStretch(1);

    m_bottomLayout = new QVBoxLayout;
    m_bottomLayout->setContentsMargins(0, 0, 0, 0);
    m_bottomLayout->setSpacing(6);
    root->addLayout(m_bottomLayout);

    auto *verRow = new QWidget;
    auto *vl = new QVBoxLayout(verRow);
    vl->setContentsMargins(12, 10, 0, 0);
    vl->setSpacing(4);
    auto *status = new DriverStatusLine;
    status->setState(false, tr("Driver not loaded"));
    m_status = status;
    vl->addWidget(status);
    auto *version = new QLabel(QStringLiteral("v%1  ·  G870").arg(QString::fromLatin1(AppVersion::string())));
    version->setFont(Theme::labelFont(8, QFont::DemiBold, 130));
    {
        QPalette p = version->palette();
        p.setColor(QPalette::WindowText, Theme::textMuted());
        version->setPalette(p);
    }
    vl->addWidget(version);
    root->addWidget(verRow);
}

void Sidebar::addSection(const QString &label)
{
    auto *l = new QLabel(label);
    l->setFont(Theme::labelFont(8, QFont::DemiBold, 150));
    {
        QPalette p = l->palette();
        p.setColor(QPalette::WindowText, Theme::textMuted());
        l->setPalette(p);
    }
    l->setContentsMargins(14, 12, 0, 2);
    m_itemsLayout->addWidget(l);
}

void Sidebar::setDriverStatus(bool connected, const QString &text)
{
    if (m_status)
        static_cast<DriverStatusLine *>(m_status)->setState(connected, text);
}

int Sidebar::addItem(const QString &label, Icon icon)
{
    const int index = m_nextIndex++;
    auto *btn = new NavButton(label, icon, index, this);
    connect(btn, &NavButton::clicked, this, &Sidebar::pageSelected);
    connect(btn, &NavButton::navigate, this, [this, btn](int delta) { focusNeighbor(this, btn, delta); });
    m_itemsLayout->addWidget(btn);
    return index;
}

void Sidebar::addBottomItem(const QString &label, Icon icon)
{
    const int index = m_nextIndex++;
    auto *btn = new NavButton(label, icon, index, this);
    connect(btn, &NavButton::clicked, this, &Sidebar::pageSelected);
    connect(btn, &NavButton::navigate, this, [this, btn](int delta) { focusNeighbor(this, btn, delta); });
    m_bottomLayout->addWidget(btn);
}

void Sidebar::setCurrentIndex(int index)
{
    m_current = index;
    const auto apply = [&](QVBoxLayout *l) {
        for (int i = 0; i < l->count(); ++i) {
            if (auto *b = qobject_cast<NavButton *>(l->itemAt(i)->widget()))
                b->setActive(b->navIndex() == index);
        }
    };
    apply(m_itemsLayout);
    apply(m_bottomLayout);
    syncIndicator(true);
}

QRectF Sidebar::activeItemRect() const
{
    const auto find = [&](QVBoxLayout *l) -> QRectF {
        for (int i = 0; i < l->count(); ++i) {
            if (auto *b = qobject_cast<NavButton *>(l->itemAt(i)->widget())) {
                if (b->navIndex() == m_current)
                    return QRectF(b->geometry()).adjusted(0.5, 1.5, -0.5, -1.5);
            }
        }
        return QRectF();
    };
    QRectF r = find(m_itemsLayout);
    if (r.isNull())
        r = find(m_bottomLayout);
    return r;
}

void Sidebar::syncIndicator(bool animate)
{
    const QRectF target = activeItemRect();
    if (target.isNull())
        return;
    if (!m_indicatorReady || !animate) {
        m_indicatorAnim->stop();
        m_indicator = target;
        m_indicatorReady = true;
        update();
        return;
    }
    if (m_indicator == target)
        return;
    m_indicatorAnim->stop();
    m_indicatorAnim->setStartValue(m_indicator);
    m_indicatorAnim->setEndValue(target);
    m_indicatorAnim->start();
}

void Sidebar::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    syncIndicator(false); // keep the pill on the active item when geometry changes
}

void Sidebar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), Theme::sidebar());

    // First paint before any layout pass: resolve the active rect directly.
    if (!m_indicatorReady) {
        m_indicator = activeItemRect();
        m_indicatorReady = !m_indicator.isNull();
    }

    if (m_indicatorReady && !m_indicator.isNull()) {
        const QRectF r = m_indicator;
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::surfaceElevated());
        p.drawRoundedRect(r, Theme::RadiusSmall + 2, Theme::RadiusSmall + 2);
        p.setBrush(Theme::accent());
        p.drawRoundedRect(QRectF(0.0, r.center().y() - 9.0, 3.0, 18.0), 1.5, 1.5);
    }
}

#include "sidebar.moc"
