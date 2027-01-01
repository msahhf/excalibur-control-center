#pragma once

#include <QVector>
#include <QWidget>

#include "app/appstate.h"
#include "app/telemetrymodel.h"

class EmptyState;
class QLabel;
class QStackedWidget;

// PC mode page: the vendor power profile the EC currently holds, and a gated
// control to change it.
//
// The page owns no hardware access — it asks the window to write and reports
// back what happened, so a refused write is visible, never silent. The
// selection always follows the firmware read-back (GET 0x0300), never the
// requested value.
class PcModePage : public QWidget
{
    Q_OBJECT

public:
    explicit PcModePage(QWidget *parent = nullptr);

public slots:
    void setTelemetry(const TelemetrySnapshot &snapshot, const QVector<HistorySample> &history);

public:
    // Outcome of a requested change, shown under the tiles.
    void showPowerModeResult(ExcWriteResult result);

signals:
    void powerModeRequested(int mode);

private:
    QLabel *m_status = nullptr;
    QLabel *m_gate = nullptr;
    QLabel *m_current = nullptr;
    QLabel *m_currentSub = nullptr;
    QLabel *m_help = nullptr;
    QLabel *m_board = nullptr;
    QLabel *m_detail = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_content = nullptr;
    EmptyState *m_empty = nullptr;
    QVector<QWidget *> m_tiles;
    const int m_tileMode[3] = {2, 0, 1}; // Office, High performance, Gaming

    int m_pendingMode = -1; // requested mode, cleared once the read confirms it
    bool m_syncing = false; // true while the snapshot updates the tiles
    bool m_writable = false;
};
