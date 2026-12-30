// Shared Linux Secret Service (org.freedesktop.secrets / libsecret-1) helper
// and OAuth metadata/secret splitting utilities for Mavernix.
//
// Deliberately keeps <libsecret/secret.h> out of this header so Qt's `signals`
// macro never collides with GLib headers.

#pragma once

#include <QJsonObject>
#include <QString>

namespace SecretStore
{

bool isAvailable();
bool storeSecret(const QString& service, const QString& account, const QString& label, const QString& secret,
                 QString* errorOut = nullptr);
bool lookupSecret(const QString& service, const QString& account, QString& secretOut, QString* errorOut = nullptr);
bool clearSecret(const QString& service, const QString& account, QString* errorOut = nullptr);

} // namespace SecretStore

namespace SecretStoreUtil
{

QJsonObject extractOAuthSecrets(const QJsonObject& fullObj);
QJsonObject stripOAuthSecrets(const QJsonObject& fullObj);
QJsonObject mergeOAuthSecrets(const QJsonObject& metadataObj, const QJsonObject& secretsObj);
bool hasPlaintextOAuthSecrets(const QJsonObject& obj);

} // namespace SecretStoreUtil
