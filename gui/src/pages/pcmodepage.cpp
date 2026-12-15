#include "pcmodepage.h"

#include "components/emptystate.h"
#include "components/surfacepanel.h"
#include "pageutils.h"
#include "theme/theme.h"

#include <QComboBox>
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
        tr("The power profile the firmware currently holds, and a control to change it.")));

    m_stack = new QStackedWidget;

    m_content = new QWidget;
    auto *v = new QVBoxLayout(m_content);
    v->setContentsMargins(0, Theme::Space::M, 0, 0);
    v->setSpacing(Theme::Space::L);

    // --- current profile + selector ----------------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(0);

        auto *title = new QLabel(tr("PC mode"));
        title->setFont(Theme::font(12, QFont::Bold, 108));
        {
            QPalette p = title->palette();
            p.setColor(QPalette::WindowText, Theme::textSecondary());
            title->setPalette(p);
        }
        pv->addWidget(title);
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

        m_status = new QLabel;
        m_status->setWordWrap(true);
        m_status->setFont(Theme::font(10, QFont::Medium));
        m_status->hide();
        pv->addWidget(m_status);

        v->addWidget(panel);
    }

    // --- what the profile does ---------------------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(Theme::Space::S);

        auto *title = new QLabel(tr("What it changes"));
        title->setFont(Theme::font(12, QFont::Bold, 108));
        {
            QPalette p = title->palette();
            p.setColor(QPalette::WindowText, Theme::textSecondary());
            title->setPalette(p);
        }
        pv->addWidget(title);

        m_detail = new QLabel(tr(
            "The profile is stored in the embedded controller and sets the platform power "
            "and thermal limits the firmware reports (720 / 240 / 160 for high performance, "
            "gaming and office). It does not command the fan: on this hardware there is no "
            "fan-speed command to send."));
        m_detail->setWordWrap(true);
        m_detail->setFont(Theme::font(10, QFont::Normal));
        {
            QPalette p = m_detail->palette();
            p.setColor(QPalette::WindowText, Theme::textMuted());
            m_detail->setPalette(p);
        }
        pv->addWidget(m_detail);

        m_board = new QLabel;
        m_board->setFont(Theme::font(10, QFont::Medium));
        {
            QPalette p = m_board->palette();
            p.setColor(QPalette::WindowText, Theme::textMuted());
            m_board->setPalette(p);
        }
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

    // The selector follows what the firmware reports, never what we asked for, so
    // an ignored write cannot look like a success. While the value is unreadable
    // the control is disabled and shows "Unknown" instead of a plausible profile.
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
        m_mode->setEnabled(connected && s.powerModeValid);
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
        // The refreshed snapshot reports the new mode; nothing to say.
        m_status->hide();
        return;
    case ExcWriteResult::PermissionDenied:
        text = tr("Not changed: the driver is read-only. Load it with power_write=1 "
                  "to allow PC mode changes.");
        color = Theme::warning();
        break;
    case ExcWriteResult::Unavailable:
        text = tr("Not changed: the EC interface is not available.");
        color = Theme::critical();
        break;
    case ExcWriteResult::Rejected:
        text = tr("Not changed: the firmware refused the new mode.");
        color = Theme::critical();
        break;
    case ExcWriteResult::Failed:
        text = tr("Not changed: the write failed.");
        color = Theme::critical();
        break;
    }

    m_status->setText(text);
    QPalette p = m_status->palette();
    p.setColor(QPalette::WindowText, color);
    m_status->setPalette(p);
    m_status->show();
}
