#include "notes-keep-import.hpp"

#include "notes-attachments.hpp"
#include "notes-store.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>

#include <sys/stat.h>

namespace NotesKeepImport
{

namespace
{

constexpr qint64 kMaxJsonBytes = 5LL * 1024 * 1024;
constexpr int kMaxZipEntries = 10000;
constexpr qint64 kMaxZipTotalBytes = 512LL * 1024 * 1024;

QString sanitizeTagToken(const QString& raw)
{
    QString s = raw.trimmed();
    if (s.startsWith(QLatin1Char('#')))
    {
        s = s.mid(1);
    }
    s.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral("-"));
    s.remove(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}_\\-/]")));
    while (s.contains(QLatin1String("--")))
    {
        s.replace(QLatin1String("--"), QStringLiteral("-"));
    }
    while (s.startsWith(QLatin1Char('-')) || s.startsWith(QLatin1Char('/')))
    {
        s.remove(0, 1);
    }
    while (s.endsWith(QLatin1Char('-')) || s.endsWith(QLatin1Char('/')))
    {
        s.chop(1);
    }
    return s;
}

QString dedupeKey(const QString& title, const QString& snippet)
{
    return title.trimmed().toLower() + QLatin1Char('\n') + snippet.trimmed().toLower();
}

bool hasKeepJsonFiles(const QDir& dir)
{
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::NoSymLinks);
    return !files.isEmpty();
}

QDir resolveKeepDir(const QString& rootPath)
{
    QDir root(rootPath);
    if (!root.exists())
    {
        return root;
    }
    if (hasKeepJsonFiles(root))
    {
        return root;
    }
    QDir takeoutKeep(root.filePath(QStringLiteral("Takeout/Keep")));
    if (takeoutKeep.exists() && hasKeepJsonFiles(takeoutKeep))
    {
        return takeoutKeep;
    }
    QDir keepSub(root.filePath(QStringLiteral("Keep")));
    if (keepSub.exists() && hasKeepJsonFiles(keepSub))
    {
        return keepSub;
    }
    return root;
}

} // namespace

bool parseKeepNoteJson(const QByteArray& jsonBytes, KeepParsedNote* out)
{
    if (!out || jsonBytes.isEmpty() || jsonBytes.size() > kMaxJsonBytes)
    {
        return false;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
    {
        return false;
    }
    const QJsonObject obj = doc.object();

    // Must resemble a Google Keep note JSON object.
    const bool looksLikeKeep = obj.contains(QStringLiteral("title")) ||
                               obj.contains(QStringLiteral("textContent")) ||
                               obj.contains(QStringLiteral("listContent")) ||
                               obj.contains(QStringLiteral("userEditedTimestampUsec")) ||
                               obj.contains(QStringLiteral("createdTimestampUsec"));
    if (!looksLikeKeep)
    {
        return false;
    }

    KeepParsedNote parsed;
    parsed.title = obj.value(QStringLiteral("title")).toString().trimmed();
    parsed.pinned = obj.value(QStringLiteral("isPinned")).toBool(false);
    parsed.archived = obj.value(QStringLiteral("isArchived")).toBool(false);
    parsed.trashed = obj.value(QStringLiteral("isTrashed")).toBool(false);

    const qint64 createdUsec = obj.value(QStringLiteral("createdTimestampUsec")).toInteger(0);
    const qint64 editedUsec = obj.value(QStringLiteral("userEditedTimestampUsec")).toInteger(0);
    parsed.createdEpoch = createdUsec > 0 ? (createdUsec / 1000000LL) : 0;
    parsed.modifiedEpoch = editedUsec > 0 ? (editedUsec / 1000000LL) : parsed.createdEpoch;

    const QString textContent = obj.value(QStringLiteral("textContent")).toString();
    QStringList checklistLines;
    const QJsonArray listArr = obj.value(QStringLiteral("listContent")).toArray();
    for (const QJsonValue& val : listArr)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject item = val.toObject();
        const QString itemText = item.value(QStringLiteral("text")).toString().trimmed();
        if (itemText.isEmpty())
        {
            continue;
        }
        const bool checked = item.value(QStringLiteral("isChecked")).toBool(false);
        checklistLines.append(QStringLiteral("- [%1] %2").arg(checked ? QStringLiteral("x") : QStringLiteral(" "),
                                                              itemText));
    }

    // Labels -> #tags + primaryLabel
    const QJsonArray labelsArr = obj.value(QStringLiteral("labels")).toArray();
    for (const QJsonValue& val : labelsArr)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QString rawLabel = val.toObject().value(QStringLiteral("name")).toString().trimmed();
        if (rawLabel.isEmpty())
        {
            continue;
        }
        if (parsed.primaryLabel.isEmpty())
        {
            parsed.primaryLabel = rawLabel;
        }
        const QString tag = sanitizeTagToken(rawLabel);
        if (!tag.isEmpty() && !parsed.tags.contains(tag, Qt::CaseInsensitive))
        {
            parsed.tags.append(tag);
        }
    }

    // Attachments (basename only for safety)
    const QJsonArray attArr = obj.value(QStringLiteral("attachments")).toArray();
    for (const QJsonValue& val : attArr)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QString rawFile = val.toObject().value(QStringLiteral("filePath")).toString().trimmed();
        if (rawFile.isEmpty())
        {
            continue;
        }
        const QString base = QFileInfo(rawFile).fileName();
        if (!base.isEmpty() && base != QLatin1String(".") && base != QLatin1String("..") &&
            !base.contains(QLatin1Char('/')) && !base.contains(QLatin1Char('\\')) &&
            !parsed.attachmentFileNames.contains(base))
        {
            parsed.attachmentFileNames.append(base);
        }
    }

    // Web annotations
    QStringList annotationLinks;
    const QJsonArray annArr = obj.value(QStringLiteral("annotations")).toArray();
    for (const QJsonValue& val : annArr)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject ann = val.toObject();
        const QString urlStr = ann.value(QStringLiteral("url")).toString().trimmed();
        if (urlStr.isEmpty())
        {
            continue;
        }
        const QUrl url(urlStr);
        const QString scheme = url.scheme().toLower();
        if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        {
            continue;
        }
        if (textContent.contains(urlStr))
        {
            continue;
        }
        const QString annTitle = ann.value(QStringLiteral("title")).toString().trimmed();
        if (!annTitle.isEmpty())
        {
            annotationLinks.append(QStringLiteral("- [%1](%2)").arg(annTitle, urlStr));
        }
        else
        {
            annotationLinks.append(QStringLiteral("- %1").arg(urlStr));
        }
    }

    QStringList sections;
    if (!parsed.title.isEmpty())
    {
        sections.append(QStringLiteral("# %1").arg(parsed.title));
    }
    const QString trimmedBody = textContent.trimmed();
    if (!trimmedBody.isEmpty())
    {
        sections.append(trimmedBody);
    }
    if (!checklistLines.isEmpty())
    {
        sections.append(checklistLines.join(QLatin1Char('\n')));
    }
    if (!annotationLinks.isEmpty())
    {
        sections.append(annotationLinks.join(QLatin1Char('\n')));
    }
    if (!parsed.tags.isEmpty())
    {
        QStringList tagTokens;
        for (const QString& t : parsed.tags)
        {
            tagTokens.append(QLatin1Char('#') + t);
        }
        sections.append(tagTokens.join(QLatin1Char(' ')));
    }

    parsed.markdown = sections.join(QStringLiteral("\n\n")).trimmed();
    if (parsed.title.isEmpty() && !parsed.markdown.isEmpty())
    {
        parsed.title = NotesStoreUtil::extractTitleAndSnippet(parsed.markdown).first;
    }

    *out = parsed;
    return true;
}

bool validateTakeoutZipListing(const QString& zipInfoOutput, QString* errorOut)
{
    auto fail = [&](const QString& msg) {
        if (errorOut)
        {
            *errorOut = msg;
        }
        return false;
    };

    const QStringList lines = zipInfoOutput.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    static const QRegularExpression entryRe(
        QStringLiteral("^([\\-dlrwxstST]{10})\\s+\\S+\\s+\\S+\\s+(\\d+)\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+(.+)$"));
    static const QRegularExpression drivePrefixRe(QStringLiteral("^[A-Za-z]:"));

    int entryCount = 0;
    qint64 totalBytes = 0;

    for (const QString& rawLine : lines)
    {
        const QString line = rawLine.trimmed();
        const QRegularExpressionMatch m = entryRe.match(line);
        if (!m.hasMatch())
        {
            continue;
        }
        entryCount++;
        if (entryCount > kMaxZipEntries)
        {
            return fail(QStringLiteral("Archive contains too many entries (limit %1).").arg(kMaxZipEntries));
        }
        const QString mode = m.captured(1);
        if (mode.startsWith(QLatin1Char('l')))
        {
            return fail(QStringLiteral("Archive contains a symbolic link entry and was rejected."));
        }
        bool sizeOk = false;
        const qint64 entrySize = m.captured(2).toLongLong(&sizeOk);
        if (sizeOk && entrySize > 0)
        {
            totalBytes += entrySize;
            if (totalBytes > kMaxZipTotalBytes)
            {
                return fail(QStringLiteral("Archive uncompressed size exceeds 512 MB limit."));
            }
        }
        const QString name = m.captured(3);
        if (name.startsWith(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
            drivePrefixRe.match(name).hasMatch())
        {
            return fail(QStringLiteral("Archive contains an unsafe path: %1").arg(name));
        }
        for (const QChar ch : name)
        {
            if (ch.unicode() < 0x20 || ch.unicode() == 0x7f)
            {
                return fail(QStringLiteral("Archive contains control characters in a file name."));
            }
        }
        const QStringList parts = name.split(QLatin1Char('/'));
        for (const QString& p : parts)
        {
            if (p == QLatin1String(".."))
            {
                return fail(QStringLiteral("Archive contains path traversal ('..'): %1").arg(name));
            }
        }
    }

    if (entryCount == 0)
    {
        return fail(QStringLiteral("Archive appears empty or could not be inspected."));
    }
    return true;
}

KeepImportResult importFromDirectory(const QString& dirPath, NotesStore* store,
                                     const KeepImportOptions& opts)
{
    KeepImportResult result;
    if (!store)
    {
        result.errorMessage = QStringLiteral("No notes storage backend available.");
        return result;
    }
    const QDir keepDir = resolveKeepDir(dirPath);
    if (!keepDir.exists())
    {
        result.errorMessage = QStringLiteral("Directory does not exist: %1").arg(dirPath);
        return result;
    }

    const QString keepCanon = QFileInfo(keepDir.absolutePath()).canonicalFilePath();
    if (keepCanon.isEmpty())
    {
        result.errorMessage = QStringLiteral("Could not resolve directory path.");
        return result;
    }

    QSet<QString> existingKeys;
    if (opts.skipDuplicates)
    {
        for (const auto& existing : store->notes())
        {
            if (!existing.trashed)
            {
                existingKeys.insert(dedupeKey(existing.title, existing.snippet));
            }
        }
    }

    const QFileInfoList jsonFiles =
        keepDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    if (jsonFiles.isEmpty())
    {
        result.errorMessage = QStringLiteral("No Google Keep JSON note files found in %1").arg(keepDir.absolutePath());
        return result;
    }

    for (const QFileInfo& fi : jsonFiles)
    {
        if (fi.isSymLink() || !fi.isFile() || fi.size() > kMaxJsonBytes)
        {
            continue;
        }
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
        {
            result.errors++;
            continue;
        }
        KeepParsedNote parsed;
        if (!parseKeepNoteJson(f.read(kMaxJsonBytes + 1), &parsed))
        {
            continue;
        }
        if (parsed.trashed && !opts.importTrashed)
        {
            result.skippedTrashed++;
            continue;
        }
        if (parsed.markdown.isEmpty() && parsed.attachmentFileNames.isEmpty())
        {
            continue;
        }

        const auto pair = NotesStoreUtil::extractTitleAndSnippet(parsed.markdown);
        const QString key = dedupeKey(pair.first, pair.second);
        if (opts.skipDuplicates && !pair.first.isEmpty() && existingKeys.contains(key))
        {
            result.skippedDuplicates++;
            continue;
        }

        QString destFolder = opts.targetFolder.trimmed();
        if (parsed.archived && opts.importArchived)
        {
            destFolder = QStringLiteral("Archived");
        }
        else if (opts.labelsAsFolders && !parsed.primaryLabel.isEmpty())
        {
            const QString cleanedLabel = NotesStoreUtil::sanitizeFolderPath(parsed.primaryLabel);
            if (!cleanedLabel.isEmpty())
            {
                destFolder = cleanedLabel;
            }
        }
        if (!destFolder.isEmpty())
        {
            store->createFolderPath(destFolder);
        }

        QString finalMarkdown = parsed.markdown;
        const QString scopeId = QUuid::createUuid().toString(QUuid::Id128).left(16);
        QStringList attachmentLines;
        for (const QString& attBase : parsed.attachmentFileNames)
        {
            const QString candidate = keepDir.filePath(attBase);
            const QFileInfo attFi(candidate);
            if (!attFi.exists() || attFi.isSymLink() || !attFi.isFile())
            {
                continue;
            }
            const QString attCanon = attFi.canonicalFilePath();
            if (attCanon.isEmpty() || !attCanon.startsWith(keepCanon + QLatin1Char('/')))
            {
                continue;
            }
            const auto imp = NotesAttachments::importFile(store->rootDir(), scopeId, attCanon);
            if (!imp.ok)
            {
                continue;
            }
            result.attachmentsImported++;
            if (imp.kind == NotesAttachments::AttachmentKind::Image)
            {
                attachmentLines.append(QStringLiteral("![%1](%2)").arg(imp.displayName, imp.relPath));
            }
            else if (imp.kind == NotesAttachments::AttachmentKind::Audio)
            {
                attachmentLines.append(QStringLiteral("[\U0001F399 %1](%2)").arg(imp.displayName, imp.relPath));
            }
            else
            {
                attachmentLines.append(QStringLiteral("[%1](%2)").arg(imp.displayName, imp.relPath));
            }
        }
        if (!attachmentLines.isEmpty())
        {
            if (!finalMarkdown.isEmpty())
            {
                finalMarkdown += QStringLiteral("\n\n");
            }
            finalMarkdown += attachmentLines.join(QStringLiteral("\n\n"));
        }

        const QString relPath = store->createNote(destFolder, finalMarkdown);
        if (relPath.isEmpty())
        {
            result.errors++;
            continue;
        }
        if (parsed.pinned && !parsed.trashed)
        {
            store->setPinned(relPath, true);
        }
        if (parsed.createdEpoch > 0 || parsed.modifiedEpoch > 0)
        {
            store->setTimestamps(relPath, parsed.createdEpoch, parsed.modifiedEpoch);
        }
        if (parsed.trashed && opts.importTrashed)
        {
            store->moveToTrash(relPath);
            result.trashedCount++;
        }
        else if (parsed.archived && opts.importArchived)
        {
            result.archivedCount++;
        }
        result.imported++;
        if (opts.skipDuplicates && !pair.first.isEmpty())
        {
            existingKeys.insert(key);
        }
    }

    result.ok = true;
    return result;
}

KeepImportResult importFromZip(const QString& zipPath, NotesStore* store,
                               const KeepImportOptions& opts)
{
    KeepImportResult result;
    if (!store)
    {
        result.errorMessage = QStringLiteral("No notes storage backend available.");
        return result;
    }
    const QFileInfo zipInfo(zipPath);
    if (!zipInfo.exists() || !zipInfo.isFile())
    {
        result.errorMessage = QStringLiteral("ZIP file not found: %1").arg(zipPath);
        return result;
    }

    // Step 1: inspect archive contents before extracting anything.
    QProcess listProc;
    listProc.start(QStringLiteral("unzip"), {QStringLiteral("-Z"), QStringLiteral("-l"), zipPath});
    if (!listProc.waitForStarted(5000))
    {
        result.errorMessage = QStringLiteral(
            "Could not run 'unzip'. Extract the Takeout ZIP manually and choose the Keep folder instead.");
        return result;
    }
    if (!listProc.waitForFinished(30000) || listProc.exitCode() != 0)
    {
        result.errorMessage = QStringLiteral("Could not inspect ZIP archive: %1")
                                  .arg(QString::fromUtf8(listProc.readAllStandardError()).trimmed());
        return result;
    }
    QString validationErr;
    if (!validateTakeoutZipListing(QString::fromUtf8(listProc.readAllStandardOutput()), &validationErr))
    {
        result.errorMessage = validationErr;
        return result;
    }

    // Step 2: extract into a private mode-0700 temp directory.
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid())
    {
        result.errorMessage = QStringLiteral("Could not create temporary extraction directory.");
        return result;
    }
    ::chmod(QFile::encodeName(tmpDir.path()).constData(), 0700);

    QProcess extractProc;
    extractProc.start(QStringLiteral("unzip"),
                      {QStringLiteral("-q"), QStringLiteral("-o"), zipPath, QStringLiteral("-d"), tmpDir.path()});
    if (!extractProc.waitForStarted(5000))
    {
        result.errorMessage = QStringLiteral(
            "Could not run 'unzip'. Extract the Takeout ZIP manually and choose the Keep folder instead.");
        return result;
    }
    if (!extractProc.waitForFinished(120000) || extractProc.exitCode() != 0)
    {
        result.errorMessage = QStringLiteral("Failed to extract ZIP archive: %1")
                                  .arg(QString::fromUtf8(extractProc.readAllStandardError()).trimmed());
        return result;
    }

    return importFromDirectory(tmpDir.path(), store, opts);
}

} // namespace NotesKeepImport
