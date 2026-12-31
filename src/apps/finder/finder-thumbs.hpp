#pragma once

#include <QCache>
#include <QIcon>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVector>
#include <atomic>

#include "finder-model.hpp"

enum class PreviewKind
{
    Image,
    Svg,
    Text,
    Pdf,
    Video,
    Audio,
    Folder,
    Generic,
};

struct FolderStats
{
    qint64 totalBytes = 0;
    qint64 fileCount = 0;
    qint64 dirCount = 0;
    qint64 symlinkCount = 0;
    bool truncated = false;
};

PreviewKind classifyPreviewPath(const QString& path, bool isDir, bool isSymlink);
QString freedesktopThumbUri(const QString& filePath);
QString freedesktopThumbPath(const QString& filePath, bool large = false);
bool isThumbnailEligiblePath(const QString& path);
bool isRegularNonSymlinkFile(const QString& path, qint64 maxBytes = 0);

FolderStats calculateFolderStatsSafe(const QString& rootPath,
                                     const std::atomic_bool* cancel = nullptr,
                                     int maxEntries = 200000);

QString readTextPreviewSafe(const QString& path,
                            qint64 maxBytes = 256 * 1024,
                            bool* truncated = nullptr,
                            bool* isBinary = nullptr);

QVector<FinderEntry> searchDirectoryRecursiveSafe(const QString& rootPath,
                                                  const QString& query,
                                                  bool showHidden,
                                                  const std::atomic_bool* cancel = nullptr,
                                                  int maxDepth = 6,
                                                  int maxResults = 500,
                                                  int maxVisited = 30000,
                                                  bool* truncatedOut = nullptr);

bool runCappedSubprocess(const QString& executable,
                         const QStringList& args,
                         int timeoutMs,
                         qint64 maxMemBytes,
                         int maxCpuSecs,
                         QByteArray* stdoutOut = nullptr,
                         std::atomic<bool>* cancelled = nullptr,
                         qint64 maxStdoutBytes = 16LL * 1024 * 1024);

QImage renderPdfPageToImage(const QString& pdfPath, int maxDim = 256, int timeoutMs = 5000);
QImage extractVideoFrameToImage(const QString& videoPath, int maxDim = 256, int timeoutMs = 5000);
QStringList probeMediaSummary(const QString& mediaPath, int timeoutMs = 3000);

class FinderThumbnailManager : public QObject
{
    Q_OBJECT

  public:
    static FinderThumbnailManager* instance();
    ~FinderThumbnailManager() override;

    QIcon cachedThumbnail(const QString& path, qint64 mtimeSecs, qint64 fileSize) const;
    void requestThumbnail(const QString& path, qint64 mtimeSecs, qint64 fileSize, bool large = true);
    void clearMemoryCache();

  signals:
    void thumbnailReady(const QString& path);

  private:
    explicit FinderThumbnailManager(QObject* parent = nullptr);
    static QString makeCacheKey(const QString& path, qint64 mtimeSecs, qint64 fileSize);
    void deliverThumbnail(const QString& key, const QString& path, const QImage& img);

    QThreadPool m_pool;
    mutable QCache<QString, QIcon> m_memCache;
    QSet<QString> m_pending;
};
