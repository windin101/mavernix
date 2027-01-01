#include "microsoft-account.hpp"
#include "secret-store.hpp"

#include <QBuffer>
#include <QCryptographicHash>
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
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimeZone>
#include <QUrlQuery>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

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
constexpr qint64 kMaxAvatarBytes = 4 * 1024 * 1024;

QString stripNewlines(QString s)
{
    s.remove(QLatin1Char('\r'));
    s.remove(QLatin1Char('\n'));
    return s;
}

bool constantTimeEquals(const QByteArray& a, const QByteArray& b)
{
    if (a.size() != b.size())
    {
        return false;
    }
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
    {
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    }
    return diff == 0;
}

bool isAllowedMicrosoftTokenUrl(const QUrl& url)
{
    return url.isValid() && url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 &&
           url.host().compare(QLatin1String(kMicrosoftHost), Qt::CaseInsensitive) == 0 &&
           url.path().endsWith(QStringLiteral("/oauth2/v2.0/token"));
}

QString normalizedLocalDir(const QString& mountDir)
{
    QString clean = QDir::cleanPath(mountDir.trimmed());
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/')))
    {
        clean.chop(1);
    }
    return clean;
}

QString escapeSystemdArg(QString s)
{
    s.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    s.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    s.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return stripNewlines(s);
}

QString encodedFolderUrl(const QString& folderPath)
{
    return QUrl::fromLocalFile(normalizedLocalDir(folderPath)).toString(QUrl::FullyEncoded);
}

QByteArray unescapeMountField(const QByteArray& field)
{
    QByteArray out;
    out.reserve(field.size());
    for (qsizetype i = 0; i < field.size(); ++i)
    {
        if (field.at(i) == '\\' && i + 3 < field.size())
        {
            const QByteArray oct = field.mid(i + 1, 3);
            bool ok = false;
            const uint val = oct.toUInt(&ok, 8);
            if (ok && val <= 0xff)
            {
                out.append(static_cast<char>(val));
                i += 3;
                continue;
            }
        }
        out.append(field.at(i));
    }
    return out;
}

bool writeAtomicWithMode(const QString& path, const QByteArray& data, mode_t mode, QString* errorOut)
{
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Could not create directory %1").arg(info.absolutePath());
        }
        return false;
    }

    int fd = -1;
    QByteArray tmpNative;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 randVal = QRandomGenerator::system()->generate64();
        const QString tmpPath = QStringLiteral("%1.tmp.%2").arg(path).arg(randVal, 16, 16, QLatin1Char('0'));
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
        if (fd >= 0 || errno != EEXIST)
        {
            break;
        }
    }
    if (fd < 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Could not open %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
        }
        return false;
    }
    ::fchmod(fd, mode);

    const char* ptr = data.constData();
    qint64 remaining = data.size();
    while (remaining > 0)
    {
        const ssize_t written = ::write(fd, ptr, static_cast<size_t>(remaining));
        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            if (errorOut)
            {
                *errorOut =
                    QStringLiteral("Could not write %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
            }
            ::close(fd);
            ::unlink(tmpNative.constData());
            return false;
        }
        ptr += written;
        remaining -= written;
    }
    ::fsync(fd);
    if (::close(fd) != 0)
    {
        if (errorOut)
        {
            *errorOut =
                QStringLiteral("Could not close %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
        }
        ::unlink(tmpNative.constData());
        return false;
    }

    const QByteArray finalNative = QFile::encodeName(path);
    if (::rename(tmpNative.constData(), finalNative.constData()) != 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Could not save %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
        }
        ::unlink(tmpNative.constData());
        return false;
    }
    if (errorOut)
    {
        errorOut->clear();
    }
    return true;
}

QByteArray buildHttpResponse(int statusCode, const QByteArray& reason, const QByteArray& body)
{
    return "HTTP/1.1 " + QByteArray::number(statusCode) + " " + reason +
           "\r\nContent-Type: text/html; charset=utf-8\r\n"
           "X-Content-Type-Options: nosniff\r\n"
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
    QByteArray raw(32, Qt::Uninitialized);
    auto* rng = QRandomGenerator::system();
    for (int i = 0; i < raw.size(); ++i)
    {
        raw[i] = static_cast<char>(rng->bounded(256));
    }
    return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString computeCodeChallenge(const QString& verifier)
{
    const QByteArray digest = QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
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
    if (parts.size() < 2 || parts.at(0) != "GET")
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
                      .arg(stripNewlines(remoteName), stripNewlines(state.creds.clientId),
                           authEndpoint(tenant).toString(QUrl::FullyEncoded),
                           tokenEndpoint(tenant).toString(QUrl::FullyEncoded));
    if (!state.driveId.trimmed().isEmpty())
    {
        out += QStringLiteral("drive_id = %1\n").arg(stripNewlines(state.driveId.trimmed()));
    }
    if (!state.driveType.trimmed().isEmpty())
    {
        out += QStringLiteral("drive_type = %1\n").arg(stripNewlines(state.driveType.trimmed()));
    }
    out += QStringLiteral("token = %1\n").arg(stripNewlines(tokenJson));
    return out;
}

QString generateOneDriveUnitFile(const QString& remoteName, const QString& mountDir,
                                 const QString& rcloneConfigPath, bool encryptedWithSecretService)
{
    const QString escapedDir = escapeSystemdArg(normalizedLocalDir(mountDir));
    QString configFlag;
    if (!rcloneConfigPath.trimmed().isEmpty())
    {
        configFlag =
            QStringLiteral(" --config \"%1\"").arg(escapeSystemdArg(QDir::cleanPath(rcloneConfigPath.trimmed())));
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
        .arg(stripNewlines(remoteName), escapedDir, configFlag, envLine);
}

QString upsertDolphinPlace(const QString& existingXml, const QString& folderPath, const QString& title,
                           const QString& iconName)
{
    const QString href = encodedFolderUrl(folderPath);
    QString xml = existingXml;
    if (xml.trimmed().isEmpty())
    {
        xml = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE xbel>\n"
            "<xbel xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\" "
            "xmlns:kdepriv=\"http://www.kde.org/kdepriv\" "
            "xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\">\n"
            "</xbel>\n");
    }

    if (xml.contains(QStringLiteral("href=\"%1\"").arg(href)) ||
        xml.contains(QStringLiteral("href=\"file://%1\"").arg(normalizedLocalDir(folderPath))))
    {
        return xml;
    }

    const QString block = QStringLiteral(
                              " <bookmark href=\"%1\">\n"
                              "  <title>%2</title>\n"
                              "  <info>\n"
                              "   <metadata owner=\"http://freedesktop.org\">\n"
                              "    <bookmark:icon name=\"%3\"/>\n"
                              "   </metadata>\n"
                              "   <metadata owner=\"http://www.kde.org\">\n"
                              "    <ID>mavernix-onedrive</ID>\n"
                              "    <isSystemItem>false</isSystemItem>\n"
                              "   </metadata>\n"
                              "  </info>\n"
                              " </bookmark>\n")
                              .arg(href.toHtmlEscaped(), title.toHtmlEscaped(), iconName.toHtmlEscaped());

    const int closeIdx = xml.lastIndexOf(QStringLiteral("</xbel>"));
    if (closeIdx >= 0)
    {
        xml.insert(closeIdx, block);
    }
    else
    {
        xml += block + QStringLiteral("</xbel>\n");
    }
    return xml;
}

QString removeDolphinPlace(const QString& existingXml, const QString& folderPath)
{
    const QString href = encodedFolderUrl(folderPath);
    const QString rawHref = QStringLiteral("file://%1").arg(normalizedLocalDir(folderPath));
    QString xml = existingXml;

    static const QRegularExpression kBlockRe(QStringLiteral("[ \\t]*<bookmark\\b[^>]*>.*?</bookmark>\\r?\\n?"),
                                             QRegularExpression::DotMatchesEverythingOption);
    QString out;
    int last = 0;
    auto it = kBlockRe.globalMatch(xml);
    while (it.hasNext())
    {
        const auto m = it.next();
        out += xml.mid(last, m.capturedStart() - last);
        const QString block = m.captured(0);
        if (!block.contains(QStringLiteral("href=\"%1\"").arg(href)) &&
            !block.contains(QStringLiteral("href=\"%1\"").arg(rawHref)))
        {
            out += block;
        }
        last = m.capturedEnd();
    }
    out += xml.mid(last);
    return out;
}

QString formatBytes(qint64 bytes)
{
    if (bytes < 0)
    {
        bytes = 0;
    }
    static const char* const kUnits[] = {"B", "KB", "MB", "GB", "TB"};
    double val = static_cast<double>(bytes);
    int idx = 0;
    while (val >= 1024.0 && idx < 4)
    {
        val /= 1024.0;
        ++idx;
    }
    return idx == 0 ? QStringLiteral("%1 B").arg(bytes)
                    : QStringLiteral("%1 %2").arg(QString::number(val, 'f', idx >= 3 ? 1 : 0),
                                                  QLatin1String(kUnits[idx]));
}

bool isMountPointInProcMounts(const QString& mountDir, const QByteArray& procMountsRaw)
{
    const QString target = normalizedLocalDir(mountDir);
    if (target.isEmpty())
    {
        return false;
    }
    const QList<QByteArray> lines = procMountsRaw.split('\n');
    for (const QByteArray& line : lines)
    {
        const QList<QByteArray> fields = line.split(' ');
        if (fields.size() >= 2 &&
            normalizedLocalDir(QString::fromUtf8(unescapeMountField(fields.at(1)))) == target)
        {
            return true;
        }
    }
    return false;
}

bool writePrivateFile(const QString& path, const QByteArray& data, QString& error)
{
    return writeAtomicWithMode(path, data, 0600, &error);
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
    QFile file(stateFilePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
    {
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return false;
    }

    const QJsonObject diskObj = doc.object();
    QJsonObject obj = diskObj;
    QString secretRaw;
    if (SecretStore::lookupSecret(QLatin1String(kSecretService), QLatin1String(kSecretAccount), secretRaw))
    {
        const QJsonDocument secretDoc = QJsonDocument::fromJson(secretRaw.toUtf8());
        if (secretDoc.isObject())
        {
            obj = SecretStoreUtil::mergeOAuthSecrets(diskObj, secretDoc.object());
        }
    }

    if (SecretStoreUtil::hasPlaintextOAuthSecrets(diskObj) && SecretStore::isAvailable())
    {
        const QString secretPayload =
            QString::fromUtf8(QJsonDocument(SecretStoreUtil::extractOAuthSecrets(obj)).toJson(QJsonDocument::Compact));
        if (SecretStore::storeSecret(QLatin1String(kSecretService), QLatin1String(kSecretAccount),
                                     QLatin1String(kSecretLabel), secretPayload))
        {
            QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(obj);
            stripped.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            QString err;
            MicrosoftAccountUtil::writePrivateFile(stateFilePath(),
                                                   QJsonDocument(stripped).toJson(QJsonDocument::Indented), err);
        }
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

    if (SecretStore::isAvailable())
    {
        const QString secretPayload =
            QString::fromUtf8(QJsonDocument(SecretStoreUtil::extractOAuthSecrets(obj)).toJson(QJsonDocument::Compact));
        if (SecretStore::storeSecret(QLatin1String(kSecretService), QLatin1String(kSecretAccount),
                                     QLatin1String(kSecretLabel), secretPayload))
        {
            QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(obj);
            stripped.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            return MicrosoftAccountUtil::writePrivateFile(
                stateFilePath(), QJsonDocument(stripped).toJson(QJsonDocument::Indented), error);
        }
        error = QStringLiteral("Could not save Microsoft credentials to the system keyring.");
        return false;
    }

    obj.insert(QStringLiteral("secret_storage"), QStringLiteral("file"));
    return MicrosoftAccountUtil::writePrivateFile(
        stateFilePath(), QJsonDocument(obj).toJson(QJsonDocument::Indented), error);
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

    m_state.creds.clientId = cid;
    m_state.creds.tenant = ten;
    if (!saveState(error))
    {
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

    m_server4 = new QTcpServer(this);
    if (!m_server4->listen(QHostAddress::LocalHost, 0))
    {
        const QString err = m_server4->errorString();
        closeLoopbackServers();
        emit errorOccurred(QStringLiteral("Could not start local OAuth callback server: %1").arg(err));
        return;
    }
    const quint16 port = m_server4->serverPort();
    connect(m_server4, &QTcpServer::newConnection, this, [this]() {
        while (m_server4 && m_server4->hasPendingConnections())
        {
            handleLoopbackConnection(m_server4->nextPendingConnection());
        }
    });

    // Best-effort IPv6 loopback listener on the same port so http://localhost works
    // whether the browser resolves localhost to 127.0.0.1 or ::1.
    m_server6 = new QTcpServer(this);
    if (m_server6->listen(QHostAddress::LocalHostIPv6, port))
    {
        connect(m_server6, &QTcpServer::newConnection, this, [this]() {
            while (m_server6 && m_server6->hasPendingConnections())
            {
                handleLoopbackConnection(m_server6->nextPendingConnection());
            }
        });
    }
    else
    {
        m_server6->deleteLater();
        m_server6 = nullptr;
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
    auto buffer = std::make_shared<QByteArray>();
    auto handled = std::make_shared<bool>(false);
    auto* timeout = new QTimer(socket);
    timeout->setSingleShot(true);
    timeout->setInterval(kLoopbackSocketTimeoutMs);
    connect(timeout, &QTimer::timeout, socket, [socket]() { socket->abort(); });
    timeout->start();

    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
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

        // Ignore favicon requests without aborting sign-in.
        if (buffer->startsWith("GET /favicon.ico"))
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
            cancelSignIn();
            emit errorOccurred(QStringLiteral("Microsoft sign-in failed: %1").arg(err));
            return;
        }

        if (!constantTimeEquals(state.toUtf8(), m_pendingState.toUtf8()))
        {
            socket->write(buildHttpResponse(
                400, "Bad Request",
                "<html><body style='font-family:sans-serif;padding:2em'><h2>Security check failed</h2>"
                "<p>State mismatch. Please retry sign-in from System Settings.</p></body></html>"));
            socket->disconnectFromHost();
            cancelSignIn();
            emit errorOccurred(QStringLiteral("Microsoft sign-in rejected due to OAuth state mismatch."));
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

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QNetworkReply* reply = m_network.post(req, form.toString(QUrl::FullyEncoded).toUtf8());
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

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QNetworkReply* reply = m_network.post(req, form.toString(QUrl::FullyEncoded).toUtf8());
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
        QString saveErr;
        saveState(saveErr);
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
    QNetworkRequest req(QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me?$select=id,displayName,mail,userPrincipalName")));
    req.setRawHeader("Authorization", "Bearer " + m_state.accessToken.toUtf8());
    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray body = reply->readAll();
        const bool ok = reply->error() == QNetworkReply::NoError;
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
    QNetworkRequest req(QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/drive?$select=id,driveType,quota")));
    req.setRawHeader("Authorization", "Bearer " + m_state.accessToken.toUtf8());
    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        const QByteArray body = reply->readAll();
        const bool ok = reply->error() == QNetworkReply::NoError;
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
    QNetworkRequest req(QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/photo/$value")));
    req.setRawHeader("Authorization", "Bearer " + m_state.accessToken.toUtf8());
    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (reply->error() != QNetworkReply::NoError)
        {
            reply->deleteLater();
            return;
        }
        const QByteArray data = reply->readAll();
        reply->deleteLater();
        if (data.isEmpty() || data.size() > kMaxAvatarBytes)
        {
            return;
        }
        QBuffer buf;
        buf.setData(data);
        buf.open(QIODevice::ReadOnly);
        QImageReader reader(&buf);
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
    const QString rcloneBin = QStandardPaths::findExecutable(QStringLiteral("rclone"));
    const QString secretToolBin = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));

    if (SecretStore::isAvailable() && !rcloneBin.isEmpty() && !secretToolBin.isEmpty())
    {
        QString pass;
        if (!SecretStore::lookupSecret(QLatin1String(kRcloneSecretService), QLatin1String(kSecretAccount), pass))
        {
            pass = MicrosoftAccountUtil::generateCodeVerifier();
            if (!SecretStore::storeSecret(QLatin1String(kRcloneSecretService), QLatin1String(kSecretAccount),
                                          QStringLiteral("Mavernix OneDrive rclone config"), pass))
            {
                pass.clear();
            }
        }

        if (!pass.isEmpty())
        {
            const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
            const QString tmpBase =
                runtimeDir.isEmpty() ? QFileInfo(rcloneConfigPath()).absolutePath()
                                     : (runtimeDir + QStringLiteral("/mavernix"));
            const quint64 randVal = QRandomGenerator::system()->generate64();
            const QString tmpPlain =
                QStringLiteral("%1/rclone-onedrive-stage-%2.conf").arg(tmpBase).arg(randVal, 16, 16, QLatin1Char('0'));
            QString stageErr;
            if (writeAtomicWithMode(tmpPlain, section.toUtf8(), 0600, &stageErr))
            {
                const QString pwCmd = QStringLiteral("%1 lookup service %2 account %3")
                                          .arg(secretToolBin, QLatin1String(kRcloneSecretService),
                                               QLatin1String(kSecretAccount));
                QProcess enc;
                enc.start(rcloneBin, {QStringLiteral("--config"), tmpPlain, QStringLiteral("--password-command"),
                                      pwCmd, QStringLiteral("config"), QStringLiteral("encryption"),
                                      QStringLiteral("set")});
                if (enc.waitForFinished(15000) && enc.exitStatus() == QProcess::NormalExit && enc.exitCode() == 0)
                {
                    QFile staged(tmpPlain);
                    if (staged.open(QIODevice::ReadOnly))
                    {
                        const QByteArray encrypted = staged.readAll();
                        staged.close();
                        ::unlink(QFile::encodeName(tmpPlain).constData());
                        QString saveErr;
                        if (!encrypted.isEmpty() &&
                            MicrosoftAccountUtil::writePrivateFile(rcloneConfigPath(), encrypted, saveErr))
                        {
                            m_rcloneEncrypted = true;
                            syncUnitIfNeeded();
                            return;
                        }
                    }
                }
                ::unlink(QFile::encodeName(tmpPlain).constData());
            }
        }
    }

    QString err;
    m_rcloneEncrypted = false;
    if (!MicrosoftAccountUtil::writePrivateFile(rcloneConfigPath(), section.toUtf8(), err))
    {
        emit errorOccurred(err);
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

    writeAtomicWithMode(dolphinPlacesPath(), updated.toUtf8(), 0644, nullptr);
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
