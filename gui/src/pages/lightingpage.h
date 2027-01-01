#pragma once

#include <QVector>
#include <QWidget>

#include "app/appstate.h"
#include "app/lighting.h"
#include "app/telemetrymodel.h"

class ActionButton;
class EmptyState;
class QLabel;
class QStackedWidget;

// Lighting page — replica of the Windows EXCALIBUR Control Center LED page:
// orange-accent "mechanical" dark panels, zone tabs (Zone A/B/C, Logo, Trunk)
// over a laptop-deck map, right-hand control column (LED on/off, Select all /
// Reload, effect tiles, colour wheel, brightness slider) and the four profile
// tiles (Office / Gaming / Performance / Custom) along the bottom.
//
// Safety contract: the page never writes by itself and never claims the LED's
// current state (no verified read-back). Every control is disabled until the
// driver reports an armed rgb gate; a command is only sent by pressing Apply,
// and the single-shot gate then closes on the driver side.
class LightingPage : public QWidget
{
    Q_OBJECT

public:
    explicit LightingPage(QWidget *parent = nullptr);

public slots:
    void setTelemetry(const TelemetrySnapshot &snapshot, const QVector<HistorySample> &history);

public:
    void showRgbResult(ExcWriteResult result);

signals:
    void rgbRequested(const Lighting::Command &command);

private:
    void selectZone(Lighting::Zone zone);
    void setEffect(Lighting::Effect effect);
    void setBrightnessLevel(int level);
    void setColor(const QColor &c);
    void setOn(bool on);
    void setSelectAll(bool on);
    void setProfile(int profile);
    void syncPreview();
    void updateLastApplied();
    static QString brightnessLabel(int level);
    void updateGateUi();
    void setControlsEnabled(bool enabled);
    Lighting::Command currentCommand() const;
    int matchingProfile() const;

    QLabel *m_gate = nullptr;
    QLabel *m_gateHint = nullptr;
    QLabel *m_zoneCaption = nullptr;
    QLabel *m_hex = nullptr;
    QLabel *m_rgbText = nullptr;
    QLabel *m_swatch = nullptr;
    QLabel *m_brightValue = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_lastApplied = nullptr;
    QLabel *m_hwBacklight = nullptr;
    QLabel *m_note = nullptr;

    QWidget *m_zoneRow = nullptr;
    QWidget *m_effectRow = nullptr;
    QWidget *m_profileRow = nullptr;
    QWidget *m_brightRow = nullptr;
    QWidget *m_colorArea = nullptr;

    QVector<QWidget *> m_zoneChips;
    QVector<QWidget *> m_effectTiles;
    QVector<QWidget *> m_profileTiles;
    QWidget *m_selectAllSwitch = nullptr;
    QWidget *m_onOffSwitch = nullptr;
    QWidget *m_wheel = nullptr;
    QWidget *m_deck = nullptr;
    QWidget *m_brightness = nullptr;
    ActionButton *m_apply = nullptr;
    ActionButton *m_resetDefaults = nullptr;

    QStackedWidget *m_stack = nullptr;
    QWidget *m_content = nullptr;
    EmptyState *m_empty = nullptr;

    Lighting::Command m_cmd;
    Lighting::Command m_cmdBeforeOff;
    Lighting::Zone m_lastZone = Lighting::Zone::ZoneA;
    bool m_ledOn = true;
    bool m_selectAll = false;
    bool m_connected = false;
    int m_profile = 3;
    int m_gateState = 0;
    int m_lastGate = 0;
    bool m_kbdBacklightValid = false;
    int m_kbdBacklight = 0;
    bool m_writable = false;
};
