#pragma once

#include <QWidget>

#include "app/appstate.h"
#include "app/lighting.h"
#include "app/telemetrymodel.h"

class ActionButton;
class BrightnessBar;
class ColorWheel;
class DeckSchematic;
class EmptyState;
class LedChip;
class LedSwitch;
class LedTile;
class QLabel;
class QStackedWidget;

// Lighting page — vendor-style LED control (Windows EXCALIBUR Control Center
// layout): zone tabs (Zone A/B/C, Logo, Trunk) over a laptop deck schematic,
// effect tiles, colour wheel, 3-level brightness slider and the four LED
// profile tiles (Office / Gaming / Performance / Custom).
//
// Safety contract is unchanged: the page never writes by itself and never
// claims the LED's current state (no verified read-back). Every control is
// disabled until the driver reports an armed rgb gate; a command is only sent
// by pressing Apply, and the single-shot gate then closes on the driver side.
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
    void buildPresets();
    void applyResponsive();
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

    QVector<LedChip *> m_zoneChips;
    QVector<LedTile *> m_effectTiles;
    QVector<LedTile *> m_profileTiles;
    LedSwitch *m_selectAllSwitch = nullptr;
    LedSwitch *m_onOff = nullptr;
    ColorWheel *m_wheel = nullptr;
    DeckSchematic *m_deck = nullptr;
    BrightnessBar *m_brightness = nullptr;
    ActionButton *m_apply = nullptr;

    QStackedWidget *m_stack = nullptr;
    QWidget *m_content = nullptr;
    EmptyState *m_empty = nullptr;

    Lighting::Command m_cmd; // command builder state (never read back from HW)
    Lighting::Command m_cmdBeforeOff;
    Lighting::Zone m_lastZone = Lighting::Zone::ZoneA;
    bool m_ledOn = true;
    bool m_selectAll = false;
    bool m_connected = false;
    bool m_appliedOnce = false;
    int m_profile = 3; // 0 Office, 1 Gaming, 2 Performance, 3 Custom
    int m_gateState = 0;
    int m_lastGate = 0;
    bool m_compact = false;
    bool m_kbdBacklightValid = false;
    int m_kbdBacklight = 0;
    bool m_writable = false;

protected:
    void resizeEvent(QResizeEvent *event) override;
};
