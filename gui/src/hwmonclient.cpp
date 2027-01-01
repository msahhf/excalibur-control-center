#include "hwmonclient.h"

#include "util/sensorrange.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileInfoList>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace {

// Board/model codes reported by GET 0x0205 (a2). The mapping comes from the
// vendor application's own switch; an unknown code stays unnamed on purpose.
QString boardName(int id)
{
    switch (id) {
    case 1:
        return QStringLiteral("NLXB");
    case 2:
        return QStringLiteral("NLZD");
    case 3:
        return QStringLiteral("NLZE");
    case 4:
    case 5:
        return QStringLiteral("NLY");
    default:
        return QString();
    }
}

int clampGate(int value)
{
    return (value >= 0 && value <= 2) ? value : 0;
}

} // namespace

HwmonClient::HwmonClient(const QString &basePath)
    : m_basePath(basePath)
{
}

QString HwmonClient::readString(const QString &file) const
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(f.readAll()).trimmed();
}

bool HwmonClient::readLong(const QString &file, long *out) const
{
    const QString s = readString(file);
    if (s.isEmpty())
        return false;
    bool ok = false;
    const long v = s.toLong(&ok);
    if (!ok)
        return false;
    *out = v;
    return true;
}

int HwmonClient::readGate(const QString &file) const
{
    long v = 0;
    if (!readLong(file, &v))
        return 0;
    return clampGate(static_cast<int>(v));
}

ExcWriteResult HwmonClient::writeAttribute(const QString &file, const QByteArray &value) const
{
    const QByteArray path = QFile::encodeName(file);

    // Raw POSIX write: sysfs attributes take one write per call and errno is
    // what tells a refusal (closed gate, read-only attribute, firmware
    // rejection) apart from a plain failure.
    const int fd = ::open(path.constData(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        switch (errno) {
        case EACCES:
        case EPERM:
        case EROFS:
            return ExcWriteResult::PermissionDenied;
        case ENOENT:
        case ENODEV:
            return ExcWriteResult::Unavailable;
        default:
            return ExcWriteResult::Failed;
        }
    }

    const ssize_t written = ::write(fd, value.constData(), static_cast<size_t>(value.size()));
    const int writeErrno = errno;
    ::close(fd);

    if (written != value.size()) {
        if (writeErrno == EIO || writeErrno == EINVAL)
            return ExcWriteResult::Rejected;
        if (writeErrno == EACCES || writeErrno == EPERM)
            return ExcWriteResult::PermissionDenied;
        return ExcWriteResult::Failed;
    }
    return ExcWriteResult::Ok;
}

bool HwmonClient::discover()
{
    m_devicePath.clear();

    const QDir dir(m_basePath);
    const QFileInfoList list =
        dir.entryInfoList(QStringList() << QStringLiteral("hwmon*"),
                          QDir::NoDotAndDotDot | QDir::AllEntries, QDir::Name);

    for (const QFileInfo &fi : list) {
        if (!fi.isDir()) // follows symlinks: /sys/class/hwmon/hwmonN -> device dir
            continue;
        const QString path = fi.absoluteFilePath();
        if (readString(path + QStringLiteral("/name")) == QLatin1String(kDeviceName)) {
            m_devicePath = path;
            return true;
        }
    }
    return false;
}

ExcTelemetry HwmonClient::read() const
{
    ExcTelemetry t;
    if (m_devicePath.isEmpty())
        return t; // deviceFound stays false

    t.deviceFound = true;
    const QString p = m_devicePath + QLatin1Char('/');

    long v = 0;

    // Temperature: millidegree Celsius -> Celsius. A parsed value is only
    // accepted when it is physically plausible; out-of-range stays UNAVAILABLE
    // (the field is left invalid), never clamped.
    if (readLong(p + QStringLiteral("temp1_input"), &v)) {
        const double c = static_cast<double>(v) / 1000.0;
        if (SensorRange::temperatureCelsiusValid(c)) {
            t.cpuTempC = c;
            t.cpuTempValid = true;
        }
    }
    if (readLong(p + QStringLiteral("temp2_input"), &v)) {
        const double c = static_cast<double>(v) / 1000.0;
        if (SensorRange::temperatureCelsiusValid(c)) {
            t.gpuTempC = c;
            t.gpuTempValid = true;
        }
    }
    // Fan: RPM (integer passthrough). Same rule: implausible readings are
    // reported as unavailable rather than shown as real.
    if (readLong(p + QStringLiteral("fan1_input"), &v)) {
        if (SensorRange::fanRpmValid(v)) {
            t.cpuFanRpm = v;
            t.cpuFanValid = true;
        }
    }
    if (readLong(p + QStringLiteral("fan2_input"), &v)) {
        if (SensorRange::fanRpmValid(v)) {
            t.gpuFanRpm = v;
            t.gpuFanValid = true;
        }
    }

    // Labels (fall back to sensible defaults if absent).
    t.cpuTempLabel = readString(p + QStringLiteral("temp1_label"));
    if (t.cpuTempLabel.isEmpty())
        t.cpuTempLabel = QStringLiteral("CPU");
    t.gpuTempLabel = readString(p + QStringLiteral("temp2_label"));
    if (t.gpuTempLabel.isEmpty())
        t.gpuTempLabel = QStringLiteral("GPU");
    t.cpuFanLabel = readString(p + QStringLiteral("fan1_label"));
    if (t.cpuFanLabel.isEmpty())
        t.cpuFanLabel = QStringLiteral("CPU Fan");
    t.gpuFanLabel = readString(p + QStringLiteral("fan2_label"));
    if (t.gpuFanLabel.isEmpty())
        t.gpuFanLabel = QStringLiteral("GPU Fan");

    // Optional board identity: the driver attribute lives on the parent device
    // (hwmonN/device/board_id). A missing file leaves it unset. A code the
    // vendor table does not define (notably 0, returned when the firmware has
    // no such branch) is deliberately NOT reported as a valid board.
    const QString id = readString(p + QStringLiteral("device/board_id"));
    if (!id.isEmpty()) {
        bool ok = false;
        const int code = id.toInt(&ok);
        const QString name = ok ? boardName(code) : QString();
        if (!name.isEmpty()) {
            t.boardId = code;
            t.boardName = name;
            t.boardValid = true;
        }
    }

    // Optional EC power mode. Only the vendor's 0..2 range is reported; anything
    // else stays "unknown" instead of being shown as a guessed profile.
    const QString pm = readString(p + QStringLiteral("device/power_mode"));
    if (!pm.isEmpty()) {
        bool ok = false;
        const int mode = pm.toInt(&ok);
        if (ok && mode >= 0 && mode <= 2) {
            t.powerMode = static_cast<ExcPowerMode>(mode);
            t.powerModeValid = true;
        }
    }

    // Write gates reported by the driver. Missing/invalid = 0 (read-only), so a
    // driver without the safe-write attributes keeps the UI in read-only mode.
    t.powerGate = readGate(p + QStringLiteral("device/power_gate"));
    t.rgbGate = readGate(p + QStringLiteral("device/rgb_gate"));

    // Write-access hint (not the gate): whether this user can open the
    // attribute for writing at all.
    t.powerWritable = ::access(QFile::encodeName(p + QStringLiteral("device/power_mode")).constData(),
                               W_OK) == 0;
    t.rgbWritable = ::access(QFile::encodeName(p + QStringLiteral("device/rgb_commit")).constData(),
                             W_OK) == 0;

    // Firmware-reported keyboard backlight level (0..2). Anything else stays
    // unset rather than being clamped into a fake level.
    const QString kb = readString(p + QStringLiteral("device/kbd_backlight"));
    if (!kb.isEmpty()) {
        bool ok = false;
        const int lvl = kb.toInt(&ok);
        if (ok && lvl >= 0 && lvl <= 2) {
            t.kbdBacklight = lvl;
            t.kbdBacklightValid = true;
        }
    }

    return t;
}

ExcWriteResult HwmonClient::writePowerMode(int mode) const
{
    if (mode < 0 || mode > 2)
        return ExcWriteResult::Invalid;
    if (m_devicePath.isEmpty())
        return ExcWriteResult::Unavailable;

    // Defense in depth: never open the write attribute unless the driver
    // reports an armed power gate (1 = single-shot, 2 = session).
    const int gate = readGate(m_devicePath + QStringLiteral("/device/power_gate"));
    if (gate <= 0)
        return ExcWriteResult::PermissionDenied;

    const QByteArray value = QByteArray::number(mode) + '\n';
    return writeAttribute(m_devicePath + QStringLiteral("/device/power_mode"), value);
}

ExcWriteResult HwmonClient::writeRgb(const Lighting::Command &command) const
{
    if (!Lighting::isValid(command))
        return ExcWriteResult::Invalid;
    if (m_devicePath.isEmpty())
        return ExcWriteResult::Unavailable;

    // Same defense in depth as the power gate: closed/missing gate means no
    // file access at all.
    const int gate = readGate(m_devicePath + QStringLiteral("/device/rgb_gate"));
    if (gate <= 0)
        return ExcWriteResult::PermissionDenied;

    const QString line = Lighting::toSysfsLine(command);
    if (line.isEmpty())
        return ExcWriteResult::Invalid;
    return writeAttribute(m_devicePath + QStringLiteral("/device/rgb_commit"),
                          line.toUtf8());
}

ExcStatus HwmonClient::status(const ExcTelemetry &t) const
{
    if (!t.deviceFound)
        return ExcStatus::Disconnected;
    if (t.cpuTempValid && t.gpuTempValid && t.cpuFanValid && t.gpuFanValid)
        return ExcStatus::Connected;
    return ExcStatus::Degraded;
}
