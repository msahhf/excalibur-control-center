#pragma once

#include <QWidget>

#include "app/appstate.h"
#include "app/lighting.h"
#include "app/telemetrymodel.h"

class ActionButton;
class EmptyState;
class QComboBox;
class QLabel;
class QSpinBox;
class QStackedWidget;

// Lighting page: an explicit, gated RGB LED command builder.
//
// The page never touches hardware itself and never claims the LED's current
// color: the firmware read-back protocol is not verified. It offers only a
// "command preview" and a "last command sent in this session" note. Controls
// are enabled ONLY while the driver reports an armed rgb gate (rgb_gate > 0);
// a missing/closed gate keeps the page read-only.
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
    void updatePreview();
    Lighting::Command currentCommand() const;
    void setControlsEnabled(bool enabled);

    QComboBox *m_zone = nullptr;
    QComboBox *m_effect = nullptr;
    QSpinBox *m_brightness = nullptr;
    QSpinBox *m_red = nullptr;
    QSpinBox *m_green = nullptr;
    QSpinBox *m_blue = nullptr;
    QLabel *m_swatch = nullptr;
    QLabel *m_gate = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_last = nullptr;
    QLabel *m_help = nullptr;
    QLabel *m_note = nullptr;
    ActionButton *m_apply = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_content = nullptr;
    EmptyState *m_empty = nullptr;

    int m_gateState = 0; // latest gate reported by the driver
    int m_lastGate = 0;  // gate reported when Apply was pressed
};
