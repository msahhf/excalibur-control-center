// Unit tests for the read-only hwmon layer (HwmonClient) against a synthetic
// sysfs tree in a temporary directory. No hardware, no root, no /sys access:
// the base path is injected and removed after the test.
//
//   ctest --test-dir <build> --output-on-failure

#include <cstdio>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "hwmonclient.h"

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

    if (g_failures == 0) {
        std::printf("all hwmon tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return 1;
}
