// Shared Microsoft OAuth 2.0 (Entra ID v2.0 / Microsoft Graph) token reader
// and refresher for Mavernix's native Qt 6 companion apps and shell widgets.

#pragma once

#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

class MicrosoftTokenStore : public QObject
{
    Q_OBJECT

  public:
    using TokenCallback = std::function<void(bool ok, const QString& accessToken, const QString& error)>;

    explicit MicrosoftTokenStore(QObject* parent = nullptr, const QString& oauthPathOverride = QString());

    QString oauthFilePath() const;
    bool reload();
    bool hasToken() const;
    bool oneDriveEnabled() const;
    bool calendarEnabled() const;
    bool setCalendarEnabled(bool enabled);
    bool tasksEnabled() const;
    bool contactsEnabled() const;
    QString accountEmail() const;
    QString accountName() const;
    QString tenant() const;
    QString driveId() const;
    QString driveType() const;

    void ensureValidToken(QNetworkAccessManager& network, TokenCallback done);

  signals:
    void accountChanged();

  private:
    bool saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch);
    QString stateFingerprint() const;
    void setupWatcher();
    void handleWatchedChange();
    void finishPendingCallbacks(bool ok, const QString& accessToken, const QString& error);

    QString m_pathOverride;
    QJsonObject m_oauthJson;
    QString m_clientId;
    QString m_tenant;
    QString m_accessToken;
    QString m_refreshToken;
    qint64 m_expiryEpoch = 0;
    QStringList m_scopes;
    QString m_driveId;
    QString m_driveType;
    bool m_oneDriveEnabled = false;
    bool m_calendarEnabled = false;
    bool m_tasksEnabled = false;
    bool m_contactsEnabled = false;

    bool m_refreshInFlight = false;
    QList<TokenCallback> m_pendingCallbacks;
    QString m_lastFingerprint;
    QFileSystemWatcher m_watcher;
    QTimer m_watchDebounce;
};
