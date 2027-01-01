#pragma once

#include <QObject>
#include <QString>
#include <QVector>

#include "appstate.h"
#include "hwmonclient.h"

class QTimer;

// A single, complete view of the system at one instant. A missing value is
// represented with an explicit `...Valid` flag (never a fake 0 shown as real).
struct TelemetrySnapshot {
    bool deviceFound = false;
    AppState::Status status = AppState::Status::Disconnected;

    bool cpuTempValid = false;
    bool gpuTempValid = false;
    bool cpuFanValid = false;
    bool gpuFanValid = false;

    double cpuTempC = 0.0;
    double gpuTempC = 0.0;
    int cpuFanRpm = 0;
    int gpuFanRpm = 0;

    QString driverName; // e.g. "excalibur_wmi" when present
    QString hwmonPath;  // technical path, shown only on the Device page

    // Sanitised sensor labels from the hwmon backend (fallback CPU/GPU/…).
    QString cpuLabel;
    QString gpuLabel;
    QString cpuFanLabel;
    QString gpuFanLabel;

    // Optional board identity (driver loaded with read_config > 0). Stays
    // unset when the driver does not report a known board code.
    bool boardValid = false;
    QString boardName;

    // Optional EC power mode (same gate). Unset when not reported.
    bool powerModeValid = false;
    ExcPowerMode powerMode = ExcPowerMode::Unknown;

    // Driver write gates (0 = off, 1 = single-shot, 2 = session). 0 means the
    // UI must stay read-only; a missing attribute also reads as 0.
    int powerGate = 0;
    int rgbGate = 0;

    // Firmware-reported keyboard backlight level (0..2), if available.
    bool kbdBacklightValid = false;
    int kbdBacklight = 0;
    bool powerWritable = false;
    bool rgbWritable = false;
};

// One history tick (1 sample/second). Kept in memory only; session only.
struct HistorySample {
    qint64 timestampMs = 0; // monotonic ms (QElapsedTimer reference) when sampled
    bool cpuTempValid = false;
    bool gpuTempValid = false;
    bool cpuFanValid = false;
    bool gpuFanValid = false;
    double cpuTempC = 0.0;
    double gpuTempC = 0.0;
    int cpuFanRpm = 0;
    int gpuFanRpm = 0;
};

// Owns telemetry polling. Wraps the unchanged HwmonClient, discovers by name on
// every tick (so it adapts to load/unload and to a changed hwmon index) and keeps
// a bounded 60-sample history. This is the ONLY object that reads sysfs.
class TelemetryModel : public QObject
{
    Q_OBJECT

public:
    static constexpr int kHistorySize = 60;    // max samples retained (1 s refresh)
    static constexpr int kHistorySeconds = 60; // rolling window duration (seconds)

    explicit TelemetryModel(QObject *parent = nullptr);

    void start(int intervalMs = 1000);
    void pollNow();

    // Write the EC power mode through the driver and refresh the snapshot.
    // Returns why it failed, if it did; the UI never has to guess. The driver
    // may consume a single-shot gate, so the snapshot is refreshed either way.
    ExcWriteResult setPowerMode(int mode);

    // Send one RGB LED command through the driver and refresh the snapshot.
    ExcWriteResult setRgb(const Lighting::Command &command);

    // Change the polling interval without recreating the timer or forcing an
    // immediate read (used by the refresh-interval setting).
    void setInterval(int intervalMs);

    const TelemetrySnapshot &snapshot() const { return m_snapshot; }
    const QVector<HistorySample> &history() const { return m_history; }

signals:
    void updated(const TelemetrySnapshot &snapshot, const QVector<HistorySample> &history);

private:
    void poll();

    HwmonClient m_client;
    TelemetrySnapshot m_snapshot;
    QVector<HistorySample> m_history;
    QTimer *m_timer = nullptr;
    int m_pendingIntervalMs = 0; // interval requested while the timer is running
    bool m_hasEmitted = false;
};
