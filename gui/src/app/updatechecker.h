#pragma once

#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

// Checks the public GitHub releases API for a newer version and reports it.
//
// Privacy: the only request is an unauthenticated GET of the repository's
// "latest release" metadata; nothing about the user or machine is sent. The
// check can be disabled in Settings; EXCALIBUR_NO_UPDATE_CHECK disables it for
// tests/CI. The result is remembered (last check + latest known version).
class UpdateChecker : public QObject
{
    Q_OBJECT

public:
    explicit UpdateChecker(QObject *parent = nullptr);

    // Network check (never blocks). With force=false it is skipped when the
    // setting is off or the last check is younger than 24 h.
    void check(bool force);

signals:
    void updateAvailable(const QString &latest, const QString &current, const QString &url);
    void upToDate(const QString &current);
    void failed(const QString &reason);

private:
    void onReplyFinished(QNetworkReply *reply);

    QNetworkAccessManager *m_net = nullptr;
    QTimer *m_timeout = nullptr;
    QNetworkReply *m_reply = nullptr;
    bool m_inFlight = false;
};
