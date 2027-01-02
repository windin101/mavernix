#include "secret-store.hpp"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QElapsedTimer>
#include <QJsonValue>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>

// GLib defines `signals` as a struct member name; undefine Qt's macro before
// including libsecret (same idiom as settings/installed-applications.cpp).
#undef signals
#include <libsecret/secret.h>

namespace
{

const char* const kOAuthSecretKeys[] = {
    "client_id",
    "client_secret",
    "access_token",
    "refresh_token",
};

bool isDisabledByEnv()
{
    return qEnvironmentVariableIntValue("MAVERNIX_DISABLE_SECRET_SERVICE") == 1;
}

const SecretSchema* mavernixSchema()
{
    static const SecretSchema kSchema = {
        "org.mavernix.Credentials",
        SECRET_SCHEMA_DONT_MATCH_NAME,
        {
            {"service", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {"account", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING},
        },
        0,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    };
    return &kSchema;
}

void setError(QString* errorOut, GError* err)
{
    if (errorOut)
    {
        *errorOut = err ? QString::fromUtf8(err->message) : QString();
    }
}

} // namespace

namespace SecretStore
{

bool tryActivateSecretService(QDBusConnectionInterface* iface)
{
    if (isDisabledByEnv() ||
        qEnvironmentVariable("QT_QPA_PLATFORM") == QLatin1String("offscreen") ||
        iface == nullptr)
    {
        return false;
    }

    static QElapsedTimer lastAttempt;
    if (lastAttempt.isValid() && lastAttempt.elapsed() < 10000)
    {
        return false;
    }
    lastAttempt.restart();

    const QString secretService = QStringLiteral("org.freedesktop.secrets");
    const QString kdeCompat = QStringLiteral("org.kde.secretservicecompat");
    const QStringList activatable = iface->activatableServiceNames().value();
    if (activatable.contains(secretService))
    {
        iface->startService(secretService);
    }
    else if (activatable.contains(kdeCompat))
    {
        iface->startService(kdeCompat);
    }
    else if (const QString ksecretd = QStandardPaths::findExecutable(QStringLiteral("ksecretd")); !ksecretd.isEmpty())
    {
        QProcess::startDetached(ksecretd, {});
    }
    else if (const QString gkd = QStandardPaths::findExecutable(QStringLiteral("gnome-keyring-daemon")); !gkd.isEmpty())
    {
        QProcess::startDetached(gkd, {QStringLiteral("--start"), QStringLiteral("--components=secrets")});
    }
    else
    {
        return false;
    }

    QElapsedTimer waitTimer;
    waitTimer.start();
    while (waitTimer.elapsed() < 1500)
    {
        if (iface->isServiceRegistered(secretService))
        {
            return true;
        }
        QThread::msleep(50);
    }
    return iface->isServiceRegistered(secretService);
}

bool isAvailable()
{
    if (isDisabledByEnv())
    {
        return false;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
    {
        return false;
    }
    QDBusConnectionInterface* iface = bus.interface();
    if (iface == nullptr)
    {
        return false;
    }
    if (iface->isServiceRegistered(QStringLiteral("org.freedesktop.secrets")))
    {
        return true;
    }
    return tryActivateSecretService(iface);
}

bool storeSecret(const QString& service, const QString& account, const QString& label, const QString& secret,
                 QString* errorOut)
{
    if (isDisabledByEnv())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Secret Service disabled by environment.");
        }
        return false;
    }
    if (!isAvailable())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Secret Service is not available.");
        }
        return false;
    }

    const QByteArray svcUtf8 = service.toUtf8();
    const QByteArray acctUtf8 = account.toUtf8();
    const QByteArray labelUtf8 = label.toUtf8();
    const QByteArray secretUtf8 = secret.toUtf8();

    GError* err = nullptr;
    const gboolean ok = secret_password_store_sync(
        mavernixSchema(), SECRET_COLLECTION_DEFAULT, labelUtf8.constData(), secretUtf8.constData(), nullptr, &err,
        "service", svcUtf8.constData(), "account", acctUtf8.constData(), nullptr);
    if (!ok)
    {
        setError(errorOut, err);
        if (err)
        {
            g_error_free(err);
        }
        return false;
    }
    if (errorOut)
    {
        errorOut->clear();
    }
    return true;
}

bool lookupSecret(const QString& service, const QString& account, QString& secretOut, QString* errorOut)
{
    secretOut.clear();
    if (isDisabledByEnv() || !isAvailable())
    {
        return false;
    }

    const QByteArray svcUtf8 = service.toUtf8();
    const QByteArray acctUtf8 = account.toUtf8();

    GError* err = nullptr;
    gchar* raw = secret_password_lookup_sync(mavernixSchema(), nullptr, &err, "service", svcUtf8.constData(),
                                             "account", acctUtf8.constData(), nullptr);
    if (err)
    {
        setError(errorOut, err);
        g_error_free(err);
        if (raw)
        {
            secret_password_free(raw);
        }
        return false;
    }
    if (!raw)
    {
        return false;
    }
    secretOut = QString::fromUtf8(raw);
    secret_password_free(raw);
    if (errorOut)
    {
        errorOut->clear();
    }
    return !secretOut.isEmpty();
}

bool clearSecret(const QString& service, const QString& account, QString* errorOut)
{
    if (isDisabledByEnv())
    {
        return true;
    }
    if (!isAvailable())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("System Keyring is unavailable.");
        }
        return false;
    }

    const QByteArray svcUtf8 = service.toUtf8();
    const QByteArray acctUtf8 = account.toUtf8();

    GError* err = nullptr;
    secret_password_clear_sync(mavernixSchema(), nullptr, &err, "service", svcUtf8.constData(), "account",
                               acctUtf8.constData(), nullptr);
    if (err)
    {
        setError(errorOut, err);
        g_error_free(err);
        return false;
    }
    if (errorOut)
    {
        errorOut->clear();
    }
    return true;
}

} // namespace SecretStore

namespace SecretStoreUtil
{

QJsonObject extractOAuthSecrets(const QJsonObject& fullObj)
{
    QJsonObject out;
    for (const char* key : kOAuthSecretKeys)
    {
        const QString k = QLatin1String(key);
        const QString val = fullObj.value(k).toString();
        if (!val.isEmpty())
        {
            out.insert(k, val);
        }
    }
    return out;
}

QJsonObject stripOAuthSecrets(const QJsonObject& fullObj)
{
    QJsonObject out = fullObj;
    for (const char* key : kOAuthSecretKeys)
    {
        out.remove(QLatin1String(key));
    }
    out.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
    return out;
}

QJsonObject mergeOAuthSecrets(const QJsonObject& metadataObj, const QJsonObject& secretsObj)
{
    QJsonObject out = metadataObj;
    for (const char* key : kOAuthSecretKeys)
    {
        const QString k = QLatin1String(key);
        const QString val = secretsObj.value(k).toString();
        if (!val.isEmpty())
        {
            out.insert(k, val);
        }
    }
    return out;
}

bool hasPlaintextOAuthSecrets(const QJsonObject& obj)
{
    const char* const kSensitive[] = {"client_secret", "access_token", "refresh_token"};
    for (const char* key : kSensitive)
    {
        if (!obj.value(QLatin1String(key)).toString().isEmpty())
        {
            return true;
        }
    }
    return false;
}

} // namespace SecretStoreUtil
