#include "microsoft-token.hpp"
#include "secret-store.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

const char* const kSecretService = "microsoft-oauth";
const char* const kSecretAccount = "default";
const char* const kSecretLabel = "Mavernix Microsoft Account";
const char* const kMicrosoftHost = "login.microsoftonline.com";

QStringList fallbackScopes()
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

bool isValidTenantValue(const QString& raw)
{
    const QString t = raw.trimmed();
    if (t.isEmpty() || t.contains(QStringLiteral("..")))
    {
        return false;
    }
    if (t == QLatin1String("common") || t == QLatin1String("consumers") || t == QLatin1String("organizations"))
    {
        return true;
    }
    static const QRegularExpression kUuidRe(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    if (kUuidRe.match(t).hasMatch())
    {
        return true;
    }
    static const QRegularExpression kDomainRe(
        QStringLiteral("^[a-zA-Z0-9]([a-zA-Z0-9-]*[a-zA-Z0-9])?(\\.[a-zA-Z0-9]([a-zA-Z0-9-]*[a-zA-Z0-9])?)+$"));
    return kDomainRe.match(t).hasMatch();
}

QUrl buildTokenUrl(const QString& tenant)
{
    if (!isValidTenantValue(tenant))
    {
        return QUrl();
    }
    QUrl url;
    url.setScheme(QStringLiteral("https"));
    url.setHost(QLatin1String(kMicrosoftHost));
    url.setPath(QStringLiteral("/%1/oauth2/v2.0/token").arg(tenant.trimmed()));
    return url;
}

bool isAllowedMicrosoftTokenUrl(const QUrl& url)
{
    return url.isValid() && url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 &&
           url.host().compare(QLatin1String(kMicrosoftHost), Qt::CaseInsensitive) == 0 &&
           url.path().endsWith(QStringLiteral("/oauth2/v2.0/token"));
}

bool writePrivateAtomic(const QString& path, const QByteArray& data)
{
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
    {
        return false;
    }

    int fd = -1;
    QByteArray tmpNative;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 randVal = QRandomGenerator::system()->generate64();
        const QString tmpPath = QStringLiteral("%1.tmp.%2").arg(path).arg(randVal, 16, 16, QLatin1Char('0'));
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd >= 0 || errno != EEXIST)
        {
            break;
        }
    }
    if (fd < 0)
    {
        return false;
    }
    ::fchmod(fd, 0600);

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
        ::unlink(tmpNative.constData());
        return false;
    }

    const QByteArray finalNative = QFile::encodeName(path);
    if (::rename(tmpNative.constData(), finalNative.constData()) != 0)
    {
        ::unlink(tmpNative.constData());
        return false;
    }
    return true;
}

} // namespace

MicrosoftTokenStore::MicrosoftTokenStore(QObject* parent, const QString& oauthPathOverride)
    : QObject(parent), m_pathOverride(oauthPathOverride)
{
    reload();
}

QString MicrosoftTokenStore::oauthFilePath() const
{
    if (!m_pathOverride.isEmpty())
    {
        return m_pathOverride;
    }
    return QDir::homePath() + QStringLiteral("/.config/mavernix/microsoft-oauth.json");
}

bool MicrosoftTokenStore::reload()
{
    m_oauthJson = QJsonObject();
    m_clientId.clear();
    m_tenant = QStringLiteral("common");
    m_accessToken.clear();
    m_refreshToken.clear();
    m_expiryEpoch = 0;
    m_scopes.clear();
    m_driveId.clear();
    m_driveType.clear();
    m_oneDriveEnabled = false;
    m_calendarEnabled = false;
    m_tasksEnabled = false;
    m_contactsEnabled = false;

    QFile file(oauthFilePath());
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
    QJsonObject merged = diskObj;
    QString secretRaw;
    if (SecretStore::lookupSecret(QLatin1String(kSecretService), QLatin1String(kSecretAccount), secretRaw))
    {
        const QJsonDocument secretDoc = QJsonDocument::fromJson(secretRaw.toUtf8());
        if (secretDoc.isObject())
        {
            merged = SecretStoreUtil::mergeOAuthSecrets(diskObj, secretDoc.object());
        }
    }

    if (SecretStoreUtil::hasPlaintextOAuthSecrets(diskObj) && SecretStore::isAvailable())
    {
        const QString secretPayload =
            QString::fromUtf8(QJsonDocument(SecretStoreUtil::extractOAuthSecrets(merged)).toJson(QJsonDocument::Compact));
        if (SecretStore::storeSecret(QLatin1String(kSecretService), QLatin1String(kSecretAccount),
                                     QLatin1String(kSecretLabel), secretPayload))
        {
            QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(merged);
            stripped.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            writePrivateAtomic(oauthFilePath(), QJsonDocument(stripped).toJson(QJsonDocument::Indented));
        }
    }

    m_oauthJson = merged;
    m_clientId = m_oauthJson.value(QStringLiteral("client_id")).toString().trimmed();
    const QString storedTenant = m_oauthJson.value(QStringLiteral("tenant")).toString(QStringLiteral("common")).trimmed();
    m_tenant = isValidTenantValue(storedTenant) ? storedTenant : QStringLiteral("common");
    m_accessToken = m_oauthJson.value(QStringLiteral("access_token")).toString();
    m_refreshToken = m_oauthJson.value(QStringLiteral("refresh_token")).toString();
    m_expiryEpoch = m_oauthJson.value(QStringLiteral("expiry_epoch")).toVariant().toLongLong();
    m_scopes = m_oauthJson.value(QStringLiteral("scopes")).toVariant().toStringList();
    m_driveId = m_oauthJson.value(QStringLiteral("drive_id")).toString().trimmed();
    m_driveType = m_oauthJson.value(QStringLiteral("drive_type")).toString().trimmed();

    const bool tokenAvailable = hasToken();
    m_oneDriveEnabled = tokenAvailable && m_oauthJson.value(QStringLiteral("onedrive_enabled")).toBool(false);
    m_calendarEnabled = tokenAvailable && m_oauthJson.value(QStringLiteral("calendar_enabled")).toBool(true);
    m_tasksEnabled = tokenAvailable && m_oauthJson.value(QStringLiteral("tasks_enabled")).toBool(true);
    m_contactsEnabled = tokenAvailable && m_oauthJson.value(QStringLiteral("contacts_enabled")).toBool(true);
    return tokenAvailable;
}

bool MicrosoftTokenStore::hasToken() const
{
    return !m_refreshToken.isEmpty() || !m_accessToken.isEmpty();
}

bool MicrosoftTokenStore::oneDriveEnabled() const
{
    return m_oneDriveEnabled;
}

bool MicrosoftTokenStore::calendarEnabled() const
{
    return m_calendarEnabled;
}

bool MicrosoftTokenStore::setCalendarEnabled(bool enabled)
{
    QFile file(oauthFilePath());
    if (!file.open(QIODevice::ReadOnly))
    {
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject())
    {
        return false;
    }
    QJsonObject diskObj = doc.object();
    diskObj.insert(QStringLiteral("calendar_enabled"), enabled);
    if (!writePrivateAtomic(oauthFilePath(), QJsonDocument(diskObj).toJson(QJsonDocument::Indented)))
    {
        return false;
    }
    m_oauthJson.insert(QStringLiteral("calendar_enabled"), enabled);
    m_calendarEnabled = hasToken() && enabled;
    return true;
}

bool MicrosoftTokenStore::tasksEnabled() const
{
    return m_tasksEnabled;
}

bool MicrosoftTokenStore::contactsEnabled() const
{
    return m_contactsEnabled;
}

QString MicrosoftTokenStore::accountEmail() const
{
    return m_oauthJson.value(QStringLiteral("email")).toString().trimmed();
}

QString MicrosoftTokenStore::accountName() const
{
    return m_oauthJson.value(QStringLiteral("name")).toString().trimmed();
}

QString MicrosoftTokenStore::tenant() const
{
    return m_tenant;
}

QString MicrosoftTokenStore::driveId() const
{
    return m_driveId;
}

QString MicrosoftTokenStore::driveType() const
{
    return m_driveType;
}

bool MicrosoftTokenStore::saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch)
{
    m_accessToken = accessToken;
    if (!refreshToken.isEmpty())
    {
        m_refreshToken = refreshToken;
    }
    m_expiryEpoch = expiryEpoch;
    m_oauthJson.insert(QStringLiteral("access_token"), m_accessToken);
    if (!m_refreshToken.isEmpty())
    {
        m_oauthJson.insert(QStringLiteral("refresh_token"), m_refreshToken);
    }
    m_oauthJson.insert(QStringLiteral("expiry_epoch"), m_expiryEpoch);

    if (SecretStore::isAvailable())
    {
        const QString secretPayload = QString::fromUtf8(
            QJsonDocument(SecretStoreUtil::extractOAuthSecrets(m_oauthJson)).toJson(QJsonDocument::Compact));
        if (SecretStore::storeSecret(QLatin1String(kSecretService), QLatin1String(kSecretAccount),
                                     QLatin1String(kSecretLabel), secretPayload))
        {
            QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(m_oauthJson);
            stripped.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            return writePrivateAtomic(oauthFilePath(), QJsonDocument(stripped).toJson(QJsonDocument::Indented));
        }
        // Refuse silent plaintext downgrade when keyring-backed.
        if (m_oauthJson.value(QStringLiteral("secret_storage")).toString() == QLatin1String("secret-service") ||
            qEnvironmentVariable("MAVERNIX_DISABLE_SECRET_SERVICE") != QLatin1String("1"))
        {
            return false;
        }
    }
    return writePrivateAtomic(oauthFilePath(), QJsonDocument(m_oauthJson).toJson(QJsonDocument::Indented));
}

void MicrosoftTokenStore::ensureValidToken(QNetworkAccessManager& network, TokenCallback done)
{
    reload();
    if (!hasToken())
    {
        done(false, QString(), QStringLiteral("Microsoft account is not connected. Open Internet Accounts to sign in."));
        return;
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_accessToken.isEmpty() && m_expiryEpoch > now + 60)
    {
        done(true, m_accessToken, QString());
        return;
    }

    if (m_refreshToken.isEmpty() || m_clientId.isEmpty())
    {
        if (!m_accessToken.isEmpty())
        {
            done(true, m_accessToken, QString());
            return;
        }
        done(false, QString(), QStringLiteral("Missing OAuth refresh credentials. Sign in again in Internet Accounts."));
        return;
    }

    const QUrl tokenUrl = buildTokenUrl(m_tenant);
    if (!isAllowedMicrosoftTokenUrl(tokenUrl))
    {
        done(false, QString(), QStringLiteral("Invalid Microsoft tenant configuration."));
        return;
    }

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    form.addQueryItem(QStringLiteral("client_id"), m_clientId);
    form.addQueryItem(QStringLiteral("refresh_token"), m_refreshToken);
    const QStringList scopes = m_scopes.isEmpty() ? fallbackScopes() : m_scopes;
    form.addQueryItem(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));

    QNetworkRequest req(tokenUrl);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QNetworkReply* reply = network.post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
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
            done(false, QString(),
                 desc.isEmpty() ? QStringLiteral("Microsoft token refresh failed: %1").arg(errStr)
                                : QStringLiteral("Microsoft token refresh failed: %1").arg(desc));
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject())
        {
            done(false, QString(), QStringLiteral("Invalid JSON received from Microsoft token endpoint."));
            return;
        }

        const QJsonObject obj = doc.object();
        const QString newAccess = obj.value(QStringLiteral("access_token")).toString();
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        if (newAccess.isEmpty())
        {
            done(false, QString(), QStringLiteral("Microsoft token endpoint did not return an access token."));
            return;
        }

        const qint64 newExpiry = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);
        saveUpdatedToken(newAccess, newRefresh, newExpiry);
        done(true, newAccess, QString());
    });
}
