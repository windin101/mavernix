// Safe Google Keep Takeout importer (ZIP archive or extracted Keep folder).
// Preserves titles, text, checklists, labels (#tags or folders), attachments,
// web annotations, pinned/archived/trashed state, and original timestamps.

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

class NotesStore;

namespace NotesKeepImport
{

struct KeepImportOptions
{
    QString targetFolder; // empty = root Notes folder
    bool importArchived = true;
    bool importTrashed = false;
    bool labelsAsFolders = false;
    bool skipDuplicates = true;
};

struct KeepParsedNote
{
    QString title;
    QString markdown;
    QStringList tags;
    QString primaryLabel;
    QStringList attachmentFileNames;
    qint64 createdEpoch = 0;
    qint64 modifiedEpoch = 0;
    bool pinned = false;
    bool archived = false;
    bool trashed = false;
};

struct KeepImportResult
{
    bool ok = false;
    int imported = 0;
    int attachmentsImported = 0;
    int archivedCount = 0;
    int trashedCount = 0;
    int skippedDuplicates = 0;
    int skippedTrashed = 0;
    int errors = 0;
    QString errorMessage;
};

bool parseKeepNoteJson(const QByteArray& jsonBytes, KeepParsedNote* out);
bool validateTakeoutZipListing(const QString& zipInfoOutput, QString* errorOut);
KeepImportResult importFromDirectory(const QString& dirPath, NotesStore* store,
                                     const KeepImportOptions& opts = {});
KeepImportResult importFromZip(const QString& zipPath, NotesStore* store,
                               const KeepImportOptions& opts = {});

} // namespace NotesKeepImport
