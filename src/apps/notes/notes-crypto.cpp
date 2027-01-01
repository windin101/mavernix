#include "notes-crypto.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include <sodium.h>

namespace
{
const char* const kEnvelopeFormat = "mavernix-note-enc-v1";
const char* const kKdfName = "argon2id13";
} // namespace

namespace NotesCrypto
{

bool ensureInit()
{
    static const bool ok = (sodium_init() >= 0);
    return ok;
}

QString hashPassword(const QString& password, bool lightKdfForTest)
{
    if (!ensureInit() || password.isEmpty())
    {
        return QString();
    }
    const QByteArray pw = password.toUtf8();
    char out[crypto_pwhash_STRBYTES];
    const unsigned long long ops = lightKdfForTest ? crypto_pwhash_OPSLIMIT_MIN : crypto_pwhash_OPSLIMIT_INTERACTIVE;
    const size_t mem = lightKdfForTest ? crypto_pwhash_MEMLIMIT_MIN : crypto_pwhash_MEMLIMIT_INTERACTIVE;
    if (crypto_pwhash_str(out, pw.constData(), static_cast<unsigned long long>(pw.size()), ops, mem) != 0)
    {
        return QString();
    }
    return QString::fromLatin1(out);
}

bool verifyPassword(const QString& password, const QString& storedHash)
{
    if (!ensureInit() || password.isEmpty() || storedHash.isEmpty())
    {
        return false;
    }
    const QByteArray pw = password.toUtf8();
    const QByteArray hashBytes = storedHash.toLatin1();
    if (hashBytes.size() >= crypto_pwhash_STRBYTES)
    {
        return false;
    }
    char hashBuf[crypto_pwhash_STRBYTES];
    sodium_memzero(hashBuf, sizeof(hashBuf));
    memcpy(hashBuf, hashBytes.constData(), static_cast<size_t>(hashBytes.size()));
    return crypto_pwhash_str_verify(hashBuf, pw.constData(), static_cast<unsigned long long>(pw.size())) == 0;
}

EncryptedEnvelope encryptNote(const QString& plaintext, const QString& titleHint, const QString& password,
                              bool lightKdfForTest)
{
    EncryptedEnvelope env;
    if (!ensureInit())
    {
        env.error = QStringLiteral("libsodium initialization failed");
        return env;
    }
    if (password.isEmpty())
    {
        env.error = QStringLiteral("Password cannot be empty");
        return env;
    }

    unsigned char salt[crypto_pwhash_SALTBYTES];
    unsigned char nonce[crypto_aead_xchacha20poly1305_ietf_NPUBBYTES];
    unsigned char key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES];
    randombytes_buf(salt, sizeof(salt));
    randombytes_buf(nonce, sizeof(nonce));

    const unsigned long long ops = lightKdfForTest ? crypto_pwhash_OPSLIMIT_MIN : crypto_pwhash_OPSLIMIT_INTERACTIVE;
    const size_t mem = lightKdfForTest ? crypto_pwhash_MEMLIMIT_MIN : crypto_pwhash_MEMLIMIT_INTERACTIVE;
    const QByteArray pw = password.toUtf8();

    if (crypto_pwhash(key, sizeof(key), pw.constData(), static_cast<unsigned long long>(pw.size()), salt, ops, mem,
                      crypto_pwhash_ALG_ARGON2ID13) != 0)
    {
        sodium_memzero(key, sizeof(key));
        env.error = QStringLiteral("Key derivation failed");
        return env;
    }

    const QByteArray ptBytes = plaintext.toUtf8();
    const QByteArray aadBytes = titleHint.toUtf8();
    QByteArray ctBytes(ptBytes.size() + static_cast<int>(crypto_aead_xchacha20poly1305_ietf_ABYTES), '\0');
    unsigned long long ctLen = 0;

    const int rc = crypto_aead_xchacha20poly1305_ietf_encrypt(
        reinterpret_cast<unsigned char*>(ctBytes.data()), &ctLen,
        reinterpret_cast<const unsigned char*>(ptBytes.constData()), static_cast<unsigned long long>(ptBytes.size()),
        reinterpret_cast<const unsigned char*>(aadBytes.constData()), static_cast<unsigned long long>(aadBytes.size()),
        nullptr, nonce, key);
    sodium_memzero(key, sizeof(key));

    if (rc != 0)
    {
        env.error = QStringLiteral("Encryption failed");
        return env;
    }
    ctBytes.truncate(static_cast<int>(ctLen));

    QJsonObject obj;
    obj.insert(QStringLiteral("format"), QLatin1String(kEnvelopeFormat));
    obj.insert(QStringLiteral("kdf"), QLatin1String(kKdfName));
    obj.insert(QStringLiteral("opslimit"), static_cast<double>(ops));
    obj.insert(QStringLiteral("memlimit"), static_cast<double>(mem));
    obj.insert(QStringLiteral("salt"), QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(salt), sizeof(salt)).toBase64()));
    obj.insert(QStringLiteral("nonce"), QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(nonce), sizeof(nonce)).toBase64()));
    obj.insert(QStringLiteral("titleHint"), titleHint);
    obj.insert(QStringLiteral("ciphertext"), QString::fromLatin1(ctBytes.toBase64()));

    env.ok = true;
    env.jsonBytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    return env;
}

DecryptedNote decryptNote(const QByteArray& envelopeJson, const QString& password)
{
    DecryptedNote out;
    if (!ensureInit())
    {
        out.error = QStringLiteral("libsodium initialization failed");
        return out;
    }
    if (password.isEmpty())
    {
        out.error = QStringLiteral("Password cannot be empty");
        return out;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(envelopeJson);
    if (!doc.isObject())
    {
        out.error = QStringLiteral("Corrupted locked note envelope");
        return out;
    }
    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("format")).toString() != QLatin1String(kEnvelopeFormat) ||
        obj.value(QStringLiteral("kdf")).toString() != QLatin1String(kKdfName))
    {
        out.error = QStringLiteral("Unsupported locked note format");
        return out;
    }

    const unsigned long long ops = static_cast<unsigned long long>(obj.value(QStringLiteral("opslimit")).toDouble(0));
    const size_t mem = static_cast<size_t>(obj.value(QStringLiteral("memlimit")).toDouble(0));
    if (ops < crypto_pwhash_OPSLIMIT_MIN || ops > crypto_pwhash_OPSLIMIT_SENSITIVE ||
        mem < crypto_pwhash_MEMLIMIT_MIN || mem > crypto_pwhash_MEMLIMIT_SENSITIVE)
    {
        out.error = QStringLiteral("Invalid key derivation parameters");
        return out;
    }

    const QByteArray salt = QByteArray::fromBase64(obj.value(QStringLiteral("salt")).toString().toLatin1());
    const QByteArray nonce = QByteArray::fromBase64(obj.value(QStringLiteral("nonce")).toString().toLatin1());
    const QByteArray ct = QByteArray::fromBase64(obj.value(QStringLiteral("ciphertext")).toString().toLatin1());
    const QString titleHint = obj.value(QStringLiteral("titleHint")).toString();

    if (salt.size() != static_cast<int>(crypto_pwhash_SALTBYTES) ||
        nonce.size() != static_cast<int>(crypto_aead_xchacha20poly1305_ietf_NPUBBYTES) ||
        ct.size() < static_cast<int>(crypto_aead_xchacha20poly1305_ietf_ABYTES))
    {
        out.error = QStringLiteral("Invalid encrypted payload sizes");
        return out;
    }

    unsigned char key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES];
    const QByteArray pw = password.toUtf8();
    if (crypto_pwhash(key, sizeof(key), pw.constData(), static_cast<unsigned long long>(pw.size()),
                      reinterpret_cast<const unsigned char*>(salt.constData()), ops, mem,
                      crypto_pwhash_ALG_ARGON2ID13) != 0)
    {
        sodium_memzero(key, sizeof(key));
        out.error = QStringLiteral("Key derivation failed");
        return out;
    }

    const QByteArray aad = titleHint.toUtf8();
    QByteArray pt(ct.size() - static_cast<int>(crypto_aead_xchacha20poly1305_ietf_ABYTES), '\0');
    unsigned long long ptLen = 0;

    const int rc = crypto_aead_xchacha20poly1305_ietf_decrypt(
        reinterpret_cast<unsigned char*>(pt.data()), &ptLen, nullptr,
        reinterpret_cast<const unsigned char*>(ct.constData()), static_cast<unsigned long long>(ct.size()),
        reinterpret_cast<const unsigned char*>(aad.constData()), static_cast<unsigned long long>(aad.size()),
        reinterpret_cast<const unsigned char*>(nonce.constData()), key);
    sodium_memzero(key, sizeof(key));

    if (rc != 0)
    {
        out.error = QStringLiteral("Incorrect password or tampered note");
        return out;
    }

    pt.truncate(static_cast<int>(ptLen));
    out.ok = true;
    out.plaintext = QString::fromUtf8(pt);
    out.titleHint = titleHint;
    return out;
}

QString peekTitleHint(const QByteArray& envelopeJson)
{
    const QJsonDocument doc = QJsonDocument::fromJson(envelopeJson);
    if (!doc.isObject())
    {
        return QString();
    }
    return doc.object().value(QStringLiteral("titleHint")).toString().trimmed();
}

} // namespace NotesCrypto
