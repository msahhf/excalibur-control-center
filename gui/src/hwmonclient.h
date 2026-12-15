#pragma once

#include <QString>

// EC power mode reported by the firmware (GET 0x0300, a2 = APMD). The vendor
// tool maps 0/1/2 to its power profiles. This application never sets it, so the
// value is whatever the EC currently holds — often from an earlier session of
// the other OS, or the firmware default.
enum class ExcPowerMode
{
    Unknown = -1,
    HighPerformance = 0,
    Gaming = 1,
    Office = 2
};

// Outcome of a write attempt, so the UI can explain a refusal instead of
// silently doing nothing.
enum class ExcWriteResult
{
    Ok,
    Unavailable,      // no attribute / no device: driver not loaded
    PermissionDenied, // the attribute is read-only (driver loaded without power_write=1)
    Rejected,         // the firmware refused, or the value did not take
    Failed            // anything else
};

// Read-only telemetry snapshot discovered from a Linux hwmon device.
struct ExcTelemetry
{
    bool deviceFound = false; // an hwmon device named "excalibur_g870" exists

    bool cpuTempValid = false;
    bool gpuTempValid = false;
    bool cpuFanValid  = false;
    bool gpuFanValid  = false;

    double cpuTempC = 0.0; // degrees Celsius
    double gpuTempC = 0.0;
    long   cpuFanRpm = 0;  // LIKELY RPM (hwmon fan*_input semantics)
    long   gpuFanRpm = 0;

    QString cpuTempLabel;
    QString gpuTempLabel;
    QString cpuFanLabel;
    QString gpuFanLabel;

    // Optional board/model identity (driver loaded with read_config > 0, one
    // extra read-only GET 0x0205). `boardValid` is set only for a code the
    // vendor table actually defines, so an unsupported/absent branch — which
    // answers 0 — is reported as "not known" instead of a false board name.
    bool boardValid = false;
    int boardId = 0;   // 1 = NLXB, 2 = NLZD, 3 = NLZE, 4/5 = NLY
    QString boardName; // display name for boardId, empty when unknown

    // Optional EC power mode (same driver gate). Unset when the driver does not
    // report it, or reports a value outside the vendor's 0..2 range.
    bool powerModeValid = false;
    ExcPowerMode powerMode = ExcPowerMode::Unknown;
};

enum class ExcStatus
{
    Connected,    // device found + all telemetry readable
    Degraded,     // device found but some telemetry missing/unreadable
    Disconnected  // device not found
};

// Discovers the EXCALIBUR hwmon device by NAME (never by a fixed hwmonN index)
// and reads its telemetry files. Pure userspace, read-only sysfs access.
class HwmonClient
{
public:
    static constexpr const char *kDeviceName = "excalibur_g870";

    // basePath defaults to /sys/class/hwmon; overridable for testing only.
    explicit HwmonClient(const QString &basePath = QStringLiteral("/sys/class/hwmon"));

    // (Re)discover the device whose "name" == kDeviceName. Safe to call repeatedly
    // so the GUI can pick up a module loaded/removed after startup.
    bool discover();

    bool deviceFound() const { return !m_devicePath.isEmpty(); }
    QString devicePath() const { return m_devicePath; }

    // Read telemetry. Never throws; missing/unreadable files yield invalid fields.
    ExcTelemetry read() const;

    // Write the EC power mode (0 = high performance, 1 = gaming, 2 = office).
    // Only succeeds when the driver was loaded with power_write=1, which is the
    // only case in which the attribute is writable; otherwise the kernel
    // refuses and this returns PermissionDenied.
    ExcWriteResult writePowerMode(int mode) const;

    ExcStatus status(const ExcTelemetry &t) const;

private:
    QString readString(const QString &file) const;
    bool readLong(const QString &file, long *out) const;

    QString m_basePath;
    QString m_devicePath; // discovered at runtime; NOT a hardcoded hwmonN
};
