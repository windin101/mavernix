#include "finder-thumbs.hpp"

#include <QApplication>
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QMimeDatabase>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QRunnable>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>
#include <functional>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <set>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{

constexpr qint64 kMaxImageThumbBytes = 20LL * 1024 * 1024;
constexpr int kMaxImageThumbDim = 4096;
constexpr qint64 kMaxPdfThumbBytes = 50LL * 1024 * 1024;
constexpr qint64 kMaxVideoThumbBytes = 4LL * 1024 * 1024 * 1024;

QString cacheBaseDir()
{
    const QByteArray xdg = qgetenv("XDG_CACHE_HOME");
    if (!xdg.isEmpty())
    {
        return QDir::cleanPath(QString::fromLocal8Bit(xdg));
    }
    return QDir::cleanPath(QDir::homePath() + QStringLiteral("/.cache"));
}

bool ensurePrivateDir(const QString& dirPath)
{
    const QDir d(dirPath);
    if (!d.exists())
    {
        if (!QDir().mkpath(dirPath))
        {
            return false;
        }
    }
    ::chmod(QFile::encodeName(dirPath).constData(), 0700);
    return true;
}

bool writeThumbnailAtomically(const QString& destPath,
                              const QImage& img,
                              const QString& uri,
                              qint64 mtimeSecs,
                              qint64 fileSize)
{
    if (img.isNull())
    {
        return false;
    }
    const QString dirPath = QFileInfo(destPath).absolutePath();
    if (!ensurePrivateDir(dirPath))
    {
        return false;
    }

    QByteArray pngData;
    {
        QBuffer buf(&pngData);
        if (!buf.open(QIODevice::WriteOnly))
        {
            return false;
        }
        QImageWriter writer(&buf, "png");
        writer.setText(QStringLiteral("Thumb::URI"), uri);
        writer.setText(QStringLiteral("Thumb::MTime"), QString::number(mtimeSecs));
        writer.setText(QStringLiteral("Thumb::Size"), QString::number(fileSize));
        if (!writer.write(img))
        {
            return false;
        }
    }

    const QString tmpPattern = dirPath + QStringLiteral("/.tmp-thumb-XXXXXX");
    QByteArray tmpBuf = QFile::encodeName(tmpPattern);
    const int fd = ::mkstemp(tmpBuf.data());
    if (fd < 0)
    {
        return false;
    }
    ::fchmod(fd, 0600);

    const char* ptr = pngData.constData();
    qint64 remaining = pngData.size();
    bool writeOk = true;
    while (remaining > 0)
    {
        const ssize_t n = ::write(fd, ptr, static_cast<size_t>(remaining));
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            writeOk = false;
            break;
        }
        ptr += n;
        remaining -= n;
    }
    if (::close(fd) != 0)
    {
        writeOk = false;
    }
    if (!writeOk)
    {
        ::unlink(tmpBuf.constData());
        return false;
    }

    if (::rename(tmpBuf.constData(), QFile::encodeName(destPath).constData()) != 0)
    {
        ::unlink(tmpBuf.constData());
        return false;
    }
    return true;
}

QImage loadCachedThumbIfValid(const QString& thumbPath,
                               const QString& expectedUri,
                               qint64 mtimeSecs,
                               qint64 fileSize)
{
    if (!isRegularNonSymlinkFile(thumbPath, 4LL * 1024 * 1024))
    {
        return {};
    }
    const int fd = ::open(QFile::encodeName(thumbPath).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return {};
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 4LL * 1024 * 1024)
    {
        ::close(fd);
        return {};
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
    {
        ::close(fd);
        return {};
    }
    QImageReader reader(&file, "png");
    if (!reader.canRead())
    {
        return {};
    }
    const QSize imgSize = reader.size();
    if (!imgSize.isValid() || imgSize.width() <= 0 || imgSize.height() <= 0 ||
        imgSize.width() > 512 || imgSize.height() > 512)
    {
        return {};
    }
    const QString savedUri = reader.text(QStringLiteral("Thumb::URI"));
    const QString savedMTime = reader.text(QStringLiteral("Thumb::MTime"));
    const QString savedSize = reader.text(QStringLiteral("Thumb::Size"));
    if (savedUri != expectedUri ||
        savedMTime != QString::number(mtimeSecs) ||
        savedSize != QString::number(fileSize))
    {
        return {};
    }
    return reader.read();
}

QImage decodeLocalImageBounded(const QString& path, bool isSvg, int targetDim)
{
    if (!path.startsWith(QLatin1Char('/')))
    {
        return {};
    }
    // Disallow compressed .svgz in-process (gzip bombs bypass compressed size checks).
    if (path.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive))
    {
        return {};
    }
    const qint64 maxBytes = isSvg ? (2LL * 1024 * 1024) : kMaxImageThumbBytes;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return {};
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > maxBytes)
    {
        ::close(fd);
        return {};
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
    {
        ::close(fd);
        return {};
    }
    QImageReader reader(&file);
    reader.setAutoTransform(true);
    if (!reader.canRead())
    {
        return {};
    }
    const QSize imgSize = reader.size();
    if (isSvg)
    {
        if (imgSize.isValid() && imgSize.width() > 0 && imgSize.height() > 0)
        {
            reader.setScaledSize(imgSize.scaled(targetDim, targetDim, Qt::KeepAspectRatio));
        }
        else
        {
            reader.setScaledSize(QSize(targetDim, targetDim));
        }
    }
    else
    {
        if (!imgSize.isValid() || imgSize.width() <= 0 || imgSize.height() <= 0 ||
            imgSize.width() > kMaxImageThumbDim || imgSize.height() > kMaxImageThumbDim)
        {
            return {};
        }
        reader.setScaledSize(imgSize.scaled(targetDim, targetDim, Qt::KeepAspectRatio));
    }
    return reader.read();
}

QString formatDurationSecs(double seconds)
{
    if (seconds < 0.0)
    {
        return {};
    }
    const qint64 total = qRound64(seconds);
    const qint64 h = total / 3600;
    const qint64 m = (total % 3600) / 60;
    const qint64 s = total % 60;
    if (h > 0)
    {
        return QStringLiteral("%1:%2:%3")
            .arg(h)
            .arg(m, 2, 10, QLatin1Char('0'))
            .arg(s, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'));
}

bool isKnownTextFilename(const QString& lowerName, const QString& lowerExt)
{
    static const QSet<QString> kExactNames = {
        QStringLiteral("makefile"),
        QStringLiteral("cmakelists.txt"),
        QStringLiteral("meson.build"),
        QStringLiteral("meson_options.txt"),
        QStringLiteral("readme"),
        QStringLiteral("license"),
        QStringLiteral("dockerfile"),
        QStringLiteral(".gitignore"),
        QStringLiteral(".bashrc"),
        QStringLiteral(".zshrc"),
        QStringLiteral(".profile"),
        QStringLiteral(".editorconfig"),
    };
    if (kExactNames.contains(lowerName))
    {
        return true;
    }
    static const QSet<QString> kTextExts = {
        QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("markdown"),
        QStringLiteral("rst"),  QStringLiteral("log"),  QStringLiteral("csv"),
        QStringLiteral("tsv"),  QStringLiteral("json"), QStringLiteral("xml"),
        QStringLiteral("toml"), QStringLiteral("yaml"), QStringLiteral("yml"),
        QStringLiteral("ini"),  QStringLiteral("conf"), QStringLiteral("cfg"),
        QStringLiteral("c"),    QStringLiteral("h"),    QStringLiteral("cc"),
        QStringLiteral("cpp"),  QStringLiteral("cxx"),  QStringLiteral("hpp"),
        QStringLiteral("hxx"),  QStringLiteral("py"),   QStringLiteral("pyi"),
        QStringLiteral("qml"),  QStringLiteral("js"),   QStringLiteral("mjs"),
        QStringLiteral("ts"),   QStringLiteral("tsx"),  QStringLiteral("jsx"),
        QStringLiteral("css"),  QStringLiteral("scss"), QStringLiteral("html"),
        QStringLiteral("htm"),  QStringLiteral("sh"),   QStringLiteral("zsh"),
        QStringLiteral("bash"), QStringLiteral("fish"), QStringLiteral("rs"),
        QStringLiteral("go"),   QStringLiteral("java"), QStringLiteral("kt"),
        QStringLiteral("lua"),  QStringLiteral("sql"),  QStringLiteral("meson"),
        QStringLiteral("cmake"), QStringLiteral("diff"), QStringLiteral("patch"),
        QStringLiteral("desktop"), QStringLiteral("service"), QStringLiteral("timer"),
        QStringLiteral("qss"),  QStringLiteral("glsl"), QStringLiteral("nix"),
    };
    return kTextExts.contains(lowerExt);
}

class ThumbnailTask : public QRunnable
{
  public:
    ThumbnailTask(QPointer<FinderThumbnailManager> mgr,
                  QString key,
                  QString path,
                  qint64 mtimeSecs,
                  qint64 fileSize,
                  bool large,
                  std::function<void(const QString&, const QString&, const QImage&)> onDone)
        : m_mgr(std::move(mgr)),
          m_key(std::move(key)),
          m_path(std::move(path)),
          m_mtimeSecs(mtimeSecs),
          m_fileSize(fileSize),
          m_large(large),
          m_onDone(std::move(onDone))
    {
        setAutoDelete(true);
    }

    void run() override
    {
        QImage result;
        if (isRegularNonSymlinkFile(m_path))
        {
            const int targetDim = m_large ? 256 : 128;
            const QString thumbPath = freedesktopThumbPath(m_path, m_large);
            const QString uri = freedesktopThumbUri(m_path);

            result = loadCachedThumbIfValid(thumbPath, uri, m_mtimeSecs, m_fileSize);
            if (result.isNull())
            {
                const PreviewKind kind = classifyPreviewPath(m_path, false, false);
                if (kind == PreviewKind::Image)
                {
                    result = decodeLocalImageBounded(m_path, false, targetDim);
                }
                else if (kind == PreviewKind::Svg)
                {
                    result = decodeLocalImageBounded(m_path, true, targetDim);
                }
                else if (kind == PreviewKind::Pdf && m_fileSize > 0 && m_fileSize <= kMaxPdfThumbBytes)
                {
                    result = renderPdfPageToImage(m_path, targetDim, 5000);
                }
                else if (kind == PreviewKind::Video && m_fileSize > 0 && m_fileSize <= kMaxVideoThumbBytes)
                {
                    result = extractVideoFrameToImage(m_path, targetDim, 5000);
                }

                if (!result.isNull())
                {
                    writeThumbnailAtomically(thumbPath, result, uri, m_mtimeSecs, m_fileSize);
                }
            }
        }

        if (QCoreApplication* app = QCoreApplication::instance())
        {
            auto cb = std::move(m_onDone);
            const QString key = m_key;
            const QString path = m_path;
            QMetaObject::invokeMethod(
                app,
                [mgr = m_mgr, cb = std::move(cb), key, path, result]() {
                    if (!mgr)
                    {
                        return;
                    }
                    cb(key, path, result);
                },
                Qt::QueuedConnection);
        }
    }

  private:
    QPointer<FinderThumbnailManager> m_mgr;
    QString m_key;
    QString m_path;
    qint64 m_mtimeSecs = 0;
    qint64 m_fileSize = 0;
    bool m_large = true;
    std::function<void(const QString&, const QString&, const QImage&)> m_onDone;
};

} // namespace

PreviewKind classifyPreviewPath(const QString& path, bool isDir, bool isSymlink)
{
    if (isDir)
    {
        return PreviewKind::Folder;
    }
    if (isSymlink)
    {
        return PreviewKind::Generic;
    }
    const QFileInfo fi(path);
    const QString lowerName = fi.fileName().toLower();
    const QString lowerExt = fi.suffix().toLower();

    if (lowerExt == QLatin1String("svg") || lowerExt == QLatin1String("svgz"))
    {
        return PreviewKind::Svg;
    }
    if (lowerExt == QLatin1String("pdf"))
    {
        return PreviewKind::Pdf;
    }
    static const QSet<QString> kImageExts = {
        QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("gif"),  QStringLiteral("bmp"),
        QStringLiteral("ico"),  QStringLiteral("tif"),  QStringLiteral("tiff"),
        QStringLiteral("avif"), QStringLiteral("heic"), QStringLiteral("heif"),
    };
    if (kImageExts.contains(lowerExt))
    {
        return PreviewKind::Image;
    }
    static const QSet<QString> kVideoExts = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("webm"),
        QStringLiteral("mov"), QStringLiteral("avi"), QStringLiteral("m4v"),
    };
    if (kVideoExts.contains(lowerExt))
    {
        return PreviewKind::Video;
    }
    static const QSet<QString> kAudioExts = {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"),
        QStringLiteral("opus"), QStringLiteral("wav"), QStringLiteral("m4a"),
        QStringLiteral("aac"),
    };
    if (kAudioExts.contains(lowerExt))
    {
        return PreviewKind::Audio;
    }
    if (isKnownTextFilename(lowerName, lowerExt))
    {
        return PreviewKind::Text;
    }

    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(fi.fileName(), QMimeDatabase::MatchExtension);
    const QString mimeName = mime.name();
    if (mimeName == QLatin1String("image/svg+xml"))
    {
        return PreviewKind::Svg;
    }
    if (mimeName.startsWith(QLatin1String("image/")))
    {
        return PreviewKind::Image;
    }
    if (mimeName == QLatin1String("application/pdf"))
    {
        return PreviewKind::Pdf;
    }
    if (mimeName.startsWith(QLatin1String("video/")))
    {
        return PreviewKind::Video;
    }
    if (mimeName.startsWith(QLatin1String("audio/")))
    {
        return PreviewKind::Audio;
    }
    if (mimeName.startsWith(QLatin1String("text/")) ||
        mimeName == QLatin1String("application/json") ||
        mimeName == QLatin1String("application/xml") ||
        mimeName == QLatin1String("application/javascript") ||
        mimeName == QLatin1String("application/x-shellscript"))
    {
        return PreviewKind::Text;
    }
    return PreviewKind::Generic;
}

QString freedesktopThumbUri(const QString& filePath)
{
    const QString cleaned = QDir::cleanPath(filePath);
    return QString::fromLatin1(QUrl::fromLocalFile(cleaned).toEncoded());
}

QString freedesktopThumbPath(const QString& filePath, bool large)
{
    const QByteArray uriBytes = freedesktopThumbUri(filePath).toUtf8();
    const QByteArray md5 = QCryptographicHash::hash(uriBytes, QCryptographicHash::Md5).toHex();
    const QString subDir = large ? QStringLiteral("large") : QStringLiteral("normal");
    return cacheBaseDir() + QStringLiteral("/thumbnails/") + subDir + QLatin1Char('/') +
           QString::fromLatin1(md5) + QStringLiteral(".png");
}

bool isThumbnailEligiblePath(const QString& path)
{
    if (path.isEmpty())
    {
        return false;
    }
    const QString cleaned = QDir::cleanPath(path);
    if (cleaned.startsWith(QLatin1String("/mnt/")) ||
        cleaned.startsWith(QLatin1String("/proc/")) ||
        cleaned.startsWith(QLatin1String("/sys/")) ||
        cleaned.startsWith(QLatin1String("/dev/")))
    {
        return false;
    }
    if (cleaned.contains(QLatin1String("/.cache/thumbnails/")))
    {
        return false;
    }
    const QString gdrive = QDir::cleanPath(QDir::homePath() + QStringLiteral("/Google Drive"));
    if (cleaned == gdrive || cleaned.startsWith(gdrive + QLatin1Char('/')))
    {
        return false;
    }
    return true;
}

FolderStats calculateFolderStatsSafe(const QString& rootPath,
                                     const std::atomic_bool* cancel,
                                     int maxEntries)
{
    FolderStats stats;
    const QString cleaned = QDir::cleanPath(rootPath);
    if (cleaned.isEmpty())
    {
        return stats;
    }

    struct stat rootSt{};
    if (::lstat(QFile::encodeName(cleaned).constData(), &rootSt) != 0)
    {
        return stats;
    }
    if (S_ISLNK(rootSt.st_mode))
    {
        stats.symlinkCount = 1;
        return stats;
    }
    if (S_ISREG(rootSt.st_mode))
    {
        stats.fileCount = 1;
        stats.totalBytes = rootSt.st_size;
        return stats;
    }
    if (!S_ISDIR(rootSt.st_mode))
    {
        return stats;
    }

    std::set<std::pair<dev_t, ino_t>> visited;
    visited.insert({rootSt.st_dev, rootSt.st_ino});
    std::vector<QString> stack;
    stack.push_back(cleaned);
    int seen = 0;

    while (!stack.empty())
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            stats.truncated = true;
            break;
        }
        const QString curDir = std::move(stack.back());
        stack.pop_back();

        const int dfd = ::open(QFile::encodeName(curDir).constData(),
                               O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dfd < 0)
        {
            continue;
        }
        DIR* dir = ::fdopendir(dfd);
        if (!dir)
        {
            ::close(dfd);
            continue;
        }
        while (struct dirent* ent = ::readdir(dir))
        {
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                stats.truncated = true;
                break;
            }
            const char* name = ent->d_name;
            if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0')))
            {
                continue;
            }
            if (++seen > maxEntries)
            {
                stats.truncated = true;
                break;
            }
            const QString childPath = (curDir == QLatin1String("/"))
                ? QStringLiteral("/") + QFile::decodeName(name)
                : curDir + QLatin1Char('/') + QFile::decodeName(name);
            struct stat st{};
            if (::fstatat(dfd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
            {
                continue;
            }
            if (S_ISLNK(st.st_mode))
            {
                stats.symlinkCount++;
            }
            else if (S_ISDIR(st.st_mode))
            {
                stats.dirCount++;
                const auto id = std::make_pair(st.st_dev, st.st_ino);
                if (visited.insert(id).second)
                {
                    stack.push_back(childPath);
                }
            }
            else if (S_ISREG(st.st_mode))
            {
                stats.fileCount++;
                stats.totalBytes += st.st_size;
            }
        }
        ::closedir(dir);
        if (stats.truncated)
        {
            break;
        }
    }
    return stats;
}

QString readTextPreviewSafe(const QString& path,
                            qint64 maxBytes,
                            bool* truncated,
                            bool* isBinary)
{
    if (truncated) *truncated = false;
    if (isBinary) *isBinary = false;

    const QByteArray enc = QFile::encodeName(path);
    const int fd = ::open(enc.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
    {
        return {};
    }

    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
    {
        ::close(fd);
        return {};
    }

    const qint64 limit = qMax<qint64>(1, maxBytes);
    const qint64 toRead = limit + 1;
    QByteArray buf;
    buf.reserve(static_cast<int>(qMin<qint64>(toRead, 512 * 1024)));

    char chunk[16384];
    qint64 total = 0;
    while (total < toRead)
    {
        const qint64 want = qMin<qint64>(sizeof(chunk), toRead - total);
        const ssize_t n = ::read(fd, chunk, static_cast<size_t>(want));
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            break;
        }
        if (n == 0)
        {
            break;
        }
        buf.append(chunk, static_cast<int>(n));
        total += n;
    }
    ::close(fd);

    if (buf.size() > limit)
    {
        if (truncated) *truncated = true;
        buf.truncate(static_cast<int>(limit));
    }

    const int probeLen = qMin(buf.size(), 8192);
    for (int i = 0; i < probeLen; ++i)
    {
        if (buf.at(i) == '\0')
        {
            if (isBinary) *isBinary = true;
            return {};
        }
    }
    return QString::fromUtf8(buf);
}

QVector<FinderEntry> searchDirectoryRecursiveSafe(const QString& rootPath,
                                                  const QString& query,
                                                  bool showHidden,
                                                  const std::atomic_bool* cancel,
                                                  int maxDepth,
                                                  int maxResults,
                                                  int maxVisited,
                                                  bool* truncatedOut)
{
    if (truncatedOut) *truncatedOut = false;
    QVector<FinderEntry> results;
    const QString cleanedRoot = QDir::cleanPath(rootPath);
    const QString needle = query.trimmed().toLower();
    if (cleanedRoot.isEmpty() || needle.isEmpty())
    {
        return results;
    }

    struct stat rootSt{};
    if (::lstat(QFile::encodeName(cleanedRoot).constData(), &rootSt) != 0 || !S_ISDIR(rootSt.st_mode))
    {
        return results;
    }

    std::set<std::pair<dev_t, ino_t>> visited;
    visited.insert({rootSt.st_dev, rootSt.st_ino});
    struct QueueItem { QString path; int depth; };
    std::vector<QueueItem> queue;
    size_t head = 0;
    queue.push_back({cleanedRoot, 0});

    QMimeDatabase mimeDb;
    const QString homeDir = QDir::homePath();
    int visitedCount = 0;

    while (head < queue.size())
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            if (truncatedOut) *truncatedOut = true;
            break;
        }
        const QueueItem cur = queue[head++];
        const int dfd = ::open(QFile::encodeName(cur.path).constData(),
                               O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dfd < 0)
        {
            continue;
        }
        DIR* dir = ::fdopendir(dfd);
        if (!dir)
        {
            ::close(dfd);
            continue;
        }
        while (struct dirent* ent = ::readdir(dir))
        {
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                if (truncatedOut) *truncatedOut = true;
                break;
            }
            const char* rawName = ent->d_name;
            if (rawName[0] == '.' && (rawName[1] == '\0' || (rawName[1] == '.' && rawName[2] == '\0')))
            {
                continue;
            }
            const bool isHidden = (rawName[0] == '.');
            if (isHidden && !showHidden)
            {
                continue;
            }
            if (++visitedCount > maxVisited)
            {
                if (truncatedOut) *truncatedOut = true;
                break;
            }

            const QString name = QFile::decodeName(rawName);
            const QString fullPath = (cur.path == QLatin1String("/"))
                ? QStringLiteral("/") + name
                : cur.path + QLatin1Char('/') + name;

            struct stat st{};
            if (::fstatat(dfd, rawName, &st, AT_SYMLINK_NOFOLLOW) != 0)
            {
                continue;
            }
            const bool isSymlink = S_ISLNK(st.st_mode);
            const bool isDir = (!isSymlink && S_ISDIR(st.st_mode));

            if (name.toLower().contains(needle))
            {
                FinderEntry e;
                e.name = name;
                e.displayName = sanitizeDisplayName(name);
                e.fullPath = fullPath;
                e.isDir = isDir;
                e.isSymlink = isSymlink;
                e.isHidden = isHidden;
                e.isExecutable = !isDir && !isSymlink && ((st.st_mode & S_IXUSR) != 0);
                e.size = isDir ? -1 : static_cast<qint64>(st.st_size);
                e.modified = QDateTime::fromSecsSinceEpoch(st.st_mtime);

                if (isDir)
                {
                    e.kind = QStringLiteral("Folder");
                    e.iconName = folderIconNameForPath(fullPath, homeDir);
                }
                else if (isSymlink)
                {
                    e.kind = QStringLiteral("Alias");
                    e.iconName = QStringLiteral("emblem-symbolic-link");
                }
                else
                {
                    const QMimeType mime = mimeDb.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
                    e.kind = mime.comment().isEmpty() ? QStringLiteral("Document") : mime.comment();
                    e.iconName = mime.iconName().isEmpty() ? QStringLiteral("text-x-generic") : mime.iconName();
                }
                results.push_back(std::move(e));
                if (results.size() >= maxResults)
                {
                    if (truncatedOut) *truncatedOut = true;
                    break;
                }
            }

            if (isDir && cur.depth + 1 < maxDepth)
            {
                const auto id = std::make_pair(st.st_dev, st.st_ino);
                if (visited.insert(id).second)
                {
                    queue.push_back({fullPath, cur.depth + 1});
                }
            }
        }
        ::closedir(dir);
        if (truncatedOut && *truncatedOut)
        {
            break;
        }
    }
    return results;
}

bool isRegularNonSymlinkFile(const QString& path, qint64 maxBytes)
{
    if (!path.startsWith(QLatin1Char('/')))
    {
        return false;
    }
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
    {
        return false;
    }
    if (!S_ISREG(st.st_mode))
    {
        return false;
    }
    if (maxBytes > 0 && (st.st_size <= 0 || st.st_size > maxBytes))
    {
        return false;
    }
    return true;
}

bool runCappedSubprocess(const QString& executable,
                         const QStringList& args,
                         int timeoutMs,
                         qint64 maxMemBytes,
                         int maxCpuSecs,
                         QByteArray* stdoutOut,
                         std::atomic<bool>* cancelled,
                         qint64 maxStdoutBytes)
{
    const QString execPath = QStandardPaths::findExecutable(executable);
    if (execPath.isEmpty())
    {
        return false;
    }

    QProcess proc;
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    if (!stdoutOut)
    {
        proc.setStandardOutputFile(QProcess::nullDevice());
    }

    const QString prlimitPath = QStandardPaths::findExecutable(QStringLiteral("prlimit"));
    if (!prlimitPath.isEmpty() && maxMemBytes > 0 && maxCpuSecs > 0)
    {
        QStringList wrappedArgs;
        wrappedArgs << QStringLiteral("--as=%1").arg(maxMemBytes)
                    << QStringLiteral("--cpu=%1").arg(maxCpuSecs)
                    << QStringLiteral("--")
                    << execPath;
        wrappedArgs << args;
        proc.start(prlimitPath, wrappedArgs, QIODevice::ReadOnly);
    }
    else
    {
        proc.start(execPath, args, QIODevice::ReadOnly);
    }

    if (!proc.waitForStarted(2000))
    {
        return false;
    }

    QByteArray captured;
    const qint64 stdoutCap = qMax<qint64>(1, maxStdoutBytes);
    QElapsedTimer timer;
    timer.start();

    auto drainStdout = [&]() -> bool {
        if (!stdoutOut)
        {
            return true;
        }
        while (proc.bytesAvailable() > 0)
        {
            const qint64 avail = proc.bytesAvailable();
            if (captured.size() + avail > stdoutCap)
            {
                return false;
            }
            captured.append(proc.read(avail));
        }
        return true;
    };

    while (proc.state() != QProcess::NotRunning)
    {
        if ((cancelled && cancelled->load(std::memory_order_relaxed)) ||
            (timeoutMs > 0 && timer.elapsed() >= timeoutMs))
        {
            proc.kill();
            proc.waitForFinished(500);
            return false;
        }
        if (!drainStdout())
        {
            proc.kill();
            proc.waitForFinished(500);
            return false;
        }
        proc.waitForFinished(100);
    }
    if (!drainStdout())
    {
        return false;
    }
    if (stdoutOut)
    {
        *stdoutOut = std::move(captured);
    }
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

QImage renderPdfPageToImage(const QString& pdfPath, int maxDim, int timeoutMs)
{
    if (!isRegularNonSymlinkFile(pdfPath))
    {
        return {};
    }
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid())
    {
        return {};
    }
    const QString outPrefix = tmpDir.filePath(QStringLiteral("page"));
    const QStringList args = {
        QStringLiteral("-png"),
        QStringLiteral("-f"), QStringLiteral("1"),
        QStringLiteral("-l"), QStringLiteral("1"),
        QStringLiteral("-scale-to"), QString::number(qBound(64, maxDim, 1600)),
        QStringLiteral("-singlefile"),
        QStringLiteral("--"),
        pdfPath,
        outPrefix,
    };
    if (!runCappedSubprocess(QStringLiteral("pdftoppm"), args, timeoutMs,
                             512LL * 1024 * 1024, qMax(1, timeoutMs / 1000)))
    {
        return {};
    }
    const QString pngPath = outPrefix + QStringLiteral(".png");
    if (!QFileInfo::exists(pngPath))
    {
        return {};
    }
    QImageReader reader(pngPath, "png");
    return reader.read();
}

QImage extractVideoFrameToImage(const QString& videoPath, int maxDim, int timeoutMs)
{
    if (!isRegularNonSymlinkFile(videoPath))
    {
        return {};
    }
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid())
    {
        return {};
    }
    const QString framePath = tmpDir.filePath(QStringLiteral("frame.png"));
    const int cappedDim = qBound(64, maxDim, 1600);
    const QString scaleExpr = QStringLiteral("scale='min(%1,iw)':-1").arg(cappedDim);

    auto tryAt = [&](const QString& seekTime) -> bool {
        QFile::remove(framePath);
        const QStringList args = {
            QStringLiteral("-nostdin"),
            QStringLiteral("-hide_banner"),
            QStringLiteral("-loglevel"), QStringLiteral("error"),
            QStringLiteral("-protocol_whitelist"), QStringLiteral("file"),
            QStringLiteral("-ss"), seekTime,
            QStringLiteral("-i"), videoPath,
            QStringLiteral("-frames:v"), QStringLiteral("1"),
            QStringLiteral("-vf"), scaleExpr,
            QStringLiteral("-y"),
            framePath,
        };
        if (!runCappedSubprocess(QStringLiteral("ffmpeg"), args, timeoutMs,
                                 768LL * 1024 * 1024, qMax(1, timeoutMs / 1000)))
        {
            return false;
        }
        const QFileInfo fi(framePath);
        return fi.exists() && fi.size() > 0;
    };

    if (!tryAt(QStringLiteral("00:00:01")))
    {
        if (!tryAt(QStringLiteral("00:00:00")))
        {
            return {};
        }
    }
    QImageReader reader(framePath, "png");
    return reader.read();
}

QStringList probeMediaSummary(const QString& mediaPath, int timeoutMs)
{
    if (!isRegularNonSymlinkFile(mediaPath))
    {
        return {};
    }
    QByteArray raw;
    const QStringList args = {
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-protocol_whitelist"), QStringLiteral("file"),
        QStringLiteral("-show_entries"),
        QStringLiteral("format=duration,bit_rate,format_long_name:stream=codec_type,codec_name,width,height,sample_rate,channels"),
        QStringLiteral("-of"), QStringLiteral("json"),
        QStringLiteral("--"),
        mediaPath,
    };
    if (!runCappedSubprocess(QStringLiteral("ffprobe"), args, timeoutMs,
                             256LL * 1024 * 1024, qMax(1, timeoutMs / 1000), &raw))
    {
        return {};
    }

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return {};
    }
    const QJsonObject root = doc.object();
    const QJsonObject format = root.value(QStringLiteral("format")).toObject();
    const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();

    QStringList lines;
    bool okDur = false;
    const double dur = format.value(QStringLiteral("duration")).toString().toDouble(&okDur);
    if (okDur && dur >= 0.0)
    {
        lines << QStringLiteral("Duration: %1").arg(formatDurationSecs(dur));
    }

    QString videoLine;
    QString audioLine;
    for (const QJsonValue& val : streams)
    {
        const QJsonObject st = val.toObject();
        const QString type = st.value(QStringLiteral("codec_type")).toString();
        const QString codec = st.value(QStringLiteral("codec_name")).toString();
        if (type == QLatin1String("video") && videoLine.isEmpty())
        {
            const int w = st.value(QStringLiteral("width")).toInt();
            const int h = st.value(QStringLiteral("height")).toInt();
            if (w > 0 && h > 0)
            {
                lines << QStringLiteral("Dimensions: %1×%2").arg(w).arg(h);
            }
            if (!codec.isEmpty())
            {
                videoLine = QStringLiteral("Video: %1").arg(codec);
            }
        }
        else if (type == QLatin1String("audio") && audioLine.isEmpty())
        {
            QStringList parts;
            if (!codec.isEmpty()) parts << codec;
            const QString sr = st.value(QStringLiteral("sample_rate")).toString();
            if (!sr.isEmpty()) parts << QStringLiteral("%1 Hz").arg(sr);
            const int ch = st.value(QStringLiteral("channels")).toInt();
            if (ch == 1) parts << QStringLiteral("mono");
            else if (ch == 2) parts << QStringLiteral("stereo");
            else if (ch > 2) parts << QStringLiteral("%1 ch").arg(ch);
            if (!parts.isEmpty())
            {
                audioLine = QStringLiteral("Audio: %1").arg(parts.join(QStringLiteral(", ")));
            }
        }
    }
    if (!videoLine.isEmpty()) lines << videoLine;
    if (!audioLine.isEmpty()) lines << audioLine;

    bool okBr = false;
    const qint64 bitrate = format.value(QStringLiteral("bit_rate")).toString().toLongLong(&okBr);
    if (okBr && bitrate > 0)
    {
        lines << QStringLiteral("Bitrate: %1 kb/s").arg(qRound64(bitrate / 1000.0));
    }
    return lines;
}

FinderThumbnailManager* FinderThumbnailManager::instance()
{
    static FinderThumbnailManager* s_inst = nullptr;
    if (!s_inst)
    {
        s_inst = new FinderThumbnailManager(qApp);
    }
    return s_inst;
}

FinderThumbnailManager::FinderThumbnailManager(QObject* parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(2);
    m_memCache.setMaxCost(400);
}

FinderThumbnailManager::~FinderThumbnailManager()
{
    m_pool.waitForDone();
}

QString FinderThumbnailManager::makeCacheKey(const QString& path, qint64 mtimeSecs, qint64 fileSize)
{
    return path + QLatin1Char('|') + QString::number(mtimeSecs) + QLatin1Char('|') + QString::number(fileSize);
}

QIcon FinderThumbnailManager::cachedThumbnail(const QString& path, qint64 mtimeSecs, qint64 fileSize) const
{
    const QString key = makeCacheKey(path, mtimeSecs, fileSize);
    if (QIcon* hit = m_memCache.object(key))
    {
        return *hit;
    }
    return {};
}

void FinderThumbnailManager::requestThumbnail(const QString& path, qint64 mtimeSecs, qint64 fileSize, bool large)
{
    if (!isThumbnailEligiblePath(path))
    {
        return;
    }
    const PreviewKind kind = classifyPreviewPath(path, false, false);
    if (kind != PreviewKind::Image && kind != PreviewKind::Svg &&
        kind != PreviewKind::Pdf && kind != PreviewKind::Video)
    {
        return;
    }
    const QString key = makeCacheKey(path, mtimeSecs, fileSize);
    if (m_memCache.contains(key) || m_pending.contains(key))
    {
        return;
    }
    m_pending.insert(key);
    QPointer<FinderThumbnailManager> self(this);
    m_pool.start(new ThumbnailTask(
        self, key, path, mtimeSecs, fileSize, large,
        [this](const QString& k, const QString& p, const QImage& img) {
            deliverThumbnail(k, p, img);
        }));
}

void FinderThumbnailManager::deliverThumbnail(const QString& key, const QString& path, const QImage& img)
{
    m_pending.remove(key);
    if (img.isNull())
    {
        return;
    }
    const QPixmap pm = QPixmap::fromImage(img);
    if (pm.isNull())
    {
        return;
    }
    m_memCache.insert(key, new QIcon(pm));
    emit thumbnailReady(path);
}

void FinderThumbnailManager::clearMemoryCache()
{
    m_memCache.clear();
}
