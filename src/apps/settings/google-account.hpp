// Google OAuth 2.0 credential/token management and Google Drive rclone/systemd
// integration for the Internet Accounts Settings pane.

#pragma once

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <functional>

class QTcpServer;
class QTcpSocket;

namespace GoogleAccountUtil
{

struct ClientCredentials
{
    QString clientId;
    QString clientSecret;
    QString authUri;
    QString tokenUri;

    bool isValid() const { return !clientId.isEmpty() && !clientSecret.isEmpty(); }
};

struct AccountState
{
    ClientCredentials creds;
    QString accessToken;
    QString refreshToken;
    QString tokenType;
    qint64 expiryEpoch = 0;
    QStringList scopes;
    QString email;
    QString name;
    QString pictureUrl;
    bool driveEnabled = false;
    bool calendarEnabled = true;
    bool tasksEnabled = true;
    bool contactsEnabled = true;
    QString mountDir;

    bool isSignedIn() const { return !refreshToken.isEmpty() || !accessToken.isEmpty(); }
};

bool parseClientSecretJson(const QByteArray& raw, ClientCredentials& out, QString& error);
QStringList defaultScopes();
QString generateCodeVerifier();
QString computeCodeChallenge(const QString& verifier);
QUrl buildAuthUrl(const ClientCredentials& creds, const QString& redirectUri, const QString& state,
                  const QString& codeChallenge, const QStringList& scopes);
bool parseLoopbackCallback(const QByteArray& httpRequest, QString& codeOut, QString& stateOut, QString& errorOut);
QString formatRcloneSection(const QString& remoteName, const AccountState& state);
QString upsertRcloneSection(const QString& existingConfig, const QString& remoteName, const QString& newSection);
QString removeRcloneSection(const QString& existingConfig, const QString& remoteName);
QString generateDriveUnitFile(const QString& remoteName, const QString& mountDir,
                              const QString& rcloneConfigPath = QString(),
                              bool encryptedWithSecretService = false);
QString upsertDolphinPlace(const QString& existingXml, const QString& folderPath, const QString& title,
                           const QString& iconName);
QString removeDolphinPlace(const QString& existingXml, const QString& folderPath);
QString formatBytes(qint64 bytes);
bool isMountPointInProcMounts(const QString& mountDir, const QByteArray& procMountsRaw);
bool writePrivateFile(const QString& path, const QByteArray& data, QString& error);

} // namespace GoogleAccountUtil

class GoogleAccountManager : public QObject
{
    Q_OBJECT

  public:
    explicit GoogleAccountManager(QObject* parent = nullptr);
    ~GoogleAccountManager() override;

    const GoogleAccountUtil::AccountState& state() const { return m_state; }
    bool hasClientCredentials() const { return m_state.creds.isValid(); }
    bool isSignedIn() const { return m_state.isSignedIn(); }
    bool isSignInInProgress() const { return m_signInInProgress; }
    QString mountDir() const;
    QString stateFilePath() const;

    bool loadState();
    bool saveState(QString& error);
    bool importClientJsonFile(const QString& path, QString& error);

    void startSignIn();
    void cancelSignIn();
    void refreshProfileAndQuota();
    void setDriveEnabled(bool enabled);
    void remountDrive();
    void setServiceToggle(const QString& service, bool enabled);
    void pollDriveStatus();
    void signOut();

  signals:
    void stateChanged();
    void signInProgressChanged(bool inProgress, const QString& status);
    void quotaUpdated(qint64 usedBytes, qint64 limitBytes, qint64 driveBytes);
    void avatarLoaded(const QPixmap& avatar);
    void driveStatusChanged(bool mounted, const QString& statusText);
    void errorOccurred(const QString& message);

  private:
    void handleLoopbackConnection(QTcpSocket* socket);
    void exchangeAuthCode(const QString& code, const QString& redirectUri, const QString& verifier);
    void ensureValidAccessToken(std::function<void(bool ok)> done);
    void fetchUserInfo();
    void fetchDriveQuota();
    void fetchAvatar(const QString& urlStr);
    void syncRcloneConfig(bool removeRemote);
    void syncDolphinPlace(bool addPlace);
    void runSystemctl(const QStringList& commands, std::function<void(int exitCode, const QString& stderrText)> done);
    QString rcloneConfigPath() const;
    QString unitFilePath() const;
    QString dolphinPlacesPath() const;
    bool isMountPointActive() const;
    void setSignInProgress(bool inProgress, const QString& status);

    GoogleAccountUtil::AccountState m_state;
    QNetworkAccessManager m_network;
    QTcpServer* m_server = nullptr;
    QString m_pendingState;
    QString m_pendingVerifier;
    QString m_pendingRedirectUri;
    bool m_signInInProgress = false;
    QTimer m_drivePollTimer;
    QTimer m_signInTimeoutTimer;
    bool m_rcloneEncrypted = false;
    int m_activeLoopbackSockets = 0;
};
