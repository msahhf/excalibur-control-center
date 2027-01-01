#include "pcmodepage.h"

#include "components/emptystate.h"
#include "components/surfacepanel.h"
#include "pageutils.h"
#include "theme/theme.h"

#include <QComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>

PcModePage::PcModePage(QWidget *parent)
    : QWidget(parent)
{
    auto *root = PageUtils::makeCenteredColumn(this);

    root->addWidget(PageUtils::pageTitle(tr("PC mode")));
    root->addWidget(PageUtils::pageSubtitle(
        tr("The power profile the firmware currently holds, and a gated control to change it.")));

    m_stack = new QStackedWidget;

    m_content = new QWidget;
    auto *v = new QVBoxLayout(m_content);
    v->setContentsMargins(0, Theme::Space::M, 0, 0);
    v->setSpacing(Theme::Space::L);

    // --- current profile + gated selector ----------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(0);

        pv->addWidget(PageUtils::makeLabel(
            tr("PC mode"), Theme::font(12, QFont::Bold, 108), Theme::textSecondary()));
        pv->addSpacing(Theme::Space::S);

        m_mode = new QComboBox;
        m_mode->setMinimumWidth(220);
        m_mode->setMinimumHeight(32);
        m_mode->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        m_mode->setAccessibleName(tr("PC mode"));
        // The "unknown" entry exists so an unreadable mode cannot be displayed as
        // a real profile; selecting it never sends a write.
        m_mode->addItem(tr("Unknown"), int(ExcPowerMode::Unknown));
        m_mode->addItem(tr("High performance"), int(ExcPowerMode::HighPerformance));
        m_mode->addItem(tr("Gaming"), int(ExcPowerMode::Gaming));
        m_mode->addItem(tr("Office"), int(ExcPowerMode::Office));
        pv->addWidget(m_mode, 0, Qt::AlignLeft);

        connect(m_mode, &QComboBox::currentIndexChanged, this, [this]() {
            if (m_syncing || m_mode->currentIndex() < 0)
                return;
            const int mode = m_mode->currentData().toInt();
            if (mode < 0) // "unknown": nothing to write
                return;
            m_pendingMode = mode;
            emit powerModeRequested(mode);
        });

        pv->addSpacing(Theme::Space::S);

        m_gate = new QLabel;
        m_gate->setWordWrap(true);
        m_gate->setFont(Theme::font(10, QFont::Medium));
        pv->addWidget(m_gate);

        m_status = new QLabel;
        m_status->setWordWrap(true);
        m_status->setFont(Theme::font(10, QFont::Medium));
        m_status->hide();
        pv->addWidget(m_status);

        m_help = new QLabel;
        m_help->setWordWrap(true);
        m_help->setTextFormat(Qt::PlainText);
        QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        mono.setPointSize(9);
        m_help->setFont(mono);
        m_help->setText(tr(
            "Read-only by default. Writes only happen after an administrator arms the driver "
            "gate:\n"
            "  single-shot (one change, then the gate closes):\n"
            "    echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/power_write\n"
            "  kill switch (stop all writes immediately):\n"
            "    echo 0 | sudo tee /sys/module/excalibur_wmi/parameters/power_write"));
        PageUtils::colorLabel(m_help, Theme::textMuted());
        pv->addSpacing(Theme::Space::S);
        pv->addWidget(m_help);

        v->addWidget(panel);
    }

    // --- what the profile does ---------------------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(Theme::Space::S);

        pv->addWidget(PageUtils::makeLabel(
            tr("What it changes"), Theme::font(12, QFont::Bold, 108), Theme::textSecondary()));

        m_detail = new QLabel(tr(
            "The profile is stored in the embedded controller and sets the platform power "
            "and thermal limits the firmware reports (720 / 240 / 160 for high performance, "
            "gaming and office). The driver verifies the write by reading the mode back; a "
            "refused or mismatched write is reported as an error. It does not command the "
            "fan: on this hardware there is no fan-speed command to send."));
        m_detail->setWordWrap(true);
        m_detail->setFont(Theme::font(10, QFont::Normal));
        PageUtils::colorLabel(m_detail, Theme::textMuted());
        pv->addWidget(m_detail);

        auto *rollback = new QLabel(tr(
            "If the firmware refuses a change or the read-back does not match, the value is "
            "shown as unknown or unchanged and nothing is rewritten automatically. To return "
            "to an earlier profile, arm the gate again and select it — or restore it from the "
            "firmware/Windows side."));
        rollback->setWordWrap(true);
        rollback->setFont(Theme::font(10, QFont::Normal));
        PageUtils::colorLabel(rollback, Theme::textMuted());
        pv->addWidget(rollback);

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

    // Board identity (a firmware constant on this hardware; reported, not guessed).
    m_board->setText(s.boardValid ? tr("Board model: %1").arg(s.boardName) : QString());
    m_board->setVisible(s.boardValid);

    // Gate state: the only thing that enables the control. 0 (or any missing
    // attribute) keeps the selector disabled — read-only by default.
    const bool armed = connected && s.powerGate > 0;
    if (!connected) {
        m_gate->setText(tr("Write gate: unavailable."));
        PageUtils::colorLabel(m_gate, Theme::textMuted());
    } else if (s.powerGate == 1) {
        m_gate->setText(tr("Write gate: single-shot armed — one change is allowed, then it closes."));
        PageUtils::colorLabel(m_gate, Theme::warning());
    } else if (s.powerGate == 2) {
        m_gate->setText(tr("Write gate: session armed — stays open until disarmed."));
        PageUtils::colorLabel(m_gate, Theme::warning());
    } else {
        m_gate->setText(tr("Write gate: closed — read-only."));
        PageUtils::colorLabel(m_gate, Theme::textSecondary());
    }

    // The selector follows what the firmware reports, never what we asked for, so
    // an ignored write cannot look like a success. While the value is unreadable
    // it shows "Unknown" instead of a plausible profile.
    {
        const QSignalBlocker block(m_mode);
        m_syncing = true;
        if (s.powerModeValid) {
            const int index = m_mode->findData(int(s.powerMode));
            if (index >= 0)
                m_mode->setCurrentIndex(index);
        } else {
            m_mode->setCurrentIndex(0); // "Unknown"
        }
        m_mode->setEnabled(armed);
        m_syncing = false;
    }

    // The change landed: drop the pending marker and the message with it.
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
        // The refreshed snapshot reports the new mode; if the read-back has not
        // arrived yet, say so instead of claiming success silently.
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
        text = tr("Not changed: the write gate is closed (read-only). Arm single-shot "
                  "or session mode in the driver first.");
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
