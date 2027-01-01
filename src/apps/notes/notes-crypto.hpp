// Authenticated encryption for locked notes via libsodium
// (Argon2id key derivation + XChaCha20-Poly1305-IETF with titleHint as AAD).

#pragma once

#include <QByteArray>
#include <QString>

namespace NotesCrypto
{

constexpr int kMinLockPasswordLength = 8;

struct EncryptedEnvelope
{
    bool ok = false;
    QByteArray jsonBytes;
    QString error;
};

struct DecryptedNote
{
    bool ok = false;
    QString plaintext;
    QString titleHint;
    QString error;
};

bool ensureInit();
QString hashPassword(const QString& password, bool lightKdfForTest = false);
bool verifyPassword(const QString& password, const QString& storedHash);

EncryptedEnvelope encryptNote(const QString& plaintext, const QString& titleHint, const QString& password,
                              bool lightKdfForTest = false);
DecryptedNote decryptNote(const QByteArray& envelopeJson, const QString& password);
QString peekTitleHint(const QByteArray& envelopeJson);

} // namespace NotesCrypto
