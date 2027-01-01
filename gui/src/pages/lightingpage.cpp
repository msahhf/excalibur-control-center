#include "lightingpage.h"

#include "components/actionbutton.h"
#include "components/emptystate.h"
#include "components/surfacepanel.h"
#include "pageutils.h"
#include "theme/theme.h"

#include <QComboBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

QSpinBox *makeSpin(int min, int max, int value, QWidget *parent)
{
    auto *s = new QSpinBox(parent);
    s->setRange(min, max);
    s->setValue(value);
    s->setMinimumWidth(86);
    s->setMinimumHeight(30);
    return s;
}

} // namespace

LightingPage::LightingPage(QWidget *parent)
    : QWidget(parent)
{
    auto *root = PageUtils::makeCenteredColumn(this);

    root->addWidget(PageUtils::pageTitle(tr("Lighting")));
    root->addWidget(PageUtils::pageSubtitle(
        tr("Send one RGB LED command, only while an administrator has armed the driver's "
           "write gate.")));

    m_stack = new QStackedWidget;

    m_content = new QWidget;
    auto *v = new QVBoxLayout(m_content);
    v->setContentsMargins(0, Theme::Space::M, 0, 0);
    v->setSpacing(Theme::Space::L);

    // --- command builder ----------------------------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(Theme::Space::S);

        pv->addWidget(PageUtils::makeLabel(
            tr("LED command"), Theme::font(12, QFont::Bold, 108), Theme::textSecondary()));

        auto *grid = new QGridLayout;
        grid->setContentsMargins(0, Theme::Space::S, 0, 0);
        grid->setHorizontalSpacing(Theme::Space::M);
        grid->setVerticalSpacing(Theme::Space::S);

        int r = 0;
        m_zone = new QComboBox;
        m_zone->setMinimumHeight(30);
        m_zone->setMinimumWidth(170);
        m_zone->setAccessibleName(tr("Zone"));
        m_effect = new QComboBox;
        m_effect->setMinimumHeight(30);
        m_effect->setMinimumWidth(170);
        m_effect->setAccessibleName(tr("Effect"));

        const Lighting::Zone zones[] = {
            Lighting::Zone::All,      Lighting::Zone::ZoneA, Lighting::Zone::ZoneB,
            Lighting::Zone::ZoneC,    Lighting::Zone::Keyboard,
            Lighting::Zone::Trunk,    Lighting::Zone::Logo,
        };
        for (Lighting::Zone z : zones)
            m_zone->addItem(Lighting::zoneToken(z), static_cast<int>(z));

        const Lighting::Effect effects[] = {
            Lighting::Effect::Static,     Lighting::Effect::Breathing,
            Lighting::Effect::ColorfulCycle, Lighting::Effect::Ambilight,
            Lighting::Effect::Off,
        };
        for (Lighting::Effect e : effects)
            m_effect->addItem(Lighting::effectToken(e), static_cast<int>(e));

        grid->addWidget(PageUtils::label(tr("ZONE")), r, 0);
        grid->addWidget(m_zone, r, 1);
        grid->addWidget(PageUtils::label(tr("EFFECT")), r, 2);
        grid->addWidget(m_effect, r++, 3);

        m_brightness = makeSpin(Lighting::kBrightnessMin, Lighting::kBrightnessMax, 1, panel);
        m_brightness->setAccessibleName(tr("Brightness level (0-2)"));
        grid->addWidget(PageUtils::label(tr("BRIGHTNESS LEVEL (0-2)")), r, 0);
        grid->addWidget(m_brightness, r++, 1);

        m_red = makeSpin(Lighting::kColorMin, Lighting::kColorMax, 255, panel);
        m_green = makeSpin(Lighting::kColorMin, Lighting::kColorMax, 0, panel);
        m_blue = makeSpin(Lighting::kColorMin, Lighting::kColorMax, 0, panel);
        m_red->setAccessibleName(tr("Red"));
        m_green->setAccessibleName(tr("Green"));
        m_blue->setAccessibleName(tr("Blue"));

        auto *colorRow = new QHBoxLayout;
        colorRow->setContentsMargins(0, 0, 0, 0);
        colorRow->setSpacing(Theme::Space::S);
        colorRow->addWidget(PageUtils::label(QStringLiteral("R")));
        colorRow->addWidget(m_red);
        colorRow->addWidget(PageUtils::label(QStringLiteral("G")));
        colorRow->addWidget(m_green);
        colorRow->addWidget(PageUtils::label(QStringLiteral("B")));
        colorRow->addWidget(m_blue);

        m_swatch = new QLabel;
        m_swatch->setFixedSize(34, 34);
        m_swatch->setAccessibleName(tr("Command preview color"));
        colorRow->addSpacing(Theme::Space::S);
        colorRow->addWidget(m_swatch);
        colorRow->addStretch(1);

        grid->addWidget(PageUtils::label(tr("COLOUR")), r, 0);
        grid->addLayout(colorRow, r++, 1, 1, 3);
        pv->addLayout(grid);

        auto *actions = new QHBoxLayout;
        actions->setContentsMargins(0, Theme::Space::S, 0, 0);
        actions->setSpacing(Theme::Space::M);
        m_apply = new ActionButton(tr("Send command"));
        actions->addWidget(m_apply);
        actions->addStretch(1);
        pv->addLayout(actions);

        m_gate = new QLabel;
        m_gate->setWordWrap(true);
        m_gate->setFont(Theme::font(10, QFont::Medium));
        pv->addWidget(m_gate);

        m_status = new QLabel;
        m_status->setWordWrap(true);
        m_status->setFont(Theme::font(10, QFont::Medium));
        m_status->hide();
        pv->addWidget(m_status);

        m_last = new QLabel;
        m_last->setWordWrap(true);
        m_last->setFont(Theme::font(9, QFont::Normal));
        PageUtils::colorLabel(m_last, Theme::textMuted());
        m_last->hide();
        pv->addWidget(m_last);

        v->addWidget(panel);
    }

    // --- safety + honesty notes --------------------------------------------
    {
        auto *panel = new SurfacePanel;
        auto *pv = new QVBoxLayout(panel);
        pv->setContentsMargins(Theme::Space::L + 2, Theme::Space::L,
                               Theme::Space::L + 2, Theme::Space::L);
        pv->setSpacing(Theme::Space::S);

        pv->addWidget(PageUtils::makeLabel(
            tr("How writes are gated"), Theme::font(12, QFont::Bold, 108), Theme::textSecondary()));

        m_help = new QLabel;
        m_help->setWordWrap(true);
        m_help->setTextFormat(Qt::PlainText);
        QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        mono.setPointSize(9);
        m_help->setFont(mono);
        m_help->setText(tr(
            "Read-only by default. Writes only happen after an administrator arms the driver "
            "gate:\n"
            "  single-shot (one command, then the gate closes):\n"
            "    echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write\n"
            "  kill switch (stop all writes immediately):\n"
            "    echo 0 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write"));
        PageUtils::colorLabel(m_help, Theme::textMuted());
        pv->addWidget(m_help);

        m_note = new QLabel(tr(
            "The colour above is a preview of the command, not the LED's current state: this "
            "protocol has no verified read-back. A refused or failed command is reported and "
            "nothing is retried automatically. To return to the previous lighting, send the "
            "Off effect (with the gate armed) or restore it from the firmware/Windows side."));
        m_note->setWordWrap(true);
        m_note->setFont(Theme::font(10, QFont::Normal));
        PageUtils::colorLabel(m_note, Theme::textMuted());
        pv->addWidget(m_note);

        v->addWidget(panel);
    }

    v->addStretch(1);

    m_empty = new EmptyState;
    m_empty->setMessage(
        tr("Lighting unavailable"),
        tr("The EXCALIBUR hardware interface is not currently available. Lighting "
           "appears once the excalibur_wmi driver is loaded."));

    m_stack->addWidget(m_content);
    m_stack->addWidget(m_empty);
    root->addWidget(m_stack, 1);
    setFocusPolicy(Qt::StrongFocus);

    connect(m_zone, &QComboBox::currentIndexChanged, this, [this]() { updatePreview(); });
    connect(m_effect, &QComboBox::currentIndexChanged, this, [this]() { updatePreview(); });
    for (QSpinBox *s : {m_brightness, m_red, m_green, m_blue})
        connect(s, &QSpinBox::valueChanged, this, [this]() { updatePreview(); });

    connect(m_apply, &ActionButton::clicked, this, [this]() {
        const Lighting::Command cmd = currentCommand();
        if (!Lighting::isValid(cmd)) {
            showRgbResult(ExcWriteResult::Invalid);
            return;
        }
        m_lastGate = m_gateState;
        emit rgbRequested(cmd);
    });

    updatePreview();
}

Lighting::Command LightingPage::currentCommand() const
{
    Lighting::Command c;
    c.zone = static_cast<Lighting::Zone>(m_zone->currentData().toInt());
    c.effect = static_cast<Lighting::Effect>(m_effect->currentData().toInt());
    c.brightness = m_brightness->value();
    c.red = m_red->value();
    c.green = m_green->value();
    c.blue = m_blue->value();
    return c;
}

void LightingPage::updatePreview()
{
    const QColor color(m_red->value(), m_green->value(), m_blue->value());
    m_swatch->setStyleSheet(
        QStringLiteral("background:%1; border:1px solid %2; border-radius:4px;")
            .arg(color.name(), Theme::border().name()));
}

void LightingPage::setControlsEnabled(bool enabled)
{
    m_zone->setEnabled(enabled);
    m_effect->setEnabled(enabled);
    m_brightness->setEnabled(enabled);
    m_red->setEnabled(enabled);
    m_green->setEnabled(enabled);
    m_blue->setEnabled(enabled);
    m_apply->setEnabled(enabled);
}

void LightingPage::setTelemetry(const TelemetrySnapshot &s, const QVector<HistorySample> &)
{
    const bool connected = s.status != AppState::Status::Disconnected;
    m_stack->setCurrentWidget(connected ? m_content : m_empty);

    m_gateState = s.rgbGate;
    const bool armed = connected && s.rgbGate > 0;
    const bool wasEnabled = m_apply->isEnabled();
    setControlsEnabled(armed);
    // When the controls first become usable, park keyboard focus on the page
    // itself instead of letting Qt land on the first spin box (which would paint
    // a focus outline on load). Tabbing still reaches the controls in order.
    if (armed && !wasEnabled)
        setFocus(Qt::OtherFocusReason);

    if (!connected) {
        m_gate->setText(tr("Write gate: unavailable."));
        PageUtils::colorLabel(m_gate, Theme::textMuted());
    } else if (s.rgbGate == 1) {
        m_gate->setText(tr("Write gate: single-shot armed — one command is allowed, then it closes."));
        PageUtils::colorLabel(m_gate, Theme::warning());
    } else if (s.rgbGate == 2) {
        m_gate->setText(tr("Write gate: session armed — stays open until disarmed."));
        PageUtils::colorLabel(m_gate, Theme::warning());
    } else {
        m_gate->setText(tr("Write gate: closed — read-only."));
        PageUtils::colorLabel(m_gate, Theme::textSecondary());
    }
}

void LightingPage::showRgbResult(ExcWriteResult result)
{
    QString text;
    QColor color = Theme::textSecondary();

    switch (result) {
    case ExcWriteResult::Ok: {
        const Lighting::Command cmd = currentCommand();
        text = tr("Command sent: %1 · %2 · brightness %3 · RGB %4 %5 %6.")
                   .arg(Lighting::zoneToken(cmd.zone), Lighting::effectToken(cmd.effect))
                   .arg(cmd.brightness)
                   .arg(cmd.red)
                   .arg(cmd.green)
                   .arg(cmd.blue);
        if (m_lastGate == 1)
            text += QLatin1Char(' ')
                    + tr("The single-shot gate is now closed; re-arm it to send another command.");
        color = Theme::textSecondary();
        m_last->setText(text);
        m_last->show();
        m_status->hide();
        return;
    }
    case ExcWriteResult::Invalid:
        text = tr("Not sent: the command is not valid.");
        color = Theme::critical();
        break;
    case ExcWriteResult::PermissionDenied:
        text = tr("Not sent: the write gate is closed (read-only). Arm single-shot "
                  "or session mode in the driver first.");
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
