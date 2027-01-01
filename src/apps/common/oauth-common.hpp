// Shared OAuth 2.0, atomic file locking, hardened HTTP, rclone config,
// systemd escaping, Dolphin bookmark, and /proc/mounts helpers for Mavernix
// Internet Accounts and companion apps.
// Uses Qt Core/Network only (no Qt Widgets) so libshellnative.so can share it.

#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QString>
#include <QUrl>

#include <sys/types.h>

class QNetworkReply;

namespace OAuthCommon
{

// Advisory exclusive flock on <lockTargetPath>.lock (0600, O_NOFOLLOW) with
// bounded retry so cross-process token read-modify-write never races or deadlocks.
class ScopedFileLock
{
  public:
    explicit ScopedFileLock(const QString& lockTargetPath, int maxWaitMs = 2000);
    ~ScopedFileLock();

    ScopedFileLock(const ScopedFileLock&) = delete;
    ScopedFileLock& operator=(const ScopedFileLock&) = delete;
    ScopedFileLock(ScopedFileLock&&) = delete;
    ScopedFileLock& operator=(ScopedFileLock&&) = delete;

    bool isLocked() const { return m_locked; }

  private:
    int m_fd = -1;
    bool m_locked = false;
};

bool writeAtomicWithMode(const QString& path, const QByteArray& data, mode_t mode, QString* errorOut = nullptr);
bool writePrivateAtomicFile(const QString& path, const QByteArray& data, QString* errorOut = nullptr);
bool readPrivateFileBounded(const QString& path, qint64 maxBytes, QByteArray& out);

bool loadOAuthStateMerged(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                          const QString& secretLabel, QJsonObject& outObj);
bool saveOAuthStateProtected(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                             const QString& secretLabel, const QJsonObject& fullObj, QString* errorOut = nullptr);
bool updateOAuthTokenLocked(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                            const QString& secretLabel, const QString& accessToken, const QString& refreshToken,
                            qint64 expiryEpoch, QJsonObject* mergedOut = nullptr);
bool updateOAuthBoolFieldLocked(const QString& oauthPath, const QString& secretService, const QString& secretAccount,
                                const QString& secretLabel, const QString& key, bool value,
                                QJsonObject* mergedOut = nullptr);

bool constantTimeEquals(const QByteArray& a, const QByteArray& b);
QString generateCodeVerifier();
QString computeCodeChallenge(const QString& verifier);
QNetworkRequest makeHardenedRequest(const QUrl& url, const QString& bearerToken = QString(), int timeoutMs = 15000);
void attachResponseSizeLimit(QNetworkReply* reply, qint64 maxBytes);

QString stripNewlines(QString s);
QString normalizedLocalDir(const QString& path);
QString encodedFolderUrl(const QString& folderPath);
QString escapeSystemdArg(QString s);
bool isMountPointInProcMounts(const QString& mountDir, const QByteArray& procMountsRaw);
QString formatBytes(qint64 bytes);

QString upsertDolphinPlace(const QString& existingXml, const QString& folderPath, const QString& title,
                           const QString& iconName, const QString& kdeId);
QString removeDolphinPlace(const QString& existingXml, const QString& folderPath);

bool writeEncryptedRcloneConfig(const QString& rcloneConfigPath, const QString& secretService,
                                const QString& secretAccount, const QString& secretLabel,
                                const QString& plainSection, bool& encryptedOut, QString* errorOut = nullptr);

} // namespace OAuthCommon
