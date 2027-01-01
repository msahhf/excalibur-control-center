#pragma once

#include <QVector>
#include <QWidget>

#include "app/appstate.h"
#include "app/telemetrymodel.h"

class HeroStatus;
class ThermalPanel;
class HardwareModule;
class EmptyState;
class QLabel;
class QStackedWidget;
class QVBoxLayout;

// Hero page. Reads a TelemetrySnapshot + history (never sysfs) and renders:
// system state first, then a single thermal panel holding the CPU/GPU modules.
// Falls back to a designed unavailable screen when the driver is absent.
class DashboardPage : public QWidget
{
    Q_OBJECT

public:
    explicit DashboardPage(QWidget *parent = nullptr);

    // One-shot startup stagger for the hero and hardware panel.
    void playIntro();

    // Shows a warning banner when a newer release exists (empty version hides it).
    void setAvailableUpdate(const QString &version, const QString &url);

public slots:
    void setSnapshot(const TelemetrySnapshot &snapshot, const QVector<HistorySample> &history);

private:
    QVBoxLayout *m_body = nullptr;

    HeroStatus *m_hero = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_content = nullptr;
    ThermalPanel *m_panel = nullptr;
    HardwareModule *m_cpu = nullptr;
    HardwareModule *m_gpu = nullptr;
    EmptyState *m_empty = nullptr;
    QWidget *m_updateBanner = nullptr;
    QLabel *m_updateText = nullptr;
    QString m_updateUrl;

    // Hysteresis-aware CPU/GPU band tracking (shared helper, Section 15).
    AppState::BandTracker m_bands;
};
