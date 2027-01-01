// Shared Microsoft OAuth 2.0 (Entra ID v2.0 / Microsoft Graph) token reader
// and refresher for Mavernix's native Qt 6 companion apps.

#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>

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

  private:
    bool saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch);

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
};
