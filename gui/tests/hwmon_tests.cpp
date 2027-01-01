// Unit tests for the read-only hwmon layer (HwmonClient) against a synthetic
// sysfs tree in a temporary directory. No hardware, no root, no /sys access:
// the base path is injected and removed after the test.
//
//   ctest --test-dir <build> --output-on-failure

#include <cstdio>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "app/lighting.h"
#include "hwmonclient.h"

#include <sys/stat.h>
#include <unistd.h>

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

void checkNear(double got, double want, double eps, const char *expr, int line)
{
    const double diff = got - want;
    if (diff > eps || diff < -eps) {
        std::fprintf(stderr, "FAIL (line %d): %s -> got %.6f want %.6f\n", line, expr, got, want);
        ++g_failures;
    }
}

} // namespace

#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_STR(got, want) checkStr((got), (want), __LINE__)
#define CHECK_NEAR(got, want) checkNear((got), (want), 1e-9, #got " == " #want, __LINE__)

namespace {

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(content) == content.size();
}

QString makeDevice(const QString &base, const QString &name)
{
    const QString dir = base + QLatin1Char('/') + name;
    QDir().mkpath(dir);
    writeFile(dir + QStringLiteral("/name"), "excalibur_g870\n");
    return dir;
}

} // namespace

int main()
{
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        std::fprintf(stderr, "FAIL: could not create temporary directory\n");
        return 1;
    }
    const QString base = tmp.path();

    // --- no device: honest Disconnected state ---------------------------------
    {
        HwmonClient client(base);
        CHECK(!client.discover());
        CHECK(!client.deviceFound());
        CHECK(client.devicePath().isEmpty());
        const ExcTelemetry t = client.read();
        CHECK(!t.deviceFound);
        CHECK(!t.cpuTempValid);
        CHECK(!t.gpuTempValid);
        CHECK(!t.cpuFanValid);
        CHECK(!t.gpuFanValid);
        CHECK(client.status(t) == ExcStatus::Disconnected);
    }

    // --- unrelated hwmon entries are ignored; discovery is by name ------------
    {
        QDir().mkpath(base + QStringLiteral("/hwmon0"));
        writeFile(base + QStringLiteral("/hwmon0/name"), "k10temp\n");
        QDir().mkpath(base + QStringLiteral("/not-a-dir"));
        HwmonClient client(base);
        CHECK(!client.discover());
    }

    // --- a full synthetic device in a non-zero index (hwmon2) -----------------
    const QString dev = makeDevice(base, QStringLiteral("hwmon2"));
    CHECK(writeFile(dev + QStringLiteral("/temp1_input"), "52000\n"));
    CHECK(writeFile(dev + QStringLiteral("/temp2_input"), "61000\n"));
    CHECK(writeFile(dev + QStringLiteral("/fan1_input"), "1500\n"));
    CHECK(writeFile(dev + QStringLiteral("/fan2_input"), "1800\n"));
    CHECK(writeFile(dev + QStringLiteral("/temp1_label"), "Package\n"));
    CHECK(writeFile(dev + QStringLiteral("/fan2_label"), "GPU fan\n"));

    {
        HwmonClient client(base);
        CHECK(client.discover());
        CHECK(client.deviceFound());
        CHECK_STR(client.devicePath(), dev.toUtf8().constData());

        const ExcTelemetry t = client.read();
        CHECK(t.deviceFound);
        CHECK(t.cpuTempValid);
        CHECK(t.gpuTempValid);
        CHECK(t.cpuFanValid);
        CHECK(t.gpuFanValid);
        CHECK_NEAR(t.cpuTempC, 52.0);
        CHECK_NEAR(t.gpuTempC, 61.0);
        CHECK(t.cpuFanRpm == 1500);
        CHECK(t.gpuFanRpm == 1800);
        CHECK_STR(t.cpuTempLabel, "Package");
        CHECK_STR(t.gpuTempLabel, "GPU");       // fallback
        CHECK_STR(t.cpuFanLabel, "CPU Fan");    // fallback
        CHECK_STR(t.gpuFanLabel, "GPU fan");    // provided label
        CHECK(client.status(t) == ExcStatus::Connected);
    }

    // --- implausible / malformed readings become unavailable, never clamped ---
    {
        CHECK(writeFile(dev + QStringLiteral("/temp1_input"), "-5000\n"));   // below 0 C
        CHECK(writeFile(dev + QStringLiteral("/temp2_input"), "not-a-number\n"));
        CHECK(writeFile(dev + QStringLiteral("/fan1_input"), "999999\n"));   // > 30000 RPM
        CHECK(writeFile(dev + QStringLiteral("/fan2_input"), "0\n"));        // 0 is valid

        HwmonClient client(base);
        CHECK(client.discover());
        const ExcTelemetry t = client.read();
        CHECK(t.deviceFound);
        CHECK(!t.cpuTempValid);
        CHECK_NEAR(t.cpuTempC, 0.0);      // untouched default, not clamped
        CHECK(!t.gpuTempValid);
        CHECK(!t.cpuFanValid);
        CHECK(t.cpuFanRpm == 0);
        CHECK(t.gpuFanValid);
        CHECK(t.gpuFanRpm == 0);
        CHECK(client.status(t) == ExcStatus::Degraded);
    }

    // --- boundary values are accepted inclusively ------------------------------
    {
        CHECK(writeFile(dev + QStringLiteral("/temp1_input"), "0\n"));
        CHECK(writeFile(dev + QStringLiteral("/temp2_input"), "150000\n"));
        CHECK(writeFile(dev + QStringLiteral("/fan1_input"), "30000\n"));
        CHECK(writeFile(dev + QStringLiteral("/fan2_input"), "0\n"));

        HwmonClient client(base);
        CHECK(client.discover());
        const ExcTelemetry t = client.read();
        CHECK(t.cpuTempValid);
        CHECK_NEAR(t.cpuTempC, 0.0);
        CHECK(t.gpuTempValid);
        CHECK_NEAR(t.gpuTempC, 150.0);
        CHECK(t.cpuFanValid && t.cpuFanRpm == 30000);
        CHECK(t.gpuFanValid && t.gpuFanRpm == 0);
        CHECK(client.status(t) == ExcStatus::Connected);
    }

    // --- partial device (no temp2/fan2): Degraded, existing values still read -
    {
        QDir().remove(dev + QStringLiteral("/temp2_input"));
        QDir().remove(dev + QStringLiteral("/fan2_input"));
        HwmonClient client(base);
        CHECK(client.discover());
        const ExcTelemetry t = client.read();
        CHECK(t.deviceFound);
        CHECK(t.cpuTempValid);
        CHECK(!t.gpuTempValid);
        CHECK(t.cpuFanValid);
        CHECK(!t.gpuFanValid);
        CHECK(client.status(t) == ExcStatus::Degraded);
    }

    // --- re-discovery adapts to a moved hwmon index and to removal ------------
    {
        const QString dev3 = base + QStringLiteral("/hwmon3");
        QDir().rename(dev, dev3);
        HwmonClient client(base);
        CHECK(client.discover());
        CHECK_STR(client.devicePath(), dev3.toUtf8().constData());

        QDir(dev3).removeRecursively();
        CHECK(!client.discover());
        CHECK(!client.deviceFound());
        const ExcTelemetry t = client.read();
        CHECK(!t.deviceFound);
        CHECK(client.status(t) == ExcStatus::Disconnected);
    }

    // --- optional board id / power mode / write gates --------------------------
    {
        QTemporaryDir tmp2;
        CHECK(tmp2.isValid());
        const QString root = tmp2.path();
        const QString dir = makeDevice(root, QStringLiteral("hwmon0"));
        CHECK(writeFile(dir + QStringLiteral("/temp1_input"), "52000\n"));
        CHECK(writeFile(dir + QStringLiteral("/temp2_input"), "61000\n"));
        CHECK(writeFile(dir + QStringLiteral("/fan1_input"), "1500\n"));
        CHECK(writeFile(dir + QStringLiteral("/fan2_input"), "1800\n"));

        const QString devDir = dir + QStringLiteral("/device");
        CHECK(QDir().mkpath(devDir));
        CHECK(writeFile(devDir + QStringLiteral("/board_id"), "1\n"));
        CHECK(writeFile(devDir + QStringLiteral("/power_mode"), "1\n"));
        CHECK(writeFile(devDir + QStringLiteral("/power_gate"), "0\n"));
        CHECK(writeFile(devDir + QStringLiteral("/rgb_gate"), "0\n"));
        // Attribute files exist (like sysfs); an empty rgb_commit is the target.
        CHECK(writeFile(devDir + QStringLiteral("/rgb_commit"), ""));

        HwmonClient client(root);
        CHECK(client.discover());

        ExcTelemetry t = client.read();
        CHECK(t.boardValid);
        CHECK(t.boardId == 1);
        CHECK_STR(t.boardName, "NLXB");
        CHECK(t.powerModeValid);
        CHECK(t.powerMode == ExcPowerMode::Gaming);
        CHECK(t.powerGate == 0);
        CHECK(t.rgbGate == 0);
        CHECK(!t.kbdBacklightValid); // attribute absent -> unset

        // Firmware keyboard backlight level: valid 0..2 only.
        CHECK(writeFile(devDir + QStringLiteral("/kbd_backlight"), "1\n"));
        t = client.read();
        CHECK(t.kbdBacklightValid);
        CHECK(t.kbdBacklight == 1);
        CHECK(writeFile(devDir + QStringLiteral("/kbd_backlight"), "2\n"));
        t = client.read();
        CHECK(t.kbdBacklightValid && t.kbdBacklight == 2);
        CHECK(writeFile(devDir + QStringLiteral("/kbd_backlight"), "3\n"));
        t = client.read();
        CHECK(!t.kbdBacklightValid);
        CHECK(writeFile(devDir + QStringLiteral("/kbd_backlight"), "x\n"));
        t = client.read();
        CHECK(!t.kbdBacklightValid);

        // Gate closed (default): no write is attempted at all, files stay intact.
        CHECK(client.writePowerMode(2) == ExcWriteResult::PermissionDenied);
        CHECK(writeFile(devDir + QStringLiteral("/power_mode"), "1\n"));
        Lighting::Command cmd;
        cmd.zone = Lighting::Zone::ZoneA;
        cmd.effect = Lighting::Effect::Static;
        cmd.brightness = 2;
        cmd.red = 255;
        cmd.green = 0;
        cmd.blue = 128;
        CHECK(client.writeRgb(cmd) == ExcWriteResult::PermissionDenied);
        {
            QFile untouched(devDir + QStringLiteral("/rgb_commit"));
            CHECK(untouched.open(QIODevice::ReadOnly));
            CHECK(untouched.readAll().isEmpty());
        }

        // Invalid input is rejected before the gate or the filesystem is touched.
        CHECK(writeFile(devDir + QStringLiteral("/power_gate"), "1\n"));
        CHECK(writeFile(devDir + QStringLiteral("/rgb_gate"), "1\n"));
        CHECK(client.writePowerMode(-1) == ExcWriteResult::Invalid);
        CHECK(client.writePowerMode(3) == ExcWriteResult::Invalid);
        CHECK(writeFile(devDir + QStringLiteral("/power_mode"), "1\n"));

        Lighting::Command bad = cmd;
        bad.zone = static_cast<Lighting::Zone>(1); // not on the whitelist
        CHECK(client.writeRgb(bad) == ExcWriteResult::Invalid);
        bad = cmd;
        bad.effect = static_cast<Lighting::Effect>(2);
        CHECK(client.writeRgb(bad) == ExcWriteResult::Invalid);
        bad = cmd;
        bad.brightness = 3;
        CHECK(client.writeRgb(bad) == ExcWriteResult::Invalid);
        bad = cmd;
        bad.red = 256;
        CHECK(client.writeRgb(bad) == ExcWriteResult::Invalid);
        bad = cmd;
        bad.blue = -1;
        CHECK(client.writeRgb(bad) == ExcWriteResult::Invalid);
        CHECK(client.writePowerMode(3) == ExcWriteResult::Invalid);
        // Invalid attempts must not consume a real single-shot gate; here we
        // simply verify the power_mode content is unchanged.
        QFile pm(devDir + QStringLiteral("/power_mode"));
        CHECK(pm.open(QIODevice::ReadOnly));
        CHECK_STR(QString::fromUtf8(pm.readAll()), "1\n");
        pm.close();

        // Armed gate: a valid write reaches the attribute with the exact value.
        CHECK(client.writePowerMode(2) == ExcWriteResult::Ok);
        QFile pm2(devDir + QStringLiteral("/power_mode"));
        CHECK(pm2.open(QIODevice::ReadOnly));
        CHECK_STR(QString::fromUtf8(pm2.readAll()), "2\n");
        pm2.close();

        CHECK(client.writeRgb(cmd) == ExcWriteResult::Ok);
        QFile rgbFile(devDir + QStringLiteral("/rgb_commit"));
        CHECK(rgbFile.open(QIODevice::ReadOnly));
        CHECK_STR(QString::fromUtf8(rgbFile.readAll()), "5 1 2 255 0 128\n");
        rgbFile.close();

        // Simulated kill switch / single-shot consumption: the driver resets
        // the gate to 0; the client re-reads the gate and refuses without
        // touching the attribute.
        CHECK(writeFile(devDir + QStringLiteral("/power_gate"), "0\n"));
        CHECK(writeFile(devDir + QStringLiteral("/rgb_gate"), "0\n"));
        CHECK(client.writePowerMode(0) == ExcWriteResult::PermissionDenied);
        CHECK(client.writeRgb(cmd) == ExcWriteResult::PermissionDenied);
        QFile pm3(devDir + QStringLiteral("/power_mode"));
        CHECK(pm3.open(QIODevice::ReadOnly));
        CHECK_STR(QString::fromUtf8(pm3.readAll()), "2\n");
        pm3.close();

        // An out-of-range gate value is treated as closed (safe default), and a
        // missing gate attribute is closed too.
        CHECK(writeFile(devDir + QStringLiteral("/power_gate"), "3\n"));
        CHECK(writeFile(devDir + QStringLiteral("/rgb_gate"), "garbage\n"));
        t = client.read();
        CHECK(t.powerGate == 0);
        CHECK(t.rgbGate == 0);
        CHECK(client.writePowerMode(0) == ExcWriteResult::PermissionDenied);
        CHECK(QFile::remove(devDir + QStringLiteral("/power_gate")));
        CHECK(client.writePowerMode(0) == ExcWriteResult::PermissionDenied);

        // Missing write attribute with an armed gate reports Unavailable.
        CHECK(writeFile(devDir + QStringLiteral("/rgb_gate"), "2\n"));
        CHECK(QFile::remove(devDir + QStringLiteral("/rgb_commit")));
        CHECK(client.writeRgb(cmd) == ExcWriteResult::Unavailable);

        // Read-only attribute with an armed gate maps to PermissionDenied
        // (skipped when the suite runs as root, where 0444 is still writable).
        if (geteuid() != 0) {
            CHECK(writeFile(devDir + QStringLiteral("/power_gate"), "2\n"));
            CHECK(writeFile(devDir + QStringLiteral("/power_mode"), "1\n"));
            CHECK(::chmod(QFile::encodeName(devDir + QStringLiteral("/power_mode")).constData(),
                          S_IRUSR | S_IRGRP | S_IROTH) == 0);
            CHECK(client.writePowerMode(0) == ExcWriteResult::PermissionDenied);
            CHECK(::chmod(QFile::encodeName(devDir + QStringLiteral("/power_mode")).constData(),
                          S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH) == 0);
        }

        // Unknown / out-of-range board and power values never become labels.
        CHECK(writeFile(devDir + QStringLiteral("/board_id"), "9\n"));
        CHECK(writeFile(devDir + QStringLiteral("/power_mode"), "3\n"));
        t = client.read();
        CHECK(!t.boardValid);
        CHECK(t.boardName.isEmpty());
        CHECK(!t.powerModeValid);
        CHECK(t.powerMode == ExcPowerMode::Unknown);
    }

    if (g_failures == 0) {
        std::printf("all hwmon tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return 1;
}
