// Pure Markdown notes storage backend for mavernix-notes. Auto-uses
// ~/Google Drive/Notes when rclone Google Drive is mounted, else falls back
// to ~/.local/share/mavernix/notes.

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

namespace NotesStoreUtil
{

struct NoteEntry
{
    QString relPath;
    QString folder;
    QString title;
    QString snippet;
    QString content;
    qint64 modifiedEpoch = 0;
    bool pinned = false;
    bool trashed = false;
    qint64 createdEpoch = 0;
    qint64 trashedEpoch = 0;
    QString originalFolder;
    QStringList tags;
    QString firstImageRelPath;
    bool hasChecklist = false;
    bool hasAttachments = false;
    bool locked = false;
    QString attachmentOcrText;
};

enum class NoteSortBy
{
    DateEdited,
    DateCreated,
    Title,
};

struct SmartFolder
{
    QString id;
    QString name;
    bool matchAll = true;
    QStringList requiredTags;
    QString textContains;
    int checklistFilter = 0;  // 0=any, 1=has, 2=none
    int attachmentFilter = 0; // 0=any, 1=has, 2=none
    int pinnedFilter = 0;     // 0=any, 1=pinned, 2=unpinned
    int modifiedWithinDays = 0;
};

struct NotesPrefs
{
    NoteSortBy sortBy = NoteSortBy::DateEdited;
    bool sortAscending = false;
    QString newNoteStartsWith = QStringLiteral("title");
    QString defaultAccount = QStringLiteral("cloud");
    bool resumeLastQuickNote = true;
    bool autoSortCheckedItems = true;
    bool enableOnMyMac = false;
    int defaultTextSize = 14;
    bool galleryView = false;
    bool sidebarVisible = true;
    QString mathNotesMode = QStringLiteral("insert"); // "insert", "suggest", "off"
    QString lockPasswordHash;
    QString lockPasswordHint;
    int lockTimeoutMinutes = 15; // 0 = never
    QString lastQuickNoteKey;
    QList<SmartFolder> smartFolders;
    QHash<QString, int> folderSortOverrides;
};

bool isMountPointActive(const QString& mountDir, const QByteArray& procMountsRaw);
bool isOneDriveMounted();
QPair<QString, QString> extractTitleAndSnippet(const QString& content);
QString sanitizeFolderName(const QString& raw);
QString sanitizeFolderPath(const QString& raw);
QString slugifyTitle(const QString& title);
QStringList extractTags(const QString& content);
QString extractFirstImageRelPath(const QString& content);
bool contentHasChecklist(const QString& content);
bool contentHasAttachments(const QString& content);
bool noteMatchesSmartFolder(const NoteEntry& note, const SmartFolder& sf, qint64 nowEpoch = 0);
QList<NoteEntry> filterAndSortNotesEx(const QList<NoteEntry>& notes, const QString& folderFilter,
                                      const QString& query, bool trashOnly, NoteSortBy sortBy, bool ascending,
                                      const QStringList& activeTags, const SmartFolder* smartFolder = nullptr,
                                      bool includeSubfolders = true, qint64 nowEpoch = 0);
QList<NoteEntry> filterAndSortNotes(const QList<NoteEntry>& notes, const QString& folderFilter,
                                    const QString& query, bool trashOnly);
QString dateGroupLabel(qint64 epoch, qint64 nowEpoch = 0);
QString defaultPrefsPath();
NotesPrefs loadNotesPrefs(const QString& pathOverride = QString());
bool saveNotesPrefs(const NotesPrefs& prefs, const QString& pathOverride = QString());

} // namespace NotesStoreUtil

class NotesStore : public QObject
{
    Q_OBJECT

  public:
    explicit NotesStore(const QString& overrideRoot = QString(), QObject* parent = nullptr);

    void reload();
    QString rootDir() const { return m_rootDir; }
    bool usingGoogleDrive() const { return m_usingGoogleDrive; }
    bool usingOneDrive() const { return m_usingOneDrive; }
    bool usingCloudDrive() const { return m_usingGoogleDrive || m_usingOneDrive; }
    QString accountId() const { return m_accountId; }
    void setAccountId(const QString& id) { m_accountId = id; }
    QStringList folders() const { return m_folders; }
    const QList<NotesStoreUtil::NoteEntry>& notes() const { return m_notes; }

    QString createNote(const QString& folder, const QString& initialContent = QString());
    bool saveNote(const QString& relPath, const QString& content);
    bool setPinned(const QString& relPath, bool pinned);
    bool setTimestamps(const QString& relPath, qint64 createdEpoch, qint64 modifiedEpoch);
    bool createFolder(const QString& name);
    bool createFolderPath(const QString& folderPath);
    bool renameFolder(const QString& oldPath, const QString& newPath);
    bool deleteFolder(const QString& folderPath);
    QString duplicateNote(const QString& relPath);
    QString moveNoteToFolder(const QString& relPath, const QString& targetFolder);
    bool moveToTrash(const QString& relPath);
    QString restoreFromTrash(const QString& relPath);
    bool deletePermanently(const QString& relPath);
    int purgeExpiredTrash(int retentionDays = 30, qint64 nowEpoch = 0);
    int emptyTrash();

    // OCR search index (.ocr-index.json)
    void setOcrText(const QString& attRelPath, const QString& text);
    QString ocrTextFor(const QString& attRelPath) const;

    // Locked notes (*.md.locked via libsodium)
    QString lockNote(const QString& relPath, const QString& password, bool lightKdfForTest = false);
    bool readLockedNoteBytes(const QString& relPath, QByteArray* rawOut) const;
    bool unlockNoteContent(const QString& relPath, const QString& password, QString* plaintextOut) const;
    bool saveLockedNote(const QString& relPath, const QString& plaintext, const QString& password,
                        bool lightKdfForTest = false);
    QString removeLock(const QString& relPath, const QString& password);

    static QString initialContentForStyle(const QString& startStyle);

  signals:
    void notesChanged();

  private:
    QByteArray readProcMounts() const;
    void loadMetadata();
    bool saveMetadata() const;
    void loadOcrIndex();
    bool saveOcrIndex() const;
    void scanFolder(const QString& dirPath, const QString& folderName, bool trashed,
                    QList<NotesStoreUtil::NoteEntry>& out) const;
    void scanSubtree(const QString& dirPath, const QString& relFolder, int depth, const QString& rootCanon,
                     QList<NotesStoreUtil::NoteEntry>& out, QStringList& customFolders) const;
    int purgeExpiredTrashInternal(int retentionDays, qint64 nowEpoch, QList<NotesStoreUtil::NoteEntry>& scanned);
    QString absolutePathFor(const QString& relPath) const;
    QString resolveSafePath(const QString& relPath, bool mustExist, bool allowDir = false) const;
    QString ensurePrivateDirPath(const QString& relDir) const;
    QString uniqueFileName(const QString& targetDir, const QString& baseName) const;
    bool writeFileAtomically(const QString& path, const QByteArray& bytes) const;
    bool moveFileSafe(const QString& srcPath, const QString& dstPath) const;
    bool copyFileSafe(const QString& srcPath, const QString& dstPath) const;

    QString m_rootDir;
    bool m_usingGoogleDrive = false;
    bool m_usingOneDrive = false;
    QString m_accountId;
    QStringList m_folders;
    QList<NotesStoreUtil::NoteEntry> m_notes;
    QSet<QString> m_pinnedPaths;
    QHash<QString, qint64> m_createdAt;
    QHash<QString, qint64> m_trashedAt;
    QHash<QString, QString> m_trashedFrom;
    QHash<QString, QString> m_ocrIndex;
};
