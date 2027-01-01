#include "pcmodepage.h"

#include "components/emptystate.h"
#include "components/surfacepanel.h"
#include "pageutils.h"
#include "theme/theme.h"

#include <QAbstractButton>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <cmath>
#include <functional>

namespace {

QString modeName(ExcPowerMode m)
{
    switch (m) {
    case ExcPowerMode::HighPerformance: return QCoreApplication::translate("PcModePage", "High performance");
    case ExcPowerMode::Gaming: return QCoreApplication::translate("PcModePage", "Gaming");
    case ExcPowerMode::Office: return QCoreApplication::translate("PcModePage", "Office");
    default: break;
    }
    return QCoreApplication::translate("PcModePage", "Unknown");
}

QString modeHint(ExcPowerMode m)
{
    switch (m) {
    case ExcPowerMode::HighPerformance:
        return QCoreApplication::translate("PcModePage", "Maximum platform power and thermal limits");
    case ExcPowerMode::Gaming:
        return QCoreApplication::translate("PcModePage", "Balanced gaming profile");
    case ExcPowerMode::Office:
        return QCoreApplication::translate("PcModePage", "Lower power limits for quiet, efficient work");
    default: break;
    }
    return QCoreApplication::translate("PcModePage", "The firmware did not report a known profile.");
}

// Power-profile tile: glyph + title + one-line hint, tinted when selected.
class PowerTile : public QAbstractButton
{
public:
    PowerTile(ExcPowerMode mode, const QString &title, const QString &hint,
              QWidget *parent = nullptr)
        : QAbstractButton(parent), m_mode(mode), m_hint(hint)
    {
        setText(title);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover, true);
        setMinimumHeight(136);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFont(Theme::font(11, QFont::DemiBold));
        setAccessibleName(title);
        setToolTip(hint);
    }

    ExcPowerMode mode() const { return m_mode; }
    QSize sizeHint() const override { return QSize(210, 136); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = isChecked();
        const bool en = isEnabled();
        const bool hov = underMouse() && en;
        const QColor accent = Theme::accent();

        p.setPen(Qt::NoPen);
        p.setBrush(on && en ? Theme::surfaceElevated()
                            : (hov ? Theme::surfaceHover() : Theme::surface()));
        p.drawRoundedRect(r, Theme::RadiusSmall, Theme::RadiusSmall);

        QColor border = on && en ? accent : Theme::border();
        if (!en)
            border = QColor(border.red(), border.green(), border.blue(), 110);
        QPen pen(border, on && en ? 1.8 : 1.0);
        if (hasFocus() && m_focus)
            pen = QPen(accent, 2);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, Theme::RadiusSmall, Theme::RadiusSmall);

        const QColor fg = en ? (on ? Theme::textPrimary() : Theme::textSecondary())
                             : Theme::textMuted();
        drawGlyph(p, QRectF(r.left() + 16.0, r.top() + 16.0, 30.0, 30.0),
                  on && en ? accent : fg, en);

        // A small filled check dot at the top-right marks the active profile
        // (shape + colour, not colour alone: the border also thickens).
        if (on && en) {
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawEllipse(QPointF(r.right() - 18.0, r.top() + 18.0), 4.0, 4.0);
        }

        QFont titleFont = font();
        titleFont.setPointSize(11);
        titleFont.setBold(true);
        p.setFont(titleFont);
        p.setPen(fg);
        p.drawText(QRectF(r.left() + 16.0, r.top() + 54.0, r.width() - 32.0, 22.0),
                   Qt::AlignLeft | Qt::AlignVCenter, text());

        QFont hintFont = font();
        hintFont.setPointSize(9);
        hintFont.setBold(false);
        p.setFont(hintFont);
        p.setPen(en ? Theme::textMuted() : QColor(Theme::textMuted().red(), Theme::textMuted().green(),
                                                  Theme::textMuted().blue(), 130));
        p.drawText(QRectF(r.left() + 16.0, r.top() + 78.0, r.width() - 32.0, 44.0),
                   Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_hint);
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
        QPen pen(c, 1.7);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        const QPointF ctr = b.center();
        const qreal r = b.width() * 0.5;
        const QColor fill = en ? c : QColor(c.red(), c.green(), c.blue(), 120);

        switch (m_mode) {
        case ExcPowerMode::Office: { // monitor
            p.drawRoundedRect(QRectF(ctr.x() - r * 0.85, ctr.y() - r * 0.62, r * 1.7, r * 1.1),
                              r * 0.12, r * 0.12);
            p.drawLine(QPointF(ctr.x() - r * 0.45, ctr.y() + r * 0.78),
                       QPointF(ctr.x() + r * 0.45, ctr.y() + r * 0.78));
            p.drawLine(QPointF(ctr.x(), ctr.y() + r * 0.48), QPointF(ctr.x(), ctr.y() + r * 0.78));
            break;
        }
        case ExcPowerMode::Gaming: { // gamepad
            const QRectF body(ctr.x() - r * 0.9, ctr.y() - r * 0.5, r * 1.8, r * 0.95);
            p.drawRoundedRect(body, r * 0.42, r * 0.42);
            p.drawLine(QPointF(ctr.x() - r * 0.52, ctr.y()),
                       QPointF(ctr.x() - r * 0.18, ctr.y()));
            p.drawLine(QPointF(ctr.x() - r * 0.35, ctr.y() - r * 0.17),
                       QPointF(ctr.x() - r * 0.35, ctr.y() + r * 0.17));
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawEllipse(QPointF(ctr.x() + r * 0.32, ctr.y() - r * 0.12), 2.0, 2.0);
            p.drawEllipse(QPointF(ctr.x() + r * 0.56, ctr.y() + r * 0.10), 2.0, 2.0);
            break;
        }
        case ExcPowerMode::HighPerformance: { // gauge
            p.drawArc(QRectF(ctr.x() - r * 0.88, ctr.y() - r * 0.7, r * 1.76, r * 1.76),
                      0, 180 * 16);
            p.drawLine(ctr, ctr + QPointF(r * 0.56, -r * 0.48));
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawEllipse(ctr, 2.4, 2.4);
            break;
        }
        default:
            p.drawEllipse(ctr, r * 0.7, r * 0.7);
            break;
        }
    }

    ExcPowerMode m_mode;
    QString m_hint;
    bool m_focus = false;
};

} // namespace

PcModePage::PcModePage(QWidget *parent)
    : QWidget(parent)
{
    auto *root = PageUtils::makeCenteredColumn(this);

    root->addWidget(PageUtils::pageHeader(
        tr("CONTROL"), tr("PC mode"),
        tr("The power profile the firmware currently holds, and a gated control to change it.")));

    m_gate = new QLabel;
    m_gate->setWordWrap(true);
    m_gate->setFont(Theme::font(10, QFont::Medium));
    root->addWidget(m_gate);

    m_stack = new QStackedWidget;

    m_content = new QWidget;
    auto *v = new QVBoxLayout(m_content);
    v->setContentsMargins(0, Theme::Space::S, 0, 0);
    v->setSpacing(Theme::Space::L);

    // --- current profile summary -------------------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(2);

        auto *cap = PageUtils::label(tr("CURRENT PROFILE"));
        pv->addWidget(cap);
        pv->addSpacing(4);

        m_current = new QLabel;
        m_current->setFont(Theme::font(20, QFont::DemiBold));
        PageUtils::colorLabel(m_current, Theme::textPrimary());
        pv->addWidget(m_current);

        m_currentSub = new QLabel;
        m_currentSub->setWordWrap(true);
        m_currentSub->setFont(Theme::font(10, QFont::Normal));
        PageUtils::colorLabel(m_currentSub, Theme::textSecondary());
        pv->addWidget(m_currentSub);

        pv->addSpacing(Theme::Space::S);
        m_status = new QLabel;
        m_status->setWordWrap(true);
        m_status->setFont(Theme::font(10, QFont::Medium));
        m_status->hide();
        pv->addWidget(m_status);

        v->addWidget(panel);
    }

    // --- profile tiles ------------------------------------------------------
    {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(Theme::Space::M);

        const ExcPowerMode modes[3] = {ExcPowerMode::Office, ExcPowerMode::HighPerformance,
                                       ExcPowerMode::Gaming};
        for (ExcPowerMode mode : modes) {
            auto *tile = new PowerTile(mode, modeName(mode), modeHint(mode));
            row->addWidget(tile, 1);
            m_tiles.append(tile);
            connect(static_cast<QAbstractButton *>(tile), &QAbstractButton::clicked, this,
                    [this, tile]() {
                        if (m_syncing)
                            return;
                        const int mode = static_cast<int>(static_cast<PowerTile *>(tile)->mode());
                        m_pendingMode = mode;
                        emit powerModeRequested(mode);
                    });
        }
        v->addLayout(row);
    }

    // --- safety + explanation ----------------------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(Theme::Space::S);

        pv->addWidget(PageUtils::makeLabel(
            tr("What it changes"), Theme::font(12, QFont::Bold, 108), Theme::textSecondary()));

        m_detail = new QLabel(tr(
            "The profile is stored in the embedded controller and sets the platform power and "
            "thermal limits the firmware reports. The driver verifies each change by reading the "
            "mode back; a refused or mismatched write is reported as an error. It does not command "
            "the fan: this hardware has no fan-speed command."));
        m_detail->setWordWrap(true);
        m_detail->setFont(Theme::font(10, QFont::Normal));
        PageUtils::colorLabel(m_detail, Theme::textMuted());
        pv->addWidget(m_detail);

        m_help = new QLabel;
        m_help->setWordWrap(true);
        m_help->setTextFormat(Qt::PlainText);
        m_help->setFont(Theme::font(9, QFont::Normal));
        m_help->setText(tr(
            "If the firmware refuses a change or the read-back does not match, nothing is rewritten "
            "automatically. Activate exactly the profile you want next. To restore an earlier "
            "profile, select it again — or restore it from Windows."));
        PageUtils::colorLabel(m_help, Theme::textMuted());
        pv->addWidget(m_help);

        m_board = new QLabel;
        m_board->setFont(Theme::font(10, QFont::Medium));
        PageUtils::colorLabel(m_board, Theme::textMuted());
        m_board->hide();
        pv->addWidget(m_board);

        v->addWidget(panel);
    }

    v->addStretch(1);

    m_empty = new EmptyState;
    m_empty->setMessage(
        tr("PC mode unavailable"),
        tr("The EXCALIBUR hardware interface is not currently available. PC mode "
           "appears once the excalibur_wmi driver is loaded."));

    m_stack->addWidget(m_content);
    m_stack->addWidget(m_empty);
    root->addWidget(m_stack, 1);
}

void PcModePage::setTelemetry(const TelemetrySnapshot &s, const QVector<HistorySample> &)
{
    const bool connected = s.status != AppState::Status::Disconnected;
    m_stack->setCurrentWidget(connected ? m_content : m_empty);

    m_board->setText(s.boardValid ? tr("Board model: %1").arg(s.boardName) : QString());
    m_board->setVisible(s.boardValid);

    const bool armed = connected && s.powerGate > 0;
    m_writable = s.powerWritable;

    if (!connected) {
        m_gate->setText(tr("Control: unavailable."));
        PageUtils::colorLabel(m_gate, Theme::textMuted());
    } else if (s.powerGate == 1) {
        m_gate->setText(tr("Control: single-shot armed — one change is allowed, then it closes."));
        PageUtils::colorLabel(m_gate, Theme::warning());
    } else if (s.powerGate == 2) {
        m_gate->setText(m_writable
            ? tr("Control: enabled — profile changes are allowed.")
            : tr("Control: enabled, but this account has no write access. "
                 "Install driver/70-excalibur-wmi.rules or run as root."));
        PageUtils::colorLabel(m_gate, m_writable ? Theme::success() : Theme::warning());
    } else {
        m_gate->setText(tr("Control: read-only — writes are disabled by the driver."));
        PageUtils::colorLabel(m_gate, Theme::textSecondary());
    }

    // Summary + tiles follow the firmware read-back only.
    m_current->setText(modeName(s.powerModeValid ? s.powerMode : ExcPowerMode::Unknown));
    m_currentSub->setText(modeHint(s.powerModeValid ? s.powerMode : ExcPowerMode::Unknown));

    m_syncing = true;
    for (QWidget *w : m_tiles) {
        auto *tile = static_cast<PowerTile *>(w);
        const QSignalBlocker block(tile);
        tile->setChecked(s.powerModeValid && tile->mode() == s.powerMode);
        tile->setEnabled(armed && s.powerModeValid);
    }
    m_syncing = false;

    if (m_pendingMode >= 0 && s.powerModeValid && int(s.powerMode) == m_pendingMode) {
        m_pendingMode = -1;
        m_status->hide();
    }
}

void PcModePage::showPowerModeResult(ExcWriteResult result)
{
    QString text;
    QColor color = Theme::textSecondary();

    switch (result) {
    case ExcWriteResult::Ok:
        if (m_pendingMode >= 0) {
            text = tr("Change accepted by the driver; waiting for the verified read-back.");
            color = Theme::textSecondary();
            break;
        }
        m_status->hide();
        return;
    case ExcWriteResult::Invalid:
        text = tr("Not changed: the requested PC mode is not valid.");
        color = Theme::critical();
        break;
    case ExcWriteResult::PermissionDenied:
        text = tr("Not changed: no write access. The driver gate is open, but this account cannot "
                  "write the driver attribute. Install driver/70-excalibur-wmi.rules or run the "
                  "app as root.");
        color = Theme::warning();
        break;
    case ExcWriteResult::Unavailable:
        text = tr("Not changed: the EC interface is not available.");
        color = Theme::critical();
        break;
    case ExcWriteResult::Rejected:
        text = tr("Not changed: the firmware refused the new mode or the read-back did not match.");
        color = Theme::critical();
        break;
    case ExcWriteResult::Failed:
        text = tr("Not changed: the write failed.");
        color = Theme::critical();
        break;
    }

    m_status->setText(text);
    PageUtils::colorLabel(m_status, color);
    m_status->show();
}
