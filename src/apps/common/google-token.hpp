// Shared Google OAuth 2.0 token reader/refresher and interface font helper
// for Mavernix's native Qt 6 companion apps and shell widgets.

#pragma once

#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

class QApplication;
class QUrl;

void applyMavernixInterfaceFont(QApplication& app);
QString resolveMavernixAccentHex();

bool isSafeHttpUrl(const QUrl& url);
bool isSafeHttpsUrl(const QUrl& url);
QUrl buildSafeMailtoUrl(const QString& email);
bool writePrivateAtomicFile(const QString& path, const QByteArray& data, QString* errorOut = nullptr);

class GoogleTokenStore : public QObject
{
    Q_OBJECT

  public:
    using TokenCallback = std::function<void(bool ok, const QString& accessToken, const QString& error)>;

    explicit GoogleTokenStore(QObject* parent = nullptr, const QString& oauthPathOverride = QString());

    QString oauthFilePath() const;
    bool reload();
    bool hasToken() const;
    bool calendarEnabled() const;
    bool setCalendarEnabled(bool enabled);
    bool tasksEnabled() const;
    bool contactsEnabled() const;
    bool hasContactsWriteScope() const;
    QString accountEmail() const;
    QString accountName() const;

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
    QString m_clientSecret;
    QString m_tokenUri;
    QString m_accessToken;
    QString m_refreshToken;
    qint64 m_expiryEpoch = 0;
    bool m_calendarEnabled = false;
    bool m_tasksEnabled = false;
    bool m_contactsEnabled = false;

    bool m_refreshInFlight = false;
    QList<TokenCallback> m_pendingCallbacks;
    QString m_lastFingerprint;
    QFileSystemWatcher m_watcher;
    QTimer m_watchDebounce;
};
