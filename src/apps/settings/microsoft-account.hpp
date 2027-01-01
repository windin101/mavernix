// Microsoft Entra ID v2.0 OAuth 2.0 (public desktop PKCE) credential/token
// management and OneDrive rclone/systemd integration for the Internet Accounts
// Settings pane.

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

namespace MicrosoftAccountUtil
{

struct ClientConfig
{
    QString clientId;
    QString tenant = QStringLiteral("common");

    bool isValid() const;
};

struct AccountState
{
    ClientConfig creds;
    QString accessToken;
    QString refreshToken;
    QString tokenType;
    qint64 expiryEpoch = 0;
    QStringList scopes;
    QString userId;
    QString email;
    QString name;
    QString driveId;
    QString driveType;
    bool oneDriveEnabled = false;
    bool calendarEnabled = true;
    bool tasksEnabled = true;
    bool contactsEnabled = true;
    QString mountDir;

    bool isSignedIn() const { return !refreshToken.isEmpty() || !accessToken.isEmpty(); }
};

struct ProfileInfo
{
    QString id;
    QString displayName;
    QString email;
};

struct DriveInfo
{
    QString driveId;
    QString driveType;
    qint64 usedBytes = 0;
    qint64 totalBytes = 0;
};

bool isValidClientId(const QString& clientId);
bool isValidTenant(const QString& tenant);
QStringList defaultScopes();
QUrl authEndpoint(const QString& tenant);
QUrl tokenEndpoint(const QString& tenant);
QString generateCodeVerifier();
QString computeCodeChallenge(const QString& verifier);
QUrl buildAuthUrl(const ClientConfig& creds, const QString& redirectUri, const QString& state,
                  const QString& codeChallenge, const QStringList& scopes);
bool parseLoopbackCallback(const QByteArray& httpRequest, QString& codeOut, QString& stateOut, QString& errorOut);
bool parseProfileJson(const QByteArray& raw, ProfileInfo& out);
bool parseDriveJson(const QByteArray& raw, DriveInfo& out);
QString formatRcloneOneDriveSection(const QString& remoteName, const AccountState& state);
QString generateOneDriveUnitFile(const QString& remoteName, const QString& mountDir,
                                 const QString& rcloneConfigPath = QString(),
                                 bool encryptedWithSecretService = false);
QString upsertDolphinPlace(const QString& existingXml, const QString& folderPath, const QString& title,
                           const QString& iconName);
QString removeDolphinPlace(const QString& existingXml, const QString& folderPath);
QString formatBytes(qint64 bytes);
bool isMountPointInProcMounts(const QString& mountDir, const QByteArray& procMountsRaw);
bool writePrivateFile(const QString& path, const QByteArray& data, QString& error);

} // namespace MicrosoftAccountUtil

class MicrosoftAccountManager : public QObject
{
    Q_OBJECT

  public:
    explicit MicrosoftAccountManager(QObject* parent = nullptr);
    ~MicrosoftAccountManager() override;

    const MicrosoftAccountUtil::AccountState& state() const { return m_state; }
    bool hasClientCredentials() const { return m_state.creds.isValid(); }
    bool isSignedIn() const { return m_state.isSignedIn(); }
    bool isSignInInProgress() const { return m_signInInProgress; }
    QString mountDir() const;
    QString stateFilePath() const;

    bool loadState();
    bool saveState(QString& error);
    bool configureApp(const QString& clientId, const QString& tenant, QString& error);

    void startSignIn();
    void cancelSignIn();
    void refreshProfileAndQuota();
    void setOneDriveEnabled(bool enabled);
    void remountOneDrive();
    void setServiceToggle(const QString& service, bool enabled);
    void pollDriveStatus();
    void signOut();

  signals:
    void stateChanged();
    void signInProgressChanged(bool inProgress, const QString& status);
    void quotaUpdated(qint64 usedBytes, qint64 totalBytes, const QString& driveType);
    void avatarLoaded(const QPixmap& avatar);
    void driveStatusChanged(bool mounted, const QString& statusText);
    void errorOccurred(const QString& message);

  private:
    void handleLoopbackConnection(QTcpSocket* socket);
    void closeLoopbackServers();
    void exchangeAuthCode(const QString& code, const QString& redirectUri, const QString& verifier);
    void ensureValidAccessToken(std::function<void(bool ok)> done);
    void fetchUserProfile();
    void fetchDriveInfo(std::function<void(bool ok)> done = {});
    void fetchAvatar();
    void enableOneDriveAfterDriveInfo();
    void syncRcloneConfig(bool removeRemote);
    void syncDolphinPlace(bool addPlace);
    void runSystemctl(const QStringList& args, std::function<void(int exitCode, const QString& stderrText)> done);
    QString rcloneConfigPath() const;
    QString unitFilePath() const;
    QString dolphinPlacesPath() const;
    bool isMountPointActive() const;
    void setSignInProgress(bool inProgress, const QString& status);

    MicrosoftAccountUtil::AccountState m_state;
    QNetworkAccessManager m_network;
    QTcpServer* m_server4 = nullptr;
    QTcpServer* m_server6 = nullptr;
    QString m_pendingState;
    QString m_pendingVerifier;
    QString m_pendingRedirectUri;
    bool m_signInInProgress = false;
    QTimer m_drivePollTimer;
    QTimer m_signInTimeoutTimer;
    bool m_rcloneEncrypted = false;
    int m_activeLoopbackSockets = 0;
};
