#include "oauth-common.hpp"
#include "secret-store.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace OAuthCommon
{

namespace
{

QByteArray unescapeMountField(const QByteArray& field)
{
    QByteArray out;
    out.reserve(field.size());
    for (qsizetype i = 0; i < field.size(); ++i)
    {
        if (field.at(i) == '\\' && i + 3 < field.size())
        {
            const QByteArray oct = field.mid(i + 1, 3);
            bool ok = false;
            const uint val = oct.toUInt(&ok, 8);
            if (ok && val <= 0xff)
            {
                out.append(static_cast<char>(val));
                i += 3;
                continue;
            }
        }
        out.append(field.at(i));
    }
    return out;
}

bool loadOAuthStateMergedUnlocked(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                                  const QString& secretLabel, QJsonObject& outObj)
{
    outObj = QJsonObject();
    QFile file(oauthPath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
    {
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject())
    {
        return false;
    }

    const QJsonObject diskObj = doc.object();
    QJsonObject merged = diskObj;
    QString secretRaw;
    if (SecretStore::lookupSecret(secretService, secretAccount, secretRaw))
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
        if (SecretStore::storeSecret(secretService, secretAccount, secretLabel, secretPayload))
        {
            QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(merged);
            stripped.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            writePrivateAtomicFile(oauthPath, QJsonDocument(stripped).toJson(QJsonDocument::Indented));
        }
    }

    outObj = merged;
    return true;
}

bool saveOAuthStateProtectedUnlocked(const QString& oauthPath, const QString& secretService,
                                     const QString& secretAccount, const QString& secretLabel,
                                     const QJsonObject& fullObj, QString* errorOut)
{
    if (SecretStore::isAvailable())
    {
        const QString secretPayload =
            QString::fromUtf8(QJsonDocument(SecretStoreUtil::extractOAuthSecrets(fullObj)).toJson(QJsonDocument::Compact));
        if (SecretStore::storeSecret(secretService, secretAccount, secretLabel, secretPayload))
        {
            QJsonObject stripped = SecretStoreUtil::stripOAuthSecrets(fullObj);
            stripped.insert(QStringLiteral("secret_storage"), QStringLiteral("secret-service"));
            return writePrivateAtomicFile(oauthPath, QJsonDocument(stripped).toJson(QJsonDocument::Indented), errorOut);
        }

        bool wasInKeyring =
            (fullObj.value(QStringLiteral("secret_storage")).toString() == QLatin1String("secret-service"));
        if (!wasInKeyring)
        {
            QFile prev(oauthPath);
            if (prev.open(QIODevice::ReadOnly))
            {
                const QJsonObject prevObj = QJsonDocument::fromJson(prev.read(256 * 1024)).object();
                wasInKeyring = (prevObj.value(QStringLiteral("secret_storage")).toString() ==
                                QLatin1String("secret-service"));
            }
        }
        if (wasInKeyring || qEnvironmentVariable("MAVERNIX_DISABLE_SECRET_SERVICE") != QLatin1String("1"))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral(
                    "Could not store credentials in System Keyring; refusing to downgrade to plaintext.");
            }
            return false;
        }
    }

    QJsonObject diskObj = fullObj;
    if (!diskObj.contains(QStringLiteral("secret_storage")))
    {
        diskObj.insert(QStringLiteral("secret_storage"), QStringLiteral("file"));
    }
    return writePrivateAtomicFile(oauthPath, QJsonDocument(diskObj).toJson(QJsonDocument::Indented), errorOut);
}

} // namespace

ScopedFileLock::ScopedFileLock(const QString& lockTargetPath, int maxWaitMs)
{
    const QString lockPath = lockTargetPath + QStringLiteral(".lock");
    const QFileInfo info(lockPath);
    if (!QDir().mkpath(info.absolutePath()))
    {
        return;
    }

    const QByteArray native = QFile::encodeName(lockPath);
    m_fd = ::open(native.constData(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (m_fd < 0)
    {
        return;
    }
    ::fchmod(m_fd, 0600);

    QElapsedTimer timer;
    timer.start();
    while (true)
    {
        if (::flock(m_fd, LOCK_EX | LOCK_NB) == 0)
        {
            m_locked = true;
            return;
        }
        if (errno == EINTR)
        {
            continue;
        }
        if (errno != EWOULDBLOCK || timer.elapsed() >= maxWaitMs)
        {
            return;
        }
        ::usleep(10000);
    }
}

ScopedFileLock::~ScopedFileLock()
{
    if (m_fd >= 0)
    {
        if (m_locked)
        {
            ::flock(m_fd, LOCK_UN);
        }
        ::close(m_fd);
    }
}

bool writeAtomicWithMode(const QString& path, const QByteArray& data, mode_t mode, QString* errorOut)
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
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
        if (fd >= 0 || errno != EEXIST)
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
    ::fchmod(fd, mode);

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

bool writePrivateAtomicFile(const QString& path, const QByteArray& data, QString* errorOut)
{
    return writeAtomicWithMode(path, data, 0600, errorOut);
}

bool loadOAuthStateMerged(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                          const QString& secretLabel, QJsonObject& outObj)
{
    ScopedFileLock lock(oauthPath);
    return loadOAuthStateMergedUnlocked(oauthPath, secretService, secretAccount, secretLabel, outObj);
}

bool saveOAuthStateProtected(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                             const QString& secretLabel, const QJsonObject& fullObj, QString* errorOut)
{
    ScopedFileLock lock(oauthPath);
    return saveOAuthStateProtectedUnlocked(oauthPath, secretService, secretAccount, secretLabel, fullObj, errorOut);
}

bool updateOAuthTokenLocked(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                            const QString& secretLabel, const QString& accessToken, const QString& refreshToken,
                            qint64 expiryEpoch, QJsonObject* mergedOut)
{
    ScopedFileLock lock(oauthPath);
    QJsonObject latest;
    loadOAuthStateMergedUnlocked(oauthPath, secretService, secretAccount, secretLabel, latest);
    latest.insert(QStringLiteral("access_token"), accessToken);
    if (!refreshToken.isEmpty())
    {
        latest.insert(QStringLiteral("refresh_token"), refreshToken);
    }
    latest.insert(QStringLiteral("expiry_epoch"), expiryEpoch);

    const bool ok =
        saveOAuthStateProtectedUnlocked(oauthPath, secretService, secretAccount, secretLabel, latest, nullptr);
    if (mergedOut)
    {
        *mergedOut = latest;
    }
    return ok;
}

bool constantTimeEquals(const QByteArray& a, const QByteArray& b)
{
    if (a.size() != b.size())
    {
        return false;
    }
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
    {
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    }
    return diff == 0;
}

QString generateCodeVerifier()
{
    QByteArray raw(32, Qt::Uninitialized);
    QRandomGenerator* rng = QRandomGenerator::system();
    for (int i = 0; i < raw.size(); ++i)
    {
        raw[i] = static_cast<char>(rng->bounded(256));
    }
    return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString computeCodeChallenge(const QString& verifier)
{
    const QByteArray digest = QCryptographicHash::hash(verifier.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QNetworkRequest makeHardenedRequest(const QUrl& url, const QString& bearerToken, int timeoutMs)
{
    QNetworkRequest req{url};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(timeoutMs);
    if (!bearerToken.isEmpty())
    {
        req.setRawHeader("Authorization", "Bearer " + bearerToken.toUtf8());
    }
    return req;
}

QString stripNewlines(QString s)
{
    s.remove(QLatin1Char('\r'));
    s.remove(QLatin1Char('\n'));
    return s;
}

QString normalizedLocalDir(const QString& path)
{
    QString clean = QDir::cleanPath(path.trimmed());
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/')))
    {
        clean.chop(1);
    }
    return clean;
}

QString encodedFolderUrl(const QString& folderPath)
{
    QString url = QUrl::fromLocalFile(normalizedLocalDir(folderPath)).toString(QUrl::FullyEncoded);
    while (url.size() > QStringLiteral("file:///").size() && url.endsWith(QLatin1Char('/')))
    {
        url.chop(1);
    }
    return url;
}

QString escapeSystemdArg(QString s)
{
    s = stripNewlines(s);
    s.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    s.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    s.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return s;
}

bool isMountPointInProcMounts(const QString& mountDir, const QByteArray& procMountsRaw)
{
    const QString target = normalizedLocalDir(mountDir);
    if (target.isEmpty() || procMountsRaw.isEmpty())
    {
        return false;
    }
    const QList<QByteArray> lines = procMountsRaw.split('\n');
    for (const QByteArray& rawLine : lines)
    {
        const QList<QByteArray> fields = rawLine.trimmed().split(' ');
        if (fields.size() >= 2 &&
            normalizedLocalDir(QString::fromUtf8(unescapeMountField(fields.at(1)))) == target)
        {
            return true;
        }
    }
    return false;
}

QString formatBytes(qint64 bytes)
{
    if (bytes <= 0)
    {
        return QStringLiteral("0 B");
    }
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    const double tb = gb * 1024.0;
    const double v = static_cast<double>(bytes);

    if (v >= tb)
    {
        return QStringLiteral("%1 TB").arg(QString::number(v / tb, 'f', 1));
    }
    if (v >= gb)
    {
        return QStringLiteral("%1 GB").arg(QString::number(v / gb, 'f', 1));
    }
    if (v >= mb)
    {
        return QStringLiteral("%1 MB").arg(QString::number(v / mb, 'f', 0));
    }
    if (v >= kb)
    {
        return QStringLiteral("%1 KB").arg(QString::number(v / kb, 'f', 0));
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QString upsertDolphinPlace(const QString& existingXml, const QString& folderPath, const QString& title,
                           const QString& iconName, const QString& kdeId)
{
    const QString href = encodedFolderUrl(folderPath);
    QString xml = existingXml;
    if (xml.trimmed().isEmpty())
    {
        xml = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE xbel>\n"
            "<xbel xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\" "
            "xmlns:kdepriv=\"http://www.kde.org/kdepriv\" "
            "xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\">\n"
            "</xbel>\n");
    }

    if (xml.contains(QStringLiteral("href=\"%1\"").arg(href)) ||
        xml.contains(QStringLiteral("href=\"file://%1\"").arg(normalizedLocalDir(folderPath))))
    {
        return xml;
    }

    const QString block = QStringLiteral(
                              " <bookmark href=\"%1\">\n"
                              "  <title>%2</title>\n"
                              "  <info>\n"
                              "   <metadata owner=\"http://freedesktop.org\">\n"
                              "    <bookmark:icon name=\"%3\"/>\n"
                              "   </metadata>\n"
                              "   <metadata owner=\"http://www.kde.org\">\n"
                              "    <ID>%4</ID>\n"
                              "    <isSystemItem>false</isSystemItem>\n"
                              "   </metadata>\n"
                              "  </info>\n"
                              " </bookmark>\n")
                              .arg(href.toHtmlEscaped(), title.toHtmlEscaped(), iconName.toHtmlEscaped(),
                                   kdeId.toHtmlEscaped());

    const int endIdx = xml.lastIndexOf(QStringLiteral("</xbel>"));
    if (endIdx < 0)
    {
        return xml + QLatin1Char('\n') + block;
    }
    return xml.left(endIdx) + block + xml.mid(endIdx);
}

QString removeDolphinPlace(const QString& existingXml, const QString& folderPath)
{
    if (existingXml.isEmpty())
    {
        return existingXml;
    }

    const QString hrefEnc = encodedFolderUrl(folderPath);
    const QString hrefRaw = QStringLiteral("file://%1").arg(normalizedLocalDir(folderPath));
    static const QRegularExpression bmRe(QStringLiteral("\\s*<bookmark\\s+href=\"([^\"]+)\"[^>]*>.*?</bookmark>"),
                                         QRegularExpression::DotMatchesEverythingOption);

    QString out;
    int lastPos = 0;
    QRegularExpressionMatchIterator it = bmRe.globalMatch(existingXml);
    while (it.hasNext())
    {
        const QRegularExpressionMatch m = it.next();
        out += existingXml.mid(lastPos, m.capturedStart() - lastPos);
        const QString href = m.captured(1);
        if (href != hrefEnc && href != hrefRaw)
        {
            out += m.captured(0);
        }
        lastPos = m.capturedEnd();
    }
    out += existingXml.mid(lastPos);
    return out;
}

bool writeEncryptedRcloneConfig(const QString& rcloneConfigPath, const QString& secretService,
                                const QString& secretAccount, const QString& secretLabel,
                                const QString& plainSection, bool& encryptedOut, QString* errorOut)
{
    const QString rcloneBin = QStandardPaths::findExecutable(QStringLiteral("rclone"));
    const QString secretToolBin = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));

    if (SecretStore::isAvailable() && !rcloneBin.isEmpty() && !secretToolBin.isEmpty())
    {
        QString pass;
        if (!SecretStore::lookupSecret(secretService, secretAccount, pass))
        {
            pass = generateCodeVerifier();
            if (!SecretStore::storeSecret(secretService, secretAccount, secretLabel, pass))
            {
                pass.clear();
            }
        }

        if (!pass.isEmpty())
        {
            const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
            const QString tmpBase = runtimeDir.isEmpty() ? QFileInfo(rcloneConfigPath).absolutePath()
                                                         : (runtimeDir + QStringLiteral("/mavernix"));
            const quint64 randVal = QRandomGenerator::system()->generate64();
            const QString tmpPlain =
                QStringLiteral("%1/rclone-stage-%2.conf").arg(tmpBase).arg(randVal, 16, 16, QLatin1Char('0'));
            QString stageErr;
            if (writeAtomicWithMode(tmpPlain, plainSection.toUtf8(), 0600, &stageErr))
            {
                const QString pwCmd = QStringLiteral("%1 lookup service %2 account %3")
                                          .arg(secretToolBin, secretService, secretAccount);
                QProcess enc;
                enc.start(rcloneBin, {QStringLiteral("--config"), tmpPlain, QStringLiteral("--password-command"),
                                      pwCmd, QStringLiteral("config"), QStringLiteral("encryption"),
                                      QStringLiteral("set")});
                if (enc.waitForFinished(15000) && enc.exitStatus() == QProcess::NormalExit && enc.exitCode() == 0)
                {
                    QFile staged(tmpPlain);
                    if (staged.open(QIODevice::ReadOnly))
                    {
                        const QByteArray encrypted = staged.readAll();
                        staged.close();
                        ::unlink(QFile::encodeName(tmpPlain).constData());
                        if (!encrypted.isEmpty() &&
                            writePrivateAtomicFile(rcloneConfigPath, encrypted, errorOut))
                        {
                            encryptedOut = true;
                            return true;
                        }
                    }
                }
                ::unlink(QFile::encodeName(tmpPlain).constData());
            }
        }
    }

    encryptedOut = false;
    return writePrivateAtomicFile(rcloneConfigPath, plainSection.toUtf8(), errorOut);
}

} // namespace OAuthCommon
