#include "google-account.hpp"
#include "secret-store.hpp"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>
#include <QHostAddress>
#include <QBuffer>
#include <QImageReader>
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
#include <QUrlQuery>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

const char* const kDefaultAuthUri = "https://accounts.google.com/o/oauth2/auth";
const char* const kDefaultTokenUri = "https://oauth2.googleapis.com/token";
const char* const kRemoteName = "mavernix-gdrive";
const char* const kUnitName = "mavernix-gdrive.service";
constexpr int kSignInTimeoutMs = 5 * 60 * 1000;
constexpr int kLoopbackSocketTimeoutMs = 10 * 1000;
constexpr int kMaxLoopbackRequestBytes = 16 * 1024;
constexpr qint64 kMaxAvatarBytes = 4 * 1024 * 1024;

bool isHttpsUrl(const QUrl& url)
{
    return url.isValid() && !url.host().isEmpty() && url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0;
}

bool isAllowedGoogleAuthUrl(const QUrl& url)
{
    return isHttpsUrl(url) &&
           url.host().compare(QLatin1String("accounts.google.com"), Qt::CaseInsensitive) == 0;
}

bool isAllowedGoogleTokenUrl(const QUrl& url)
{
    if (!isHttpsUrl(url))
    {
        return false;
    }
    const QString host = url.host().toLower();
    return host == QLatin1String("oauth2.googleapis.com") ||
           host == QLatin1String("accounts.google.com");
}

bool isAllowedGoogleAvatarUrl(const QUrl& url)
{
    if (!isHttpsUrl(url))
    {
        return false;
    }
    const QString host = url.host().toLower();
    return host.endsWith(QLatin1String(".googleusercontent.com")) ||
           host == QLatin1String("googleusercontent.com") ||
           host.endsWith(QLatin1String(".ggpht.com")) ||
           host == QLatin1String("ggpht.com");
}

QString stripNewlines(QString s)
{
    s.remove(QLatin1Char('\r'));
    s.remove(QLatin1Char('\n'));
    return s;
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
                *errorOut = QStringLiteral("Could not write %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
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
            *errorOut = QStringLiteral("Could not close %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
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

QString normalizedLocalDir(const QString& path)
{
    QString clean = QDir::cleanPath(path);
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/')))
    {
        clean.chop(1);
    }
    return clean;
}

QString encodedFolderUrl(const QString& folderPath)
{
    QString url = QUrl::fromLocalFile(normalizedLocalDir(folderPath)).toString(QUrl::FullyEncoded);
    while (url.size() > QStringLiteral("file:///").size() && url.endsWith(QLatin1Char('/')))
    {
        url.chop(1);
    }
    return url;
}

QString escapeSystemdArg(const QString& value)
{
    QString out = stripNewlines(value);
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    out.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    out.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return out;
}

QByteArray buildLoopbackHtmlResponse(bool success, const QString& detail)
{
    const QString title = success ? QStringLiteral("Signed in to Google") : QStringLiteral("Sign-in failed");
    const QString color = success ? QStringLiteral("#30d158") : QStringLiteral("#ff453a");
    const QString bodyText = detail.toHtmlEscaped();
    const QString html = QStringLiteral(
                             "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>%1</title>"
                             "<style>body{font-family:sans-serif;background:#1c1c1e;color:#f5f5f7;"
                             "display:flex;align-items:center;justify-content:center;height:100vh;margin:0;}"
                             ".card{background:#2c2c2e;border-radius:16px;padding:28px 36px;max-width:420px;"
                             "text-align:center;box-shadow:0 12px 32px rgba(0,0,0,0.4);}"
                             "h1{margin:0 0 10px;font-size:20px;color:%2;}p{margin:0;color:#c7c7cc;font-size:14px;}</style>"
                             "</head><body><div class=\"card\"><h1>%1</h1><p>%3</p></div></body></html>")
                             .arg(title, color, bodyText);
    const QByteArray htmlBytes = html.toUtf8();
    QByteArray response;
    response.append(success ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 400 Bad Request\r\n");
    response.append("Content-Type: text/html; charset=utf-8\r\n");
    response.append("Connection: close\r\n");
    response.append("Content-Length: " + QByteArray::number(htmlBytes.size()) + "\r\n\r\n");
    response.append(htmlBytes);
    return response;
}

} // namespace

namespace GoogleAccountUtil
{

bool parseClientSecretJson(const QByteArray& raw, ClientCredentials& out, QString& error)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        error = QStringLiteral("File is not valid JSON: %1").arg(parseError.errorString());
        return false;
    }

    QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("installed")) && obj.value(QStringLiteral("installed")).isObject())
    {
        obj = obj.value(QStringLiteral("installed")).toObject();
    }
    else if (obj.contains(QStringLiteral("web")) && obj.value(QStringLiteral("web")).isObject())
    {
        obj = obj.value(QStringLiteral("web")).toObject();
    }

    const QString clientId = obj.value(QStringLiteral("client_id")).toString().trimmed();
    const QString clientSecret = obj.value(QStringLiteral("client_secret")).toString().trimmed();
    if (clientId.isEmpty() || clientSecret.isEmpty())
    {
        error = QStringLiteral("JSON is missing client_id or client_secret.");
        return false;
    }
    if (clientId.contains(QLatin1Char('\r')) || clientId.contains(QLatin1Char('\n')) ||
        clientSecret.contains(QLatin1Char('\r')) || clientSecret.contains(QLatin1Char('\n')))
    {
        error = QStringLiteral("client_id and client_secret must not contain newline characters.");
        return false;
    }

    out.clientId = clientId;
    out.clientSecret = clientSecret;
    out.authUri = obj.value(QStringLiteral("auth_uri")).toString().trimmed();
    if (out.authUri.isEmpty())
    {
        out.authUri = QLatin1String(kDefaultAuthUri);
    }
    if (!isAllowedGoogleAuthUrl(QUrl(out.authUri)))
    {
        error = QStringLiteral("auth_uri must be a valid https://accounts.google.com URL.");
        return false;
    }
    out.tokenUri = obj.value(QStringLiteral("token_uri")).toString().trimmed();
    if (out.tokenUri.isEmpty())
    {
        out.tokenUri = QLatin1String(kDefaultTokenUri);
    }
    if (!isAllowedGoogleTokenUrl(QUrl(out.tokenUri)))
    {
        error = QStringLiteral("token_uri must be a valid Google OAuth HTTPS URL.");
        return false;
    }
    error.clear();
    return true;
}

QStringList defaultScopes()
{
    return {
        QStringLiteral("openid"),
        QStringLiteral("email"),
        QStringLiteral("profile"),
        QStringLiteral("https://www.googleapis.com/auth/drive"),
        QStringLiteral("https://www.googleapis.com/auth/calendar"),
        QStringLiteral("https://www.googleapis.com/auth/tasks"),
        QStringLiteral("https://www.googleapis.com/auth/contacts.readonly"),
    };
}

QString generateCodeVerifier()
{
    QByteArray bytes(32, '\0');
    QRandomGenerator* rng = QRandomGenerator::system();
    for (int i = 0; i < bytes.size(); ++i)
    {
        bytes[i] = static_cast<char>(rng->bounded(256));
    }
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString computeCodeChallenge(const QString& verifier)
{
    const QByteArray hash = QCryptographicHash::hash(verifier.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(hash.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QUrl buildAuthUrl(const ClientCredentials& creds, const QString& redirectUri, const QString& state,
                  const QString& codeChallenge, const QStringList& scopes)
{
    QUrl url(creds.authUri.isEmpty() ? QLatin1String(kDefaultAuthUri) : creds.authUri);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), creds.clientId);
    query.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
    query.addQueryItem(QStringLiteral("access_type"), QStringLiteral("offline"));
    query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("consent"));
    query.addQueryItem(QStringLiteral("state"), state);
    query.addQueryItem(QStringLiteral("code_challenge"), codeChallenge);
    query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    url.setQuery(query);
    return url;
}

bool parseLoopbackCallback(const QByteArray& httpRequest, QString& codeOut, QString& stateOut, QString& errorOut)
{
    codeOut.clear();
    stateOut.clear();
    errorOut.clear();

    const int lineEnd = httpRequest.indexOf('\n');
    const QByteArray firstLine = (lineEnd >= 0 ? httpRequest.left(lineEnd) : httpRequest).trimmed();
    const QList<QByteArray> parts = firstLine.split(' ');
    if (parts.size() < 2 || parts[0] != "GET")
    {
        errorOut = QStringLiteral("Invalid HTTP callback request.");
        return false;
    }

    const QUrl url(QString::fromUtf8(parts[1]));
    const QUrlQuery query(url);
    const QString oauthError = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
    if (!oauthError.isEmpty())
    {
        const QString desc = query.queryItemValue(QStringLiteral("error_description"), QUrl::FullyDecoded);
        errorOut = desc.isEmpty() ? oauthError : QStringLiteral("%1: %2").arg(oauthError, desc);
        return false;
    }

    codeOut = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
    stateOut = query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
    if (codeOut.isEmpty())
    {
        errorOut = QStringLiteral("Callback did not include an authorization code.");
        return false;
    }
    return true;
}

QString formatRcloneSection(const QString& remoteName, const AccountState& state)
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

    return QStringLiteral("[%1]\ntype = drive\nclient_id = %2\nclient_secret = %3\nscope = drive\ntoken = %4\n")
        .arg(stripNewlines(remoteName), stripNewlines(state.creds.clientId), stripNewlines(state.creds.clientSecret),
             tokenJson);
}

QString upsertRcloneSection(const QString& existingConfig, const QString& remoteName, const QString& newSection)
{
    const QString cleaned = removeRcloneSection(existingConfig, remoteName).trimmed();
    const QString sectionTrimmed = newSection.trimmed();
    if (cleaned.isEmpty())
    {
        return sectionTrimmed + QLatin1Char('\n');
    }
    return cleaned + QStringLiteral("\n\n") + sectionTrimmed + QLatin1Char('\n');
}

QString removeRcloneSection(const QString& existingConfig, const QString& remoteName)
{
    static const QRegularExpression headerRe(QStringLiteral("^\\s*\\[([^\\]]+)\\]\\s*$"));
    const QStringList lines = existingConfig.split(QLatin1Char('\n'));
    QStringList kept;
    bool skipping = false;

    for (const QString& line : lines)
    {
        const QRegularExpressionMatch m = headerRe.match(line);
        if (m.hasMatch())
        {
            skipping = (m.captured(1).trimmed() == remoteName);
            if (skipping)
            {
                continue;
            }
        }
        if (!skipping)
        {
            kept.append(line);
        }
    }

    QString out = kept.join(QLatin1Char('\n'));
    static const QRegularExpression multiBlank(QStringLiteral("\n{3,}"));
    out.replace(multiBlank, QStringLiteral("\n\n"));
    out = out.trimmed();
    return out.isEmpty() ? QString() : (out + QLatin1Char('\n'));
}

QString generateDriveUnitFile(const QString& remoteName, const QString& mountDir,
                              const QString& rcloneConfigPath, bool encryptedWithSecretService)
{
    const QString escapedDir = escapeSystemdArg(normalizedLocalDir(mountDir));
    QString configFlag;
    if (!rcloneConfigPath.trimmed().isEmpty())
    {
        configFlag = QStringLiteral(" --config \"%1\"").arg(escapeSystemdArg(QDir::cleanPath(rcloneConfigPath.trimmed())));
    }
    QString envLine;
    if (encryptedWithSecretService)
    {
        envLine = QStringLiteral(
            "Environment=\"RCLONE_PASSWORD_COMMAND=/usr/bin/secret-tool lookup service mavernix-rclone account default\"\n");
    }
    return QStringLiteral(
               "[Unit]\n"
               "Description=Google Drive mount via rclone (%1)\n"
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
        .arg(remoteName, escapedDir, configFlag, envLine);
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
                              "    <ID>mavernix-gdrive/1</ID>\n"
                              "   </metadata>\n"
                              "  </info>\n"
                              " </bookmark>\n")
                              .arg(href, title.toHtmlEscaped(), iconName.toHtmlEscaped());

    const int endIdx = xml.lastIndexOf(QStringLiteral("</xbel>"));
    if (endIdx < 0)
    {
        return xml + QLatin1Char('\n') + block;
    }
    return xml.left(endIdx) + block + xml.mid(endIdx);
}

QString removeDolphinPlace(const QString& existingXml, const QString& folderPath)
{
    if (existingXml.isEmpty())
    {
        return existingXml;
    }

    const QString hrefEnc = encodedFolderUrl(folderPath);
    const QString hrefRaw = QStringLiteral("file://%1").arg(normalizedLocalDir(folderPath));
    static const QRegularExpression bmRe(QStringLiteral("\\s*<bookmark\\s+href=\"([^\"]+)\"[^>]*>.*?</bookmark>"),
                                         QRegularExpression::DotMatchesEverythingOption);

    QString out;
    int lastPos = 0;
    QRegularExpressionMatchIterator it = bmRe.globalMatch(existingXml);
    while (it.hasNext())
    {
        const QRegularExpressionMatch m = it.next();
        out += existingXml.mid(lastPos, m.capturedStart() - lastPos);
        const QString href = m.captured(1);
        if (href != hrefEnc && href != hrefRaw)
        {
            out += m.captured(0);
        }
        lastPos = m.capturedEnd();
    }
    out += existingXml.mid(lastPos);
    return out;
}

QString formatBytes(qint64 bytes)
{
    if (bytes <= 0)
    {
        return QStringLiteral("0 B");
    }
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    const double tb = gb * 1024.0;
    const double v = static_cast<double>(bytes);

    if (v >= tb)
    {
        return QStringLiteral("%1 TB").arg(QString::number(v / tb, 'f', 1));
    }
    if (v >= gb)
    {
        return QStringLiteral("%1 GB").arg(QString::number(v / gb, 'f', 1));
    }
    if (v >= mb)
    {
        return QStringLiteral("%1 MB").arg(QString::number(v / mb, 'f', 0));
    }
    if (v >= kb)
    {
        return QStringLiteral("%1 KB").arg(QString::number(v / kb, 'f', 0));
    }
    return QStringLiteral("%1 B").arg(bytes);
}

bool isMountPointInProcMounts(const QString& mountDir, const QByteArray& procMountsRaw)
{
    const QString target = normalizedLocalDir(mountDir);
    if (target.isEmpty() || procMountsRaw.isEmpty())
    {
        return false;
    }
    const QList<QByteArray> lines = procMountsRaw.split('\n');
    for (const QByteArray& rawLine : lines)
    {
        const QList<QByteArray> fields = rawLine.trimmed().split(' ');
        if (fields.size() < 2)
        {
            continue;
        }
        QByteArray decoded;
        const QByteArray& rawPath = fields.at(1);
        decoded.reserve(rawPath.size());
        for (int i = 0; i < rawPath.size(); ++i)
        {
            if (rawPath[i] == '\\' && i + 3 < rawPath.size())
            {
                const QByteArray seq = rawPath.mid(i + 1, 3);
                if (seq == "040")
                {
                    decoded.append(' ');
                    i += 3;
                    continue;
                }
                if (seq == "011")
                {
                    decoded.append('\t');
                    i += 3;
                    continue;
                }
                if (seq == "012")
                {
                    decoded.append('\n');
                    i += 3;
                    continue;
                }
                if (seq == "134")
                {
                    decoded.append('\\');
                    i += 3;
                    continue;
                }
            }
            decoded.append(rawPath[i]);
        }
        if (normalizedLocalDir(QString::fromUtf8(decoded)) == target)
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

} // namespace GoogleAccountUtil

GoogleAccountManager::GoogleAccountManager(QObject* parent) : QObject(parent)
{
    m_state.mountDir = QDir::homePath() + QStringLiteral("/Google Drive");
    m_drivePollTimer.setInterval(5000);
    connect(&m_drivePollTimer, &QTimer::timeout, this, &GoogleAccountManager::pollDriveStatus);
    m_signInTimeoutTimer.setSingleShot(true);
    m_signInTimeoutTimer.setInterval(kSignInTimeoutMs);
    connect(&m_signInTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (m_signInInProgress)
        {
            cancelSignIn();
            emit errorOccurred(QStringLiteral("Google sign-in timed out."));
        }
    });
    loadState();
    m_drivePollTimer.start();
}

GoogleAccountManager::~GoogleAccountManager()
{
    cancelSignIn();
}

QString GoogleAccountManager::mountDir() const
{
    return m_state.mountDir.isEmpty() ? (QDir::homePath() + QStringLiteral("/Google Drive")) : m_state.mountDir;
}

QString GoogleAccountManager::stateFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/google-oauth.json");
}

QString GoogleAccountManager::rcloneConfigPath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/rclone.conf");
}

QString GoogleAccountManager::unitFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/systemd/user/") + QLatin1String(kUnitName);
}

QString GoogleAccountManager::dolphinPlacesPath() const
{
    return QDir::homePath() + QStringLiteral("/.local/share/user-places.xbel");
}

bool GoogleAccountManager::loadState()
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
    if (SecretStore::lookupSecret(QStringLiteral("google-oauth"), QStringLiteral("default"), secretRaw))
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
        if (SecretStore::storeSecret(QStringLiteral("google-oauth"), QStringLiteral("default"),
                                     QStringLiteral("Mavernix Google Account"), secretPayload))
        {
            QString ignoreErr;
            GoogleAccountUtil::writePrivateFile(
                stateFilePath(),
                QJsonDocument(SecretStoreUtil::stripOAuthSecrets(obj)).toJson(QJsonDocument::Indented), ignoreErr);
        }
    }

    m_state.creds.clientId = obj.value(QStringLiteral("client_id")).toString();
    m_state.creds.clientSecret = obj.value(QStringLiteral("client_secret")).toString();
    m_state.creds.authUri = obj.value(QStringLiteral("auth_uri")).toString(QLatin1String(kDefaultAuthUri));
    m_state.creds.tokenUri = obj.value(QStringLiteral("token_uri")).toString(QLatin1String(kDefaultTokenUri));
    m_state.accessToken = obj.value(QStringLiteral("access_token")).toString();
    m_state.refreshToken = obj.value(QStringLiteral("refresh_token")).toString();
    m_state.tokenType = obj.value(QStringLiteral("token_type")).toString(QStringLiteral("Bearer"));
    m_state.expiryEpoch = obj.value(QStringLiteral("expiry_epoch")).toVariant().toLongLong();
    m_state.scopes = obj.value(QStringLiteral("scopes")).toVariant().toStringList();
    m_state.email = obj.value(QStringLiteral("email")).toString();
    m_state.name = obj.value(QStringLiteral("name")).toString();
    m_state.pictureUrl = obj.value(QStringLiteral("picture_url")).toString();
    m_state.driveEnabled = obj.value(QStringLiteral("drive_enabled")).toBool(false);
    m_state.calendarEnabled = obj.value(QStringLiteral("calendar_enabled")).toBool(true);
    m_state.tasksEnabled = obj.value(QStringLiteral("tasks_enabled")).toBool(true);
    m_state.contactsEnabled = obj.value(QStringLiteral("contacts_enabled")).toBool(true);
    const QString savedMount = obj.value(QStringLiteral("mount_dir")).toString();
    m_state.mountDir = savedMount.isEmpty() ? (QDir::homePath() + QStringLiteral("/Google Drive")) : savedMount;
    return true;
}

bool GoogleAccountManager::saveState(QString& error)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("client_id"), m_state.creds.clientId);
    obj.insert(QStringLiteral("client_secret"), m_state.creds.clientSecret);
    obj.insert(QStringLiteral("auth_uri"), m_state.creds.authUri);
    obj.insert(QStringLiteral("token_uri"), m_state.creds.tokenUri);
    obj.insert(QStringLiteral("access_token"), m_state.accessToken);
    obj.insert(QStringLiteral("refresh_token"), m_state.refreshToken);
    obj.insert(QStringLiteral("token_type"), m_state.tokenType);
    obj.insert(QStringLiteral("expiry_epoch"), m_state.expiryEpoch);
    obj.insert(QStringLiteral("scopes"), QJsonValue::fromVariant(m_state.scopes));
    obj.insert(QStringLiteral("email"), m_state.email);
    obj.insert(QStringLiteral("name"), m_state.name);
    obj.insert(QStringLiteral("picture_url"), m_state.pictureUrl);
    obj.insert(QStringLiteral("drive_enabled"), m_state.driveEnabled);
    obj.insert(QStringLiteral("calendar_enabled"), m_state.calendarEnabled);
    obj.insert(QStringLiteral("tasks_enabled"), m_state.tasksEnabled);
    obj.insert(QStringLiteral("contacts_enabled"), m_state.contactsEnabled);
    obj.insert(QStringLiteral("mount_dir"), mountDir());

    if (SecretStore::isAvailable())
    {
        const QString secretPayload =
            QString::fromUtf8(QJsonDocument(SecretStoreUtil::extractOAuthSecrets(obj)).toJson(QJsonDocument::Compact));
        if (SecretStore::storeSecret(QStringLiteral("google-oauth"), QStringLiteral("default"),
                                     QStringLiteral("Mavernix Google Account"), secretPayload))
        {
            QJsonObject metaObj = SecretStoreUtil::stripOAuthSecrets(obj);
            metaObj.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            const QByteArray metaPayload = QJsonDocument(metaObj).toJson(QJsonDocument::Indented);
            return GoogleAccountUtil::writePrivateFile(stateFilePath(), metaPayload, error);
        }
        bool wasInKeyring = false;
        {
            QFile prev(stateFilePath());
            if (prev.open(QIODevice::ReadOnly))
            {
                const QJsonObject prevObj = QJsonDocument::fromJson(prev.read(256 * 1024)).object();
                wasInKeyring = (prevObj.value(QStringLiteral("secret_storage")).toString() ==
                                QLatin1String("secret-service"));
            }
        }
        if (wasInKeyring || qEnvironmentVariable("MAVERNIX_DISABLE_SECRET_SERVICE") != QLatin1String("1"))
        {
            error = QStringLiteral(
                "Could not store credentials in System Keyring; refusing to downgrade to plaintext.");
            return false;
        }
    }

    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    return GoogleAccountUtil::writePrivateFile(stateFilePath(), payload, error);
}

bool GoogleAccountManager::importClientJsonFile(const QString& path, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        error = QStringLiteral("Could not read %1.").arg(path);
        return false;
    }

    GoogleAccountUtil::ClientCredentials parsed;
    if (!GoogleAccountUtil::parseClientSecretJson(file.readAll(), parsed, error))
    {
        return false;
    }

    m_state.creds = parsed;
    if (!saveState(error))
    {
        return false;
    }
    emit stateChanged();
    return true;
}

void GoogleAccountManager::setSignInProgress(bool inProgress, const QString& status)
{
    m_signInInProgress = inProgress;
    emit signInProgressChanged(inProgress, status);
}

void GoogleAccountManager::startSignIn()
{
    if (!m_state.creds.isValid())
    {
        emit errorOccurred(QStringLiteral("Import your Google Desktop OAuth JSON file first."));
        return;
    }

    cancelSignIn();

    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::LocalHost, 0))
    {
        const QString msg = QStringLiteral("Could not start local OAuth callback listener: %1")
                                .arg(m_server->errorString());
        delete m_server;
        m_server = nullptr;
        emit errorOccurred(msg);
        return;
    }

    m_pendingState = GoogleAccountUtil::generateCodeVerifier().left(24);
    m_pendingVerifier = GoogleAccountUtil::generateCodeVerifier();
    m_pendingRedirectUri = QStringLiteral("http://127.0.0.1:%1/callback").arg(m_server->serverPort());
    m_state.scopes = GoogleAccountUtil::defaultScopes();

    connect(m_server, &QTcpServer::newConnection, this, [this]() {
        while (m_server != nullptr && m_server->hasPendingConnections())
        {
            QTcpSocket* sock = m_server->nextPendingConnection();
            handleLoopbackConnection(sock);
        }
    });

    const QString challenge = GoogleAccountUtil::computeCodeChallenge(m_pendingVerifier);
    const QUrl authUrl = GoogleAccountUtil::buildAuthUrl(m_state.creds, m_pendingRedirectUri, m_pendingState, challenge,
                                                         m_state.scopes);
    if (!isAllowedGoogleAuthUrl(authUrl))
    {
        cancelSignIn();
        emit errorOccurred(QStringLiteral("OAuth authorization URL must use https://accounts.google.com."));
        return;
    }

    m_signInTimeoutTimer.start();
    setSignInProgress(true, QStringLiteral("Waiting for Google sign-in in your browser…"));
    if (!QDesktopServices::openUrl(authUrl))
    {
        cancelSignIn();
        emit errorOccurred(QStringLiteral("Could not open your web browser for Google sign-in."));
    }
}

void GoogleAccountManager::cancelSignIn()
{
    m_signInTimeoutTimer.stop();
    if (m_server != nullptr)
    {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    m_pendingState.clear();
    m_pendingVerifier.clear();
    m_pendingRedirectUri.clear();
    if (m_signInInProgress)
    {
        setSignInProgress(false, QString());
    }
}

void GoogleAccountManager::handleLoopbackConnection(QTcpSocket* socket)
{
    auto buffer = std::make_shared<QByteArray>();
    auto handled = std::make_shared<bool>(false);
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    QTimer::singleShot(kLoopbackSocketTimeoutMs, socket, [socket]() { socket->disconnectFromHost(); });
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled]() {
        if (*handled)
        {
            return;
        }
        buffer->append(socket->readAll());
        if (buffer->size() > kMaxLoopbackRequestBytes)
        {
            *handled = true;
            socket->write(buildLoopbackHtmlResponse(false, QStringLiteral("Request too large.")));
            socket->flush();
            socket->disconnectFromHost();
            return;
        }
        if (!buffer->contains("\r\n\r\n") && !buffer->contains("\n\n"))
        {
            return;
        }
        *handled = true;

        // Ignore unrelated browser probes (e.g. /favicon.ico) without aborting sign-in.
        const int lineEnd = buffer->indexOf('\n');
        const QByteArray firstLine = (lineEnd >= 0 ? buffer->left(lineEnd) : *buffer).trimmed();
        const QList<QByteArray> parts = firstLine.split(' ');
        if (parts.size() >= 2 && parts[0] == "GET")
        {
            const QUrl reqUrl(QString::fromUtf8(parts[1]));
            if (reqUrl.path() != QLatin1String("/callback"))
            {
                const QByteArray notFound("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->write(notFound);
                socket->flush();
                socket->disconnectFromHost();
                return;
            }
        }

        if (m_server == nullptr || m_pendingState.isEmpty())
        {
            const QByteArray gone("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->write(gone);
            socket->flush();
            socket->disconnectFromHost();
            return;
        }

        QString code;
        QString state;
        QString error;
        const bool ok = GoogleAccountUtil::parseLoopbackCallback(*buffer, code, state, error);
        if (!ok)
        {
            socket->write(buildLoopbackHtmlResponse(false, error));
            socket->flush();
            socket->disconnectFromHost();
            return;
        }

        if (m_pendingState.isEmpty() || state != m_pendingState)
        {
            const QString mismatch = QStringLiteral("OAuth state mismatch.");
            socket->write(buildLoopbackHtmlResponse(false, mismatch));
            socket->flush();
            socket->disconnectFromHost();
            return;
        }

        socket->write(buildLoopbackHtmlResponse(
            true, QStringLiteral("You can close this tab and return to System Settings.")));
        socket->flush();
        socket->disconnectFromHost();

        const QString redirectUri = m_pendingRedirectUri;
        const QString verifier = m_pendingVerifier;
        m_signInTimeoutTimer.stop();
        if (m_server != nullptr)
        {
            m_server->close();
            m_server->deleteLater();
            m_server = nullptr;
        }
        m_pendingState.clear();
        m_pendingVerifier.clear();
        m_pendingRedirectUri.clear();

        setSignInProgress(true, QStringLiteral("Completing sign-in…"));
        exchangeAuthCode(code, redirectUri, verifier);
    });
}

void GoogleAccountManager::exchangeAuthCode(const QString& code, const QString& redirectUri, const QString& verifier)
{
    const QUrl tokenUrl(m_state.creds.tokenUri.isEmpty() ? QLatin1String(kDefaultTokenUri) : m_state.creds.tokenUri);
    if (!isAllowedGoogleTokenUrl(tokenUrl))
    {
        setSignInProgress(false, QString());
        emit errorOccurred(QStringLiteral("OAuth token URL must be a valid Google endpoint."));
        return;
    }
    QNetworkRequest req{tokenUrl};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QUrlQuery body;
    body.addQueryItem(QStringLiteral("code"), code);
    body.addQueryItem(QStringLiteral("client_id"), m_state.creds.clientId);
    body.addQueryItem(QStringLiteral("client_secret"), m_state.creds.clientSecret);
    body.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    body.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    body.addQueryItem(QStringLiteral("code_verifier"), verifier);

    QNetworkReply* reply = m_network.post(req, body.query(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray raw = reply->readAll();
        const bool netOk = (reply->error() == QNetworkReply::NoError);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();

        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        if (!netOk || obj.contains(QStringLiteral("error")) || !obj.contains(QStringLiteral("access_token")))
        {
            const QString errDesc = obj.value(QStringLiteral("error_description")).toString(
                obj.value(QStringLiteral("error")).toString(QStringLiteral("HTTP %1").arg(status)));
            setSignInProgress(false, QString());
            emit errorOccurred(QStringLiteral("Google token exchange failed: %1").arg(errDesc));
            return;
        }

        m_state.accessToken = obj.value(QStringLiteral("access_token")).toString();
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
        if (!newRefresh.isEmpty())
        {
            m_state.refreshToken = newRefresh;
        }
        m_state.tokenType = obj.value(QStringLiteral("token_type")).toString(QStringLiteral("Bearer"));
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        m_state.expiryEpoch = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);

        QString saveErr;
        if (!saveState(saveErr))
        {
            setSignInProgress(false, QString());
            emit errorOccurred(saveErr);
            return;
        }

        if (m_state.driveEnabled)
        {
            syncRcloneConfig(false);
        }

        setSignInProgress(false, QString());
        emit stateChanged();
        fetchUserInfo();
        fetchDriveQuota();
    });
}

void GoogleAccountManager::ensureValidAccessToken(std::function<void(bool ok)> done)
{
    if (!m_state.isSignedIn())
    {
        done(false);
        return;
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_state.accessToken.isEmpty() && now < (m_state.expiryEpoch - 120))
    {
        done(true);
        return;
    }

    if (m_state.refreshToken.isEmpty() || !m_state.creds.isValid())
    {
        done(false);
        return;
    }

    const QUrl tokenUrl(m_state.creds.tokenUri.isEmpty() ? QLatin1String(kDefaultTokenUri) : m_state.creds.tokenUri);
    if (!isAllowedGoogleTokenUrl(tokenUrl))
    {
        emit errorOccurred(QStringLiteral("OAuth token URL must be a valid Google endpoint."));
        done(false);
        return;
    }
    QNetworkRequest req{tokenUrl};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QUrlQuery body;
    body.addQueryItem(QStringLiteral("client_id"), m_state.creds.clientId);
    body.addQueryItem(QStringLiteral("client_secret"), m_state.creds.clientSecret);
    body.addQueryItem(QStringLiteral("refresh_token"), m_state.refreshToken);
    body.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));

    QNetworkReply* reply = m_network.post(req, body.query(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        const QByteArray raw = reply->readAll();
        const bool netOk = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();

        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        if (!netOk || !obj.contains(QStringLiteral("access_token")))
        {
            const QString errDesc = obj.value(QStringLiteral("error_description")).toString(
                obj.value(QStringLiteral("error")).toString(QStringLiteral("Could not refresh Google token.")));
            emit errorOccurred(errDesc);
            done(false);
            return;
        }

        m_state.accessToken = obj.value(QStringLiteral("access_token")).toString();
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
        if (!newRefresh.isEmpty())
        {
            m_state.refreshToken = newRefresh;
        }
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        m_state.expiryEpoch = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);

        QString saveErr;
        saveState(saveErr);
        if (m_state.driveEnabled)
        {
            syncRcloneConfig(false);
        }
        done(true);
    });
}

void GoogleAccountManager::refreshProfileAndQuota()
{
    if (!m_state.isSignedIn())
    {
        return;
    }
    ensureValidAccessToken([this](bool ok) {
        if (!ok)
        {
            return;
        }
        fetchUserInfo();
        fetchDriveQuota();
    });
}

void GoogleAccountManager::fetchUserInfo()
{
    QNetworkRequest req{QUrl(QStringLiteral("https://www.googleapis.com/oauth2/v3/userinfo"))};
    req.setRawHeader("Authorization", QByteArray("Bearer ") + m_state.accessToken.toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray raw = reply->read(1024 * 1024 + 1);
        const bool ok = (reply->error() == QNetworkReply::NoError) && raw.size() <= 1024 * 1024;
        reply->deleteLater();
        if (!ok)
        {
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        const QString email = obj.value(QStringLiteral("email")).toString();
        const QString name = obj.value(QStringLiteral("name")).toString();
        const QString pic = obj.value(QStringLiteral("picture")).toString();
        if (!email.isEmpty())
        {
            m_state.email = email;
        }
        if (!name.isEmpty())
        {
            m_state.name = name;
        }
        if (!pic.isEmpty())
        {
            m_state.pictureUrl = pic;
        }
        QString saveErr;
        saveState(saveErr);
        emit stateChanged();
        if (!m_state.pictureUrl.isEmpty())
        {
            fetchAvatar(m_state.pictureUrl);
        }
    });
}

void GoogleAccountManager::fetchDriveQuota()
{
    QNetworkRequest req{
        QUrl(QStringLiteral("https://www.googleapis.com/drive/v3/about?fields=storageQuota,user"))};
    req.setRawHeader("Authorization", QByteArray("Bearer ") + m_state.accessToken.toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray raw = reply->read(1024 * 1024 + 1);
        const bool ok = (reply->error() == QNetworkReply::NoError) && raw.size() <= 1024 * 1024;
        reply->deleteLater();
        if (!ok)
        {
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        const QJsonObject quota = obj.value(QStringLiteral("storageQuota")).toObject();
        const qint64 used = quota.value(QStringLiteral("usage")).toString().toLongLong();
        const qint64 limit = quota.value(QStringLiteral("limit")).toString().toLongLong();
        const qint64 inDrive = quota.value(QStringLiteral("usageInDrive")).toString().toLongLong();
        emit quotaUpdated(used, limit, inDrive);
    });
}

void GoogleAccountManager::fetchAvatar(const QString& urlStr)
{
    const QUrl parsed(urlStr);
    if (!isAllowedGoogleAvatarUrl(parsed))
    {
        return;
    }
    QNetworkRequest req{parsed};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(10000);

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
        const QImage img = reader.read();
        if (!img.isNull())
        {
            emit avatarLoaded(QPixmap::fromImage(img));
        }
    });
}

void GoogleAccountManager::syncRcloneConfig(bool removeRemote)
{
    auto cleanLegacyRclone = []() {
        const QString legacyPath = QDir::homePath() + QStringLiteral("/.config/rclone/rclone.conf");
        QFile legacy(legacyPath);
        if (!legacy.exists() || !legacy.open(QIODevice::ReadOnly))
        {
            return;
        }
        const QString existing = QString::fromUtf8(legacy.readAll());
        legacy.close();
        const QString cleaned = GoogleAccountUtil::removeRcloneSection(existing, QLatin1String(kRemoteName));
        if (cleaned != existing)
        {
            QString err;
            if (cleaned.trimmed().isEmpty())
            {
                QFile::remove(legacyPath);
            }
            else
            {
                GoogleAccountUtil::writePrivateFile(legacyPath, cleaned.toUtf8(), err);
            }
        }
    };

    auto syncUnitIfNeeded = [this]() {
        if (!m_state.driveEnabled)
        {
            return;
        }
        const QString desired = GoogleAccountUtil::generateDriveUnitFile(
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
            if (GoogleAccountUtil::writePrivateFile(unitFilePath(), desired.toUtf8(), unitErr))
            {
                runSystemctl({QStringLiteral("--user"), QStringLiteral("daemon-reload")}, nullptr);
            }
        }
    };

    if (removeRemote)
    {
        QFile::remove(rcloneConfigPath());
        SecretStore::clearSecret(QStringLiteral("mavernix-rclone"), QStringLiteral("default"));
        cleanLegacyRclone();
        m_rcloneEncrypted = false;
        return;
    }

    const QString section = GoogleAccountUtil::formatRcloneSection(QLatin1String(kRemoteName), m_state);
    const QString rcloneBin = QStandardPaths::findExecutable(QStringLiteral("rclone"));
    const QString secretToolBin = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));

    if (SecretStore::isAvailable() && !rcloneBin.isEmpty() && !secretToolBin.isEmpty())
    {
        QString pass;
        if (!SecretStore::lookupSecret(QStringLiteral("mavernix-rclone"), QStringLiteral("default"), pass))
        {
            pass = GoogleAccountUtil::generateCodeVerifier();
            if (!SecretStore::storeSecret(QStringLiteral("mavernix-rclone"), QStringLiteral("default"),
                                          QStringLiteral("Mavernix Google Drive rclone config"), pass))
            {
                pass.clear();
            }
        }

        if (!pass.isEmpty())
        {
            const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
            const QString tmpBase =
                runtimeDir.isEmpty() ? QFileInfo(rcloneConfigPath()).absolutePath() : (runtimeDir + QStringLiteral("/mavernix"));
            const quint64 randVal = QRandomGenerator::system()->generate64();
            const QString tmpPlain =
                QStringLiteral("%1/rclone-stage-%2.conf").arg(tmpBase).arg(randVal, 16, 16, QLatin1Char('0'));
            QString stageErr;
            if (writeAtomicWithMode(tmpPlain, section.toUtf8(), 0600, &stageErr))
            {
                const QString pwCmd = QStringLiteral("%1 lookup service mavernix-rclone account default").arg(secretToolBin);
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
                            GoogleAccountUtil::writePrivateFile(rcloneConfigPath(), encrypted, saveErr))
                        {
                            m_rcloneEncrypted = true;
                            cleanLegacyRclone();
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
    if (!GoogleAccountUtil::writePrivateFile(rcloneConfigPath(), section.toUtf8(), err))
    {
        emit errorOccurred(err);
    }
    cleanLegacyRclone();
    syncUnitIfNeeded();
}

void GoogleAccountManager::syncDolphinPlace(bool addPlace)
{
    QString existing;
    QFile file(dolphinPlacesPath());
    if (file.open(QIODevice::ReadOnly))
    {
        existing = QString::fromUtf8(file.readAll());
        file.close();
    }

    const QString updated = addPlace
                                ? GoogleAccountUtil::upsertDolphinPlace(existing, mountDir(),
                                                                        QStringLiteral("Google Drive"),
                                                                        QStringLiteral("folder-gdrive"))
                                : GoogleAccountUtil::removeDolphinPlace(existing, mountDir());

    writeAtomicWithMode(dolphinPlacesPath(), updated.toUtf8(), 0644, nullptr);
}

void GoogleAccountManager::runSystemctl(const QStringList& args,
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

void GoogleAccountManager::setDriveEnabled(bool enabled)
{
    if (enabled && !m_state.isSignedIn())
    {
        emit errorOccurred(QStringLiteral("Sign in with Google before enabling Google Drive."));
        emit stateChanged();
        return;
    }

    m_state.driveEnabled = enabled;
    QString saveErr;
    saveState(saveErr);

    if (enabled)
    {
        ensureValidAccessToken([this](bool ok) {
            if (!ok)
            {
                m_state.driveEnabled = false;
                QString err;
                saveState(err);
                emit stateChanged();
                return;
            }
            syncRcloneConfig(false);

            const QString unitText = GoogleAccountUtil::generateDriveUnitFile(
                QLatin1String(kRemoteName), mountDir(), rcloneConfigPath(), m_rcloneEncrypted);
            QString unitErr;
            if (!GoogleAccountUtil::writePrivateFile(unitFilePath(), unitText.toUtf8(), unitErr))
            {
                emit errorOccurred(unitErr);
                return;
            }
            QDir().mkpath(mountDir());
            syncDolphinPlace(true);

            emit driveStatusChanged(false, QStringLiteral("Mounting…"));
            runSystemctl({QStringLiteral("--user"), QStringLiteral("daemon-reload")},
                         [this](int reloadCode, const QString& reloadErr) {
                             if (reloadCode != 0)
                             {
                                 emit errorOccurred(QStringLiteral("systemd reload failed: %1").arg(reloadErr));
                                 pollDriveStatus();
                                 return;
                             }
                             runSystemctl({QStringLiteral("--user"), QStringLiteral("enable"),
                                           QStringLiteral("--now"), QLatin1String(kUnitName)},
                                          [this](int startCode, const QString& startErr) {
                                              if (startCode != 0)
                                              {
                                                  emit errorOccurred(
                                                      QStringLiteral("Google Drive mount failed: %1").arg(startErr));
                                              }
                                              pollDriveStatus();
                                          });
                         });
            emit stateChanged();
        });
    }
    else
    {
        syncDolphinPlace(false);
        emit driveStatusChanged(false, QStringLiteral("Stopping…"));
        runSystemctl({QStringLiteral("--user"), QStringLiteral("disable"), QStringLiteral("--now"),
                      QLatin1String(kUnitName)},
                     [this](int, const QString&) { pollDriveStatus(); });
        emit stateChanged();
    }
}

void GoogleAccountManager::remountDrive()
{
    if (!m_state.driveEnabled)
    {
        return;
    }
    emit driveStatusChanged(false, QStringLiteral("Remounting…"));
    ensureValidAccessToken([this](bool ok) {
        if (ok)
        {
            syncRcloneConfig(false);
        }
        const QString unitText = GoogleAccountUtil::generateDriveUnitFile(
            QLatin1String(kRemoteName), mountDir(), rcloneConfigPath(), m_rcloneEncrypted);
        QString unitErr;
        if (!GoogleAccountUtil::writePrivateFile(unitFilePath(), unitText.toUtf8(), unitErr))
        {
            emit errorOccurred(unitErr);
            pollDriveStatus();
            return;
        }
        QDir().mkpath(mountDir());
        runSystemctl({QStringLiteral("--user"), QStringLiteral("daemon-reload")},
                     [this](int reloadCode, const QString& reloadErr) {
                         if (reloadCode != 0)
                         {
                             emit errorOccurred(QStringLiteral("systemd reload failed: %1").arg(reloadErr));
                             pollDriveStatus();
                             return;
                         }
                         runSystemctl({QStringLiteral("--user"), QStringLiteral("restart"), QLatin1String(kUnitName)},
                                      [this](int code, const QString& err) {
                                          if (code != 0)
                                          {
                                              emit errorOccurred(QStringLiteral("Remount failed: %1").arg(err));
                                          }
                                          pollDriveStatus();
                                      });
                     });
    });
}

void GoogleAccountManager::setServiceToggle(const QString& service, bool enabled)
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

bool GoogleAccountManager::isMountPointActive() const
{
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (!mounts.open(QIODevice::ReadOnly))
    {
        return false;
    }
    return GoogleAccountUtil::isMountPointInProcMounts(mountDir(), mounts.readAll());
}

void GoogleAccountManager::pollDriveStatus()
{
    if (!m_state.driveEnabled)
    {
        emit driveStatusChanged(false, QStringLiteral("Off"));
        return;
    }

    const bool mounted = isMountPointActive();
    if (mounted)
    {
        emit driveStatusChanged(true, QStringLiteral("Mounted at %1").arg(mountDir()));
        return;
    }

    runSystemctl({QStringLiteral("--user"), QStringLiteral("is-active"), QLatin1String(kUnitName)},
                 [this](int code, const QString&) {
                     if (isMountPointActive())
                     {
                         emit driveStatusChanged(true, QStringLiteral("Mounted at %1").arg(mountDir()));
                     }
                     else if (code == 0)
                     {
                         emit driveStatusChanged(false, QStringLiteral("Starting…"));
                     }
                     else
                     {
                         emit driveStatusChanged(false, QStringLiteral("Not mounted"));
                     }
                 });
}

void GoogleAccountManager::signOut()
{
    cancelSignIn();

    const bool hadUnit = QFileInfo::exists(unitFilePath());
    syncDolphinPlace(false);
    syncRcloneConfig(true);
    SecretStore::clearSecret(QStringLiteral("google-oauth"), QStringLiteral("default"));
    SecretStore::clearSecret(QStringLiteral("mavernix-rclone"), QStringLiteral("default"));
    QFile::remove(stateFilePath());

    const QString keptMountDir = mountDir();
    m_state = GoogleAccountUtil::AccountState();
    m_state.mountDir = keptMountDir;

    if (hadUnit)
    {
        runSystemctl({QStringLiteral("--user"), QStringLiteral("disable"), QStringLiteral("--now"),
                      QLatin1String(kUnitName)},
                     [this](int, const QString&) { pollDriveStatus(); });
    }
    else
    {
        emit driveStatusChanged(false, QStringLiteral("Off"));
    }

    emit avatarLoaded(QPixmap());
    emit stateChanged();
}
