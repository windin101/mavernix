#include "secret-vault.hpp"

#include "secret-store.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace
{

const char* const kHaService = "home-assistant";
const char* const kHaAccount = "default";
const char* const kHaLabel = "Mavernix Home Assistant Token";
constexpr qint64 kMaxLegacyTokenBytes = 64 * 1024;

QString readLegacyTokenFile(const QString& rawPath)
{
    const QString trimmed = rawPath.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QStringLiteral("..")))
    {
        return QString();
    }
    const QString resolved = trimmed.startsWith(QStringLiteral("~/"))
                                 ? (QDir::homePath() + trimmed.mid(1))
                                 : trimmed;
    const QFileInfo info(resolved);
    if (!info.exists() || !info.isFile() || info.isSymLink() || info.size() <= 0 ||
        info.size() > kMaxLegacyTokenBytes)
    {
        return QString();
    }
    QFile file(resolved);
    if (!file.open(QIODevice::ReadOnly))
    {
        return QString();
    }
    const QString token = QString::fromUtf8(file.readAll()).trimmed();
    if (token.contains(QLatin1Char('\r')) || token.contains(QLatin1Char('\n')))
    {
        return QString();
    }
    return token;
}

} // namespace

SecretVault::SecretVault(QObject* parent) : QObject(parent)
{
}

bool SecretVault::isAvailable() const
{
    return SecretStore::isAvailable();
}

bool SecretVault::hasHomeAssistantToken() const
{
    QString token;
    return SecretStore::lookupSecret(QLatin1String(kHaService), QLatin1String(kHaAccount), token);
}

QString SecretVault::readHomeAssistantToken(const QString& legacyFilePath)
{
    QString token;
    if (SecretStore::lookupSecret(QLatin1String(kHaService), QLatin1String(kHaAccount), token))
    {
        return token.trimmed();
    }

    const QString legacy = readLegacyTokenFile(legacyFilePath);
    if (!legacy.isEmpty() && SecretStore::isAvailable())
    {
        if (SecretStore::storeSecret(QLatin1String(kHaService), QLatin1String(kHaAccount), QLatin1String(kHaLabel),
                                     legacy))
        {
            emit homeAssistantTokenChanged();
        }
    }
    return legacy;
}

bool SecretVault::saveHomeAssistantToken(const QString& token)
{
    const QString trimmed = token.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('\r')) || trimmed.contains(QLatin1Char('\n')))
    {
        return false;
    }
    const bool ok = SecretStore::storeSecret(QLatin1String(kHaService), QLatin1String(kHaAccount),
                                             QLatin1String(kHaLabel), trimmed);
    if (ok)
    {
        emit homeAssistantTokenChanged();
    }
    return ok;
}

bool SecretVault::clearHomeAssistantToken()
{
    const bool ok = SecretStore::clearSecret(QLatin1String(kHaService), QLatin1String(kHaAccount));
    if (ok)
    {
        emit homeAssistantTokenChanged();
    }
    return ok;
}
