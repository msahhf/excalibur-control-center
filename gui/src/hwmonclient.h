#pragma once

#include <QByteArray>
#include <QString>

#include "app/lighting.h"

// EC power mode reported by the firmware (GET 0x0300, a2 = APMD). The vendor
// tool maps 0/1/2 to its power profiles. Reading needs the driver's opt-in
// read_config gate; writing needs the separate power_write gate (default off).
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
    Invalid,          // the requested value/command failed validation
    Unavailable,      // no attribute / no device: driver not loaded
    PermissionDenied, // write gate closed (or attribute read-only)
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

    // Write gates reported by the driver (0 = off, 1 = single-shot armed,
    // 2 = session armed). Always 0 when the attribute is missing, so the UI
    // stays read-only unless the driver explicitly reports an armed gate.
    int powerGate = 0;
    int rgbGate = 0;

    // Current keyboard backlight level read from the firmware (GET 0x0200 a6;
    // 0..2). Unset when the attribute is missing or reports another value.
    bool kbdBacklightValid = false;
    int kbdBacklight = 0;

    // Whether THIS process may write the gated attribute (access(W_OK)). The
    // driver gate is the security boundary; this only lets the UI explain a
    // missing udev group grant before the user presses Apply.
    bool powerWritable = false;
    bool rgbWritable = false;
};

enum class ExcStatus
{
    Connected,    // device found + all telemetry readable
    Degraded,     // device found but some telemetry missing/unreadable
    Disconnected  // device not found
};

// Discovers the EXCALIBUR hwmon device by NAME (never by a fixed hwmonN index)
// and reads its telemetry files. Pure userspace, read-only sysfs access for
// telemetry; writes happen only through explicit methods that are refused when
// the driver's write gate is closed (0) — defense in depth on top of the
// driver's own gate check.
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
    // Returns Invalid for out-of-range input, PermissionDenied when the driver
    // reports the power gate closed (or the attribute is read-only), and Ok only
    // after the driver accepted and verified the write.
    ExcWriteResult writePowerMode(int mode) const;

    // Send one RGB LED command. Validates the command first; then checks the
    // driver's rgb gate; only an armed gate can reach the write attribute.
    ExcWriteResult writeRgb(const Lighting::Command &command) const;

    ExcStatus status(const ExcTelemetry &t) const;

private:
    QString readString(const QString &file) const;
    bool readLong(const QString &file, long *out) const;
    int readGate(const QString &file) const;
    ExcWriteResult writeAttribute(const QString &file, const QByteArray &value) const;

    QString m_basePath;
    QString m_devicePath; // discovered at runtime; NOT a hardcoded hwmonN
};
