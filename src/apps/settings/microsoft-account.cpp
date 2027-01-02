#include "microsoft-account.hpp"
#include "oauth-common.hpp"
#include "secret-store.hpp"

#include <QBuffer>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimeZone>
#include <QUrlQuery>

#include <memory>

namespace
{

const char* const kMicrosoftHost = "login.microsoftonline.com";
const char* const kSecretService = "microsoft-oauth";
const char* const kSecretAccount = "default";
const char* const kSecretLabel = "Mavernix Microsoft Account";
const char* const kRcloneSecretService = "mavernix-rclone-onedrive";
const char* const kRemoteName = "mavernix-onedrive";
const char* const kUnitName = "mavernix-onedrive.service";
constexpr int kSignInTimeoutMs = 5 * 60 * 1000;
constexpr int kLoopbackSocketTimeoutMs = 10 * 1000;
constexpr int kMaxLoopbackRequestBytes = 16 * 1024;
constexpr int kMaxActiveLoopbackSockets = 8;
constexpr qint64 kMaxAvatarBytes = 4 * 1024 * 1024;

bool isAllowedLoopbackHost(const QByteArray& rawRequest, quint16 port)
{
    const QList<QByteArray> lines = rawRequest.split('\n');
    for (int i = 1; i < lines.size(); ++i)
    {
        const QByteArray line = lines.at(i).trimmed();
        if (line.isEmpty())
        {
            break;
        }
        if (line.toLower().startsWith("host:"))
        {
            const QByteArray host = line.mid(5).trimmed().toLower();
            const QByteArray p = QByteArray::number(port);
            return host == ("localhost:" + p) || host == ("127.0.0.1:" + p) || host == ("[::1]:" + p);
        }
    }
    return false;
}

bool isAllowedMicrosoftTokenUrl(const QUrl& url)
{
    return url.isValid() && url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 &&
           url.host().compare(QLatin1String(kMicrosoftHost), Qt::CaseInsensitive) == 0 &&
           url.path().endsWith(QStringLiteral("/oauth2/v2.0/token"));
}

QByteArray buildHttpResponse(int statusCode, const QByteArray& reason, const QByteArray& body)
{
    return "HTTP/1.1 " + QByteArray::number(statusCode) + " " + reason +
           "\r\nContent-Type: text/html; charset=utf-8\r\n"
           "X-Content-Type-Options: nosniff\r\n"
           "Referrer-Policy: no-referrer\r\n"
           "Cache-Control: no-store\r\n"
           "Connection: close\r\n"
           "Content-Length: " +
           QByteArray::number(body.size()) + "\r\n\r\n" + body;
}

} // namespace

namespace MicrosoftAccountUtil
{

bool ClientConfig::isValid() const
{
    return isValidClientId(clientId) && isValidTenant(tenant);
}

bool isValidClientId(const QString& clientId)
{
    if (clientId.contains(QLatin1Char('\n')) || clientId.contains(QLatin1Char('\r')))
    {
        return false;
    }
    static const QRegularExpression kUuidRe(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    return kUuidRe.match(clientId.trimmed()).hasMatch();
}

bool isValidTenant(const QString& tenant)
{
    const QString t = tenant.trimmed();
    if (t.isEmpty() || t.contains(QStringLiteral("..")))
    {
        return false;
    }
    if (t == QLatin1String("common") || t == QLatin1String("consumers") || t == QLatin1String("organizations"))
    {
        return true;
    }
    if (isValidClientId(t))
    {
        return true;
    }
    static const QRegularExpression kDomainRe(
        QStringLiteral("^[a-zA-Z0-9]([a-zA-Z0-9-]*[a-zA-Z0-9])?(\\.[a-zA-Z0-9]([a-zA-Z0-9-]*[a-zA-Z0-9])?)+$"));
    return kDomainRe.match(t).hasMatch();
}

QStringList defaultScopes()
{
    return {
        QStringLiteral("openid"),
        QStringLiteral("profile"),
        QStringLiteral("email"),
        QStringLiteral("offline_access"),
        QStringLiteral("User.Read"),
        QStringLiteral("Calendars.ReadWrite"),
        QStringLiteral("Tasks.ReadWrite"),
        QStringLiteral("Contacts.ReadWrite"),
        QStringLiteral("Files.ReadWrite"),
    };
}

QUrl authEndpoint(const QString& tenant)
{
    if (!isValidTenant(tenant))
    {
        return QUrl();
    }
    QUrl url;
    url.setScheme(QStringLiteral("https"));
    url.setHost(QLatin1String(kMicrosoftHost));
    url.setPath(QStringLiteral("/%1/oauth2/v2.0/authorize").arg(tenant.trimmed()));
    return url;
}

QUrl tokenEndpoint(const QString& tenant)
{
    if (!isValidTenant(tenant))
    {
        return QUrl();
    }
    QUrl url;
    url.setScheme(QStringLiteral("https"));
    url.setHost(QLatin1String(kMicrosoftHost));
    url.setPath(QStringLiteral("/%1/oauth2/v2.0/token").arg(tenant.trimmed()));
    return url;
}

QString generateCodeVerifier()
{
    return OAuthCommon::generateCodeVerifier();
}

QString computeCodeChallenge(const QString& verifier)
{
    return OAuthCommon::computeCodeChallenge(verifier);
}

QUrl buildAuthUrl(const ClientConfig& creds, const QString& redirectUri, const QString& state,
                  const QString& codeChallenge, const QStringList& scopes)
{
    if (!creds.isValid())
    {
        return QUrl();
    }
    QUrl url = authEndpoint(creds.tenant);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), creds.clientId.trimmed());
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    query.addQueryItem(QStringLiteral("response_mode"), QStringLiteral("query"));
    query.addQueryItem(QStringLiteral("scope"), (scopes.isEmpty() ? defaultScopes() : scopes).join(QLatin1Char(' ')));
    query.addQueryItem(QStringLiteral("state"), state);
    query.addQueryItem(QStringLiteral("code_challenge"), codeChallenge);
    query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("select_account"));
    url.setQuery(query);
    return url;
}

bool parseLoopbackCallback(const QByteArray& httpRequest, QString& codeOut, QString& stateOut, QString& errorOut)
{
    codeOut.clear();
    stateOut.clear();
    errorOut.clear();

    const int lineEnd = httpRequest.indexOf("\r\n");
    const QByteArray firstLine = lineEnd >= 0 ? httpRequest.left(lineEnd) : httpRequest;
    const QList<QByteArray> parts = firstLine.split(' ');
    if (parts.size() < 2 || parts.at(0) != "GET" || !parts.at(1).startsWith('/'))
    {
        errorOut = QStringLiteral("Invalid HTTP callback request.");
        return false;
    }

    const QUrl url(QStringLiteral("http://localhost") + QString::fromUtf8(parts.at(1)));
    const QString path = url.path();
    if (path != QLatin1String("/") && path != QLatin1String("/callback"))
    {
        errorOut = QStringLiteral("Unexpected callback path.");
        return false;
    }

    const QUrlQuery query(url);
    stateOut = query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
    const QString err = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
    if (!err.isEmpty())
    {
        QString rawDesc = query.queryItemValue(QStringLiteral("error_description"), QUrl::FullyEncoded);
        rawDesc.replace(QLatin1Char('+'), QLatin1Char(' '));
        const QString desc = QUrl::fromPercentEncoding(rawDesc.toUtf8());
        errorOut = desc.isEmpty() ? err : QStringLiteral("%1: %2").arg(err, desc);
        return false;
    }

    codeOut = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
    if (codeOut.isEmpty() || stateOut.isEmpty())
    {
        errorOut = QStringLiteral("Missing authorization code or state parameter.");
        return false;
    }
    return true;
}

bool parseProfileJson(const QByteArray& raw, ProfileInfo& out)
{
    out = ProfileInfo();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return false;
    }
    const QJsonObject obj = doc.object();
    out.id = obj.value(QStringLiteral("id")).toString().trimmed();
    out.displayName = obj.value(QStringLiteral("displayName")).toString().trimmed();
    out.email = obj.value(QStringLiteral("mail")).toString().trimmed();
    if (out.email.isEmpty())
    {
        out.email = obj.value(QStringLiteral("userPrincipalName")).toString().trimmed();
    }
    return !out.id.isEmpty() || !out.email.isEmpty() || !out.displayName.isEmpty();
}

bool parseDriveJson(const QByteArray& raw, DriveInfo& out)
{
    out = DriveInfo();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return false;
    }
    const QJsonObject obj = doc.object();
    out.driveId = obj.value(QStringLiteral("id")).toString().trimmed();
    out.driveType = obj.value(QStringLiteral("driveType")).toString().trimmed();
    const QJsonObject quota = obj.value(QStringLiteral("quota")).toObject();
    out.usedBytes = quota.value(QStringLiteral("used")).toVariant().toLongLong();
    out.totalBytes = quota.value(QStringLiteral("total")).toVariant().toLongLong();
    return !out.driveId.isEmpty() || out.totalBytes > 0;
}

QString formatRcloneOneDriveSection(const QString& remoteName, const AccountState& state)
{
    QJsonObject tokenObj;
    tokenObj.insert(QStringLiteral("access_token"), state.accessToken);
    tokenObj.insert(QStringLiteral("token_type"),
                    state.tokenType.isEmpty() ? QStringLiteral("Bearer") : state.tokenType);
    tokenObj.insert(QStringLiteral("refresh_token"), state.refreshToken);
    const qint64 exp = state.expiryEpoch > 0 ? state.expiryEpoch : (QDateTime::currentSecsSinceEpoch() + 300);
    tokenObj.insert(QStringLiteral("expiry"),
                    QDateTime::fromSecsSinceEpoch(exp, QTimeZone::UTC).toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ")));
    const QString tokenJson = QString::fromUtf8(QJsonDocument(tokenObj).toJson(QJsonDocument::Compact));

    const QString tenant = isValidTenant(state.creds.tenant) ? state.creds.tenant.trimmed() : QStringLiteral("common");
    QString out = QStringLiteral("[%1]\ntype = onedrive\nclient_id = %2\nauth_url = %3\ntoken_url = %4\n")
                      .arg(OAuthCommon::stripNewlines(remoteName), OAuthCommon::stripNewlines(state.creds.clientId),
                           authEndpoint(tenant).toString(QUrl::FullyEncoded),
                           tokenEndpoint(tenant).toString(QUrl::FullyEncoded));
    if (!state.driveId.trimmed().isEmpty())
    {
        out += QStringLiteral("drive_id = %1\n").arg(OAuthCommon::stripNewlines(state.driveId.trimmed()));
    }
    if (!state.driveType.trimmed().isEmpty())
    {
        out += QStringLiteral("drive_type = %1\n").arg(OAuthCommon::stripNewlines(state.driveType.trimmed()));
    }
    out += QStringLiteral("token = %1\n").arg(OAuthCommon::stripNewlines(tokenJson));
    return out;
}

QString generateOneDriveUnitFile(const QString& remoteName, const QString& mountDir,
                                 const QString& rcloneConfigPath, bool encryptedWithSecretService)
{
    const QString escapedDir = OAuthCommon::escapeSystemdArg(OAuthCommon::normalizedLocalDir(mountDir));
    QString configFlag;
    if (!rcloneConfigPath.trimmed().isEmpty())
    {
        configFlag = QStringLiteral(" --config \"%1\"")
                         .arg(OAuthCommon::escapeSystemdArg(QDir::cleanPath(rcloneConfigPath.trimmed())));
    }
    QString envLine;
    if (encryptedWithSecretService)
    {
        envLine = QStringLiteral(
            "Environment=\"RCLONE_PASSWORD_COMMAND=/usr/bin/secret-tool lookup service %1 account %2\"\n")
                      .arg(QLatin1String(kRcloneSecretService), QLatin1String(kSecretAccount));
    }
    return QStringLiteral(
               "[Unit]\n"
               "Description=Microsoft OneDrive mount via rclone (%1)\n"
               "After=network-online.target\n"
               "Wants=network-online.target\n"
               "\n"
               "[Service]\n"
               "Type=notify\n"
               "%4"
               "ExecStartPre=/usr/bin/mkdir -p \"%2\"\n"
               "ExecStart=/usr/bin/rclone%3 mount %1: \"%2\" --vfs-cache-mode full --vfs-cache-max-age 24h "
               "--vfs-cache-max-size 2G --dir-cache-time 5m --poll-interval 1m\n"
               "ExecStop=/usr/bin/fusermount3 -uz \"%2\"\n"
               "Restart=on-failure\n"
               "RestartSec=5\n"
               "\n"
               "[Install]\n"
               "WantedBy=default.target\n")
        .arg(OAuthCommon::stripNewlines(remoteName), escapedDir, configFlag, envLine);
}

QString upsertDolphinPlace(const QString& existingXml, const QString& folderPath, const QString& title,
                           const QString& iconName)
{
    return OAuthCommon::upsertDolphinPlace(existingXml, folderPath, title, iconName,
                                             QStringLiteral("mavernix-onedrive"));
}

QString removeDolphinPlace(const QString& existingXml, const QString& folderPath)
{
    return OAuthCommon::removeDolphinPlace(existingXml, folderPath);
}

QString formatBytes(qint64 bytes)
{
    return OAuthCommon::formatBytes(bytes);
}

bool isMountPointInProcMounts(const QString& mountDir, const QByteArray& procMountsRaw)
{
    return OAuthCommon::isMountPointInProcMounts(mountDir, procMountsRaw);
}

bool writePrivateFile(const QString& path, const QByteArray& data, QString& error)
{
    return OAuthCommon::writePrivateAtomicFile(path, data, &error);
}

} // namespace MicrosoftAccountUtil

MicrosoftAccountManager::MicrosoftAccountManager(QObject* parent) : QObject(parent)
{
    m_state.mountDir = QDir::homePath() + QStringLiteral("/OneDrive");
    m_drivePollTimer.setInterval(4000);
    connect(&m_drivePollTimer, &QTimer::timeout, this, &MicrosoftAccountManager::pollDriveStatus);

    m_signInTimeoutTimer.setSingleShot(true);
    m_signInTimeoutTimer.setInterval(kSignInTimeoutMs);
    connect(&m_signInTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (m_signInInProgress)
        {
            cancelSignIn();
            emit errorOccurred(QStringLiteral("Microsoft sign-in timed out after 5 minutes. Please try again."));
        }
    });

    loadState();
    if (m_state.oneDriveEnabled)
    {
        m_drivePollTimer.start();
    }
}

MicrosoftAccountManager::~MicrosoftAccountManager()
{
    closeLoopbackServers();
}

QString MicrosoftAccountManager::mountDir() const
{
    return m_state.mountDir.isEmpty() ? (QDir::homePath() + QStringLiteral("/OneDrive")) : m_state.mountDir;
}

QString MicrosoftAccountManager::stateFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/microsoft-oauth.json");
}

QString MicrosoftAccountManager::rcloneConfigPath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/rclone-onedrive.conf");
}

QString MicrosoftAccountManager::unitFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/systemd/user/") + QLatin1String(kUnitName);
}

QString MicrosoftAccountManager::dolphinPlacesPath() const
{
    return QDir::homePath() + QStringLiteral("/.local/share/user-places.xbel");
}

bool MicrosoftAccountManager::loadState()
{
    QJsonObject obj;
    if (!OAuthCommon::loadOAuthStateMerged(stateFilePath(), QLatin1String(kSecretService), QLatin1String(kSecretAccount),
                                           QLatin1String(kSecretLabel), obj))
    {
        return false;
    }

    m_state.creds.clientId = obj.value(QStringLiteral("client_id")).toString().trimmed();
    const QString tenant = obj.value(QStringLiteral("tenant")).toString(QStringLiteral("common")).trimmed();
    m_state.creds.tenant = MicrosoftAccountUtil::isValidTenant(tenant) ? tenant : QStringLiteral("common");
    m_state.accessToken = obj.value(QStringLiteral("access_token")).toString();
    m_state.refreshToken = obj.value(QStringLiteral("refresh_token")).toString();
    m_state.tokenType = obj.value(QStringLiteral("token_type")).toString(QStringLiteral("Bearer"));
    m_state.expiryEpoch = obj.value(QStringLiteral("expiry_epoch")).toVariant().toLongLong();
    m_state.scopes = obj.value(QStringLiteral("scopes")).toVariant().toStringList();
    m_state.userId = obj.value(QStringLiteral("user_id")).toString();
    m_state.email = obj.value(QStringLiteral("email")).toString();
    m_state.name = obj.value(QStringLiteral("name")).toString();
    m_state.driveId = obj.value(QStringLiteral("drive_id")).toString();
    m_state.driveType = obj.value(QStringLiteral("drive_type")).toString();
    m_state.oneDriveEnabled = obj.value(QStringLiteral("onedrive_enabled")).toBool(false);
    m_state.calendarEnabled = obj.value(QStringLiteral("calendar_enabled")).toBool(true);
    m_state.tasksEnabled = obj.value(QStringLiteral("tasks_enabled")).toBool(true);
    m_state.contactsEnabled = obj.value(QStringLiteral("contacts_enabled")).toBool(true);
    const QString dir = obj.value(QStringLiteral("mount_dir")).toString().trimmed();
    m_state.mountDir = dir.isEmpty() ? (QDir::homePath() + QStringLiteral("/OneDrive")) : dir;
    return true;
}

bool MicrosoftAccountManager::saveState(QString& error)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("client_id"), m_state.creds.clientId);
    obj.insert(QStringLiteral("tenant"), m_state.creds.tenant);
    obj.insert(QStringLiteral("access_token"), m_state.accessToken);
    obj.insert(QStringLiteral("refresh_token"), m_state.refreshToken);
    obj.insert(QStringLiteral("token_type"),
               m_state.tokenType.isEmpty() ? QStringLiteral("Bearer") : m_state.tokenType);
    obj.insert(QStringLiteral("expiry_epoch"), m_state.expiryEpoch);
    obj.insert(QStringLiteral("scopes"), QJsonArray::fromStringList(m_state.scopes));
    obj.insert(QStringLiteral("user_id"), m_state.userId);
    obj.insert(QStringLiteral("email"), m_state.email);
    obj.insert(QStringLiteral("name"), m_state.name);
    obj.insert(QStringLiteral("drive_id"), m_state.driveId);
    obj.insert(QStringLiteral("drive_type"), m_state.driveType);
    obj.insert(QStringLiteral("onedrive_enabled"), m_state.oneDriveEnabled);
    obj.insert(QStringLiteral("calendar_enabled"), m_state.calendarEnabled);
    obj.insert(QStringLiteral("tasks_enabled"), m_state.tasksEnabled);
    obj.insert(QStringLiteral("contacts_enabled"), m_state.contactsEnabled);
    obj.insert(QStringLiteral("mount_dir"), mountDir());

    return OAuthCommon::saveOAuthStateProtected(stateFilePath(), QLatin1String(kSecretService),
                                                QLatin1String(kSecretAccount), QLatin1String(kSecretLabel), obj,
                                                &error);
}

bool MicrosoftAccountManager::configureApp(const QString& clientId, const QString& tenant, QString& error)
{
    const QString cid = clientId.trimmed();
    const QString ten = tenant.trimmed().isEmpty() ? QStringLiteral("common") : tenant.trimmed();

    if (!MicrosoftAccountUtil::isValidClientId(cid))
    {
        error = QStringLiteral("Application (Client) ID must be a valid UUID (e.g. 12345678-1234-1234-1234-123456789abc).");
        return false;
    }
    if (!MicrosoftAccountUtil::isValidTenant(ten))
    {
        error = QStringLiteral("Tenant must be 'common', 'consumers', 'organizations', a Tenant UUID, or a domain name.");
        return false;
    }

    const auto previousCreds = m_state.creds;
    m_state.creds.clientId = cid;
    m_state.creds.tenant = ten;
    if (!saveState(error))
    {
        m_state.creds = previousCreds;
        return false;
    }
    emit stateChanged();
    return true;
}

void MicrosoftAccountManager::setSignInProgress(bool inProgress, const QString& status)
{
    m_signInInProgress = inProgress;
    if (inProgress)
    {
        m_signInTimeoutTimer.start();
    }
    else
    {
        m_signInTimeoutTimer.stop();
    }
    emit signInProgressChanged(inProgress, status);
}

void MicrosoftAccountManager::closeLoopbackServers()
{
    if (m_server4)
    {
        m_server4->close();
        m_server4->deleteLater();
        m_server4 = nullptr;
    }
    if (m_server6)
    {
        m_server6->close();
        m_server6->deleteLater();
        m_server6 = nullptr;
    }
}

void MicrosoftAccountManager::startSignIn()
{
    if (!m_state.creds.isValid())
    {
        emit errorOccurred(QStringLiteral("Configure a Microsoft Entra Application (Client) ID first."));
        return;
    }

    cancelSignIn();

    quint16 port = 0;
    QString bindErr;
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        m_server4 = new QTcpServer(this);
        if (!m_server4->listen(QHostAddress::LocalHost, 0))
        {
            bindErr = m_server4->errorString();
            closeLoopbackServers();
            emit errorOccurred(QStringLiteral("Could not start local OAuth callback server: %1").arg(bindErr));
            return;
        }
        port = m_server4->serverPort();

        m_server6 = new QTcpServer(this);
        if (m_server6->listen(QHostAddress::LocalHostIPv6, port))
        {
            break;
        }
        const auto err6 = m_server6->serverError();
        m_server6->deleteLater();
        m_server6 = nullptr;
        if (err6 != QAbstractSocket::AddressInUseError)
        {
            break;
        }
        // Retry ephemeral port if another listener holds [::1]:port.
        closeLoopbackServers();
        port = 0;
    }
    if (!m_server4 || port == 0)
    {
        closeLoopbackServers();
        emit errorOccurred(QStringLiteral("Could not bind a free loopback port for Microsoft sign-in."));
        return;
    }
    connect(m_server4, &QTcpServer::newConnection, this, [this]() {
        while (m_server4 && m_server4->hasPendingConnections())
        {
            handleLoopbackConnection(m_server4->nextPendingConnection());
        }
    });
    if (m_server6)
    {
        connect(m_server6, &QTcpServer::newConnection, this, [this]() {
            while (m_server6 && m_server6->hasPendingConnections())
            {
                handleLoopbackConnection(m_server6->nextPendingConnection());
            }
        });
    }

    m_pendingRedirectUri = QStringLiteral("http://localhost:%1").arg(port);
    m_pendingState = MicrosoftAccountUtil::generateCodeVerifier();
    m_pendingVerifier = MicrosoftAccountUtil::generateCodeVerifier();
    const QString challenge = MicrosoftAccountUtil::computeCodeChallenge(m_pendingVerifier);
    const QUrl url = MicrosoftAccountUtil::buildAuthUrl(m_state.creds, m_pendingRedirectUri, m_pendingState, challenge,
                                                        MicrosoftAccountUtil::defaultScopes());

    setSignInProgress(true, QStringLiteral("Waiting for Microsoft sign-in in your browser…"));
    if (!QDesktopServices::openUrl(url))
    {
        cancelSignIn();
        emit errorOccurred(QStringLiteral("Could not open your web browser for Microsoft sign-in."));
    }
}

void MicrosoftAccountManager::cancelSignIn()
{
    closeLoopbackServers();
    m_pendingState.clear();
    m_pendingVerifier.clear();
    m_pendingRedirectUri.clear();
    if (m_signInInProgress)
    {
        setSignInProgress(false, QString());
    }
}

void MicrosoftAccountManager::handleLoopbackConnection(QTcpSocket* socket)
{
    if (!socket)
    {
        return;
    }
    if (m_activeLoopbackSockets >= kMaxActiveLoopbackSockets)
    {
        socket->abort();
        socket->deleteLater();
        return;
    }
    ++m_activeLoopbackSockets;
    auto buffer = std::make_shared<QByteArray>();
    auto handled = std::make_shared<bool>(false);
    auto* timeout = new QTimer(socket);
    timeout->setSingleShot(true);
    timeout->setInterval(kLoopbackSocketTimeoutMs);
    connect(timeout, &QTimer::timeout, socket, [socket]() { socket->abort(); });
    timeout->start();

    connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
        m_activeLoopbackSockets = qMax(0, m_activeLoopbackSockets - 1);
        socket->deleteLater();
    });
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled, timeout]() {
        if (*handled)
        {
            return;
        }
        buffer->append(socket->readAll());
        if (buffer->size() > kMaxLoopbackRequestBytes)
        {
            *handled = true;
            timeout->stop();
            socket->write(buildHttpResponse(400, "Bad Request", "Request too large."));
            socket->disconnectFromHost();
            return;
        }
        if (!buffer->contains("\r\n\r\n"))
        {
            return;
        }

        const quint16 boundPort = m_server4 ? m_server4->serverPort() : 0;
        if (boundPort == 0 || !isAllowedLoopbackHost(*buffer, boundPort))
        {
            *handled = true;
            timeout->stop();
            socket->write(buildHttpResponse(400, "Bad Request", "Invalid Host header."));
            socket->disconnectFromHost();
            return;
        }

        // Ignore unrelated browser requests (e.g. /favicon.ico, /robots.txt) without aborting sign-in.
        const int lineEnd = buffer->indexOf("\r\n");
        const QByteArray firstLine = lineEnd >= 0 ? buffer->left(lineEnd) : *buffer;
        const QList<QByteArray> parts = firstLine.split(' ');
        if (parts.size() < 2 || parts.at(0) != "GET" || !parts.at(1).startsWith('/'))
        {
            *handled = true;
            timeout->stop();
            socket->write(buildHttpResponse(400, "Bad Request", "Invalid HTTP request."));
            socket->disconnectFromHost();
            return;
        }
        const QUrl reqUrl(QStringLiteral("http://localhost") + QString::fromUtf8(parts.at(1)));
        if (reqUrl.path() != QLatin1String("/") && reqUrl.path() != QLatin1String("/callback"))
        {
            *handled = true;
            timeout->stop();
            socket->write(buildHttpResponse(404, "Not Found", ""));
            socket->disconnectFromHost();
            return;
        }

        *handled = true;
        timeout->stop();

        QString code;
        QString state;
        QString err;
        if (!MicrosoftAccountUtil::parseLoopbackCallback(*buffer, code, state, err))
        {
            socket->write(buildHttpResponse(
                400, "Bad Request",
                "<html><body style='font-family:sans-serif;padding:2em'><h2>Microsoft sign-in failed</h2><p>" +
                    err.toHtmlEscaped().toUtf8() + "</p><p>You can close this tab.</p></body></html>"));
            socket->disconnectFromHost();
            return;
        }

        if (m_pendingState.isEmpty() || !OAuthCommon::constantTimeEquals(state.toUtf8(), m_pendingState.toUtf8()))
        {
            socket->write(buildHttpResponse(
                400, "Bad Request",
                "<html><body style='font-family:sans-serif;padding:2em'><h2>Security check failed</h2>"
                "<p>State mismatch. Please retry sign-in from System Settings.</p></body></html>"));
            socket->disconnectFromHost();
            return;
        }

        socket->write(buildHttpResponse(
            200, "OK",
            "<html><body style='font-family:sans-serif;padding:2em'><h2>Signed in to Microsoft</h2>"
            "<p>You can close this tab and return to System Settings.</p></body></html>"));
        socket->disconnectFromHost();

        const QString redirectUri = m_pendingRedirectUri;
        const QString verifier = m_pendingVerifier;
        closeLoopbackServers();
        m_pendingState.clear();
        m_pendingVerifier.clear();
        m_pendingRedirectUri.clear();
        exchangeAuthCode(code, redirectUri, verifier);
    });
}

void MicrosoftAccountManager::exchangeAuthCode(const QString& code, const QString& redirectUri, const QString& verifier)
{
    const QUrl url = MicrosoftAccountUtil::tokenEndpoint(m_state.creds.tenant);
    if (!isAllowedMicrosoftTokenUrl(url))
    {
        setSignInProgress(false, QString());
        emit errorOccurred(QStringLiteral("Invalid Microsoft token endpoint."));
        return;
    }

    setSignInProgress(true, QStringLiteral("Completing Microsoft sign-in…"));

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("client_id"), m_state.creds.clientId.trimmed());
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    form.addQueryItem(QStringLiteral("code_verifier"), verifier);
    form.addQueryItem(QStringLiteral("scope"), MicrosoftAccountUtil::defaultScopes().join(QLatin1Char(' ')));

    QNetworkRequest req = OAuthCommon::makeHardenedRequest(url, QString(), 15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QNetworkReply* reply = m_network.post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    OAuthCommon::attachResponseSizeLimit(reply, 256 * 1024);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError err = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (err != QNetworkReply::NoError)
        {
            const QJsonDocument errDoc = QJsonDocument::fromJson(body);
            const QString desc = errDoc.isObject()
                                     ? errDoc.object().value(QStringLiteral("error_description")).toString()
                                     : QString();
            setSignInProgress(false, QString());
            emit errorOccurred(desc.isEmpty() ? QStringLiteral("Token exchange failed: %1").arg(errStr)
                                              : QStringLiteral("Token exchange failed: %1").arg(desc));
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject())
        {
            setSignInProgress(false, QString());
            emit errorOccurred(QStringLiteral("Invalid JSON returned by Microsoft token endpoint."));
            return;
        }

        const QJsonObject obj = doc.object();
        const QString access = obj.value(QStringLiteral("access_token")).toString();
        const QString refresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        const QString scopeStr = obj.value(QStringLiteral("scope")).toString();

        if (access.isEmpty())
        {
            setSignInProgress(false, QString());
            emit errorOccurred(QStringLiteral("Microsoft did not return an access token."));
            return;
        }

        m_state.accessToken = access;
        if (!refresh.isEmpty())
        {
            m_state.refreshToken = refresh;
        }
        m_state.tokenType = obj.value(QStringLiteral("token_type")).toString(QStringLiteral("Bearer"));
        m_state.expiryEpoch = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);
        m_state.scopes = scopeStr.isEmpty()
                             ? MicrosoftAccountUtil::defaultScopes()
                             : scopeStr.split(QLatin1Char(' '), Qt::SkipEmptyParts);

        QString saveErr;
        if (!saveState(saveErr))
        {
            setSignInProgress(false, QString());
            emit errorOccurred(saveErr);
            return;
        }

        setSignInProgress(false, QString());
        emit stateChanged();
        refreshProfileAndQuota();
    });
}

void MicrosoftAccountManager::ensureValidAccessToken(std::function<void(bool ok)> done)
{
    if (!isSignedIn())
    {
        if (done)
        {
            done(false);
        }
        return;
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_state.accessToken.isEmpty() && m_state.expiryEpoch > now + 60)
    {
        if (done)
        {
            done(true);
        }
        return;
    }

    if (m_state.refreshToken.isEmpty() || !m_state.creds.isValid())
    {
        if (done)
        {
            done(!m_state.accessToken.isEmpty());
        }
        return;
    }

    const QUrl url = MicrosoftAccountUtil::tokenEndpoint(m_state.creds.tenant);
    if (!isAllowedMicrosoftTokenUrl(url))
    {
        if (done)
        {
            done(false);
        }
        return;
    }

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    form.addQueryItem(QStringLiteral("client_id"), m_state.creds.clientId.trimmed());
    form.addQueryItem(QStringLiteral("refresh_token"), m_state.refreshToken);
    const QStringList scopes = m_state.scopes.isEmpty() ? MicrosoftAccountUtil::defaultScopes() : m_state.scopes;
    form.addQueryItem(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));

    QNetworkRequest req = OAuthCommon::makeHardenedRequest(url, QString(), 15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QNetworkReply* reply = m_network.post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    OAuthCommon::attachResponseSizeLimit(reply, 256 * 1024);
    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError err = reply->error();
        reply->deleteLater();

        if (err != QNetworkReply::NoError)
        {
            if (done)
            {
                done(false);
            }
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject())
        {
            if (done)
            {
                done(false);
            }
            return;
        }
        const QJsonObject obj = doc.object();
        const QString access = obj.value(QStringLiteral("access_token")).toString();
        const QString refresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        if (access.isEmpty())
        {
            if (done)
            {
                done(false);
            }
            return;
        }
        m_state.accessToken = access;
        if (!refresh.isEmpty())
        {
            m_state.refreshToken = refresh;
        }
        m_state.expiryEpoch = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);
        OAuthCommon::updateOAuthTokenLocked(stateFilePath(), QLatin1String(kSecretService),
                                            QLatin1String(kSecretAccount), QLatin1String(kSecretLabel),
                                            m_state.accessToken, m_state.refreshToken, m_state.expiryEpoch);
        if (done)
        {
            done(true);
        }
    });
}

void MicrosoftAccountManager::refreshProfileAndQuota()
{
    ensureValidAccessToken([this](bool ok) {
        if (!ok)
        {
            return;
        }
        fetchUserProfile();
        fetchDriveInfo();
        fetchAvatar();
    });
}

void MicrosoftAccountManager::fetchUserProfile()
{
    QNetworkRequest req = OAuthCommon::makeHardenedRequest(
        QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me?$select=id,displayName,mail,userPrincipalName")),
        m_state.accessToken, 10000);
    QNetworkReply* reply = m_network.get(req);
    OAuthCommon::attachResponseSizeLimit(reply, 256 * 1024);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray body = reply->read(1024 * 1024 + 1);
        const bool ok = (reply->error() == QNetworkReply::NoError) && body.size() <= 1024 * 1024;
        reply->deleteLater();
        if (!ok)
        {
            return;
        }
        MicrosoftAccountUtil::ProfileInfo info;
        if (MicrosoftAccountUtil::parseProfileJson(body, info))
        {
            m_state.userId = info.id;
            m_state.name = info.displayName;
            m_state.email = info.email;
            QString err;
            saveState(err);
            emit stateChanged();
        }
    });
}

void MicrosoftAccountManager::fetchDriveInfo(std::function<void(bool ok)> done)
{
    QNetworkRequest req = OAuthCommon::makeHardenedRequest(
        QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/drive?$select=id,driveType,quota")),
        m_state.accessToken, 10000);
    QNetworkReply* reply = m_network.get(req);
    OAuthCommon::attachResponseSizeLimit(reply, 256 * 1024);
    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        const QByteArray body = reply->read(1024 * 1024 + 1);
        const bool ok = (reply->error() == QNetworkReply::NoError) && body.size() <= 1024 * 1024;
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (!ok)
        {
            if (done)
            {
                done(false);
            }
            else if (m_state.oneDriveEnabled)
            {
                emit errorOccurred(QStringLiteral("Could not query OneDrive info: %1").arg(errStr));
            }
            return;
        }
        MicrosoftAccountUtil::DriveInfo info;
        if (!MicrosoftAccountUtil::parseDriveJson(body, info))
        {
            if (done)
            {
                done(false);
            }
            return;
        }
        const bool driveChanged = (m_state.driveId != info.driveId || m_state.driveType != info.driveType);
        if (!info.driveId.isEmpty())
        {
            m_state.driveId = info.driveId;
        }
        if (!info.driveType.isEmpty())
        {
            m_state.driveType = info.driveType;
        }
        QString err;
        saveState(err);
        if (driveChanged && m_state.oneDriveEnabled)
        {
            syncRcloneConfig(false);
        }
        emit quotaUpdated(info.usedBytes, info.totalBytes, m_state.driveType);
        emit stateChanged();
        if (done)
        {
            done(true);
        }
    });
}

void MicrosoftAccountManager::fetchAvatar()
{
    QNetworkRequest req = OAuthCommon::makeHardenedRequest(
        QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/photo/$value")), m_state.accessToken, 10000);
    QNetworkReply* reply = m_network.get(req);
    auto buf = std::make_shared<QByteArray>();
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, this, [reply, buf, tooLarge]() {
        if (*tooLarge)
        {
            return;
        }
        const QVariant lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
        if (lenVar.isValid() && lenVar.toLongLong() > kMaxAvatarBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
            return;
        }
        buf->append(reply->readAll());
        if (buf->size() > kMaxAvatarBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, buf, tooLarge]() {
        if (!*tooLarge)
        {
            buf->append(reply->readAll());
            if (buf->size() > kMaxAvatarBytes)
            {
                *tooLarge = true;
                buf->clear();
            }
        }
        const bool ok = !*tooLarge && (reply->error() == QNetworkReply::NoError) && !buf->isEmpty();
        reply->deleteLater();
        if (!ok)
        {
            return;
        }
        QBuffer imgBuf(buf.get());
        if (!imgBuf.open(QIODevice::ReadOnly))
        {
            return;
        }
        QImageReader reader(&imgBuf);
        const QByteArray fmt = reader.format().toLower();
        if (fmt != "png" && fmt != "jpeg" && fmt != "jpg" && fmt != "webp")
        {
            return;
        }
        const QSize sz = reader.size();
        if (sz.isValid() && (sz.width() > 4096 || sz.height() > 4096))
        {
            return;
        }
        const QImage img = reader.read();
        if (!img.isNull())
        {
            emit avatarLoaded(QPixmap::fromImage(img));
        }
    });
}

void MicrosoftAccountManager::syncRcloneConfig(bool removeRemote)
{
    auto syncUnitIfNeeded = [this]() {
        if (!m_state.oneDriveEnabled)
        {
            return;
        }
        const QString desired = MicrosoftAccountUtil::generateOneDriveUnitFile(
            QLatin1String(kRemoteName), mountDir(), rcloneConfigPath(), m_rcloneEncrypted);
        QString current;
        QFile existingUnit(unitFilePath());
        if (existingUnit.open(QIODevice::ReadOnly))
        {
            current = QString::fromUtf8(existingUnit.readAll());
            existingUnit.close();
        }
        if (current != desired)
        {
            QString unitErr;
            if (MicrosoftAccountUtil::writePrivateFile(unitFilePath(), desired.toUtf8(), unitErr))
            {
                runSystemctl({QStringLiteral("--user"), QStringLiteral("daemon-reload")}, nullptr);
            }
        }
    };

    if (removeRemote)
    {
        QFile::remove(rcloneConfigPath());
        SecretStore::clearSecret(QLatin1String(kRcloneSecretService), QLatin1String(kSecretAccount));
        m_rcloneEncrypted = false;
        return;
    }

    const QString section = MicrosoftAccountUtil::formatRcloneOneDriveSection(QLatin1String(kRemoteName), m_state);
    QString err;
    if (!OAuthCommon::writeEncryptedRcloneConfig(
            rcloneConfigPath(), QLatin1String(kRcloneSecretService), QLatin1String(kSecretAccount),
            QStringLiteral("Mavernix OneDrive rclone config"), section, m_rcloneEncrypted, &err))
    {
        if (!err.isEmpty())
        {
            emit errorOccurred(err);
        }
        return;
    }
    syncUnitIfNeeded();
}

void MicrosoftAccountManager::syncDolphinPlace(bool addPlace)
{
    QString existing;
    QFile file(dolphinPlacesPath());
    if (file.open(QIODevice::ReadOnly))
    {
        existing = QString::fromUtf8(file.readAll());
        file.close();
    }

    const QString updated = addPlace
                                ? MicrosoftAccountUtil::upsertDolphinPlace(existing, mountDir(),
                                                                           QStringLiteral("OneDrive"),
                                                                           QStringLiteral("folder-cloud"))
                                : MicrosoftAccountUtil::removeDolphinPlace(existing, mountDir());

    OAuthCommon::writeAtomicWithMode(dolphinPlacesPath(), updated.toUtf8(), 0644, nullptr);
}

void MicrosoftAccountManager::runSystemctl(const QStringList& args,
                                           std::function<void(int exitCode, const QString& stderrText)> done)
{
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [proc, done](int code, QProcess::ExitStatus) {
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                proc->deleteLater();
                if (done)
                {
                    done(code, err);
                }
            });
    connect(proc, &QProcess::errorOccurred, this, [proc, done](QProcess::ProcessError) {
        const QString err = proc->errorString();
        proc->deleteLater();
        if (done)
        {
            done(-1, err);
        }
    });
    proc->start(QStringLiteral("systemctl"), args);
}

void MicrosoftAccountManager::enableOneDriveAfterDriveInfo()
{
    QDir().mkpath(mountDir());
    syncRcloneConfig(false);

    QString unitErr;
    const QString unit = MicrosoftAccountUtil::generateOneDriveUnitFile(
        QLatin1String(kRemoteName), mountDir(), rcloneConfigPath(), m_rcloneEncrypted);
    if (!MicrosoftAccountUtil::writePrivateFile(unitFilePath(), unit.toUtf8(), unitErr))
    {
        emit errorOccurred(unitErr);
        return;
    }

    syncDolphinPlace(true);
    m_drivePollTimer.start();
    emit driveStatusChanged(false, QStringLiteral("Starting mount…"));

    runSystemctl({QStringLiteral("--user"), QStringLiteral("daemon-reload")}, [this](int code, const QString& err) {
        if (code != 0)
        {
            emit errorOccurred(QStringLiteral("systemctl daemon-reload failed: %1").arg(err));
            return;
        }
        runSystemctl({QStringLiteral("--user"), QStringLiteral("enable"), QStringLiteral("--now"),
                      QLatin1String(kUnitName)},
                     [this](int code2, const QString& err2) {
                         if (code2 != 0)
                         {
                             emit errorOccurred(
                                 QStringLiteral("Could not start OneDrive mount: %1").arg(err2));
                         }
                         pollDriveStatus();
                     });
    });
}

void MicrosoftAccountManager::setOneDriveEnabled(bool enabled)
{
    if (enabled && !isSignedIn())
    {
        emit errorOccurred(QStringLiteral("Sign in with Microsoft before enabling OneDrive."));
        emit stateChanged();
        return;
    }

    if (enabled)
    {
        if (QStandardPaths::findExecutable(QStringLiteral("rclone")).isEmpty())
        {
            emit errorOccurred(QStringLiteral("rclone is not installed. Install rclone to mount OneDrive."));
            emit stateChanged();
            return;
        }
        if (QStandardPaths::findExecutable(QStringLiteral("fusermount3")).isEmpty())
        {
            emit errorOccurred(QStringLiteral("fuse3 (fusermount3) is not installed. Install fuse3 to mount OneDrive."));
            emit stateChanged();
            return;
        }

        m_state.oneDriveEnabled = true;
        QString saveErr;
        saveState(saveErr);
        emit stateChanged();

        ensureValidAccessToken([this](bool ok) {
            if (!ok)
            {
                emit errorOccurred(QStringLiteral("Could not refresh Microsoft token to mount OneDrive."));
                return;
            }
            if (m_state.driveId.isEmpty() || m_state.driveType.isEmpty())
            {
                fetchDriveInfo([this](bool gotDrive) {
                    if (!gotDrive && m_state.driveId.isEmpty())
                    {
                        emit errorOccurred(QStringLiteral("Could not retrieve OneDrive metadata from Microsoft Graph."));
                        return;
                    }
                    enableOneDriveAfterDriveInfo();
                });
            }
            else
            {
                enableOneDriveAfterDriveInfo();
            }
        });
        return;
    }

    m_state.oneDriveEnabled = false;
    QString saveErr;
    saveState(saveErr);
    m_drivePollTimer.stop();
    syncDolphinPlace(false);
    syncRcloneConfig(true);
    emit stateChanged();
    emit driveStatusChanged(false, QStringLiteral("Off"));

    runSystemctl({QStringLiteral("--user"), QStringLiteral("disable"), QStringLiteral("--now"),
                  QLatin1String(kUnitName)},
                 [this](int, const QString&) { pollDriveStatus(); });
}

void MicrosoftAccountManager::remountOneDrive()
{
    if (!m_state.oneDriveEnabled || !isSignedIn())
    {
        return;
    }
    emit driveStatusChanged(false, QStringLiteral("Restarting mount…"));
    ensureValidAccessToken([this](bool ok) {
        if (!ok)
        {
            emit errorOccurred(QStringLiteral("Could not refresh Microsoft token."));
            return;
        }
        syncRcloneConfig(false);
        runSystemctl({QStringLiteral("--user"), QStringLiteral("restart"), QLatin1String(kUnitName)},
                     [this](int code, const QString& err) {
                         if (code != 0)
                         {
                             emit errorOccurred(QStringLiteral("OneDrive remount failed: %1").arg(err));
                         }
                         pollDriveStatus();
                     });
    });
}

void MicrosoftAccountManager::setServiceToggle(const QString& service, bool enabled)
{
    if (service == QLatin1String("calendar"))
    {
        m_state.calendarEnabled = enabled;
    }
    else if (service == QLatin1String("tasks"))
    {
        m_state.tasksEnabled = enabled;
    }
    else if (service == QLatin1String("contacts"))
    {
        m_state.contactsEnabled = enabled;
    }
    QString err;
    saveState(err);
    emit stateChanged();
}

bool MicrosoftAccountManager::isMountPointActive() const
{
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (!mounts.open(QIODevice::ReadOnly))
    {
        return false;
    }
    return MicrosoftAccountUtil::isMountPointInProcMounts(mountDir(), mounts.readAll());
}

void MicrosoftAccountManager::pollDriveStatus()
{
    if (!m_state.oneDriveEnabled)
    {
        emit driveStatusChanged(false, QStringLiteral("Off"));
        return;
    }
    const bool mounted = isMountPointActive();
    emit driveStatusChanged(mounted, mounted ? QStringLiteral("Mounted at ~/OneDrive") : QStringLiteral("Not mounted"));
}

void MicrosoftAccountManager::signOut()
{
    cancelSignIn();
    m_drivePollTimer.stop();
    syncDolphinPlace(false);
    syncRcloneConfig(true);
    SecretStore::clearSecret(QLatin1String(kSecretService), QLatin1String(kSecretAccount));

    runSystemctl({QStringLiteral("--user"), QStringLiteral("disable"), QStringLiteral("--now"),
                  QLatin1String(kUnitName)},
                 nullptr);

    const MicrosoftAccountUtil::ClientConfig keptCreds = m_state.creds;
    m_state = MicrosoftAccountUtil::AccountState();
    m_state.creds = keptCreds;
    m_state.mountDir = QDir::homePath() + QStringLiteral("/OneDrive");

    QString err;
    saveState(err);
    emit driveStatusChanged(false, QStringLiteral("Off"));
    emit stateChanged();
}
