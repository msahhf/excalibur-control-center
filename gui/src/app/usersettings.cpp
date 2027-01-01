#include "usersettings.h"

#include "app/identity.h"

namespace {
constexpr char kKeyTheme[] = "theme";
constexpr char kKeyUnit[] = "temperatureUnit";
constexpr char kKeyRefresh[] = "refreshIntervalMs";
constexpr char kKeyLanguage[] = "language";
constexpr char kKeyLastRgb[] = "lighting/lastCommand";
constexpr char kKeyCheckUpdates[] = "updates/enabled";
constexpr char kKeyLastCheck[] = "updates/lastCheckMs";
constexpr char kKeyLatestVersion[] = "updates/latestVersion";
} // namespace

UserSettings &UserSettings::instance()
{
    static UserSettings s;
    return s;
}

UserSettings::UserSettings(QObject *parent)
    : QObject(parent),
      m_settings(AppIdentity::organization(), AppIdentity::desktopId())
{
    load();
}

void UserSettings::load()
{
    // Validate everything read from disk; unknown/corrupt values fall back.
    m_theme = themeFromString(m_settings.value(kKeyTheme, themeToString(AppTheme::System)).toString());
    m_unit = tempUnitFromString(m_settings.value(kKeyUnit, tempUnitToString(Units::TemperatureUnit::Celsius)).toString());

    bool ok = false;
    const int refresh = m_settings.value(kKeyRefresh, kDefaultRefreshMs).toInt(&ok);
    m_refreshMs = (ok && isRefreshValid(refresh)) ? refresh : kDefaultRefreshMs;

    // Missing key (older configs) or an unknown value -> System, which means
    // "follow the operating system language" (see main.cpp).
    m_language = languageFromString(
        m_settings.value(kKeyLanguage, languageToString(Language::System)).toString());

    m_lastRgb = m_settings.value(kKeyLastRgb, QString()).toString();

    m_checkUpdates = m_settings.value(kKeyCheckUpdates, true).toBool();
    m_lastUpdateCheckMs = m_settings.value(kKeyLastCheck, 0).toLongLong();
    m_latestVersion = m_settings.value(kKeyLatestVersion, QString()).toString();
}

void UserSettings::setCheckUpdates(bool enabled)
{
    if (m_checkUpdates == enabled)
        return;
    m_checkUpdates = enabled;
    m_settings.setValue(kKeyCheckUpdates, enabled);
    m_settings.sync();
}

void UserSettings::setLastUpdateCheckMs(qint64 ms)
{
    m_lastUpdateCheckMs = ms;
    m_settings.setValue(kKeyLastCheck, ms);
    m_settings.sync();
}

void UserSettings::setLatestVersion(const QString &v)
{
    if (m_latestVersion == v)
        return;
    m_latestVersion = v;
    m_settings.setValue(kKeyLatestVersion, v);
    m_settings.sync();
}

void UserSettings::setLightingLastCommand(const QString &line)
{
    if (m_lastRgb == line)
        return;
    m_lastRgb = line;
    m_settings.setValue(kKeyLastRgb, line);
    m_settings.sync();
}

void UserSettings::setTheme(AppTheme theme, bool persist)
{
    if (m_theme == theme)
        return;
    m_theme = theme;
    if (persist) {
        m_settings.setValue(kKeyTheme, themeToString(theme));
        m_settings.sync();
    }
    emit themeChanged();
}

void UserSettings::setTempUnit(Units::TemperatureUnit unit, bool persist)
{
    if (m_unit == unit)
        return;
    m_unit = unit;
    if (persist) {
        m_settings.setValue(kKeyUnit, tempUnitToString(unit));
        m_settings.sync();
    }
    emit tempUnitChanged();
}

void UserSettings::setRefreshMs(int ms, bool persist)
{
    if (!isRefreshValid(ms) || m_refreshMs == ms)
        return;
    m_refreshMs = ms;
    if (persist) {
        m_settings.setValue(kKeyRefresh, ms);
        m_settings.sync();
    }
    emit refreshMsChanged();
}

void UserSettings::setLanguage(Language language, bool persist)
{
    if (m_language == language)
        return;
    m_language = language;
    if (persist) {
        m_settings.setValue(kKeyLanguage, languageToString(language));
        m_settings.sync();
    }
    emit languageChanged();
}

void UserSettings::resetToDefaults()
{
    setTheme(AppTheme::System);
    setTempUnit(Units::TemperatureUnit::Celsius);
    setRefreshMs(kDefaultRefreshMs);
    setLanguage(Language::System);
    setLightingLastCommand(QString());
    setCheckUpdates(true);
    setLastUpdateCheckMs(0);
    setLatestVersion(QString());
}

UserSettings::AppTheme UserSettings::themeFromString(const QString &s)
{
    const QString v = s.trimmed().toLower();
    if (v == QLatin1String("light"))
        return AppTheme::Light;
    if (v == QLatin1String("dark"))
        return AppTheme::Dark;
    return AppTheme::System; // default / invalid
}

Units::TemperatureUnit UserSettings::tempUnitFromString(const QString &s)
{
    return s.trimmed().toLower() == QLatin1String("fahrenheit") ? Units::TemperatureUnit::Fahrenheit
                                                                : Units::TemperatureUnit::Celsius;
}

QString UserSettings::themeToString(AppTheme theme)
{
    switch (theme) {
    case AppTheme::Light: return QStringLiteral("light");
    case AppTheme::Dark: return QStringLiteral("dark");
    case AppTheme::System: break;
    }
    return QStringLiteral("system");
}

QString UserSettings::tempUnitToString(Units::TemperatureUnit unit)
{
    return Units::isFahrenheit(unit) ? QStringLiteral("fahrenheit") : QStringLiteral("celsius");
}

UserSettings::Language UserSettings::languageFromString(const QString &s)
{
    const QString v = s.trimmed().toLower();
    if (v == QLatin1String("en"))
        return Language::English;
    if (v == QLatin1String("tr"))
        return Language::Turkish;
    if (v == QLatin1String("de"))
        return Language::German;
    if (v == QLatin1String("es"))
        return Language::Spanish;
    return Language::System; // default / invalid
}

QString UserSettings::languageToString(Language language)
{
    switch (language) {
    case Language::English: return QStringLiteral("en");
    case Language::Turkish: return QStringLiteral("tr");
    case Language::German: return QStringLiteral("de");
    case Language::Spanish: return QStringLiteral("es");
    case Language::System: break;
    }
    return QStringLiteral("system");
}

QVector<int> UserSettings::refreshOptions()
{
    return {1000, 2000, 5000, 10000};
}

bool UserSettings::isRefreshValid(int ms)
{
    return refreshOptions().contains(ms);
}
