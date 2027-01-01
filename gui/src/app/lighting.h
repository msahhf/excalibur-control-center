#pragma once

#include <QString>
#include <QStringList>

// RGB LED command protocol for the excalibur-wmi driver (SET 0xFB00/0x0100).
//
// This header holds only the pure, testable command model and validation. It
// performs no I/O: the GUI validates before asking HwmonClient to write, and the
// driver re-validates independently before any WMI call.
//
// Note on honesty: the firmware protocol for reading LED state back is NOT
// verified, so the application never claims a color/effect is the hardware's
// current state. A Lighting::Command is a request the user explicitly submits.
namespace Lighting {

// Zone ids from the vendor protocol (a2).
enum class Zone {
    All = 0,
    ZoneC = 3,
    ZoneB = 4,
    ZoneA = 5,
    Keyboard = 6,
    Trunk = 7,
    Logo = 8
};

// Effect ids (mode nibble of LEDData32).
enum class Effect {
    Off = 0,
    Static = 1,
    Breathing = 3,
    ColorfulCycle = 6,
    Ambilight = 7
};

struct Command {
    Zone zone = Zone::All;
    Effect effect = Effect::Static;
    int brightness = 1; // 0..2 (vendor levels: 5% / 50% / 100%)
    int red = 255;      // 0..255
    int green = 0;
    int blue = 0;
};

// The firmware's SET 0x0100 branch (this machine's DSDT, see
// docs/vendor-protocol-audit.md) maps the brightness nibble through a Switch
// with only three cases (0 -> LKBL=2, 1 -> LKBL=0, 2 -> LKBL=1). Any other
// nibble matches no case and leaves LKBL unwritten, so the driver and GUI
// intentionally accept only the three verified levels the vendor app sends.
constexpr int kBrightnessMin = 0;
constexpr int kBrightnessMax = 2;
constexpr int kColorMin = 0;
constexpr int kColorMax = 255;

inline bool isValidZone(Zone z)
{
    switch (z) {
    case Zone::All:
    case Zone::ZoneC:
    case Zone::ZoneB:
    case Zone::ZoneA:
    case Zone::Keyboard:
    case Zone::Trunk:
    case Zone::Logo:
        return true;
    }
    return false;
}

inline bool isValidZoneId(int id)
{
    return isValidZone(static_cast<Zone>(id));
}

inline bool isValidEffect(Effect e)
{
    switch (e) {
    case Effect::Off:
    case Effect::Static:
    case Effect::Breathing:
    case Effect::ColorfulCycle:
    case Effect::Ambilight:
        return true;
    }
    return false;
}

inline bool isValidEffectId(int id)
{
    return isValidEffect(static_cast<Effect>(id));
}

inline bool isValid(const Command &c)
{
    return isValidZone(c.zone) && isValidEffect(c.effect)
           && c.brightness >= kBrightnessMin && c.brightness <= kBrightnessMax
           && c.red >= kColorMin && c.red <= kColorMax
           && c.green >= kColorMin && c.green <= kColorMax
           && c.blue >= kColorMin && c.blue <= kColorMax;
}

// The exact single line written to .../device/rgb_commit:
//   "zone mode brightness r g b\n"
// Returns an empty string for an invalid command (never formats a bad frame).
inline QString toSysfsLine(const Command &c)
{
    if (!isValid(c))
        return QString();
    return QStringLiteral("%1 %2 %3 %4 %5 %6\n")
        .arg(static_cast<int>(c.zone))
        .arg(static_cast<int>(c.effect))
        .arg(c.brightness)
        .arg(c.red)
        .arg(c.green)
        .arg(c.blue);
}

// Parses the sysfs line format ("zone mode brightness r g b") back into a
// Command. Returns false when the text is malformed or any field is outside
// the validated ranges, so an old/corrupt setting can never become a write.
inline bool fromSysfsLine(const QString &line, Command *out)
{
    if (!out)
        return false;
    const QStringList parts = line.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() != 6)
        return false;
    bool ok[6] = {false, false, false, false, false, false};
    const int v[6] = {parts[0].toInt(&ok[0]), parts[1].toInt(&ok[1]), parts[2].toInt(&ok[2]),
                      parts[3].toInt(&ok[3]), parts[4].toInt(&ok[4]), parts[5].toInt(&ok[5])};
    for (bool b : ok)
        if (!b)
            return false;
    Command c;
    c.zone = static_cast<Zone>(v[0]);
    c.effect = static_cast<Effect>(v[1]);
    c.brightness = v[2];
    c.red = v[3];
    c.green = v[4];
    c.blue = v[5];
    if (!isValid(c))
        return false;
    *out = c;
    return true;
}

inline QString zoneToken(Zone z)
{
    switch (z) {
    case Zone::All: return QStringLiteral("All");
    case Zone::ZoneA: return QStringLiteral("Zone A");
    case Zone::ZoneB: return QStringLiteral("Zone B");
    case Zone::ZoneC: return QStringLiteral("Zone C");
    case Zone::Keyboard: return QStringLiteral("Keyboard");
    case Zone::Trunk: return QStringLiteral("Trunk");
    case Zone::Logo: return QStringLiteral("Logo");
    }
    return QString();
}

inline QString effectToken(Effect e)
{
    switch (e) {
    case Effect::Off: return QStringLiteral("Off");
    case Effect::Static: return QStringLiteral("Static");
    case Effect::Breathing: return QStringLiteral("Breathing");
    case Effect::ColorfulCycle: return QStringLiteral("Colorful cycle");
    case Effect::Ambilight: return QStringLiteral("Ambilight");
    }
    return QString();
}

} // namespace Lighting
