#include "app/updatechecker.h"

#include "app/usersettings.h"
#include "app/version.h"
#include "util/versioncompare.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace {
constexpr char kReleasesLatestUrl[] =
    "https://api.github.com/repos/msahhf/excalibur-control-center/releases/latest";
}

UpdateChecker::UpdateChecker(QObject *parent)
    : QObject(parent), m_net(new QNetworkAccessManager(this)), m_timeout(new QTimer(this))
{
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this]() {
        if (m_reply && m_inFlight)
            m_reply->abort();
    });
}

void UpdateChecker::check(bool force)
{
    if (!qEnvironmentVariableIsEmpty("EXCALIBUR_NO_UPDATE_CHECK"))
        return;
    if (m_inFlight)
        return;

    UserSettings &us = UserSettings::instance();
    if (!force && !us.checkUpdates())
        return;

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && us.lastUpdateCheckMs() > 0
        && now - us.lastUpdateCheckMs() < 24LL * 60 * 60 * 1000)
        return; // recent enough; the cached latestVersion is shown by the UI

    QNetworkRequest req{QUrl(QString::fromLatin1(kReleasesLatestUrl))};
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("excalibur-control-center/%1")
                      .arg(QString::fromLatin1(AppVersion::string())));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    m_inFlight = true;
    m_reply = m_net->get(req);
    connect(m_reply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        m_inFlight = false;
        m_timeout->stop();
        onReplyFinished(reply);
        if (reply)
            reply->deleteLater();
    });
    m_timeout->start(10000);
}

void UpdateChecker::onReplyFinished(QNetworkReply *reply)
{
    if (!reply)
        return;
    UserSettings &us = UserSettings::instance();
    const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int status = statusAttr.isValid() ? statusAttr.toInt() : 0;
    if (status != 200) {
        emit failed(reply->errorString());
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
    if (!doc.isObject()) {
        emit failed(tr("Invalid update response"));
        return;
    }
    const QJsonObject obj = doc.object();
    const QString tag = obj.value(QStringLiteral("tag_name")).toString();
    QString url = obj.value(QStringLiteral("html_url")).toString();
    if (tag.isEmpty()) {
        emit failed(tr("Invalid update response"));
        return;
    }
    if (url.isEmpty())
        url = QStringLiteral("https://github.com/msahhf/excalibur-control-center/releases/latest");

    QString latest = tag.trimmed();
    if (latest.startsWith(QLatin1Char('v')) || latest.startsWith(QLatin1Char('V')))
        latest.remove(0, 1);

    us.setLastUpdateCheckMs(QDateTime::currentMSecsSinceEpoch());
    us.setLatestVersion(latest);

    const QString current = QString::fromLatin1(AppVersion::string());
    if (compareVersionStrings(latest, current) > 0)
        emit updateAvailable(latest, current, url);
    else
        emit upToDate(current);
}
