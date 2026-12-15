#pragma once

#include <QWidget>

#include "app/appstate.h"
#include "app/telemetrymodel.h"

class EmptyState;
class QComboBox;
class QLabel;
class QStackedWidget;

// PC mode page: the vendor power profile the EC currently holds, and a selector
// to change it. The page owns no hardware access — it asks the window to write
// and reports back what happened, so a refused write is visible, never silent.
class PcModePage : public QWidget
{
    Q_OBJECT

public:
    explicit PcModePage(QWidget *parent = nullptr);

public slots:
    void setTelemetry(const TelemetrySnapshot &snapshot, const QVector<HistorySample> &history);

public:
    // Outcome of a requested change, shown under the selector.
    void showPowerModeResult(ExcWriteResult result);

signals:
    void powerModeRequested(int mode);

private:
    QComboBox *m_mode = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_board = nullptr;
    QLabel *m_detail = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_content = nullptr;
    EmptyState *m_empty = nullptr;

    int m_pendingMode = -1; // requested mode, cleared once the read confirms it
    bool m_syncing = false; // true while the snapshot updates the selector
};
