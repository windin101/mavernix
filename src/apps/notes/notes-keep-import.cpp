#include "notes-keep-import.hpp"

#include "notes-attachments.hpp"
#include "notes-store.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>

#include <archive.h>
#include <archive_entry.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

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

bool isSafeZipEntryPath(const QString& rawName, QString& cleanRelOut, QString* errorOut)
{
    static const QRegularExpression drivePrefixRe(QStringLiteral("^[A-Za-z]:"));
    if (rawName.isEmpty())
    {
        if (errorOut) *errorOut = QStringLiteral("Archive contains an empty file name.");
        return false;
    }
    if (rawName.startsWith(QLatin1Char('/')) || rawName.contains(QLatin1Char('\\')) ||
        drivePrefixRe.match(rawName).hasMatch())
    {
        if (errorOut) *errorOut = QStringLiteral("Archive contains an unsafe path: %1").arg(rawName);
        return false;
    }
    for (const QChar ch : rawName)
    {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7f)
        {
            if (errorOut) *errorOut = QStringLiteral("Archive contains control characters in a file name.");
            return false;
        }
    }
    QString trimmed = rawName;
    while (trimmed.endsWith(QLatin1Char('/')))
    {
        trimmed.chop(1);
    }
    if (trimmed.isEmpty())
    {
        cleanRelOut.clear();
        return true;
    }
    const QStringList parts = trimmed.split(QLatin1Char('/'));
    for (const QString& p : parts)
    {
        if (p.isEmpty() || p == QLatin1String(".") || p == QLatin1String(".."))
        {
            if (errorOut) *errorOut = QStringLiteral("Archive contains path traversal ('..'): %1").arg(rawName);
            return false;
        }
    }
    cleanRelOut = parts.join(QLatin1Char('/'));
    return true;
}

bool ensurePrivateSubdirNoSymlink(const QString& rootCanon, const QString& relDir, QString& absOut)
{
    absOut = rootCanon;
    if (relDir.isEmpty())
    {
        return true;
    }
    const QStringList parts = relDir.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString cur = rootCanon;
    for (const QString& part : parts)
    {
        if (part == QLatin1String(".") || part == QLatin1String(".."))
        {
            return false;
        }
        cur += QLatin1Char('/') + part;
        const QByteArray native = QFile::encodeName(cur);
        struct stat st{};
        if (::lstat(native.constData(), &st) == 0)
        {
            if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode))
            {
                return false;
            }
            ::chmod(native.constData(), 0700);
        }
        else if (errno == ENOENT)
        {
            if (::mkdir(native.constData(), 0700) != 0)
            {
                return false;
            }
        }
        else
        {
            return false;
        }
    }
    const QString curCanon = QFileInfo(cur).canonicalFilePath();
    if (curCanon.isEmpty() || (curCanon != rootCanon && !curCanon.startsWith(rootCanon + QLatin1Char('/'))))
    {
        return false;
    }
    absOut = curCanon;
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
    // Match both unzip -Z -s (8 cols before filename) and unzip -Z -l (9 cols before filename)
    // unambiguously by anchoring explicitly on the date and HH:MM timestamp columns.
    static const QRegularExpression entryRe(
        QStringLiteral("^([\\-dlrwxstST?]{10}|[\\-aAhHsSrRdDlL]{7,10})\\s+\\S+\\s+\\S+\\s+(\\d+)\\s+\\S+\\s+(?:\\d+\\s+)?\\S+\\s+(?:\\d{2}-[A-Za-z]{3}-\\d{2}|\\d{4}-\\d{2}-\\d{2})\\s+\\d{2}:\\d{2}\\s+(.+)$"));
    static const QRegularExpression footerRe(QStringLiteral("^\\d+\\s+files?,\\s+"));

    int entryCount = 0;
    qint64 totalBytes = 0;

    for (const QString& rawLine : lines)
    {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        if (line.startsWith(QLatin1String("Archive:")) ||
            line.startsWith(QLatin1String("Zip file size:")) ||
            footerRe.match(line).hasMatch())
        {
            continue;
        }
        const QRegularExpressionMatch m = entryRe.match(line);
        if (!m.hasMatch())
        {
            return fail(QStringLiteral("Archive listing contains an unrecognized entry format."));
        }
        entryCount++;
        if (entryCount > kMaxZipEntries)
        {
            return fail(QStringLiteral("Archive contains too many entries (limit %1).").arg(kMaxZipEntries));
        }
        const QString mode = m.captured(1);
        if (mode.startsWith(QLatin1Char('l')) || mode.startsWith(QLatin1Char('b')) ||
            mode.startsWith(QLatin1Char('c')) || mode.startsWith(QLatin1Char('p')) ||
            mode.startsWith(QLatin1Char('s')) || mode.startsWith(QLatin1Char('?')))
        {
            return fail(QStringLiteral("Archive contains a disallowed special/symlink entry and was rejected."));
        }
        bool sizeOk = false;
        const qint64 entrySize = m.captured(2).toLongLong(&sizeOk);
        if (!sizeOk || entrySize < 0)
        {
            return fail(QStringLiteral("Archive contains an invalid entry size."));
        }
        totalBytes += entrySize;
        if (totalBytes > kMaxZipTotalBytes)
        {
            return fail(QStringLiteral("Archive uncompressed size exceeds 512 MB limit."));
        }
        const QString name = m.captured(3);
        QString cleanRel;
        if (!isSafeZipEntryPath(name, cleanRel, errorOut))
        {
            return false;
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

    const QByteArray zipNative = QFile::encodeName(zipPath);
    const int zipFd = ::open(zipNative.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (zipFd < 0)
    {
        result.errorMessage = QStringLiteral("ZIP file could not be opened: %1").arg(zipPath);
        return result;
    }
    struct stat zipSt{};
    if (::fstat(zipFd, &zipSt) != 0 || !S_ISREG(zipSt.st_mode))
    {
        ::close(zipFd);
        result.errorMessage = QStringLiteral("ZIP path is not a regular file: %1").arg(zipPath);
        return result;
    }

    QTemporaryDir tmpDir;
    if (!tmpDir.isValid())
    {
        ::close(zipFd);
        result.errorMessage = QStringLiteral("Could not create temporary extraction directory.");
        return result;
    }
    ::chmod(QFile::encodeName(tmpDir.path()).constData(), 0700);
    const QString tmpCanon = QFileInfo(tmpDir.path()).canonicalFilePath();
    if (tmpCanon.isEmpty())
    {
        ::close(zipFd);
        result.errorMessage = QStringLiteral("Could not resolve temporary extraction directory.");
        return result;
    }

    struct archive* a = archive_read_new();
    if (!a)
    {
        ::close(zipFd);
        result.errorMessage = QStringLiteral("Failed to initialize ZIP reader.");
        return result;
    }
    archive_read_support_format_zip(a);
    if (archive_read_open_fd(a, zipFd, 16384) != ARCHIVE_OK)
    {
        result.errorMessage = QStringLiteral("Could not open ZIP archive: %1")
                                  .arg(QString::fromUtf8(archive_error_string(a)));
        archive_read_free(a);
        ::close(zipFd);
        return result;
    }

    int entryCount = 0;
    qint64 totalBytes = 0;
    char buf[16384];
    struct archive_entry* entry = nullptr;
    QString errMsg;

    while (true)
    {
        const int r = archive_read_next_header(a, &entry);
        if (r == ARCHIVE_EOF)
        {
            break;
        }
        if (r != ARCHIVE_OK)
        {
            errMsg = QStringLiteral("Corrupted ZIP archive: %1").arg(QString::fromUtf8(archive_error_string(a)));
            break;
        }

        entryCount++;
        if (entryCount > kMaxZipEntries)
        {
            errMsg = QStringLiteral("Archive contains too many entries (limit %1).").arg(kMaxZipEntries);
            break;
        }

        const mode_t ftype = archive_entry_filetype(entry);
        if (ftype != AE_IFREG && ftype != AE_IFDIR)
        {
            errMsg = QStringLiteral("Archive contains a disallowed special/symlink entry and was rejected.");
            break;
        }

        const char* rawPath = archive_entry_pathname_utf8(entry);
        if (!rawPath)
        {
            rawPath = archive_entry_pathname(entry);
        }
        const QString entryName = rawPath ? QString::fromUtf8(rawPath) : QString();
        QString cleanRel;
        if (!isSafeZipEntryPath(entryName, cleanRel, &errMsg))
        {
            break;
        }
        if (cleanRel.isEmpty())
        {
            continue;
        }

        if (ftype == AE_IFDIR)
        {
            QString dirAbs;
            if (!ensurePrivateSubdirNoSymlink(tmpCanon, cleanRel, dirAbs))
            {
                errMsg = QStringLiteral("Failed to create directory safely: %1").arg(cleanRel);
                break;
            }
            continue;
        }

        const int slash = cleanRel.lastIndexOf(QLatin1Char('/'));
        const QString parentRel = (slash >= 0) ? cleanRel.left(slash) : QString();
        const QString fileName = (slash >= 0) ? cleanRel.mid(slash + 1) : cleanRel;
        QString parentAbs;
        if (!ensurePrivateSubdirNoSymlink(tmpCanon, parentRel, parentAbs))
        {
            errMsg = QStringLiteral("Failed to create parent directory safely: %1").arg(cleanRel);
            break;
        }

        const QString destAbs = parentAbs + QLatin1Char('/') + fileName;
        const QByteArray destNative = QFile::encodeName(destAbs);
        const int outFd = ::open(destNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (outFd < 0)
        {
            errMsg = QStringLiteral("Failed to extract entry safely: %1").arg(cleanRel);
            break;
        }
        ::fchmod(outFd, 0600);

        bool writeOk = true;
        while (true)
        {
            const la_ssize_t n = archive_read_data(a, buf, sizeof(buf));
            if (n == 0)
            {
                break;
            }
            if (n < 0)
            {
                errMsg = QStringLiteral("Failed to read ZIP entry: %1").arg(QString::fromUtf8(archive_error_string(a)));
                writeOk = false;
                break;
            }
            totalBytes += static_cast<qint64>(n);
            if (totalBytes > kMaxZipTotalBytes)
            {
                errMsg = QStringLiteral("Archive uncompressed size exceeds 512 MB limit.");
                writeOk = false;
                break;
            }
            const char* p = buf;
            la_ssize_t rem = n;
            while (rem > 0)
            {
                const ssize_t w = ::write(outFd, p, static_cast<size_t>(rem));
                if (w < 0)
                {
                    if (errno == EINTR) continue;
                    errMsg = QStringLiteral("Failed to write extracted file: %1").arg(cleanRel);
                    writeOk = false;
                    break;
                }
                p += w;
                rem -= w;
            }
            if (!writeOk)
            {
                break;
            }
        }

        if (::close(outFd) != 0 && writeOk)
        {
            errMsg = QStringLiteral("Failed to finalize extracted file: %1").arg(cleanRel);
            writeOk = false;
        }
        if (!writeOk)
        {
            ::unlink(destNative.constData());
            break;
        }
    }

    archive_read_free(a);
    ::close(zipFd);

    if (!errMsg.isEmpty())
    {
        result.errorMessage = errMsg;
        return result;
    }
    if (entryCount == 0)
    {
        result.errorMessage = QStringLiteral("Archive appears empty or could not be inspected.");
        return result;
    }

    return importFromDirectory(tmpDir.path(), store, opts);
}

} // namespace NotesKeepImport
