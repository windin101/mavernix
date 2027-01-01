#include "finder-ops.hpp"
#include "finder-thumbs.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{

constexpr size_t kCopyChunkBytes = 256 * 1024;

QString errnoString(const QString& prefix, int err)
{
    return QStringLiteral("%1: %2").arg(prefix, QString::fromLocal8Bit(std::strerror(err)));
}

QString opTitle(FinderOpKind kind)
{
    switch (kind)
    {
      case FinderOpKind::Copy:              return QStringLiteral("Copying");
      case FinderOpKind::Move:              return QStringLiteral("Moving");
      case FinderOpKind::Duplicate:         return QStringLiteral("Duplicating");
      case FinderOpKind::MoveToTrash:       return QStringLiteral("Moving to Trash");
      case FinderOpKind::PutBack:           return QStringLiteral("Putting Back");
      case FinderOpKind::DeleteImmediately: return QStringLiteral("Deleting");
      case FinderOpKind::EmptyTrash:        return QStringLiteral("Emptying Trash");
      case FinderOpKind::CompressZip:       return QStringLiteral("Compressing");
      case FinderOpKind::ExtractArchive:    return QStringLiteral("Extracting");
    }
    return QStringLiteral("Working");
}

bool renameNoReplaceOps(const QString& src, const QString& dst, int* errnoOut = nullptr, QString* errorOut = nullptr)
{
    const QByteArray srcEnc = QFile::encodeName(src);
    const QByteArray dstEnc = QFile::encodeName(dst);
#ifdef RENAME_NOREPLACE
    if (::renameat2(AT_FDCWD, srcEnc.constData(), AT_FDCWD, dstEnc.constData(), RENAME_NOREPLACE) == 0)
    {
        return true;
    }
    const int err = errno;
    if (err != ENOSYS && err != EINVAL && err != EOPNOTSUPP)
    {
        if (errnoOut) *errnoOut = err;
        if (errorOut) *errorOut = errnoString(QStringLiteral("Rename failed"), err);
        return false;
    }
#endif
    if (::link(srcEnc.constData(), dstEnc.constData()) == 0)
    {
        ::unlink(srcEnc.constData());
        return true;
    }
    const int err2 = errno;
    if (err2 == EPERM || err2 == EOPNOTSUPP || err2 == ENOSYS || err2 == EMLINK || err2 == EISDIR)
    {
        // Filesystems without hardlinks (fuse.rclone, vfat, exfat, SMB) or directory sources.
        struct stat dstSt{};
        if (::lstat(dstEnc.constData(), &dstSt) == 0)
        {
            if (errnoOut) *errnoOut = EEXIST;
            if (errorOut) *errorOut = errnoString(QStringLiteral("Rename failed"), EEXIST);
            return false;
        }
        if (::rename(srcEnc.constData(), dstEnc.constData()) == 0)
        {
            return true;
        }
        const int err3 = errno;
        if (errnoOut) *errnoOut = err3;
        if (errorOut) *errorOut = errnoString(QStringLiteral("Rename failed"), err3);
        return false;
    }
    if (errnoOut) *errnoOut = err2;
    if (errorOut) *errorOut = errnoString(QStringLiteral("Rename failed"), err2);
    return false;
}

bool placeUniqueNoReplaceOps(const QString& tmpPath,
                             const QString& parentDir,
                             const QString& desiredBaseName,
                             QString* createdPathOut,
                             QString* errorOut)
{
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const QString destName = uniqueAvailableName(parentDir, desiredBaseName);
        const QString destPath = QDir::cleanPath(parentDir + QLatin1Char('/') + destName);
        int err = 0;
        if (renameNoReplaceOps(tmpPath, destPath, &err, errorOut))
        {
            if (createdPathOut) *createdPathOut = destPath;
            return true;
        }
        if (err != EEXIST)
        {
            return false;
        }
    }
    if (errorOut) *errorOut = QStringLiteral("Could not allocate a unique destination name.");
    return false;
}

bool ensureDirMode(const QString& path, mode_t mode, QString* errorOut)
{
    const QString cleaned = QDir::cleanPath(path);
    if (cleaned.isEmpty() || !cleaned.startsWith(QLatin1Char('/')))
    {
        if (errorOut) *errorOut = QStringLiteral("Invalid directory path.");
        return false;
    }
    QDir dir;
    if (!dir.exists(cleaned) && !dir.mkpath(cleaned))
    {
        if (errorOut) *errorOut = QStringLiteral("Could not create folder “%1”.").arg(cleaned);
        return false;
    }
    const int fd = ::open(QFile::encodeName(cleaned).constData(),
                          O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Unsafe folder “%1”").arg(cleaned), errno);
        return false;
    }
    ::fchmod(fd, mode);
    ::close(fd);
    return true;
}

bool ensureParentDirsExistNoChmod(const QString& dirPath, QString* errorOut)
{
    const QString cleaned = QDir::cleanPath(dirPath);
    if (cleaned.isEmpty() || !cleaned.startsWith(QLatin1Char('/')))
    {
        if (errorOut) *errorOut = QStringLiteral("Restore parent directory must be absolute.");
        return false;
    }
    if (cleaned == QLatin1String("/"))
    {
        return true;
    }
    const QStringList parts = cleaned.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString current;
    for (const QString& part : parts)
    {
        current += QLatin1Char('/') + part;
        const QByteArray enc = QFile::encodeName(current);
        struct stat st{};
        if (::lstat(enc.constData(), &st) == 0)
        {
            if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode))
            {
                if (errorOut) *errorOut = QStringLiteral("Refusing to traverse symlink or non-directory “%1”.").arg(current);
                return false;
            }
            continue;
        }
        if (errno != ENOENT)
        {
            if (errorOut) *errorOut = errnoString(QStringLiteral("Cannot access “%1”").arg(current), errno);
            return false;
        }
        if (::mkdir(enc.constData(), 0700) != 0 && errno != EEXIST)
        {
            if (errorOut) *errorOut = errnoString(QStringLiteral("Could not create folder “%1”").arg(current), errno);
            return false;
        }
        // Re-verify if created concurrently.
        if (::lstat(enc.constData(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode))
        {
            if (errorOut) *errorOut = QStringLiteral("Refusing to traverse unsafe directory “%1”.").arg(current);
            return false;
        }
    }
    return true;
}

bool removeDirFdRecursive(int dirfd, const QString& displayPath, QString* errorOut)
{
    DIR* dir = ::fdopendir(dirfd);
    if (!dir)
    {
        const int err = errno;
        ::close(dirfd);
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not open folder “%1”").arg(displayPath), err);
        return false;
    }

    bool ok = true;
    while (struct dirent* ent = ::readdir(dir))
    {
        const char* name = ent->d_name;
        if (std::strcmp(name, ".") == 0 || std::strcmp(name, "..") == 0)
        {
            continue;
        }
        struct stat st{};
        if (::fstatat(dirfd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
        {
            if (errno == ENOENT)
            {
                continue;
            }
            if (errorOut) *errorOut = errnoString(QStringLiteral("Cannot access “%1/%2”").arg(displayPath, QFile::decodeName(name)), errno);
            ok = false;
            break;
        }
        const QString childDisplay = displayPath + QLatin1Char('/') + QFile::decodeName(name);
        if (!S_ISLNK(st.st_mode) && S_ISDIR(st.st_mode))
        {
            const int subfd = ::openat(dirfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (subfd < 0)
            {
                if (errno == ENOENT)
                {
                    continue;
                }
                if (errorOut) *errorOut = errnoString(QStringLiteral("Could not open folder “%1”").arg(childDisplay), errno);
                ok = false;
                break;
            }
            if (!removeDirFdRecursive(subfd, childDisplay, errorOut))
            {
                ok = false;
                break;
            }
            if (::unlinkat(dirfd, name, AT_REMOVEDIR) != 0 && errno != ENOENT)
            {
                if (errorOut) *errorOut = errnoString(QStringLiteral("Could not remove folder “%1”").arg(childDisplay), errno);
                ok = false;
                break;
            }
        }
        else
        {
            if (::unlinkat(dirfd, name, 0) != 0 && errno != ENOENT)
            {
                if (errorOut) *errorOut = errnoString(QStringLiteral("Could not delete “%1”").arg(childDisplay), errno);
                ok = false;
                break;
            }
        }
    }
    ::closedir(dir); // closes dirfd too
    return ok;
}

bool hasControlChars(const QString& text)
{
    for (const QChar ch : text)
    {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7F)
        {
            return true;
        }
    }
    return false;
}

QString normalizeArchiveRelPath(const QString& raw)
{
    QString s = raw.trimmed();
    while (s.startsWith(QStringLiteral("./")))
    {
        s = s.mid(2);
    }
    while (s.endsWith(QLatin1Char('/')))
    {
        s.chop(1);
    }
    return QDir::cleanPath(s);
}

bool pathHasSymlinkParent(const QString& relPath, const QSet<QString>& declaredSymlinks)
{
    const QString norm = normalizeArchiveRelPath(relPath);
    if (norm.isEmpty() || norm == QLatin1String("."))
    {
        return false;
    }
    const QStringList parts = norm.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString prefix;
    for (int i = 0; i < parts.size() - 1; ++i)
    {
        prefix = prefix.isEmpty() ? parts[i] : (prefix + QLatin1Char('/') + parts[i]);
        if (declaredSymlinks.contains(prefix))
        {
            return true;
        }
    }
    return false;
}

bool splitArchiveEntryFields(const QString& line, QChar* typeOut, QString* entryTextOut)
{
    // bsdtar -tvf lines: "<mode> <nlink> <uid> <gid> <size> <mon> <day> <time/year> <name...>"
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty())
    {
        return false;
    }
    if (typeOut)
    {
        *typeOut = trimmed[0];
    }

    int i = 0;
    const int n = static_cast<int>(trimmed.size());
    for (int field = 0; field < 8; ++field)
    {
        while (i < n && trimmed[i].isSpace()) ++i;
        if (i >= n) return false;
        while (i < n && !trimmed[i].isSpace()) ++i;
    }
    while (i < n && trimmed[i].isSpace()) ++i;
    if (i >= n)
    {
        return false;
    }
    if (entryTextOut)
    {
        *entryTextOut = trimmed.mid(i);
    }
    return true;
}

bool hasEscapingDotDot(const QString& relPath)
{
    const QString normalized = relPath.trimmed();
    if (normalized.isEmpty())
    {
        return false;
    }
    if (normalized.startsWith(QLatin1Char('/')))
    {
        return true;
    }
    const QStringList parts = normalized.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& p : parts)
    {
        if (p == QLatin1String(".."))
        {
            return true;
        }
    }
    return false;
}

bool symlinkTargetEscapesRoot(const QString& linkPath, const QString& target)
{
    if (target.isEmpty())
    {
        return false;
    }
    if (target.startsWith(QLatin1Char('/')))
    {
        return true;
    }
    // Simulate stack resolution from linkPath's parent directory relative to extraction root.
    QStringList parts = linkPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (!parts.isEmpty())
    {
        parts.removeLast(); // parent directory of the link
    }
    int depth = static_cast<int>(parts.size());
    const QStringList targetParts = target.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& tp : targetParts)
    {
        if (tp == QLatin1String("."))
        {
            continue;
        }
        if (tp == QLatin1String(".."))
        {
            depth--;
            if (depth < 0)
            {
                return true;
            }
        }
        else
        {
            depth++;
        }
    }
    return false;
}

bool copyRegularFileAtomic(const QString& src,
                           const QString& dst,
                           const struct stat& srcStat,
                           std::atomic<bool>* cancelled,
                           const FinderProgressFn& onProgress,
                           QString* errorOut)
{
    const QByteArray srcEnc = QFile::encodeName(src);
    const QByteArray dstEnc = QFile::encodeName(dst);

    const int inFd = ::open(srcEnc.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (inFd < 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not open source file"), errno);
        return false;
    }

    const QFileInfo dstInfo(dst);
    const QString tmpPath = dstInfo.absolutePath() +
                            QStringLiteral("/.mavernix-copy-%1-%2.tmp")
                                .arg(QCoreApplication::applicationPid())
                                .arg(QDateTime::currentMSecsSinceEpoch());
    QString finalTmp = tmpPath;
    int outFd = -1;
    for (int attempt = 0; attempt < 32; ++attempt)
    {
        finalTmp = (attempt == 0) ? tmpPath : QStringLiteral("%1.%2").arg(tmpPath).arg(attempt);
        outFd = ::open(QFile::encodeName(finalTmp).constData(),
                       O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                       srcStat.st_mode & 0777);
        if (outFd >= 0 || errno != EEXIST)
        {
            break;
        }
    }
    if (outFd < 0)
    {
        const int err = errno;
        ::close(inFd);
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not create destination file"), err);
        return false;
    }

    std::vector<char> buf(kCopyChunkBytes);
    bool ok = true;
    while (true)
    {
        if (cancelled && cancelled->load())
        {
            if (errorOut) *errorOut = QStringLiteral("Operation cancelled.");
            ok = false;
            break;
        }
        const ssize_t nRead = ::read(inFd, buf.data(), buf.size());
        if (nRead == 0)
        {
            break;
        }
        if (nRead < 0)
        {
            if (errno == EINTR) continue;
            if (errorOut) *errorOut = errnoString(QStringLiteral("Read failed"), errno);
            ok = false;
            break;
        }
        ssize_t written = 0;
        while (written < nRead)
        {
            const ssize_t nWr = ::write(outFd, buf.data() + written, static_cast<size_t>(nRead - written));
            if (nWr < 0)
            {
                if (errno == EINTR) continue;
                if (errorOut) *errorOut = errnoString(QStringLiteral("Write failed"), errno);
                ok = false;
                break;
            }
            written += nWr;
        }
        if (!ok)
        {
            break;
        }
        if (onProgress)
        {
            onProgress(dstInfo.fileName(), nRead);
        }
    }

    if (ok)
    {
        ::fchmod(outFd, srcStat.st_mode & 0777);
        struct timespec times[2] = {srcStat.st_atim, srcStat.st_mtim};
        ::futimens(outFd, times);
    }

    const int closeOutErr = (::close(outFd) != 0) ? errno : 0;
    ::close(inFd);
    const QByteArray tmpEnc = QFile::encodeName(finalTmp);

    if (!ok || closeOutErr != 0)
    {
        ::unlink(tmpEnc.constData());
        if (ok && errorOut)
        {
            *errorOut = errnoString(QStringLiteral("Could not finalize destination file"), closeOutErr);
        }
        return false;
    }

    if (::rename(tmpEnc.constData(), dstEnc.constData()) != 0)
    {
        const int err = errno;
        ::unlink(tmpEnc.constData());
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not move copied file into place"), err);
        return false;
    }
    return true;
}

bool copySymlinkSafe(const QString& src, const QString& dst, QString* errorOut)
{
    const QByteArray srcEnc = QFile::encodeName(src);
    std::vector<char> targetBuf(4096);
    const ssize_t len = ::readlink(srcEnc.constData(), targetBuf.data(), targetBuf.size() - 1);
    if (len < 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not read symlink"), errno);
        return false;
    }
    targetBuf[static_cast<size_t>(len)] = '\0';

    const QByteArray dstEnc = QFile::encodeName(dst);
    ::unlink(dstEnc.constData());
    if (::symlink(targetBuf.data(), dstEnc.constData()) != 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not create symlink"), errno);
        return false;
    }
    return true;
}

QString splitArchiveBaseName(const QString& filePath)
{
    const QString name = QFileInfo(filePath).fileName();
    const QStringList doubleExts = {
        QStringLiteral(".tar.gz"),
        QStringLiteral(".tar.xz"),
        QStringLiteral(".tar.bz2"),
        QStringLiteral(".tar.zst"),
    };
    for (const QString& ext : doubleExts)
    {
        if (name.endsWith(ext, Qt::CaseInsensitive))
        {
            return name.left(name.size() - ext.size());
        }
    }
    return QFileInfo(filePath).completeBaseName();
}

} // namespace

bool pathExistsNoFollow(const QString& path)
{
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

QString uniqueAvailableName(const QString& destDir, const QString& baseName)
{
    const QString dir = QDir::cleanPath(destDir);
    if (!pathExistsNoFollow(dir + QLatin1Char('/') + baseName))
    {
        return baseName;
    }

    QString stem = baseName;
    QString suffix;
    const QStringList compoundExts = {
        QStringLiteral(".tar.gz"), QStringLiteral(".tar.xz"),
        QStringLiteral(".tar.bz2"), QStringLiteral(".tar.zst"),
    };
    bool matchedCompound = false;
    for (const QString& ext : compoundExts)
    {
        if (baseName.endsWith(ext, Qt::CaseInsensitive) && baseName.size() > ext.size())
        {
            stem = baseName.left(baseName.size() - ext.size());
            suffix = baseName.right(ext.size());
            matchedCompound = true;
            break;
        }
    }
    if (!matchedCompound)
    {
        const int dot = baseName.lastIndexOf(QLatin1Char('.'));
        if (dot > 0)
        {
            stem = baseName.left(dot);
            suffix = baseName.mid(dot);
        }
    }

    const QString firstCopy = stem + QStringLiteral(" copy") + suffix;
    if (!pathExistsNoFollow(dir + QLatin1Char('/') + firstCopy))
    {
        return firstCopy;
    }
    for (int i = 2; i < 10000; ++i)
    {
        const QString cand = stem + QStringLiteral(" copy %1").arg(i) + suffix;
        if (!pathExistsNoFollow(dir + QLatin1Char('/') + cand))
        {
            return cand;
        }
    }
    return stem + QStringLiteral(" copy ") + QString::number(QDateTime::currentMSecsSinceEpoch()) + suffix;
}

bool isSameFilesystem(const QString& pathA, const QString& pathB)
{
    auto statOrParent = [](const QString& p, struct stat& st) -> bool {
        if (::lstat(QFile::encodeName(p).constData(), &st) == 0)
        {
            return true;
        }
        const QString parent = QFileInfo(p).absolutePath();
        return ::lstat(QFile::encodeName(parent).constData(), &st) == 0;
    };
    struct stat a{};
    struct stat b{};
    if (!statOrParent(pathA, a) || !statOrParent(pathB, b))
    {
        return false;
    }
    return a.st_dev == b.st_dev;
}

bool isDescendantOrSamePath(const QString& candidateChild, const QString& ancestor)
{
    auto checkPair = [](const QString& c, const QString& a) -> bool {
        if (c.isEmpty() || a.isEmpty())
        {
            return false;
        }
        if (c == a)
        {
            return true;
        }
        if (a == QLatin1String("/"))
        {
            return c.startsWith(QLatin1Char('/'));
        }
        return c.startsWith(a + QLatin1Char('/'));
    };

    const QString child = QDir::cleanPath(candidateChild);
    const QString anc = QDir::cleanPath(ancestor);
    if (checkPair(child, anc))
    {
        return true;
    }

    const QString canonAnc = QFileInfo(anc).canonicalFilePath();
    if (!canonAnc.isEmpty())
    {
        QString canonChild = QFileInfo(child).canonicalFilePath();
        if (canonChild.isEmpty())
        {
            const QString parentCanon = QFileInfo(QFileInfo(child).absolutePath()).canonicalFilePath();
            if (!parentCanon.isEmpty())
            {
                canonChild = QDir::cleanPath(parentCanon + QLatin1Char('/') + QFileInfo(child).fileName());
            }
        }
        if (checkPair(canonChild, canonAnc))
        {
            return true;
        }
    }
    return false;
}

QString trashFilesDir()
{
    return QDir::cleanPath(QDir::homePath() + QStringLiteral("/.local/share/Trash/files"));
}

QString trashInfoDir()
{
    return QDir::cleanPath(QDir::homePath() + QStringLiteral("/.local/share/Trash/info"));
}

QString encodeTrashInfoPath(const QString& absPath)
{
    const QByteArray raw = QFile::encodeName(QDir::cleanPath(absPath));
    // Freedesktop Trash spec: percent-encode bytes outside unreserved + '/'.
    return QString::fromLatin1(raw.toPercentEncoding("/"));
}

QString decodeTrashInfoPath(const QString& encoded)
{
    return QFile::decodeName(QByteArray::fromPercentEncoding(encoded.toLatin1()));
}

bool validateTrashRestoreTarget(const QString& originalPath, QString* errorOut)
{
    if (originalPath.isEmpty())
    {
        if (errorOut) *errorOut = QStringLiteral("Trash metadata has an empty original path.");
        return false;
    }
    for (const QChar ch : originalPath)
    {
        if (ch.unicode() == 0 || ch.unicode() < 0x20)
        {
            if (errorOut) *errorOut = QStringLiteral("Trash restore path contains invalid control characters.");
            return false;
        }
    }
    if (!originalPath.startsWith(QLatin1Char('/')))
    {
        if (errorOut) *errorOut = QStringLiteral("Trash restore path must be absolute.");
        return false;
    }
    const QStringList parts = originalPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& part : parts)
    {
        if (part == QLatin1String("..") || part == QLatin1String("."))
        {
            if (errorOut) *errorOut = QStringLiteral("Trash restore path contains traversal segments.");
            return false;
        }
    }
    const QString cleaned = QDir::cleanPath(originalPath);
    const QString home = QDir::cleanPath(QDir::homePath());
    if (cleaned == QLatin1String("/") || cleaned == home)
    {
        if (errorOut) *errorOut = QStringLiteral("Refusing to restore over “%1”.").arg(cleaned);
        return false;
    }
    return true;
}

bool parseTrashInfoFile(const QString& trashInfoPath, QString* origPathOut, QDateTime* deletionDateOut)
{
    QFile file(trashInfoPath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return false;
    }
    if (file.size() > 64 * 1024)
    {
        return false;
    }
    bool inSection = false;
    bool gotPath = false;
    const QStringList lines = QString::fromUtf8(file.read(64 * 1024)).split(QLatin1Char('\n'));
    for (const QString& raw : lines)
    {
        const QString line = raw.trimmed();
        if (line == QLatin1String("[Trash Info]"))
        {
            inSection = true;
            continue;
        }
        if (line.startsWith(QLatin1Char('[')))
        {
            inSection = false;
            continue;
        }
        if (!inSection) continue;
        if (line.startsWith(QLatin1String("Path=")))
        {
            if (origPathOut)
            {
                *origPathOut = decodeTrashInfoPath(line.mid(5));
            }
            gotPath = true;
        }
        else if (line.startsWith(QLatin1String("DeletionDate=")) && deletionDateOut)
        {
            *deletionDateOut = QDateTime::fromString(line.mid(13), Qt::ISODate);
        }
    }
    return gotPath;
}

bool validateArchiveListing(const QString& bsdtarTvfOutput, QString* errorOut)
{
    static constexpr int kMaxArchiveEntries = 50000;
    const QStringList lines = bsdtarTvfOutput.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.size() > kMaxArchiveEntries)
    {
        if (errorOut) *errorOut = QStringLiteral("Archive blocked: too many entries (%1).").arg(lines.size());
        return false;
    }

    QSet<QString> declaredSymlinks;
    for (const QString& line : lines)
    {
        if (line.trimmed().isEmpty())
        {
            continue;
        }
        QChar entryType;
        QString entryText;
        if (!splitArchiveEntryFields(line, &entryType, &entryText))
        {
            if (errorOut) *errorOut = QStringLiteral("Archive blocked: unrecognized listing line.");
            return false;
        }
        if (hasControlChars(entryText))
        {
            if (errorOut) *errorOut = QStringLiteral("Archive blocked: entry contains control characters.");
            return false;
        }
        if (entryType != QLatin1Char('-') && entryType != QLatin1Char('d') &&
            entryType != QLatin1Char('l') && entryType != QLatin1Char('h'))
        {
            if (errorOut) *errorOut = QStringLiteral("Archive blocked: unsupported special entry type “%1”.").arg(entryType);
            return false;
        }
        if (entryType == QLatin1Char('l'))
        {
            if (entryText.count(QStringLiteral(" -> ")) != 1)
            {
                if (errorOut) *errorOut = QStringLiteral("Archive blocked: ambiguous symlink entry.");
                return false;
            }
            const int arrow = entryText.indexOf(QStringLiteral(" -> "));
            const QString linkName = entryText.left(arrow);
            const QString target = entryText.mid(arrow + 4);
            if (hasEscapingDotDot(linkName) || pathHasSymlinkParent(linkName, declaredSymlinks))
            {
                if (errorOut) *errorOut = QStringLiteral("Archive blocked: unsafe symlink path “%1”.").arg(linkName);
                return false;
            }
            if (symlinkTargetEscapesRoot(linkName, target))
            {
                if (errorOut) *errorOut = QStringLiteral("Archive blocked: symlink “%1” escapes destination.").arg(linkName);
                return false;
            }
            const QString normLink = normalizeArchiveRelPath(linkName);
            if (!normLink.isEmpty() && normLink != QLatin1String("."))
            {
                declaredSymlinks.insert(normLink);
            }
            continue;
        }
        if (entryType == QLatin1Char('h'))
        {
            if (entryText.count(QStringLiteral(" link to ")) != 1)
            {
                if (errorOut) *errorOut = QStringLiteral("Archive blocked: ambiguous hardlink entry.");
                return false;
            }
            const int linkIdx = entryText.indexOf(QStringLiteral(" link to "));
            const QString entryName = entryText.left(linkIdx);
            const QString target = entryText.mid(linkIdx + 9);
            if (hasEscapingDotDot(entryName) || hasEscapingDotDot(target) ||
                pathHasSymlinkParent(entryName, declaredSymlinks) ||
                pathHasSymlinkParent(target, declaredSymlinks))
            {
                if (errorOut) *errorOut = QStringLiteral("Archive blocked: unsafe hardlink “%1”.").arg(entryName);
                return false;
            }
            continue;
        }
        if (hasEscapingDotDot(entryText) || pathHasSymlinkParent(entryText, declaredSymlinks))
        {
            if (errorOut) *errorOut = QStringLiteral("Archive blocked: unsafe entry path “%1”.").arg(entryText);
            return false;
        }
    }
    return true;
}

bool isSupportedArchivePath(const QString& path)
{
    const QString lower = path.toLower();
    static const QStringList kExts = {
        QStringLiteral(".zip"),
        QStringLiteral(".tar"),
        QStringLiteral(".tar.gz"),
        QStringLiteral(".tgz"),
        QStringLiteral(".tar.xz"),
        QStringLiteral(".txz"),
        QStringLiteral(".tar.bz2"),
        QStringLiteral(".tbz2"),
        QStringLiteral(".tar.zst"),
        QStringLiteral(".7z"),
    };
    for (const QString& ext : kExts)
    {
        if (lower.endsWith(ext))
        {
            return true;
        }
    }
    return false;
}

bool removeRecursivelySafe(const QString& path, QString* errorOut)
{
    const QByteArray enc = QFile::encodeName(path);
    struct stat st{};
    if (::lstat(enc.constData(), &st) != 0)
    {
        if (errno == ENOENT)
        {
            return true;
        }
        if (errorOut) *errorOut = errnoString(QStringLiteral("Cannot access “%1”").arg(path), errno);
        return false;
    }

    // CRITICAL: never follow symlinks; unlink the symlink itself.
    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode))
    {
        if (::unlink(enc.constData()) != 0 && errno != ENOENT)
        {
            if (errorOut) *errorOut = errnoString(QStringLiteral("Could not delete “%1”").arg(path), errno);
            return false;
        }
        return true;
    }

    const int dirfd = ::open(enc.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dirfd < 0)
    {
        if (errno == ENOENT)
        {
            return true;
        }
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not open folder “%1”").arg(path), errno);
        return false;
    }
    if (!removeDirFdRecursive(dirfd, path, errorOut))
    {
        return false;
    }
    if (::rmdir(enc.constData()) != 0 && errno != ENOENT)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not remove folder “%1”").arg(path), errno);
        return false;
    }
    return true;
}

bool copyEntrySafe(const QString& src,
                   const QString& dst,
                   std::atomic<bool>* cancelled,
                   const FinderProgressFn& onProgress,
                   QString* errorOut)
{
    if (cancelled && cancelled->load())
    {
        if (errorOut) *errorOut = QStringLiteral("Operation cancelled.");
        return false;
    }

    const QByteArray srcEnc = QFile::encodeName(src);
    struct stat st{};
    if (::lstat(srcEnc.constData(), &st) != 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Cannot read “%1”").arg(src), errno);
        return false;
    }

    if (S_ISLNK(st.st_mode))
    {
        return copySymlinkSafe(src, dst, errorOut);
    }

    if (S_ISREG(st.st_mode))
    {
        return copyRegularFileAtomic(src, dst, st, cancelled, onProgress, errorOut);
    }

    if (S_ISDIR(st.st_mode))
    {
        if (isDescendantOrSamePath(dst, src))
        {
            if (errorOut) *errorOut = QStringLiteral("Cannot copy a folder into itself.");
            return false;
        }
        const QByteArray dstEnc = QFile::encodeName(dst);
        if (::mkdir(dstEnc.constData(), (st.st_mode & 0777) | 0700) != 0 && errno != EEXIST)
        {
            if (errorOut) *errorOut = errnoString(QStringLiteral("Could not create folder “%1”").arg(dst), errno);
            return false;
        }
        // Pin destination with O_NOFOLLOW|O_DIRECTORY so an existing symlinked dir is rejected.
        const int dstFd = ::open(dstEnc.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dstFd < 0)
        {
            if (errorOut) *errorOut = errnoString(QStringLiteral("Unsafe destination folder “%1”").arg(dst), errno);
            return false;
        }
        const int srcFd = ::open(srcEnc.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (srcFd < 0)
        {
            ::close(dstFd);
            if (errorOut) *errorOut = errnoString(QStringLiteral("Could not list folder “%1”").arg(src), errno);
            return false;
        }
        DIR* dir = ::fdopendir(srcFd);
        if (!dir)
        {
            const int err = errno;
            ::close(srcFd);
            ::close(dstFd);
            if (errorOut) *errorOut = errnoString(QStringLiteral("Could not list folder “%1”").arg(src), err);
            return false;
        }
        bool ok = true;
        while (struct dirent* ent = ::readdir(dir))
        {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0)
            {
                continue;
            }
            const QString name = QFile::decodeName(ent->d_name);
            if (!copyEntrySafe(src + QLatin1Char('/') + name,
                               dst + QLatin1Char('/') + name,
                               cancelled, onProgress, errorOut))
            {
                ok = false;
                break;
            }
        }
        ::closedir(dir); // closes srcFd
        if (ok)
        {
            ::fchmod(dstFd, st.st_mode & 0777);
        }
        ::close(dstFd);
        return ok;
    }

    if (errorOut) *errorOut = QStringLiteral("Unsupported special file “%1”.").arg(src);
    return false;
}

bool moveEntrySafe(const QString& src,
                   const QString& dst,
                   std::atomic<bool>* cancelled,
                   const FinderProgressFn& onProgress,
                   QString* errorOut)
{
    if (isDescendantOrSamePath(dst, src))
    {
        if (errorOut) *errorOut = QStringLiteral("Cannot move a folder into itself.");
        return false;
    }

    if (isSameFilesystem(src, dst))
    {
        if (pathExistsNoFollow(dst))
        {
            if (!removeRecursivelySafe(dst, errorOut))
            {
                return false;
            }
        }
        if (::rename(QFile::encodeName(src).constData(), QFile::encodeName(dst).constData()) == 0)
        {
            if (onProgress) onProgress(QFileInfo(dst).fileName(), 0);
            return true;
        }
        if (errno != EXDEV)
        {
            if (errorOut) *errorOut = errnoString(QStringLiteral("Move failed"), errno);
            return false;
        }
    }

    // Cross-filesystem move: stage full copy into sibling temp dir BEFORE replacing dst.
    const QString dstParent = QFileInfo(dst).absolutePath();
    QTemporaryDir stageDir(dstParent + QStringLiteral("/.mavernix-mv-XXXXXX"));
    if (!stageDir.isValid())
    {
        if (errorOut) *errorOut = QStringLiteral("Could not create temporary staging folder.");
        return false;
    }
    ::chmod(QFile::encodeName(stageDir.path()).constData(), 0700);
    const QString staged = stageDir.filePath(QStringLiteral("payload"));
    if (!copyEntrySafe(src, staged, cancelled, onProgress, errorOut))
    {
        return false;
    }
    if (pathExistsNoFollow(dst))
    {
        if (!removeRecursivelySafe(dst, errorOut))
        {
            return false;
        }
    }
    if (!renameNoReplaceOps(staged, dst, nullptr, errorOut))
    {
        return false;
    }
    return removeRecursivelySafe(src, errorOut);
}

bool moveToTrashSafe(const QString& srcPath,
                     std::atomic<bool>* cancelled,
                     const FinderProgressFn& onProgress,
                     QString* errorOut)
{
    const QString cleanedSrc = QDir::cleanPath(srcPath);
    const QString trashRoot = QDir::cleanPath(QDir::homePath() + QStringLiteral("/.local/share/Trash"));
    if (cleanedSrc == QLatin1String("/") || cleanedSrc == QDir::cleanPath(QDir::homePath()) ||
        cleanedSrc == trashRoot || cleanedSrc == trashFilesDir() || cleanedSrc == trashInfoDir() ||
        isDescendantOrSamePath(trashRoot, cleanedSrc))
    {
        if (errorOut) *errorOut = QStringLiteral("Refusing to move “%1” to Trash.").arg(cleanedSrc);
        return false;
    }

    const QString filesDir = trashFilesDir();
    const QString infoDir = trashInfoDir();
    if (!ensureDirMode(filesDir, 0700, errorOut) || !ensureDirMode(infoDir, 0700, errorOut))
    {
        return false;
    }

    const QString baseName = QFileInfo(cleanedSrc).fileName();
    QString trashName = baseName;
    QString infoPath;
    int infoFd = -1;

    for (int i = 0; i < 10000; ++i)
    {
        if (i == 0)
        {
            trashName = baseName;
        }
        else
        {
            const int dot = baseName.lastIndexOf(QLatin1Char('.'));
            trashName = (dot > 0)
                ? QStringLiteral("%1.%2%3").arg(baseName.left(dot)).arg(i).arg(baseName.mid(dot))
                : QStringLiteral("%1.%2").arg(baseName).arg(i);
        }
        if (pathExistsNoFollow(filesDir + QLatin1Char('/') + trashName))
        {
            continue;
        }
        infoPath = infoDir + QLatin1Char('/') + trashName + QStringLiteral(".trashinfo");
        infoFd = ::open(QFile::encodeName(infoPath).constData(),
                        O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                        0600);
        if (infoFd >= 0)
        {
            break;
        }
        if (errno != EEXIST)
        {
            if (errorOut) *errorOut = errnoString(QStringLiteral("Could not create Trash info"), errno);
            return false;
        }
    }
    if (infoFd < 0)
    {
        if (errorOut) *errorOut = QStringLiteral("Could not reserve a unique name in Trash.");
        return false;
    }

    const QByteArray payload =
        QByteArray("[Trash Info]\nPath=") +
        encodeTrashInfoPath(cleanedSrc).toUtf8() +
        "\nDeletionDate=" +
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")).toUtf8() +
        "\n";
    const ssize_t wr = ::write(infoFd, payload.constData(), static_cast<size_t>(payload.size()));
    ::close(infoFd);
    if (wr != payload.size())
    {
        ::unlink(QFile::encodeName(infoPath).constData());
        if (errorOut) *errorOut = QStringLiteral("Could not write Trash metadata.");
        return false;
    }

    const QString trashTarget = filesDir + QLatin1Char('/') + trashName;
    if (!moveEntrySafe(cleanedSrc, trashTarget, cancelled, onProgress, errorOut))
    {
        ::unlink(QFile::encodeName(infoPath).constData());
        return false;
    }
    return true;
}

bool restoreFromTrashSafe(const QString& trashedFilePath,
                          std::atomic<bool>* cancelled,
                          const FinderProgressFn& onProgress,
                          QString* errorOut)
{
    const QString cleaned = QDir::cleanPath(trashedFilePath);
    const QString trashName = QFileInfo(cleaned).fileName();
    const QString infoPath = trashInfoDir() + QLatin1Char('/') + trashName + QStringLiteral(".trashinfo");

    QString origPath;
    if (!parseTrashInfoFile(infoPath, &origPath, nullptr))
    {
        if (errorOut) *errorOut = QStringLiteral("Missing Trash metadata for “%1”.").arg(trashName);
        return false;
    }
    if (!validateTrashRestoreTarget(origPath, errorOut))
    {
        return false;
    }

    const QString parentDir = QFileInfo(origPath).absolutePath();
    if (!ensureParentDirsExistNoChmod(parentDir, errorOut))
    {
        return false;
    }

    QString finalTarget = origPath;
    if (pathExistsNoFollow(finalTarget))
    {
        finalTarget = parentDir + QLatin1Char('/') + uniqueAvailableName(parentDir, QFileInfo(origPath).fileName());
    }
    if (!moveEntrySafe(cleaned, finalTarget, cancelled, onProgress, errorOut))
    {
        return false;
    }
    ::unlink(QFile::encodeName(infoPath).constData());
    return true;
}

bool emptyTrashSafe(std::atomic<bool>* cancelled,
                    const FinderProgressFn& onProgress,
                    QString* errorOut)
{
    for (const QString& folder : {trashFilesDir(), trashInfoDir()})
    {
        QDir dir(folder);
        if (!dir.exists())
        {
            continue;
        }
        const QStringList entries = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QString& name : entries)
        {
            if (cancelled && cancelled->load())
            {
                if (errorOut) *errorOut = QStringLiteral("Operation cancelled.");
                return false;
            }
            if (onProgress) onProgress(name, 0);
            if (!removeRecursivelySafe(dir.filePath(name), errorOut))
            {
                return false;
            }
        }
    }
    return true;
}

bool renameEntrySafe(const QString& srcPath,
                     const QString& newName,
                     QString* newPathOut,
                     QString* errorOut)
{
    if (newName.isEmpty() || newName == QLatin1String(".") || newName == QLatin1String("..") ||
        newName.contains(QLatin1Char('/')))
    {
        if (errorOut) *errorOut = QStringLiteral("Invalid file name “%1”.").arg(newName);
        return false;
    }
    for (const QChar ch : newName)
    {
        if (ch.unicode() == 0 || ch.unicode() < 0x20)
        {
            if (errorOut) *errorOut = QStringLiteral("File name contains invalid control characters.");
            return false;
        }
    }
    const QString cleaned = QDir::cleanPath(srcPath);
    const QString parentDir = QFileInfo(cleaned).absolutePath();
    const QString dst = parentDir + QLatin1Char('/') + newName;
    if (cleaned == dst)
    {
        if (newPathOut) *newPathOut = dst;
        return true;
    }
    if (pathExistsNoFollow(dst))
    {
        if (errorOut) *errorOut = QStringLiteral("An item named “%1” already exists.").arg(newName);
        return false;
    }
    int rerr = 0;
    if (!renameNoReplaceOps(cleaned, dst, &rerr, errorOut))
    {
        if (rerr == EEXIST && errorOut)
        {
            *errorOut = QStringLiteral("An item named “%1” already exists.").arg(newName);
        }
        return false;
    }
    if (newPathOut) *newPathOut = dst;
    return true;
}

bool createNewFolderSafe(const QString& parentDir,
                         QString* createdPathOut,
                         QString* errorOut)
{
    const QString name = uniqueAvailableName(parentDir, QStringLiteral("untitled folder"));
    const QString target = QDir::cleanPath(parentDir) + QLatin1Char('/') + name;
    if (::mkdir(QFile::encodeName(target).constData(), 0755) != 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not create folder"), errno);
        return false;
    }
    if (createdPathOut) *createdPathOut = target;
    return true;
}

// --- Dialogs ------------------------------------------------------------------

FinderConflictDialog::FinderConflictDialog(const QString& itemName, const QString& destDir, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Copy"));
    setModal(true);
    setMinimumWidth(380);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    auto* msg = new QLabel(
        QStringLiteral("An item named “%1” already exists in “%2”. Do you want to replace it?")
            .arg(itemName, QFileInfo(destDir).fileName().isEmpty() ? destDir : QFileInfo(destDir).fileName()),
        this);
    msg->setTextFormat(Qt::PlainText);
    msg->setWordWrap(true);
    root->addWidget(msg);

    m_applyAll = new QCheckBox(QStringLiteral("Apply to all"), this);
    root->addWidget(m_applyAll);

    auto* btns = new QHBoxLayout();
    auto* stopBtn = new QPushButton(QStringLiteral("Stop"), this);
    auto* skipBtn = new QPushButton(QStringLiteral("Skip"), this);
    auto* keepBtn = new QPushButton(QStringLiteral("Keep Both"), this);
    auto* replaceBtn = new QPushButton(QStringLiteral("Replace"), this);
    replaceBtn->setDefault(true);

    connect(stopBtn, &QPushButton::clicked, this, [this]() { m_choice = FinderConflictChoice::Stop; accept(); });
    connect(skipBtn, &QPushButton::clicked, this, [this]() { m_choice = FinderConflictChoice::Skip; accept(); });
    connect(keepBtn, &QPushButton::clicked, this, [this]() { m_choice = FinderConflictChoice::KeepBoth; accept(); });
    connect(replaceBtn, &QPushButton::clicked, this, [this]() { m_choice = FinderConflictChoice::Replace; accept(); });

    btns->addWidget(stopBtn);
    btns->addStretch(1);
    btns->addWidget(skipBtn);
    btns->addWidget(keepBtn);
    btns->addWidget(replaceBtn);
    root->addLayout(btns);
}

bool FinderConflictDialog::applyToAll() const
{
    return m_applyAll && m_applyAll->isChecked();
}

FinderProgressDialog::FinderProgressDialog(const QString& title, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(title);
    setMinimumWidth(360);
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(8);

    m_titleLabel = new QLabel(title, this);
    m_titleLabel->setTextFormat(Qt::PlainText);
    QFont f = m_titleLabel->font();
    f.setBold(true);
    m_titleLabel->setFont(f);
    root->addWidget(m_titleLabel);

    m_itemLabel = new QLabel(QStringLiteral("Preparing..."), this);
    m_itemLabel->setTextFormat(Qt::PlainText);
    m_itemLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    root->addWidget(m_itemLabel);

    auto* row = new QHBoxLayout();
    m_bar = new QProgressBar(this);
    m_bar->setRange(0, 0);
    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        m_cancelBtn->setEnabled(false);
        m_itemLabel->setText(QStringLiteral("Cancelling..."));
        emit cancelRequested();
    });
    row->addWidget(m_bar, 1);
    row->addWidget(m_cancelBtn);
    root->addLayout(row);

    m_showTimer = new QTimer(this);
    m_showTimer->setSingleShot(true);
    connect(m_showTimer, &QTimer::timeout, this, [this]() {
        if (!m_done) show();
    });
}

void FinderProgressDialog::setStatus(const QString& currentItem, int itemsDone, int itemsTotal)
{
    if (itemsTotal > 0)
    {
        m_bar->setRange(0, itemsTotal);
        m_bar->setValue(qBound(0, itemsDone, itemsTotal));
    }
    if (!currentItem.isEmpty())
    {
        const int w = qMax(200, m_itemLabel->width() - 4);
        m_itemLabel->setText(m_itemLabel->fontMetrics().elidedText(currentItem, Qt::ElideMiddle, w));
    }
}

void FinderProgressDialog::scheduleShow(int delayMs)
{
    m_showTimer->start(delayMs);
}

void FinderProgressDialog::markDone()
{
    m_done = true;
    m_showTimer->stop();
    close();
}

// --- Async Runner -------------------------------------------------------------

namespace
{

FinderConflictChoice askConflictViaUi(const std::shared_ptr<FinderOpRunner::OpState>& state,
                                      const QPointer<FinderOpRunner>& self,
                                      const QString& itemName,
                                      const QString& destDir,
                                      bool* applyAllOut)
{
    {
        std::lock_guard<std::mutex> lock(state->conflictMutex);
        state->conflictReady = false;
        state->conflictChoice = FinderConflictChoice::Stop;
        state->conflictApplyAll = false;
    }

    QCoreApplication* app = QCoreApplication::instance();
    if (!app || state->cancelled.load())
    {
        if (applyAllOut) *applyAllOut = false;
        return FinderConflictChoice::Stop;
    }

    QMetaObject::invokeMethod(
        app,
        [state, self, itemName, destDir]() {
            if (!self || state->cancelled.load())
            {
                std::lock_guard<std::mutex> lock(state->conflictMutex);
                state->conflictChoice = FinderConflictChoice::Stop;
                state->conflictApplyAll = false;
                state->conflictReady = true;
                state->conflictCv.notify_all();
                return;
            }
            QWidget* parent = qobject_cast<QWidget*>(self->parent());
            FinderConflictDialog dlg(itemName, destDir, parent);
            dlg.exec();
            {
                std::lock_guard<std::mutex> lock(state->conflictMutex);
                state->conflictChoice = dlg.choice();
                state->conflictApplyAll = dlg.applyToAll();
                state->conflictReady = true;
            }
            state->conflictCv.notify_all();
        },
        Qt::QueuedConnection);

    std::unique_lock<std::mutex> lock(state->conflictMutex);
    state->conflictCv.wait(lock, [&]() {
        return state->conflictReady || state->cancelled.load();
    });
    if (state->cancelled.load())
    {
        if (applyAllOut) *applyAllOut = false;
        return FinderConflictChoice::Stop;
    }
    if (applyAllOut) *applyAllOut = state->conflictApplyAll;
    return state->conflictChoice;
}

void runOpWorker(const std::shared_ptr<FinderOpRunner::OpState>& state,
                 const QPointer<FinderOpRunner>& self,
                 const QPointer<FinderProgressDialog>& progress)
{
    auto postProgress = [&](const QString& item, int done, int total) {
        if (QCoreApplication* app = QCoreApplication::instance())
        {
            QMetaObject::invokeMethod(
                app,
                [self, progress, item, done, total]() {
                    if (self && progress)
                    {
                        progress->setStatus(item, done, total);
                    }
                },
                Qt::QueuedConnection);
        }
    };

    bool ok = true;
    QString err;
    bool hasDefaultChoice = false;
    FinderConflictChoice defaultChoice = FinderConflictChoice::Skip;

    const int total = qMax(1, static_cast<int>(state->sources.size()));
    int done = 0;

    auto resolveDst = [&](const QString& src, const QString& targetDir, QString* outDst) -> bool {
        const QString base = QFileInfo(src).fileName();
        QString cand = targetDir + QLatin1Char('/') + base;
        if (state->kind == FinderOpKind::Duplicate)
        {
            *outDst = targetDir + QLatin1Char('/') + uniqueAvailableName(targetDir, base);
            return true;
        }
        if (QDir::cleanPath(src) == QDir::cleanPath(cand))
        {
            if (state->kind == FinderOpKind::Move)
            {
                return false;
            }
            *outDst = targetDir + QLatin1Char('/') + uniqueAvailableName(targetDir, base);
            return true;
        }
        if (pathExistsNoFollow(cand))
        {
            FinderConflictChoice c = defaultChoice;
            if (!hasDefaultChoice)
            {
                bool applyAll = false;
                c = askConflictViaUi(state, self, base, targetDir, &applyAll);
                if (applyAll)
                {
                    hasDefaultChoice = true;
                    defaultChoice = c;
                }
            }
            if (c == FinderConflictChoice::Stop)
            {
                state->cancelled.store(true);
                err = QStringLiteral("Operation stopped.");
                ok = false;
                return false;
            }
            if (c == FinderConflictChoice::Skip)
            {
                return false;
            }
            if (c == FinderConflictChoice::KeepBoth)
            {
                cand = targetDir + QLatin1Char('/') + uniqueAvailableName(targetDir, base);
            }
            else if (c == FinderConflictChoice::Replace)
            {
                if (!removeRecursivelySafe(cand, &err))
                {
                    ok = false;
                    return false;
                }
            }
        }
        *outDst = cand;
        return true;
    };

    if (state->kind == FinderOpKind::EmptyTrash)
    {
        ok = emptyTrashSafe(&state->cancelled, [&](const QString& name, qint64) {
            postProgress(name, done, total);
        }, &err);
    }
    else if (state->kind == FinderOpKind::CompressZip)
    {
        if (state->sources.isEmpty())
        {
            ok = false;
            err = QStringLiteral("Nothing selected to compress.");
        }
        else
        {
            const QString parentDir = QFileInfo(state->sources.first()).absolutePath();
            const QString rawBase = (state->sources.size() == 1)
                ? QFileInfo(state->sources.first()).fileName() + QStringLiteral(".zip")
                : QStringLiteral("Archive.zip");
            postProgress(rawBase, 0, 1);

            QTemporaryDir tmpDir(parentDir + QStringLiteral("/.mavernix-zip-XXXXXX"));
            if (!tmpDir.isValid())
            {
                ok = false;
                err = QStringLiteral("Could not create temporary staging folder.");
            }
            else
            {
                ::chmod(QFile::encodeName(tmpDir.path()).constData(), 0700);
                const QString tmpZip = tmpDir.filePath(QStringLiteral("archive.zip"));
                QStringList args = {QStringLiteral("-a"), QStringLiteral("-cf"), tmpZip};
                for (const QString& src : state->sources)
                {
                    const QFileInfo sfi(src);
                    // Prefix with "./" to neutralize both "-" flags and bsdtar "@archive" syntax.
                    args << QStringLiteral("-C") << sfi.absolutePath()
                         << (QStringLiteral("./") + sfi.fileName());
                }
                if (!runCappedSubprocess(QStringLiteral("bsdtar"), args, 300000,
                                         1024LL * 1024 * 1024, 300, nullptr, &state->cancelled))
                {
                    ok = false;
                    err = state->cancelled.load()
                        ? QStringLiteral("Operation cancelled.")
                        : QStringLiteral("Compression failed.");
                }
                else
                {
                    QString finalPath;
                    if (!placeUniqueNoReplaceOps(tmpZip, parentDir, rawBase, &finalPath, &err))
                    {
                        ok = false;
                    }
                }
            }
        }
    }
    else if (state->kind == FinderOpKind::ExtractArchive)
    {
        for (const QString& archivePath : state->sources)
        {
            if (state->cancelled.load())
            {
                ok = false;
                err = QStringLiteral("Operation cancelled.");
                break;
            }
            const QString archName = QFileInfo(archivePath).fileName();
            struct stat stBefore{};
            if (!archivePath.startsWith(QLatin1Char('/')) ||
                ::lstat(QFile::encodeName(archivePath).constData(), &stBefore) != 0 ||
                !S_ISREG(stBefore.st_mode))
            {
                ok = false;
                err = QStringLiteral("Archive “%1” is not a regular file.").arg(archName);
                break;
            }

            postProgress(QStringLiteral("Inspecting %1...").arg(archName), done, total);
            QByteArray listingBytes;
            if (!runCappedSubprocess(QStringLiteral("bsdtar"),
                                     {QStringLiteral("-tvf"), archivePath},
                                     60000, 512LL * 1024 * 1024, 60,
                                     &listingBytes, &state->cancelled, 16LL * 1024 * 1024))
            {
                ok = false;
                err = state->cancelled.load()
                    ? QStringLiteral("Operation cancelled.")
                    : QStringLiteral("Could not inspect archive “%1”.").arg(archName);
                break;
            }
            if (!validateArchiveListing(QString::fromUtf8(listingBytes), &err))
            {
                ok = false;
                break;
            }

            // Re-verify archive identity to close TOCTOU window between inspect and extract.
            struct stat stAfter{};
            if (::lstat(QFile::encodeName(archivePath).constData(), &stAfter) != 0 ||
                !S_ISREG(stAfter.st_mode) ||
                stAfter.st_dev != stBefore.st_dev || stAfter.st_ino != stBefore.st_ino)
            {
                ok = false;
                err = QStringLiteral("Archive “%1” changed during inspection.").arg(archName);
                break;
            }

            const QString parentDir = QFileInfo(archivePath).absolutePath();
            QTemporaryDir tmpStage(parentDir + QStringLiteral("/.mavernix-ext-XXXXXX"));
            if (!tmpStage.isValid())
            {
                ok = false;
                err = QStringLiteral("Could not create temporary extraction folder.");
                break;
            }
            ::chmod(QFile::encodeName(tmpStage.path()).constData(), 0700);
            const QString tmpOut = tmpStage.filePath(QStringLiteral("out"));
            if (::mkdir(QFile::encodeName(tmpOut).constData(), 0700) != 0)
            {
                ok = false;
                err = errnoString(QStringLiteral("Could not create extraction folder"), errno);
                break;
            }

            postProgress(QStringLiteral("Extracting %1...").arg(archName), done, total);
            const QStringList exArgs = {
                QStringLiteral("-xf"), archivePath,
                QStringLiteral("-C"), tmpOut,
                QStringLiteral("--no-same-owner"),
                QStringLiteral("--no-same-permissions"),
                QStringLiteral("--no-acls"),
                QStringLiteral("--no-xattrs"),
                QStringLiteral("--no-fflags"),
                QStringLiteral("--no-mac-metadata"),
            };
            if (!runCappedSubprocess(QStringLiteral("bsdtar"), exArgs, 300000,
                                     1024LL * 1024 * 1024, 300, nullptr, &state->cancelled))
            {
                ok = false;
                err = state->cancelled.load()
                    ? QStringLiteral("Operation cancelled.")
                    : QStringLiteral("Could not extract “%1”.").arg(archName);
                break;
            }
            const QString folderBase = splitArchiveBaseName(archivePath);
            QString finalOut;
            if (!placeUniqueNoReplaceOps(tmpOut, parentDir, folderBase, &finalOut, &err))
            {
                ok = false;
                break;
            }
            done++;
        }
    }
    else
    {
        for (const QString& src : state->sources)
        {
            if (state->cancelled.load())
            {
                ok = false;
                if (err.isEmpty()) err = QStringLiteral("Operation cancelled.");
                break;
            }
            const QString name = QFileInfo(src).fileName();
            postProgress(name, done, total);

            FinderProgressFn cb = [&](const QString& cur, qint64) {
                postProgress(cur, done, total);
            };

            if (state->kind == FinderOpKind::Copy || state->kind == FinderOpKind::Duplicate)
            {
                const QString targetDir = (state->kind == FinderOpKind::Duplicate)
                    ? QFileInfo(src).absolutePath()
                    : state->destDir;
                QString dst;
                if (resolveDst(src, targetDir, &dst))
                {
                    if (!copyEntrySafe(src, dst, &state->cancelled, cb, &err))
                    {
                        ok = false;
                        break;
                    }
                }
                else if (!ok)
                {
                    break;
                }
            }
            else if (state->kind == FinderOpKind::Move)
            {
                QString dst;
                if (resolveDst(src, state->destDir, &dst))
                {
                    if (!moveEntrySafe(src, dst, &state->cancelled, cb, &err))
                    {
                        ok = false;
                        break;
                    }
                }
                else if (!ok)
                {
                    break;
                }
            }
            else if (state->kind == FinderOpKind::MoveToTrash)
            {
                if (!moveToTrashSafe(src, &state->cancelled, cb, &err))
                {
                    ok = false;
                    break;
                }
            }
            else if (state->kind == FinderOpKind::PutBack)
            {
                if (!restoreFromTrashSafe(src, &state->cancelled, cb, &err))
                {
                    ok = false;
                    break;
                }
            }
            else if (state->kind == FinderOpKind::DeleteImmediately)
            {
                if (!removeRecursivelySafe(src, &err))
                {
                    ok = false;
                    break;
                }
            }
            done++;
        }
    }

    if (QCoreApplication* app = QCoreApplication::instance())
    {
        QMetaObject::invokeMethod(
            app,
            [self, progress, ok, err]() {
                if (progress)
                {
                    progress->markDone();
                    progress->deleteLater();
                }
                if (self)
                {
                    emit self->finished(ok, err);
                    self->deleteLater();
                }
            },
            Qt::QueuedConnection);
    }
}

} // namespace

FinderOpRunner::FinderOpRunner(FinderOpKind kind,
                               QStringList sources,
                               QString destDir,
                               QWidget* parentWindow)
    : QObject(parentWindow),
      m_state(std::make_shared<OpState>()),
      m_parentWindow(parentWindow)
{
    m_state->kind = kind;
    m_state->sources = std::move(sources);
    m_state->destDir = QDir::cleanPath(std::move(destDir));
    m_progress = new FinderProgressDialog(opTitle(kind), parentWindow);
    connect(m_progress, &FinderProgressDialog::cancelRequested, this, &FinderOpRunner::cancel);
}

FinderOpRunner::~FinderOpRunner()
{
    cancel();
    if (m_thread && m_thread->isRunning())
    {
        m_thread->wait(3000);
    }
}

void FinderOpRunner::start()
{
    m_progress->scheduleShow(200);
    auto state = m_state;
    QPointer<FinderOpRunner> self(this);
    QPointer<FinderProgressDialog> progress(m_progress);
    m_thread = QThread::create([state, self, progress]() {
        runOpWorker(state, self, progress);
    });
    connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
    m_thread->start();
}

void FinderOpRunner::cancel()
{
    if (m_state)
    {
        m_state->cancelled.store(true);
        m_state->conflictCv.notify_all();
    }
}

QString resolveFinderLaunchPath(const QString& rawArg)
{
    const QString trimmed = rawArg.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }
    if (trimmed.startsWith(QLatin1String("trash:///"), Qt::CaseInsensitive) ||
        trimmed.compare(QLatin1String("trash:/"), Qt::CaseInsensitive) == 0)
    {
        const QString trashDir = trashFilesDir();
        QDir().mkpath(trashDir);
        return trashDir;
    }

    QString path;
    if (trimmed.startsWith(QLatin1String("file://"), Qt::CaseInsensitive))
    {
        const QUrl url(trimmed);
        if (!url.isLocalFile())
        {
            return {};
        }
        path = url.toLocalFile();
    }
    else if (trimmed == QLatin1String("~"))
    {
        path = QDir::homePath();
    }
    else if (trimmed.startsWith(QLatin1String("~/")))
    {
        path = QDir::homePath() + trimmed.mid(1);
    }
    else
    {
        path = trimmed;
    }

    const QString cleaned = QDir::cleanPath(path);
    const QFileInfo fi(cleaned);
    if (fi.exists() && !fi.isDir())
    {
        return QDir::cleanPath(fi.absolutePath());
    }
    return cleaned;
}

bool createAliasSafe(const QString& srcPath,
                     QString* createdPathOut,
                     QString* errorOut)
{
    const QString cleanedSrc = QDir::cleanPath(srcPath);
    if (cleanedSrc.isEmpty())
    {
        if (errorOut) *errorOut = QStringLiteral("Invalid source path.");
        return false;
    }
    struct stat st{};
    if (::lstat(QFile::encodeName(cleanedSrc).constData(), &st) != 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Cannot access item"), errno);
        return false;
    }
    const QFileInfo fi(cleanedSrc);
    const QString parentDir = fi.absolutePath();
    const QString baseName = fi.fileName();
    const bool isDir = S_ISDIR(st.st_mode);
    QString aliasBase;
    const int dotIdx = baseName.lastIndexOf(QLatin1Char('.'));
    if (!isDir && dotIdx > 0)
    {
        aliasBase = baseName.left(dotIdx) + QStringLiteral(" alias") + baseName.mid(dotIdx);
    }
    else
    {
        aliasBase = baseName + QStringLiteral(" alias");
    }

    const QString aliasName = uniqueAvailableName(parentDir, aliasBase);
    const QString destPath = QDir::cleanPath(parentDir + QLatin1Char('/') + aliasName);
    if (::symlink(QFile::encodeName(cleanedSrc).constData(),
                  QFile::encodeName(destPath).constData()) != 0)
    {
        if (errorOut) *errorOut = errnoString(QStringLiteral("Could not create alias"), errno);
        return false;
    }
    if (createdPathOut) *createdPathOut = destPath;
    return true;
}
