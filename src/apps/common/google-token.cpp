#include "google-token.hpp"
#include "secret-store.hpp"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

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
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd >= 0)
        {
            break;
        }
        if (errno != EEXIST)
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

GoogleTokenStore::GoogleTokenStore(QObject* parent) : QObject(parent)
{
    reload();
}

QString GoogleTokenStore::oauthFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/google-oauth.json");
}

bool GoogleTokenStore::reload()
{
    QFile file(oauthFilePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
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
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        m_calendarEnabled = false;
        m_tasksEnabled = false;
        m_contactsEnabled = false;
        return false;
    }

    const QJsonObject diskObj = doc.object();
    QJsonObject merged = diskObj;
    QString secretRaw;
    if (SecretStore::lookupSecret(QStringLiteral("google-oauth"), QStringLiteral("default"), secretRaw))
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
        if (SecretStore::storeSecret(QStringLiteral("google-oauth"), QStringLiteral("default"),
                                     QStringLiteral("Mavernix Google Account"), secretPayload))
        {
            writePrivateAtomicFile(oauthFilePath(),
                                   QJsonDocument(SecretStoreUtil::stripOAuthSecrets(merged)).toJson(QJsonDocument::Indented));
        }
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
    if (!writePrivateAtomicFile(oauthFilePath(), QJsonDocument(diskObj).toJson(QJsonDocument::Indented)))
    {
        return false;
    }
    m_oauthJson.insert(QStringLiteral("calendar_enabled"), enabled);
    m_calendarEnabled = hasToken() && enabled;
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
        if (SecretStore::storeSecret(QStringLiteral("google-oauth"), QStringLiteral("default"),
                                     QStringLiteral("Mavernix Google Account"), secretPayload))
        {
            QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(m_oauthJson);
            stripped.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            return writePrivateAtomicFile(
                oauthFilePath(),
                QJsonDocument(stripped).toJson(QJsonDocument::Indented));
        }
        // Refuse silent plaintext downgrade if credentials were previously keyring-backed.
        if (m_oauthJson.value(QStringLiteral("secret_storage")).toString() == QLatin1String("secret-service") ||
            qEnvironmentVariable("MAVERNIX_DISABLE_SECRET_SERVICE") != QLatin1String("1"))
        {
            return false;
        }
    }
    return writePrivateAtomicFile(oauthFilePath(), QJsonDocument(m_oauthJson).toJson(QJsonDocument::Indented));
}

void GoogleTokenStore::ensureValidToken(QNetworkAccessManager& network, TokenCallback done)
{
    reload();
    if (!hasToken())
    {
        done(false, QString(), QStringLiteral("Google account is not connected. Open Internet Accounts to sign in."));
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

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    form.addQueryItem(QStringLiteral("refresh_token"), m_refreshToken);
    form.addQueryItem(QStringLiteral("client_id"), m_clientId);
    if (!m_clientSecret.isEmpty())
    {
        form.addQueryItem(QStringLiteral("client_secret"), m_clientSecret);
    }

    const QUrl tokenUrl(m_tokenUri.isEmpty() ? QLatin1String(kDefaultTokenUri) : m_tokenUri);
    const QString tokenHost = tokenUrl.host().toLower();
    if (!isSafeHttpsUrl(tokenUrl) ||
        (tokenHost != QLatin1String("oauth2.googleapis.com") &&
         tokenHost != QLatin1String("accounts.google.com")))
    {
        done(false, QString(), QStringLiteral("Invalid OAuth token URL (Google HTTPS endpoint required)."));
        return;
    }

    QNetworkRequest req{tokenUrl};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QNetworkReply* reply = network.post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, done = std::move(done)]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
        {
            done(false, QString(), QStringLiteral("Token refresh failed: %1").arg(reply->errorString()));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        const QJsonObject obj = doc.object();
        const QString newAccess = obj.value(QStringLiteral("access_token")).toString();
        if (newAccess.isEmpty())
        {
            done(false, QString(), QStringLiteral("Token refresh returned no access token."));
            return;
        }
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        const qint64 expiry = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);
        saveUpdatedToken(newAccess, newRefresh, expiry);
        done(true, m_accessToken, QString());
    });
}
