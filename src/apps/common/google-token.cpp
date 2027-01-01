#include "google-token.hpp"
#include "oauth-common.hpp"
#include "secret-store.hpp"

#ifdef QT_WIDGETS_LIB
#include <QApplication>
#endif
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QHash>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace
{

const char* const kSecretService = "google-oauth";
const char* const kSecretAccount = "default";
const char* const kSecretLabel = "Mavernix Google Account";
const char* const kDefaultTokenUri = "https://oauth2.googleapis.com/token";

} // namespace

bool isSafeHttpUrl(const QUrl& url)
{
    if (!url.isValid() || url.host().isEmpty())
    {
        return false;
    }
    const QString scheme = url.scheme().toLower();
    return scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

bool isSafeHttpsUrl(const QUrl& url)
{
    if (!url.isValid() || url.host().isEmpty())
    {
        return false;
    }
    return url.scheme().toLower() == QLatin1String("https");
}

QUrl buildSafeMailtoUrl(const QString& email)
{
    const QString trimmed = email.trimmed();
    if (trimmed.isEmpty())
    {
        return QUrl();
    }
    int atCount = 0;
    for (const QChar& ch : trimmed)
    {
        const ushort code = ch.unicode();
        if (code < 0x20 || code == 0x7f || ch.isSpace())
        {
            return QUrl();
        }
        if (ch == QLatin1Char('?') || ch == QLatin1Char('&') || ch == QLatin1Char('#') ||
            ch == QLatin1Char('/') || ch == QLatin1Char('\\'))
        {
            return QUrl();
        }
        if (ch == QLatin1Char('@'))
        {
            ++atCount;
        }
    }
    if (atCount != 1 || trimmed.startsWith(QLatin1Char('@')) || trimmed.endsWith(QLatin1Char('@')))
    {
        return QUrl();
    }
    QUrl url;
    url.setScheme(QStringLiteral("mailto"));
    url.setPath(trimmed);
    return url.isValid() ? url : QUrl();
}

bool writePrivateAtomicFile(const QString& path, const QByteArray& data, QString* errorOut)
{
    return OAuthCommon::writePrivateAtomicFile(path, data, errorOut);
}

#ifdef QT_WIDGETS_LIB
void applyMavernixInterfaceFont(QApplication& app)
{
    const QString settingsPath = qEnvironmentVariable("DESKTOP_SHELL_SETTINGS");
    if (settingsPath.isEmpty())
    {
        return;
    }
    QFile file(settingsPath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return;
    }
    const QJsonObject face = doc.object()
                                 .value(QStringLiteral("theme"))
                                 .toObject()
                                 .value(QStringLiteral("fonts"))
                                 .toObject()
                                 .value(QStringLiteral("interface"))
                                 .toObject();
    if (face.contains(QStringLiteral("family")))
    {
        QFont font(face.value(QStringLiteral("family")).toString());
        font.setPixelSize(face.value(QStringLiteral("size")).toInt(13));
        app.setFont(font);
    }
}
#endif

QString resolveMavernixAccentHex()
{
    static const QHash<QString, QString> kAccentMap = {
        {QStringLiteral("blue"), QStringLiteral("#007aff")},
        {QStringLiteral("purple"), QStringLiteral("#953d96")},
        {QStringLiteral("pink"), QStringLiteral("#f74f9e")},
        {QStringLiteral("red"), QStringLiteral("#e0383e")},
        {QStringLiteral("orange"), QStringLiteral("#f7821b")},
        {QStringLiteral("yellow"), QStringLiteral("#d69800")},
        {QStringLiteral("green"), QStringLiteral("#62ba46")},
        {QStringLiteral("graphite"), QStringLiteral("#8e8e93")},
    };

    QFile plainFile(QDir::homePath() + QStringLiteral("/.config/mavernix/plain.json"));
    if (plainFile.open(QIODevice::ReadOnly))
    {
        const QJsonDocument doc = QJsonDocument::fromJson(plainFile.readAll());
        if (doc.isObject())
        {
            const QString name = doc.object()
                                     .value(QStringLiteral("appearance"))
                                     .toObject()
                                     .value(QStringLiteral("accent"))
                                     .toString()
                                     .trimmed()
                                     .toLower();
            if (kAccentMap.contains(name))
            {
                return kAccentMap.value(name);
            }
        }
    }

    const QString settingsPath = qEnvironmentVariable("DESKTOP_SHELL_SETTINGS");
    if (!settingsPath.isEmpty())
    {
        QFile settingsFile(settingsPath);
        if (settingsFile.open(QIODevice::ReadOnly))
        {
            const QJsonDocument doc = QJsonDocument::fromJson(settingsFile.readAll());
            if (doc.isObject())
            {
                const QString hex = doc.object()
                                        .value(QStringLiteral("theme"))
                                        .toObject()
                                        .value(QStringLiteral("controls"))
                                        .toObject()
                                        .value(QStringLiteral("highlight_color"))
                                        .toString()
                                        .trimmed()
                                        .toLower();
                static const QRegularExpression kHexRe(QStringLiteral("^#[0-9a-f]{6}$"));
                if (kHexRe.match(hex).hasMatch())
                {
                    return hex;
                }
            }
        }
    }

    return QStringLiteral("#0a84ff");
}

GoogleTokenStore::GoogleTokenStore(QObject* parent, const QString& oauthPathOverride)
    : QObject(parent), m_pathOverride(oauthPathOverride)
{
    reload();
    m_lastFingerprint = stateFingerprint();
    setupWatcher();
}

QString GoogleTokenStore::oauthFilePath() const
{
    if (!m_pathOverride.isEmpty())
    {
        return m_pathOverride;
    }
    return QDir::homePath() + QStringLiteral("/.config/mavernix/google-oauth.json");
}

QString GoogleTokenStore::stateFingerprint() const
{
    return QStringLiteral("%1|%2|%3|%4|%5|%6|%7")
        .arg(hasToken() ? 1 : 0)
        .arg(accountEmail())
        .arg(accountName())
        .arg(m_calendarEnabled ? 1 : 0)
        .arg(m_tasksEnabled ? 1 : 0)
        .arg(m_contactsEnabled ? 1 : 0)
        .arg(hasContactsWriteScope() ? 1 : 0);
}

void GoogleTokenStore::setupWatcher()
{
    m_watchDebounce.setSingleShot(true);
    m_watchDebounce.setInterval(250);
    connect(&m_watchDebounce, &QTimer::timeout, this, &GoogleTokenStore::handleWatchedChange);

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

void GoogleTokenStore::handleWatchedChange()
{
    reload();
    const QString fp = stateFingerprint();
    if (fp != m_lastFingerprint)
    {
        m_lastFingerprint = fp;
        emit accountChanged();
    }
}

bool GoogleTokenStore::reload()
{
    m_oauthJson = QJsonObject();
    m_clientId.clear();
    m_clientSecret.clear();
    m_tokenUri = QLatin1String(kDefaultTokenUri);
    m_accessToken.clear();
    m_refreshToken.clear();
    m_expiryEpoch = 0;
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
    m_clientId = m_oauthJson.value(QStringLiteral("client_id")).toString();
    m_clientSecret = m_oauthJson.value(QStringLiteral("client_secret")).toString();
    m_tokenUri = m_oauthJson.value(QStringLiteral("token_uri")).toString(QLatin1String(kDefaultTokenUri));
    m_accessToken = m_oauthJson.value(QStringLiteral("access_token")).toString();
    m_refreshToken = m_oauthJson.value(QStringLiteral("refresh_token")).toString();
    m_expiryEpoch = m_oauthJson.value(QStringLiteral("expiry_epoch")).toVariant().toLongLong();

    const bool tokenAvailable = hasToken();
    m_calendarEnabled = tokenAvailable && m_oauthJson.value(QStringLiteral("calendar_enabled")).toBool(true);
    m_tasksEnabled = tokenAvailable && m_oauthJson.value(QStringLiteral("tasks_enabled")).toBool(true);
    m_contactsEnabled = tokenAvailable && m_oauthJson.value(QStringLiteral("contacts_enabled")).toBool(true);
    return tokenAvailable;
}

bool GoogleTokenStore::hasToken() const
{
    return !m_refreshToken.isEmpty() || !m_accessToken.isEmpty();
}

bool GoogleTokenStore::calendarEnabled() const
{
    return m_calendarEnabled;
}

bool GoogleTokenStore::setCalendarEnabled(bool enabled)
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

bool GoogleTokenStore::tasksEnabled() const
{
    return m_tasksEnabled;
}

bool GoogleTokenStore::contactsEnabled() const
{
    return m_contactsEnabled;
}

bool GoogleTokenStore::hasContactsWriteScope() const
{
    return m_oauthJson.value(QStringLiteral("scopes"))
        .toVariant()
        .toStringList()
        .contains(QStringLiteral("https://www.googleapis.com/auth/contacts"));
}

QString GoogleTokenStore::accountEmail() const
{
    return m_oauthJson.value(QStringLiteral("email")).toString().trimmed();
}

QString GoogleTokenStore::accountName() const
{
    return m_oauthJson.value(QStringLiteral("name")).toString().trimmed();
}

bool GoogleTokenStore::saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch)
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

void GoogleTokenStore::finishPendingCallbacks(bool ok, const QString& accessToken, const QString& error)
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

void GoogleTokenStore::ensureValidToken(QNetworkAccessManager& network, TokenCallback done)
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
            done(false, QString(), QStringLiteral("Google account is not connected. Open Internet Accounts to sign in."));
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

    const QUrl tokenUrl(m_tokenUri.isEmpty() ? QLatin1String(kDefaultTokenUri) : m_tokenUri);
    const QString tokenHost = tokenUrl.host().toLower();
    if (!isSafeHttpsUrl(tokenUrl) ||
        (tokenHost != QLatin1String("oauth2.googleapis.com") &&
         tokenHost != QLatin1String("accounts.google.com")))
    {
        if (done)
        {
            done(false, QString(), QStringLiteral("Invalid OAuth token URL (Google HTTPS endpoint required)."));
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
    form.addQueryItem(QStringLiteral("refresh_token"), m_refreshToken);
    form.addQueryItem(QStringLiteral("client_id"), m_clientId);
    if (!m_clientSecret.isEmpty())
    {
        form.addQueryItem(QStringLiteral("client_secret"), m_clientSecret);
    }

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
            finishPendingCallbacks(false, QString(), QStringLiteral("Token refresh failed: %1").arg(errStr));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        const QJsonObject obj = doc.object();
        const QString newAccess = obj.value(QStringLiteral("access_token")).toString();
        if (newAccess.isEmpty())
        {
            finishPendingCallbacks(false, QString(), QStringLiteral("Token refresh returned no access token."));
            return;
        }
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        const qint64 expiry = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);
        saveUpdatedToken(newAccess, newRefresh, expiry);
        finishPendingCallbacks(true, m_accessToken, QString());
    });
}
