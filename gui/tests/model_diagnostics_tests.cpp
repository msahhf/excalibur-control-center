// Unit/integration tests for the read-only telemetry pipeline and diagnostics:
//   * TelemetryModel against a synthetic hwmon tree (env override, no /sys)
//   * history cap / emit de-duplication / invalid-value propagation
//   * Diagnostics JSON shape, privacy (no environment dump) and file export
//
// Headless: needs only QCoreApplication, never creates a window or touches
// real hardware/sysfs.

#include <cstdio>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "app/diagnostics.h"
#include "app/telemetrymodel.h"
#include "app/usersettings.h"

namespace {

int g_failures = 0;

void check(bool ok, const char *expr, int line)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL (line %d): %s\n", line, expr);
        ++g_failures;
    }
}

void checkStr(const QString &got, const char *want, int line)
{
    if (got != QString::fromUtf8(want)) {
        std::fprintf(stderr, "FAIL (line %d): got \"%s\" want \"%s\"\n",
                     line, got.toUtf8().constData(), want);
        ++g_failures;
    }
}

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(content) == content.size();
}

QString makeTelemetryDevice(const QString &root)
{
    const QString dir = root + QStringLiteral("/hwmon0");
    QDir().mkpath(dir);
    writeFile(dir + QStringLiteral("/name"), "excalibur_g870\n");
    writeFile(dir + QStringLiteral("/temp1_input"), "52000\n");
    writeFile(dir + QStringLiteral("/temp2_input"), "61000\n");
    writeFile(dir + QStringLiteral("/fan1_input"), "1500\n");
    writeFile(dir + QStringLiteral("/fan2_input"), "1800\n");
    return dir;
}

} // namespace

#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_STR(got, want) checkStr((got), (want), __LINE__)

int main(int argc, char **argv)
{
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        std::fprintf(stderr, "FAIL: could not create temporary directory\n");
        return 1;
    }
    // Keep QSettings away from the real user configuration.
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8() + "/config");
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("EXCALIBUR-test"));
    QCoreApplication::setApplicationName(QStringLiteral("excalibur-control-center-test"));

    const QString rootA = tmp.path() + QStringLiteral("/hwmon-full");
    const QString devA = makeTelemetryDevice(rootA);

    // --- TelemetryModel: connected snapshot + history emission ----------------
    qputenv("EXCALIBUR_HWMON_ROOT", rootA.toUtf8());
    {
        TelemetryModel model;
        int emitted = 0;
        TelemetrySnapshot last;
        QVector<HistorySample> lastHistory;
        QObject::connect(&model, &TelemetryModel::updated, &model,
                         [&](const TelemetrySnapshot &s, const QVector<HistorySample> &h) {
                             ++emitted;
                             last = s;
                             lastHistory = h;
                         });

        model.pollNow();
        CHECK(emitted == 1);
        CHECK(last.deviceFound);
        CHECK(last.status == AppState::Status::Connected);
        CHECK(last.cpuTempValid && last.gpuTempValid);
        CHECK(last.cpuFanValid && last.gpuFanValid);
        CHECK(last.cpuTempC > 51.9 && last.cpuTempC < 52.1);
        CHECK(last.gpuTempC > 60.9 && last.gpuTempC < 61.1);
        CHECK(last.cpuFanRpm == 1500);
        CHECK(last.gpuFanRpm == 1800);
        CHECK_STR(last.driverName, "excalibur_wmi");
        CHECK_STR(last.cpuLabel, "CPU");
        CHECK_STR(last.cpuFanLabel, "CPU Fan");
        CHECK(lastHistory.size() == 1);

        // Unchanged snapshots stop emitting once the 60-sample window is full.
        for (int i = 0; i < 61; ++i)
            model.pollNow();
        CHECK(model.history().size() == TelemetryModel::kHistorySize);
        CHECK(emitted == TelemetryModel::kHistorySize);

        // A changed reading emits again and updates the newest history sample.
        writeFile(devA + QStringLiteral("/temp2_input"), "bad\n");
        writeFile(devA + QStringLiteral("/temp1_label"),
                  "  A very long sensor label that must be capped  \n");
        model.pollNow();
        CHECK(emitted == TelemetryModel::kHistorySize + 1);
        const TelemetrySnapshot &s = model.snapshot();
        CHECK(s.status == AppState::Status::Degraded);
        CHECK(s.cpuTempValid);
        CHECK(!s.gpuTempValid);
        CHECK(s.gpuTempC == 0.0);
        CHECK(s.cpuLabel.size() <= 14);
        CHECK(s.cpuLabel.endsWith(QChar(0x2026)));
        CHECK(model.history().size() == TelemetryModel::kHistorySize);
        CHECK(!model.history().last().gpuTempValid);
        CHECK(model.history().last().cpuTempValid);
    }

    // --- TelemetryModel: no device → honest disconnected snapshot -------------
    const QString rootB = tmp.path() + QStringLiteral("/hwmon-empty");
    QDir().mkpath(rootB);
    qputenv("EXCALIBUR_HWMON_ROOT", rootB.toUtf8());
    {
        TelemetryModel model;
        model.pollNow();
        const TelemetrySnapshot &s = model.snapshot();
        CHECK(!s.deviceFound);
        CHECK(s.status == AppState::Status::Disconnected);
        CHECK(!s.cpuTempValid && !s.gpuTempValid);
        CHECK(!s.cpuFanValid && !s.gpuFanValid);
        CHECK(s.driverName.isEmpty());
        CHECK(s.hwmonPath.isEmpty());
        CHECK(model.history().size() == 1);
    }

    // --- Diagnostics: JSON shape, privacy and null handling -------------------
    qputenv("EXCALIBUR_TEST_SECRET", "super-secret-value-must-not-leak");
    {
        TelemetrySnapshot t;
        t.deviceFound = true;
        t.status = AppState::Status::Degraded;
        t.cpuTempValid = true;
        t.cpuTempC = 52.36;
        t.gpuTempValid = false;
        t.cpuFanValid = true;
        t.cpuFanRpm = 1500;
        t.gpuFanValid = false;
        t.hwmonPath = QStringLiteral("/sys/class/hwmon/hwmon0");
        t.cpuLabel = QStringLiteral("CPU");

        HistorySample h1;
        h1.timestampMs = 1000;
        h1.cpuTempValid = true;
        h1.cpuTempC = 50.0;
        h1.cpuFanValid = true;
        h1.cpuFanRpm = 1400;
        HistorySample h2;
        h2.timestampMs = 2000;
        h2.cpuTempValid = true;
        h2.cpuTempC = 51.0;

        SystemInfo sys;
        sys.kernelType = QStringLiteral("Linux");
        sys.kernelVersion = QStringLiteral("6.18.0-test");
        sys.architecture = QStringLiteral("x86_64");
        sys.productName = QStringLiteral("EXCALIBUR G870");

        DiagnosticsContext ctx;
        ctx.currentPage = QStringLiteral("Cooling");
        ctx.trayAvailable = true;
        ctx.trayVisible = false;
        ctx.singleInstance = true;

        const DiagnosticsSnapshot d =
            buildDiagnostics(t, QVector<HistorySample>{h1, h2}, sys, ctx);
        CHECK_STR(d.version, "0.5.8");
        CHECK_STR(d.deviceName, "excalibur_g870");
        CHECK(d.sensorsAvailable);
        CHECK(d.history.size() == 2);
        CHECK(d.historyWindowSeconds == 60);

        const QJsonObject root = d.toJson();
        CHECK(root.contains(QStringLiteral("application")));
        CHECK(root.contains(QStringLiteral("system")));
        CHECK(root.contains(QStringLiteral("telemetry")));
        CHECK(root.contains(QStringLiteral("runtime")));
        CHECK(root.contains(QStringLiteral("settings")));
        CHECK(root.contains(QStringLiteral("sensors")));
        CHECK(root.contains(QStringLiteral("history")));

        const QJsonObject tel = root.value(QStringLiteral("telemetry")).toObject();
        CHECK(tel.value(QStringLiteral("state")).toString() == QStringLiteral("Degraded"));
        // 52.36 rounded to one decimal; unavailable sensors are explicit JSON null.
        CHECK(tel.value(QStringLiteral("cpu_temperature_c")).toDouble() > 52.39
              && tel.value(QStringLiteral("cpu_temperature_c")).toDouble() < 52.41);
        CHECK(tel.value(QStringLiteral("gpu_temperature_c")).isNull());
        CHECK(tel.value(QStringLiteral("gpu_fan_rpm")).isNull());
        CHECK(tel.value(QStringLiteral("cpu_fan_rpm")).toInt() == 1500);
        CHECK(tel.value(QStringLiteral("history_samples")).toInt() == 2);

        const QJsonArray samples =
            root.value(QStringLiteral("history")).toObject().value(QStringLiteral("samples")).toArray();
        CHECK(samples.size() == 2);
        const QString ts1 = samples.at(0).toObject().value(QStringLiteral("timestamp")).toString();
        const QString ts2 = samples.at(1).toObject().value(QStringLiteral("timestamp")).toString();
        CHECK(!ts1.isEmpty());
        CHECK(ts1 <= ts2);
        CHECK(samples.at(0).toObject().value(QStringLiteral("gpu_temperature_c")).isNull());

        const QString json = diagnosticsJson(d);
        CHECK(!json.contains(QStringLiteral("super-secret-value-must-not-leak")));
        CHECK(!json.contains(QStringLiteral("EXCALIBUR_TEST_SECRET")));
        CHECK(!json.contains(QStringLiteral("environment")));

        const QString outPath = tmp.path() + QStringLiteral("/diagnostics.json");
        QString error;
        CHECK(saveDiagnostics(d, outPath, &error));
        QFile f(outPath);
        CHECK(f.open(QIODevice::ReadOnly));
        QJsonParseError parseError{};
        const QJsonDocument parsed = QJsonDocument::fromJson(f.readAll(), &parseError);
        CHECK(parseError.error == QJsonParseError::NoError);
        CHECK(parsed.isObject());
        CHECK(parsed.object().value(QStringLiteral("application")).isObject());

        CHECK(diagnosticsFileName().startsWith(QStringLiteral("excalibur-control-center-diagnostics-")));
        CHECK(diagnosticsFileName().endsWith(QStringLiteral(".json")));

        // Writing to a non-existent directory fails cleanly and sets the error.
        QString err2;
        CHECK(!saveDiagnostics(d, tmp.path() + QStringLiteral("/missing-dir/x.json"), &err2));
        CHECK(!err2.isEmpty());
    }

    if (g_failures == 0) {
        std::printf("all telemetry/diagnostics tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return 1;
}
