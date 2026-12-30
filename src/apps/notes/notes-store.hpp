// Pure Markdown notes storage backend for mavernix-notes. Auto-uses
// ~/Google Drive/Notes when rclone Google Drive is mounted, else falls back
// to ~/.local/share/mavernix/notes.

#pragma once

#include <QByteArray>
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
};

bool isMountPointActive(const QString& mountDir, const QByteArray& procMountsRaw);
QPair<QString, QString> extractTitleAndSnippet(const QString& content);
QString sanitizeFolderName(const QString& raw);
QString slugifyTitle(const QString& title);
QList<NoteEntry> filterAndSortNotes(const QList<NoteEntry>& notes, const QString& folderFilter,
                                    const QString& query, bool trashOnly);

} // namespace NotesStoreUtil

class NotesStore : public QObject
{
    Q_OBJECT

  public:
    explicit NotesStore(const QString& overrideRoot = QString(), QObject* parent = nullptr);

    void reload();
    QString rootDir() const { return m_rootDir; }
    bool usingGoogleDrive() const { return m_usingGoogleDrive; }
    QStringList folders() const { return m_folders; }
    const QList<NotesStoreUtil::NoteEntry>& notes() const { return m_notes; }

    QString createNote(const QString& folder, const QString& initialContent = QString());
    bool saveNote(const QString& relPath, const QString& content);
    bool setPinned(const QString& relPath, bool pinned);
    bool createFolder(const QString& name);
    QString moveNoteToFolder(const QString& relPath, const QString& targetFolder);
    bool moveToTrash(const QString& relPath);
    QString restoreFromTrash(const QString& relPath);
    bool deletePermanently(const QString& relPath);

  signals:
    void notesChanged();

  private:
    QByteArray readProcMounts() const;
    void loadMetadata();
    bool saveMetadata() const;
    void scanFolder(const QString& dirPath, const QString& folderName, bool trashed,
                    QList<NotesStoreUtil::NoteEntry>& out) const;
    QString absolutePathFor(const QString& relPath) const;
    QString uniqueFileName(const QString& targetDir, const QString& baseName) const;
    bool writeFileAtomically(const QString& path, const QByteArray& bytes) const;
    bool moveFileSafe(const QString& srcPath, const QString& dstPath) const;

    QString m_rootDir;
    bool m_usingGoogleDrive = false;
    QStringList m_folders;
    QList<NotesStoreUtil::NoteEntry> m_notes;
    QSet<QString> m_pinnedPaths;
};
