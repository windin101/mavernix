#include "notes-crypto.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include <sodium.h>

namespace
{
const char* const kEnvelopeFormatV1 = "mavernix-note-enc-v1";
const char* const kEnvelopeFormatV2 = "mavernix-note-enc-v2";
const char* const kKdfName = "argon2id13";
constexpr qint64 kMaxDecryptMemLimit = 256LL * 1024 * 1024;

struct ScopedZeroBytes
{
    QByteArray& buf;
    explicit ScopedZeroBytes(QByteArray& b) : buf(b) {}
    ~ScopedZeroBytes()
    {
        if (!buf.isEmpty())
        {
            sodium_memzero(buf.data(), static_cast<size_t>(buf.size()));
        }
    }
};

QByteArray buildHeaderAadV2(const QString& kdf, qint64 ops, qint64 mem, const QString& saltB64,
                            const QString& nonceB64, const QString& titleHint)
{
    return (QString::fromLatin1(kEnvelopeFormatV2) + QLatin1Char('\n') + kdf + QLatin1Char('\n') +
            QString::number(ops) + QLatin1Char('\n') + QString::number(mem) + QLatin1Char('\n') + saltB64 +
            QLatin1Char('\n') + nonceB64 + QLatin1Char('\n') + titleHint)
        .toUtf8();
}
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
    if (!ensureInit() || password.size() < kMinLockPasswordLength)
    {
        return QString();
    }
    QByteArray pw = password.toUtf8();
    ScopedZeroBytes pwGuard(pw);
    char out[crypto_pwhash_STRBYTES];
    sodium_memzero(out, sizeof(out));
    const unsigned long long ops = lightKdfForTest ? crypto_pwhash_OPSLIMIT_MIN : crypto_pwhash_OPSLIMIT_INTERACTIVE;
    const size_t mem = lightKdfForTest ? crypto_pwhash_MEMLIMIT_MIN : crypto_pwhash_MEMLIMIT_INTERACTIVE;
    if (crypto_pwhash_str(out, pw.constData(), static_cast<unsigned long long>(pw.size()), ops, mem) != 0)
    {
        sodium_memzero(out, sizeof(out));
        return QString();
    }
    const QString result = QString::fromLatin1(out);
    sodium_memzero(out, sizeof(out));
    return result;
}

bool verifyPassword(const QString& password, const QString& storedHash)
{
    if (!ensureInit() || password.isEmpty() || storedHash.isEmpty())
    {
        return false;
    }
    QByteArray pw = password.toUtf8();
    ScopedZeroBytes pwGuard(pw);
    const QByteArray hashBytes = storedHash.toLatin1();
    if (hashBytes.size() >= crypto_pwhash_STRBYTES)
    {
        return false;
    }
    char hashBuf[crypto_pwhash_STRBYTES];
    sodium_memzero(hashBuf, sizeof(hashBuf));
    memcpy(hashBuf, hashBytes.constData(), static_cast<size_t>(hashBytes.size()));
    const bool ok =
        crypto_pwhash_str_verify(hashBuf, pw.constData(), static_cast<unsigned long long>(pw.size())) == 0;
    sodium_memzero(hashBuf, sizeof(hashBuf));
    return ok;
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
    if (password.size() < kMinLockPasswordLength)
    {
        env.error = QStringLiteral("Password must be at least %1 characters").arg(kMinLockPasswordLength);
        return env;
    }

    unsigned char salt[crypto_pwhash_SALTBYTES];
    unsigned char nonce[crypto_aead_xchacha20poly1305_ietf_NPUBBYTES];
    unsigned char key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES];
    randombytes_buf(salt, sizeof(salt));
    randombytes_buf(nonce, sizeof(nonce));

    const unsigned long long ops = lightKdfForTest ? crypto_pwhash_OPSLIMIT_MIN : crypto_pwhash_OPSLIMIT_INTERACTIVE;
    const size_t mem = lightKdfForTest ? crypto_pwhash_MEMLIMIT_MIN : crypto_pwhash_MEMLIMIT_INTERACTIVE;
    QByteArray pw = password.toUtf8();
    ScopedZeroBytes pwGuard(pw);

    if (crypto_pwhash(key, sizeof(key), pw.constData(), static_cast<unsigned long long>(pw.size()), salt, ops, mem,
                      crypto_pwhash_ALG_ARGON2ID13) != 0)
    {
        sodium_memzero(key, sizeof(key));
        env.error = QStringLiteral("Key derivation failed");
        return env;
    }

    const QString saltB64 =
        QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(salt), sizeof(salt)).toBase64());
    const QString nonceB64 =
        QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(nonce), sizeof(nonce)).toBase64());

    QByteArray ptBytes = plaintext.toUtf8();
    ScopedZeroBytes ptGuard(ptBytes);
    const QByteArray aadBytes = buildHeaderAadV2(
        QLatin1String(kKdfName), static_cast<qint64>(ops), static_cast<qint64>(mem), saltB64, nonceB64, titleHint);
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
    obj.insert(QStringLiteral("format"), QLatin1String(kEnvelopeFormatV2));
    obj.insert(QStringLiteral("kdf"), QLatin1String(kKdfName));
    obj.insert(QStringLiteral("opslimit"), static_cast<qint64>(ops));
    obj.insert(QStringLiteral("memlimit"), static_cast<qint64>(mem));
    obj.insert(QStringLiteral("salt"), saltB64);
    obj.insert(QStringLiteral("nonce"), nonceB64);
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
    const QString format = obj.value(QStringLiteral("format")).toString();
    const bool isV1 = (format == QLatin1String(kEnvelopeFormatV1));
    const bool isV2 = (format == QLatin1String(kEnvelopeFormatV2));
    const QString kdf = obj.value(QStringLiteral("kdf")).toString();
    if ((!isV1 && !isV2) || kdf != QLatin1String(kKdfName))
    {
        out.error = QStringLiteral("Unsupported locked note format");
        return out;
    }

    const qint64 opsSigned = obj.value(QStringLiteral("opslimit")).toInteger(-1);
    const qint64 memSigned = obj.value(QStringLiteral("memlimit")).toInteger(-1);
    if (opsSigned < static_cast<qint64>(crypto_pwhash_OPSLIMIT_MIN) ||
        opsSigned > static_cast<qint64>(crypto_pwhash_OPSLIMIT_MODERATE) ||
        memSigned < static_cast<qint64>(crypto_pwhash_MEMLIMIT_MIN) ||
        memSigned > kMaxDecryptMemLimit)
    {
        out.error = QStringLiteral("Invalid key derivation parameters");
        return out;
    }
    const unsigned long long ops = static_cast<unsigned long long>(opsSigned);
    const size_t mem = static_cast<size_t>(memSigned);

    const QString saltB64 = obj.value(QStringLiteral("salt")).toString();
    const QString nonceB64 = obj.value(QStringLiteral("nonce")).toString();
    const QByteArray salt = QByteArray::fromBase64(saltB64.toLatin1());
    const QByteArray nonce = QByteArray::fromBase64(nonceB64.toLatin1());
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
    QByteArray pw = password.toUtf8();
    ScopedZeroBytes pwGuard(pw);
    if (crypto_pwhash(key, sizeof(key), pw.constData(), static_cast<unsigned long long>(pw.size()),
                      reinterpret_cast<const unsigned char*>(salt.constData()), ops, mem,
                      crypto_pwhash_ALG_ARGON2ID13) != 0)
    {
        sodium_memzero(key, sizeof(key));
        out.error = QStringLiteral("Key derivation failed");
        return out;
    }

    const QByteArray aad = isV2 ? buildHeaderAadV2(kdf, opsSigned, memSigned, saltB64, nonceB64, titleHint)
                                : titleHint.toUtf8();
    QByteArray pt(ct.size() - static_cast<int>(crypto_aead_xchacha20poly1305_ietf_ABYTES), '\0');
    ScopedZeroBytes ptGuard(pt);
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
