#pragma once

#include <QDateTime>
#include <QDialog>
#include <QObject>
#include <QString>
#include <QStringList>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QThread;
class QTimer;
class QWidget;

enum class FinderOpKind
{
    Copy,
    Move,
    Duplicate,
    MoveToTrash,
    PutBack,
    DeleteImmediately,
    EmptyTrash,
    CompressZip,
    ExtractArchive,
};

enum class FinderConflictChoice
{
    Replace,
    KeepBoth,
    Skip,
    Stop,
};

// --- Pure testable utilities --------------------------------------------------
QString resolveFinderLaunchPath(const QString& rawArg);
QString uniqueAvailableName(const QString& destDir, const QString& baseName);
bool isSameFilesystem(const QString& pathA, const QString& pathB);
bool isDescendantOrSamePath(const QString& candidateChild, const QString& ancestor);

QString trashFilesDir();
QString trashInfoDir();
QString encodeTrashInfoPath(const QString& absPath);
QString decodeTrashInfoPath(const QString& encoded);
bool validateTrashRestoreTarget(const QString& originalPath, QString* errorOut = nullptr);
bool parseTrashInfoFile(const QString& trashInfoPath, QString* origPathOut, QDateTime* deletionDateOut = nullptr);

bool validateArchiveListing(const QString& bsdtarTvfOutput, QString* errorOut = nullptr);
bool isSupportedArchivePath(const QString& path);

// --- Symlink-safe POSIX file primitives ---------------------------------------
using FinderProgressFn = std::function<void(const QString& currentName, qint64 bytesDelta)>;

bool pathExistsNoFollow(const QString& path);
bool removeRecursivelySafe(const QString& path, QString* errorOut = nullptr);
bool copyEntrySafe(const QString& src,
                   const QString& dst,
                   std::atomic<bool>* cancelled,
                   const FinderProgressFn& onProgress = {},
                   QString* errorOut = nullptr);
bool moveEntrySafe(const QString& src,
                   const QString& dst,
                   std::atomic<bool>* cancelled,
                   const FinderProgressFn& onProgress = {},
                   QString* errorOut = nullptr);
bool moveToTrashSafe(const QString& srcPath,
                     std::atomic<bool>* cancelled,
                     const FinderProgressFn& onProgress = {},
                     QString* errorOut = nullptr);
bool restoreFromTrashSafe(const QString& trashedFilePath,
                          std::atomic<bool>* cancelled,
                          const FinderProgressFn& onProgress = {},
                          QString* errorOut = nullptr);
bool emptyTrashSafe(std::atomic<bool>* cancelled,
                    const FinderProgressFn& onProgress = {},
                    QString* errorOut = nullptr);
bool renameEntrySafe(const QString& srcPath,
                     const QString& newName,
                     QString* newPathOut = nullptr,
                     QString* errorOut = nullptr);
bool createNewFolderSafe(const QString& parentDir,
                         QString* createdPathOut = nullptr,
                         QString* errorOut = nullptr);
bool createAliasSafe(const QString& srcPath,
                     QString* createdPathOut = nullptr,
                     QString* errorOut = nullptr);

// --- Dialogs & Async Runner ---------------------------------------------------
class FinderConflictDialog : public QDialog
{
    Q_OBJECT

  public:
    FinderConflictDialog(const QString& itemName, const QString& destDir, QWidget* parent = nullptr);

    FinderConflictChoice choice() const { return m_choice; }
    bool applyToAll() const;

  private:
    FinderConflictChoice m_choice = FinderConflictChoice::Skip;
    QCheckBox* m_applyAll = nullptr;
};

class FinderProgressDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit FinderProgressDialog(const QString& title, QWidget* parent = nullptr);

    void setStatus(const QString& currentItem, int itemsDone, int itemsTotal);
    void scheduleShow(int delayMs = 200);
    void markDone();

  signals:
    void cancelRequested();

  private:
    QLabel* m_titleLabel = nullptr;
    QLabel* m_itemLabel = nullptr;
    QProgressBar* m_bar = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QTimer* m_showTimer = nullptr;
    bool m_done = false;
};

class FinderOpRunner : public QObject
{
    Q_OBJECT

  public:
    struct OpState
    {
        FinderOpKind kind;
        QStringList sources;
        QString destDir;
        std::atomic<bool> cancelled{false};
        std::mutex conflictMutex;
        std::condition_variable conflictCv;
        bool conflictReady = false;
        FinderConflictChoice conflictChoice = FinderConflictChoice::Skip;
        bool conflictApplyAll = false;
    };

    FinderOpRunner(FinderOpKind kind,
                   QStringList sources,
                   QString destDir,
                   QWidget* parentWindow);
    ~FinderOpRunner() override;

    void start();
    void cancel();

  signals:
    void finished(bool ok, const QString& errorMessage);

  private:
    std::shared_ptr<OpState> m_state;
    QWidget* m_parentWindow = nullptr;
    FinderProgressDialog* m_progress = nullptr;
    QThread* m_thread = nullptr;
};
