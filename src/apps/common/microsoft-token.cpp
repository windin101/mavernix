#include "microsoft-token.hpp"
#include "oauth-common.hpp"
#include "secret-store.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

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

} // namespace

MicrosoftTokenStore::MicrosoftTokenStore(QObject* parent, const QString& oauthPathOverride)
    : QObject(parent), m_pathOverride(oauthPathOverride)
{
    reload();
    m_lastFingerprint = stateFingerprint();
    setupWatcher();
}

QString MicrosoftTokenStore::oauthFilePath() const
{
    if (!m_pathOverride.isEmpty())
    {
        return m_pathOverride;
    }
    return QDir::homePath() + QStringLiteral("/.config/mavernix/microsoft-oauth.json");
}

QString MicrosoftTokenStore::stateFingerprint() const
{
    return QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8")
        .arg(hasToken() ? 1 : 0)
        .arg(accountEmail())
        .arg(accountName())
        .arg(m_tenant)
        .arg(m_oneDriveEnabled ? 1 : 0)
        .arg(m_calendarEnabled ? 1 : 0)
        .arg(m_tasksEnabled ? 1 : 0)
        .arg(m_contactsEnabled ? 1 : 0);
}

void MicrosoftTokenStore::setupWatcher()
{
    m_watchDebounce.setSingleShot(true);
    m_watchDebounce.setInterval(250);
    connect(&m_watchDebounce, &QTimer::timeout, this, &MicrosoftTokenStore::handleWatchedChange);

    const QString path = oauthFilePath();
    const QString dirPath = QFileInfo(path).absolutePath();
    QDir().mkpath(dirPath);
    m_watcher.addPath(dirPath);
    if (QFileInfo::exists(path))
    {
        m_watcher.addPath(path);
    }

    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        const QString filePath = oauthFilePath();
        if (QFileInfo::exists(filePath) && !m_watcher.files().contains(filePath))
        {
            m_watcher.addPath(filePath);
        }
        m_watchDebounce.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
        const QString filePath = oauthFilePath();
        if (QFileInfo::exists(filePath) && !m_watcher.files().contains(filePath))
        {
            m_watcher.addPath(filePath);
        }
        m_watchDebounce.start();
    });
}

void MicrosoftTokenStore::handleWatchedChange()
{
    reload();
    const QString fp = stateFingerprint();
    if (fp != m_lastFingerprint)
    {
        m_lastFingerprint = fp;
        emit accountChanged();
    }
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

    QJsonObject merged;
    if (!OAuthCommon::loadOAuthStateMerged(oauthFilePath(), QLatin1String(kSecretService), QLatin1String(kSecretAccount),
                                           QLatin1String(kSecretLabel), merged))
    {
        return false;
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
    OAuthCommon::ScopedFileLock lock(oauthFilePath());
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
    if (!OAuthCommon::writePrivateAtomicFile(oauthFilePath(), QJsonDocument(diskObj).toJson(QJsonDocument::Indented)))
    {
        return false;
    }
    m_oauthJson.insert(QStringLiteral("calendar_enabled"), enabled);
    m_calendarEnabled = hasToken() && enabled;
    m_lastFingerprint = stateFingerprint();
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

    QJsonObject latest;
    const bool ok = OAuthCommon::updateOAuthTokenLocked(
        oauthFilePath(), QLatin1String(kSecretService), QLatin1String(kSecretAccount), QLatin1String(kSecretLabel),
        m_accessToken, m_refreshToken, m_expiryEpoch, &latest);
    if (!latest.isEmpty())
    {
        m_oauthJson = latest;
    }
    m_lastFingerprint = stateFingerprint();
    return ok;
}

void MicrosoftTokenStore::finishPendingCallbacks(bool ok, const QString& accessToken, const QString& error)
{
    m_refreshInFlight = false;
    const QList<TokenCallback> callbacks = std::move(m_pendingCallbacks);
    m_pendingCallbacks.clear();
    for (const TokenCallback& cb : callbacks)
    {
        if (cb)
        {
            cb(ok, accessToken, error);
        }
    }
}

void MicrosoftTokenStore::ensureValidToken(QNetworkAccessManager& network, TokenCallback done)
{
    if (m_refreshInFlight)
    {
        if (done)
        {
            m_pendingCallbacks.push_back(std::move(done));
        }
        return;
    }

    reload();
    if (!hasToken())
    {
        if (done)
        {
            done(false, QString(), QStringLiteral("Microsoft account is not connected. Open Internet Accounts to sign in."));
        }
        return;
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_accessToken.isEmpty() && m_expiryEpoch > now + 60)
    {
        if (done)
        {
            done(true, m_accessToken, QString());
        }
        return;
    }

    if (m_refreshToken.isEmpty() || m_clientId.isEmpty())
    {
        if (!m_accessToken.isEmpty())
        {
            if (done)
            {
                done(true, m_accessToken, QString());
            }
            return;
        }
        if (done)
        {
            done(false, QString(), QStringLiteral("Missing OAuth refresh credentials. Sign in again in Internet Accounts."));
        }
        return;
    }

    const QUrl tokenUrl = buildTokenUrl(m_tenant);
    if (!isAllowedMicrosoftTokenUrl(tokenUrl))
    {
        if (done)
        {
            done(false, QString(), QStringLiteral("Invalid Microsoft tenant configuration."));
        }
        return;
    }

    m_refreshInFlight = true;
    if (done)
    {
        m_pendingCallbacks.push_back(std::move(done));
    }

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    form.addQueryItem(QStringLiteral("client_id"), m_clientId);
    form.addQueryItem(QStringLiteral("refresh_token"), m_refreshToken);
    const QStringList scopes = m_scopes.isEmpty() ? fallbackScopes() : m_scopes;
    form.addQueryItem(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));

    QNetworkRequest req = OAuthCommon::makeHardenedRequest(tokenUrl, QString(), 15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));

    QNetworkReply* reply = network.post(req, form.toString(QUrl::FullyEncoded).toUtf8());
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
            finishPendingCallbacks(false, QString(),
                                   desc.isEmpty() ? QStringLiteral("Microsoft token refresh failed: %1").arg(errStr)
                                                  : QStringLiteral("Microsoft token refresh failed: %1").arg(desc));
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject())
        {
            finishPendingCallbacks(false, QString(), QStringLiteral("Invalid JSON received from Microsoft token endpoint."));
            return;
        }

        const QJsonObject obj = doc.object();
        const QString newAccess = obj.value(QStringLiteral("access_token")).toString();
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        if (newAccess.isEmpty())
        {
            finishPendingCallbacks(false, QString(), QStringLiteral("Microsoft token endpoint did not return an access token."));
            return;
        }

        const qint64 newExpiry = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);
        saveUpdatedToken(newAccess, newRefresh, newExpiry);
        finishPendingCallbacks(true, newAccess, QString());
    });
}
