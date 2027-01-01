#include "notes-store.hpp"

#include "notes-attachments.hpp"
#include "notes-crypto.hpp"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

const char* const kMetaFileName = ".notes-meta.json";
const char* const kOcrFileName = ".ocr-index.json";
const char* const kTrashDirName = ".Trash";
constexpr qint64 kMaxNoteBytes = 5 * 1024 * 1024;
constexpr int kMaxFolderDepth = 4;
constexpr qint64 kSecondsPerDay = 86400;

bool readPrivateFileBoundedLocal(const QString& absPath, qint64 maxBytes, QByteArray& out)
{
    out.clear();
    if (maxBytes <= 0)
    {
        return false;
    }
    const QByteArray native = QFile::encodeName(absPath);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > maxBytes)
    {
        ::close(fd);
        return false;
    }
    QByteArray buf;
    char chunk[16384];
    while (true)
    {
        const ssize_t n = ::read(fd, chunk, sizeof(chunk));
        if (n == 0)
        {
            break;
        }
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ::close(fd);
            return false;
        }
        if (buf.size() + n > maxBytes)
        {
            ::close(fd);
            return false;
        }
        buf.append(chunk, static_cast<qsizetype>(n));
    }
    ::close(fd);
    out = buf;
    return true;
}

QString unescapeProcMountPath(const QByteArray& raw)
{
    QByteArray out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i)
    {
        if (raw[i] == '\\' && i + 3 < raw.size())
        {
            const QByteArray seq = raw.mid(i + 1, 3);
            if (seq == "040")
            {
                out.append(' ');
                i += 3;
                continue;
            }
            if (seq == "011")
            {
                out.append('\t');
                i += 3;
                continue;
            }
            if (seq == "012")
            {
                out.append('\n');
                i += 3;
                continue;
            }
            if (seq == "134")
            {
                out.append('\\');
                i += 3;
                continue;
            }
        }
        out.append(raw[i]);
    }
    return QDir::cleanPath(QString::fromUtf8(out));
}

bool isSafeRelativePath(const QString& relPath)
{
    if (relPath.isEmpty() || relPath.startsWith(QLatin1Char('/')) || relPath.contains(QLatin1Char('\\')))
    {
        return false;
    }
    const QStringList parts = relPath.split(QLatin1Char('/'));
    for (const QString& part : parts)
    {
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String(".."))
        {
            return false;
        }
    }
    return true;
}

bool writePrivateAtomicFileLocal(const QString& path, const QByteArray& bytes)
{
    const mode_t mode = 0600;

    int fd = -1;
    QByteArray tmpNative;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 randVal = QRandomGenerator::system()->generate64();
        const QString tmpPath = QStringLiteral("%1.tmp.%2").arg(path).arg(randVal, 16, 16, QLatin1Char('0'));
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
        if (fd >= 0 || errno != EEXIST)
        {
            break;
        }
    }

    if (fd >= 0)
    {
        ::fchmod(fd, 0600);
        const char* ptr = bytes.constData();
        qint64 remaining = bytes.size();
        bool ok = true;
        while (remaining > 0)
        {
            const ssize_t written = ::write(fd, ptr, static_cast<size_t>(remaining));
            if (written < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                ok = false;
                break;
            }
            ptr += written;
            remaining -= written;
        }
        ::fsync(fd);
        if (::close(fd) != 0)
        {
            ok = false;
        }
        const QByteArray finalNative = QFile::encodeName(path);
        if (ok && ::rename(tmpNative.constData(), finalNative.constData()) == 0)
        {
            return true;
        }
        ::unlink(tmpNative.constData());
    }

    // Fallback direct write (for FUSE mounts that reject temp rename or O_EXCL).
    const QByteArray finalNative = QFile::encodeName(path);
    const int directFd = ::open(finalNative.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, mode);
    if (directFd < 0)
    {
        return false;
    }
    ::fchmod(directFd, 0600);
    const char* ptr = bytes.constData();
    qint64 remaining = bytes.size();
    bool ok = true;
    while (remaining > 0)
    {
        const ssize_t written = ::write(directFd, ptr, static_cast<size_t>(remaining));
        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ok = false;
            break;
        }
        ptr += written;
        remaining -= written;
    }
    ::fsync(directFd);
    if (::close(directFd) != 0)
    {
        ok = false;
    }
    return ok;
}

QString stripInlineCode(const QString& line)
{
    QString out;
    out.reserve(line.size());
    bool inCode = false;
    for (int i = 0; i < line.size(); ++i)
    {
        if (line[i] == QLatin1Char('`'))
        {
            inCode = !inCode;
            out.append(QLatin1Char(' '));
            continue;
        }
        out.append(inCode ? QLatin1Char(' ') : line[i]);
    }
    return out;
}

bool noteHasTagCI(const NotesStoreUtil::NoteEntry& note, const QString& tag)
{
    const QString needle = tag.trimmed().startsWith(QLatin1Char('#')) ? tag.trimmed().mid(1) : tag.trimmed();
    if (needle.isEmpty())
    {
        return true;
    }
    for (const QString& t : note.tags)
    {
        if (t.compare(needle, Qt::CaseInsensitive) == 0)
        {
            return true;
        }
    }
    return false;
}

QString sortByToString(NotesStoreUtil::NoteSortBy sortBy)
{
    switch (sortBy)
    {
    case NotesStoreUtil::NoteSortBy::DateCreated:
        return QStringLiteral("dateCreated");
    case NotesStoreUtil::NoteSortBy::Title:
        return QStringLiteral("title");
    case NotesStoreUtil::NoteSortBy::DateEdited:
    default:
        return QStringLiteral("dateEdited");
    }
}

NotesStoreUtil::NoteSortBy sortByFromString(const QString& raw)
{
    if (raw == QLatin1String("dateCreated"))
    {
        return NotesStoreUtil::NoteSortBy::DateCreated;
    }
    if (raw == QLatin1String("title"))
    {
        return NotesStoreUtil::NoteSortBy::Title;
    }
    return NotesStoreUtil::NoteSortBy::DateEdited;
}

void removeEmptyDirTree(const QString& dirPath)
{
    QDir dir(dirPath);
    if (!dir.exists())
    {
        return;
    }
    const QFileInfoList subdirs =
        dir.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo& info : subdirs)
    {
        if (!info.isSymLink())
        {
            removeEmptyDirTree(info.absoluteFilePath());
        }
    }
    dir.rmdir(dirPath);
}

} // namespace

namespace NotesStoreUtil
{

bool isMountPointActive(const QString& mountDir, const QByteArray& procMountsRaw)
{
    const QString target = QDir::cleanPath(mountDir.trimmed());
    if (target.isEmpty() || procMountsRaw.isEmpty())
    {
        return false;
    }
    const QList<QByteArray> lines = procMountsRaw.split('\n');
    for (const QByteArray& line : lines)
    {
        const QList<QByteArray> fields = line.trimmed().split(' ');
        if (fields.size() >= 2 && unescapeProcMountPath(fields.at(1)) == target)
        {
            return true;
        }
    }
    return false;
}

QPair<QString, QString> extractTitleAndSnippet(const QString& content)
{
    QString title;
    QString snippet;
    const QStringList lines = content.split(QLatin1Char('\n'));
    static const QRegularExpression kHeadingRe(QStringLiteral("^#+\\s*"));

    for (const QString& rawLine : lines)
    {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty())
        {
            continue;
        }
        if (title.isEmpty())
        {
            QString cleaned = trimmed;
            cleaned.remove(kHeadingRe);
            cleaned = cleaned.trimmed();
            title = cleaned.isEmpty() ? trimmed : cleaned;
            if (title.size() > 100)
            {
                title = title.left(100);
            }
        }
        else
        {
            snippet = trimmed.simplified();
            if (snippet.size() > 120)
            {
                snippet = snippet.left(120);
            }
            break;
        }
    }

    if (title.isEmpty())
    {
        title = QStringLiteral("New Note");
    }
    return {title, snippet};
}

QString sanitizeFolderName(const QString& raw)
{
    const QString name = raw.trimmed();
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')))
    {
        return QString();
    }
    if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) || name.contains(QLatin1String("..")))
    {
        return QString();
    }
    for (const QChar ch : name)
    {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7f)
        {
            return QString();
        }
    }
    return name;
}

QString sanitizeFolderPath(const QString& raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('/')) || trimmed.endsWith(QLatin1Char('/')) ||
        trimmed.contains(QLatin1Char('\\')))
    {
        return QString();
    }
    const QStringList parts = trimmed.split(QLatin1Char('/'));
    if (parts.isEmpty() || parts.size() > kMaxFolderDepth)
    {
        return QString();
    }
    QStringList cleanParts;
    cleanParts.reserve(parts.size());
    for (const QString& part : parts)
    {
        const QString safe = sanitizeFolderName(part);
        if (safe.isEmpty())
        {
            return QString();
        }
        cleanParts.append(safe);
    }
    return cleanParts.join(QLatin1Char('/'));
}

QString slugifyTitle(const QString& title)
{
    QString out;
    bool prevDash = false;
    for (const QChar& ch : title.toLower())
    {
        if (ch.isLetterOrNumber() && ch.unicode() < 128)
        {
            out.append(ch);
            prevDash = false;
        }
        else if (!out.isEmpty() && !prevDash)
        {
            out.append(QLatin1Char('-'));
            prevDash = true;
        }
        if (out.size() >= 48)
        {
            break;
        }
    }
    while (out.endsWith(QLatin1Char('-')))
    {
        out.chop(1);
    }
    return out.isEmpty() ? QStringLiteral("note") : out;
}

QStringList extractTags(const QString& content)
{
    QStringList result;
    QSet<QString> seenLower;

    static const QRegularExpression kFenceRe(QStringLiteral("^\\s*(```|~~~)"));
    static const QRegularExpression kHeadingRe(QStringLiteral("^\\s*#{1,6}(\\s|$)"));
    static const QRegularExpression kTagRe(QStringLiteral("(?:^|\\s)#([A-Za-z][A-Za-z0-9_-]{0,39})(?![A-Za-z0-9_-])"));

    bool inFence = false;
    QString fenceMarker;

    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& rawLine : lines)
    {
        const auto fenceMatch = kFenceRe.match(rawLine);
        if (fenceMatch.hasMatch())
        {
            const QString marker = fenceMatch.captured(1);
            if (!inFence)
            {
                inFence = true;
                fenceMarker = marker;
            }
            else if (marker == fenceMarker)
            {
                inFence = false;
                fenceMarker.clear();
            }
            continue;
        }
        if (inFence)
        {
            continue;
        }
        if (kHeadingRe.match(rawLine).hasMatch())
        {
            continue;
        }

        const QString scrubbed = stripInlineCode(rawLine);
        auto it = kTagRe.globalMatch(scrubbed);
        while (it.hasNext())
        {
            const QString tag = it.next().captured(1);
            const QString lower = tag.toLower();
            if (!seenLower.contains(lower))
            {
                seenLower.insert(lower);
                result.append(tag);
            }
        }
    }
    return result;
}

QString extractFirstImageRelPath(const QString& content)
{
    static const QRegularExpression kImgRe(QStringLiteral("!\\[[^\\]]*\\]\\(([^)\\s]+)(?:\\s+\"[^\"]*\")?\\)"));
    auto it = kImgRe.globalMatch(content);
    while (it.hasNext())
    {
        const QString target = it.next().captured(1).trimmed();
        if (target.startsWith(QLatin1String(".attachments/")) && isSafeRelativePath(target))
        {
            return target;
        }
    }
    return QString();
}

bool contentHasChecklist(const QString& content)
{
    static const QRegularExpression kChecklistRe(QStringLiteral("(^|\\n)\\s*[-*]\\s+\\[[ xX]\\]\\s+"));
    return kChecklistRe.match(content).hasMatch();
}

bool contentHasAttachments(const QString& content)
{
    return content.contains(QLatin1String(".attachments/"));
}

bool noteMatchesSmartFolder(const NoteEntry& note, const SmartFolder& sf, qint64 nowEpoch)
{
    if (note.trashed)
    {
        return false;
    }

    QList<bool> results;

    for (const QString& reqTag : sf.requiredTags)
    {
        const QString clean = reqTag.trimmed();
        if (!clean.isEmpty())
        {
            results.append(noteHasTagCI(note, clean));
        }
    }

    const QString textNeedle = sf.textContains.trimmed().toLower();
    if (!textNeedle.isEmpty())
    {
        const bool found = note.title.toLower().contains(textNeedle) || note.content.toLower().contains(textNeedle) ||
                           note.folder.toLower().contains(textNeedle);
        results.append(found);
    }

    if (sf.checklistFilter == 1)
    {
        results.append(note.hasChecklist);
    }
    else if (sf.checklistFilter == 2)
    {
        results.append(!note.hasChecklist);
    }

    if (sf.attachmentFilter == 1)
    {
        results.append(note.hasAttachments);
    }
    else if (sf.attachmentFilter == 2)
    {
        results.append(!note.hasAttachments);
    }

    if (sf.pinnedFilter == 1)
    {
        results.append(note.pinned);
    }
    else if (sf.pinnedFilter == 2)
    {
        results.append(!note.pinned);
    }

    if (sf.modifiedWithinDays > 0)
    {
        const qint64 now = nowEpoch > 0 ? nowEpoch : QDateTime::currentSecsSinceEpoch();
        const qint64 cutoff = now - static_cast<qint64>(sf.modifiedWithinDays) * kSecondsPerDay;
        results.append(note.modifiedEpoch >= cutoff);
    }

    if (results.isEmpty())
    {
        return true;
    }

    if (sf.matchAll)
    {
        for (bool ok : results)
        {
            if (!ok)
            {
                return false;
            }
        }
        return true;
    }

    for (bool ok : results)
    {
        if (ok)
        {
            return true;
        }
    }
    return false;
}

QList<NoteEntry> filterAndSortNotesEx(const QList<NoteEntry>& notes, const QString& folderFilter,
                                      const QString& query, bool trashOnly, NoteSortBy sortBy, bool ascending,
                                      const QStringList& activeTags, const SmartFolder* smartFolder,
                                      bool includeSubfolders, qint64 nowEpoch)
{
    const QString needle = query.trimmed().toLower();
    QList<NoteEntry> out;
    for (const NoteEntry& note : notes)
    {
        if (trashOnly)
        {
            if (!note.trashed)
            {
                continue;
            }
        }
        else
        {
            if (note.trashed)
            {
                continue;
            }
            if (smartFolder != nullptr)
            {
                if (!noteMatchesSmartFolder(note, *smartFolder, nowEpoch))
                {
                    continue;
                }
            }
            else if (folderFilter != QLatin1String("__ALL__"))
            {
                if (folderFilter.isEmpty())
                {
                    if (!note.folder.isEmpty())
                    {
                        continue;
                    }
                }
                else if (includeSubfolders)
                {
                    if (note.folder != folderFilter && !note.folder.startsWith(folderFilter + QLatin1Char('/')))
                    {
                        continue;
                    }
                }
                else if (note.folder != folderFilter)
                {
                    continue;
                }
            }
        }

        if (!activeTags.isEmpty())
        {
            bool allTagsMatch = true;
            for (const QString& tag : activeTags)
            {
                if (!noteHasTagCI(note, tag))
                {
                    allTagsMatch = false;
                    break;
                }
            }
            if (!allTagsMatch)
            {
                continue;
            }
        }

        if (!needle.isEmpty())
        {
            bool tagHit = false;
            for (const QString& t : note.tags)
            {
                if (t.toLower().contains(needle))
                {
                    tagHit = true;
                    break;
                }
            }
            const bool ocrHit = !note.locked && !note.attachmentOcrText.isEmpty() &&
                                note.attachmentOcrText.toLower().contains(needle);
            const bool match = tagHit || ocrHit || note.title.toLower().contains(needle) ||
                               note.content.toLower().contains(needle) || note.folder.toLower().contains(needle);
            if (!match)
            {
                continue;
            }
        }
        out.append(note);
    }

    std::sort(out.begin(), out.end(), [trashOnly, sortBy, ascending](const NoteEntry& a, const NoteEntry& b) {
        if (!trashOnly && a.pinned != b.pinned)
        {
            return a.pinned;
        }
        if (sortBy == NoteSortBy::Title)
        {
            const int cmp = a.title.compare(b.title, Qt::CaseInsensitive);
            if (cmp != 0)
            {
                return ascending ? (cmp < 0) : (cmp > 0);
            }
            return a.modifiedEpoch > b.modifiedEpoch;
        }
        const qint64 valA =
            (sortBy == NoteSortBy::DateCreated) ? (a.createdEpoch > 0 ? a.createdEpoch : a.modifiedEpoch) : a.modifiedEpoch;
        const qint64 valB =
            (sortBy == NoteSortBy::DateCreated) ? (b.createdEpoch > 0 ? b.createdEpoch : b.modifiedEpoch) : b.modifiedEpoch;
        if (valA != valB)
        {
            return ascending ? (valA < valB) : (valA > valB);
        }
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QList<NoteEntry> filterAndSortNotes(const QList<NoteEntry>& notes, const QString& folderFilter,
                                    const QString& query, bool trashOnly)
{
    return filterAndSortNotesEx(notes, folderFilter, query, trashOnly, NoteSortBy::DateEdited, false, {}, nullptr,
                                false, 0);
}

QString dateGroupLabel(qint64 epoch, qint64 nowEpoch)
{
    const qint64 now = nowEpoch > 0 ? nowEpoch : QDateTime::currentSecsSinceEpoch();
    const QDate today = QDateTime::fromSecsSinceEpoch(now).date();
    const QDate noteDate = QDateTime::fromSecsSinceEpoch(epoch > 0 ? epoch : now).date();
    const qint64 daysAgo = noteDate.daysTo(today);
    if (daysAgo <= 0)
    {
        return QStringLiteral("Today");
    }
    if (daysAgo == 1)
    {
        return QStringLiteral("Yesterday");
    }
    if (daysAgo < 7)
    {
        return QStringLiteral("Previous 7 Days");
    }
    if (daysAgo < 30)
    {
        return QStringLiteral("Previous 30 Days");
    }
    return noteDate.toString(QStringLiteral("MMMM yyyy"));
}

QString defaultPrefsPath()
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/notes-prefs.json");
}

NotesPrefs loadNotesPrefs(const QString& pathOverride)
{
    NotesPrefs prefs;
    const QString path = pathOverride.trimmed().isEmpty() ? defaultPrefsPath() : pathOverride.trimmed();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return prefs;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return prefs;
    }
    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("sortBy")))
    {
        prefs.sortBy = sortByFromString(obj.value(QStringLiteral("sortBy")).toString());
    }
    if (obj.contains(QStringLiteral("sortAscending")))
    {
        prefs.sortAscending = obj.value(QStringLiteral("sortAscending")).toBool(false);
    }
    if (obj.contains(QStringLiteral("newNoteStartsWith")))
    {
        const QString style = obj.value(QStringLiteral("newNoteStartsWith")).toString();
        if (style == QLatin1String("title") || style == QLatin1String("heading") ||
            style == QLatin1String("subheading") || style == QLatin1String("body"))
        {
            prefs.newNoteStartsWith = style;
        }
    }
    if (obj.contains(QStringLiteral("defaultAccount")))
    {
        const QString acct = obj.value(QStringLiteral("defaultAccount")).toString();
        if (acct == QLatin1String("cloud") || acct == QLatin1String("local"))
        {
            prefs.defaultAccount = acct;
        }
    }
    prefs.resumeLastQuickNote = obj.value(QStringLiteral("resumeLastQuickNote")).toBool(true);
    prefs.autoSortCheckedItems = obj.value(QStringLiteral("autoSortCheckedItems")).toBool(true);
    prefs.enableOnMyMac = obj.value(QStringLiteral("enableOnMyMac")).toBool(false);
    prefs.defaultTextSize = qBound(11, obj.value(QStringLiteral("defaultTextSize")).toInt(14), 22);
    prefs.galleryView = obj.value(QStringLiteral("galleryView")).toBool(false);
    prefs.sidebarVisible = obj.value(QStringLiteral("sidebarVisible")).toBool(true);
    {
        const QString mode = obj.value(QStringLiteral("mathNotesMode")).toString();
        if (mode == QLatin1String("insert") || mode == QLatin1String("suggest") || mode == QLatin1String("off"))
        {
            prefs.mathNotesMode = mode;
        }
        else
        {
            prefs.mathNotesMode = QStringLiteral("insert");
        }
    }
    prefs.lockPasswordHash = obj.value(QStringLiteral("lockPasswordHash")).toString();
    prefs.lockPasswordHint = obj.value(QStringLiteral("lockPasswordHint")).toString();
    prefs.lockTimeoutMinutes = qBound(0, obj.value(QStringLiteral("lockTimeoutMinutes")).toInt(15), 1440);
    prefs.lastQuickNoteKey = obj.value(QStringLiteral("lastQuickNoteKey")).toString();

    const QJsonArray sfArr = obj.value(QStringLiteral("smartFolders")).toArray();
    for (const QJsonValue& val : sfArr)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject sfObj = val.toObject();
        SmartFolder sf;
        sf.id = sfObj.value(QStringLiteral("id")).toString();
        sf.name = sfObj.value(QStringLiteral("name")).toString().trimmed();
        if (sf.id.isEmpty() || sf.name.isEmpty())
        {
            continue;
        }
        sf.matchAll = sfObj.value(QStringLiteral("matchAll")).toBool(true);
        for (const QJsonValue& tv : sfObj.value(QStringLiteral("requiredTags")).toArray())
        {
            const QString t = tv.toString().trimmed();
            if (!t.isEmpty())
            {
                sf.requiredTags.append(t);
            }
        }
        sf.textContains = sfObj.value(QStringLiteral("textContains")).toString();
        sf.checklistFilter = qBound(0, sfObj.value(QStringLiteral("checklistFilter")).toInt(0), 2);
        sf.attachmentFilter = qBound(0, sfObj.value(QStringLiteral("attachmentFilter")).toInt(0), 2);
        sf.pinnedFilter = qBound(0, sfObj.value(QStringLiteral("pinnedFilter")).toInt(0), 2);
        sf.modifiedWithinDays = qMax(0, sfObj.value(QStringLiteral("modifiedWithinDays")).toInt(0));
        prefs.smartFolders.append(sf);
    }

    const QJsonObject sortOverrides = obj.value(QStringLiteral("folderSortOverrides")).toObject();
    for (auto it = sortOverrides.begin(); it != sortOverrides.end(); ++it)
    {
        prefs.folderSortOverrides.insert(it.key(), it.value().toInt(0));
    }

    return prefs;
}

bool saveNotesPrefs(const NotesPrefs& prefs, const QString& pathOverride)
{
    const QString path = pathOverride.trimmed().isEmpty() ? defaultPrefsPath() : pathOverride.trimmed();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QJsonObject obj;
    obj.insert(QStringLiteral("sortBy"), sortByToString(prefs.sortBy));
    obj.insert(QStringLiteral("sortAscending"), prefs.sortAscending);
    obj.insert(QStringLiteral("newNoteStartsWith"), prefs.newNoteStartsWith);
    obj.insert(QStringLiteral("defaultAccount"), prefs.defaultAccount);
    obj.insert(QStringLiteral("resumeLastQuickNote"), prefs.resumeLastQuickNote);
    obj.insert(QStringLiteral("autoSortCheckedItems"), prefs.autoSortCheckedItems);
    obj.insert(QStringLiteral("enableOnMyMac"), prefs.enableOnMyMac);
    obj.insert(QStringLiteral("defaultTextSize"), qBound(11, prefs.defaultTextSize, 22));
    obj.insert(QStringLiteral("galleryView"), prefs.galleryView);
    obj.insert(QStringLiteral("sidebarVisible"), prefs.sidebarVisible);
    obj.insert(QStringLiteral("mathNotesMode"), prefs.mathNotesMode);
    obj.insert(QStringLiteral("lockPasswordHash"), prefs.lockPasswordHash);
    obj.insert(QStringLiteral("lockPasswordHint"), prefs.lockPasswordHint);
    obj.insert(QStringLiteral("lockTimeoutMinutes"), qBound(0, prefs.lockTimeoutMinutes, 1440));
    obj.insert(QStringLiteral("lastQuickNoteKey"), prefs.lastQuickNoteKey);

    QJsonArray sfArr;
    for (const SmartFolder& sf : prefs.smartFolders)
    {
        QJsonObject sfObj;
        sfObj.insert(QStringLiteral("id"), sf.id);
        sfObj.insert(QStringLiteral("name"), sf.name);
        sfObj.insert(QStringLiteral("matchAll"), sf.matchAll);
        QJsonArray tagsArr;
        for (const QString& t : sf.requiredTags)
        {
            tagsArr.append(t);
        }
        sfObj.insert(QStringLiteral("requiredTags"), tagsArr);
        sfObj.insert(QStringLiteral("textContains"), sf.textContains);
        sfObj.insert(QStringLiteral("checklistFilter"), sf.checklistFilter);
        sfObj.insert(QStringLiteral("attachmentFilter"), sf.attachmentFilter);
        sfObj.insert(QStringLiteral("pinnedFilter"), sf.pinnedFilter);
        sfObj.insert(QStringLiteral("modifiedWithinDays"), sf.modifiedWithinDays);
        sfArr.append(sfObj);
    }
    obj.insert(QStringLiteral("smartFolders"), sfArr);

    QJsonObject sortObj;
    for (auto it = prefs.folderSortOverrides.begin(); it != prefs.folderSortOverrides.end(); ++it)
    {
        sortObj.insert(it.key(), it.value());
    }
    obj.insert(QStringLiteral("folderSortOverrides"), sortObj);

    return writePrivateAtomicFileLocal(path, QJsonDocument(obj).toJson(QJsonDocument::Indented));
}

bool isOneDriveMounted()
{
    QFile file(QStringLiteral("/proc/mounts"));
    if (!file.open(QIODevice::ReadOnly))
    {
        return false;
    }
    const QString oneDriveMount = QDir::homePath() + QStringLiteral("/OneDrive");
    return isMountPointActive(oneDriveMount, file.readAll());
}

} // namespace NotesStoreUtil

NotesStore::NotesStore(const QString& overrideRoot, QObject* parent) : QObject(parent)
{
    if (!overrideRoot.trimmed().isEmpty())
    {
        m_rootDir = QDir::cleanPath(overrideRoot.trimmed());
        m_usingGoogleDrive = false;
        m_usingOneDrive = false;
        m_accountId = QStringLiteral("local");
    }
    else
    {
        const QByteArray mounts = readProcMounts();
        const QString gdriveMount = QDir::homePath() + QStringLiteral("/Google Drive");
        const QString oneDriveMount = QDir::homePath() + QStringLiteral("/OneDrive");
        if (NotesStoreUtil::isMountPointActive(gdriveMount, mounts))
        {
            m_rootDir = gdriveMount + QStringLiteral("/Notes");
            m_usingGoogleDrive = true;
            m_usingOneDrive = false;
            m_accountId = QStringLiteral("cloud");
        }
        else if (NotesStoreUtil::isMountPointActive(oneDriveMount, mounts))
        {
            m_rootDir = oneDriveMount + QStringLiteral("/Notes");
            m_usingGoogleDrive = false;
            m_usingOneDrive = true;
            m_accountId = QStringLiteral("onedrive");
        }
        else
        {
            m_rootDir = QDir::homePath() + QStringLiteral("/.local/share/mavernix/notes");
            m_usingGoogleDrive = false;
            m_usingOneDrive = false;
            m_accountId = QStringLiteral("local");
        }
    }

    QDir().mkpath(m_rootDir);
    if (!m_usingGoogleDrive && !m_usingOneDrive && !QFileInfo(m_rootDir).isSymLink())
    {
        ::chmod(QFile::encodeName(m_rootDir).constData(), 0700);
    }
    reload();
}

QByteArray NotesStore::readProcMounts() const
{
    QFile file(QStringLiteral("/proc/mounts"));
    if (!file.open(QIODevice::ReadOnly))
    {
        return QByteArray();
    }
    return file.readAll();
}

QString NotesStore::absolutePathFor(const QString& relPath) const
{
    return m_rootDir + QLatin1Char('/') + relPath;
}

QString NotesStore::resolveSafePath(const QString& relPath, bool mustExist, bool allowDir) const
{
    if (relPath.isEmpty() || relPath.startsWith(QLatin1Char('/')) || relPath.contains(QLatin1Char('\\')))
    {
        return QString();
    }
    for (const QChar ch : relPath)
    {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7f)
        {
            return QString();
        }
    }
    const QStringList parts = relPath.split(QLatin1Char('/'));
    for (const QString& p : parts)
    {
        if (p.isEmpty() || p == QLatin1String(".") || p == QLatin1String(".."))
        {
            return QString();
        }
    }
    const QFileInfo rootInfo(m_rootDir);
    if (rootInfo.isSymLink())
    {
        return QString();
    }
    const QString rootCanon = rootInfo.canonicalFilePath();
    if (rootCanon.isEmpty())
    {
        return QString();
    }

    QString cur = rootCanon;
    for (int i = 0; i < parts.size(); ++i)
    {
        const bool isLast = (i == parts.size() - 1);
        cur += QLatin1Char('/') + parts[i];
        const QByteArray native = QFile::encodeName(cur);
        struct stat st{};
        if (::lstat(native.constData(), &st) == 0)
        {
            if (S_ISLNK(st.st_mode))
            {
                return QString();
            }
            if (!isLast)
            {
                if (!S_ISDIR(st.st_mode))
                {
                    return QString();
                }
            }
            else
            {
                if (allowDir)
                {
                    if (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))
                    {
                        return QString();
                    }
                }
                else if (!S_ISREG(st.st_mode))
                {
                    return QString();
                }
            }
        }
        else if (errno == ENOENT)
        {
            if (!isLast || mustExist)
            {
                return QString();
            }
        }
        else
        {
            return QString();
        }
    }

    const QString parentCanon = QFileInfo(QFileInfo(cur).absolutePath()).canonicalFilePath();
    if (parentCanon.isEmpty() || (parentCanon != rootCanon && !parentCanon.startsWith(rootCanon + QLatin1Char('/'))))
    {
        return QString();
    }
    if (mustExist)
    {
        const QString fullCanon = QFileInfo(cur).canonicalFilePath();
        if (fullCanon.isEmpty() || !fullCanon.startsWith(rootCanon + QLatin1Char('/')))
        {
            return QString();
        }
        return fullCanon;
    }
    return parentCanon + QLatin1Char('/') + parts.last();
}

QString NotesStore::ensurePrivateDirPath(const QString& relDir) const
{
    const QFileInfo rootInfo(m_rootDir);
    if (rootInfo.isSymLink())
    {
        return QString();
    }
    const QString rootCanon = rootInfo.canonicalFilePath();
    if (rootCanon.isEmpty())
    {
        return QString();
    }
    if (relDir.isEmpty())
    {
        return rootCanon;
    }
    if (relDir.startsWith(QLatin1Char('/')) || relDir.contains(QLatin1Char('\\')))
    {
        return QString();
    }
    const QStringList parts = relDir.split(QLatin1Char('/'));
    QString cur = rootCanon;
    for (const QString& p : parts)
    {
        if (p.isEmpty() || p == QLatin1String(".") || p == QLatin1String(".."))
        {
            return QString();
        }
        cur += QLatin1Char('/') + p;
        const QByteArray native = QFile::encodeName(cur);
        struct stat st{};
        if (::lstat(native.constData(), &st) == 0)
        {
            if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode))
            {
                return QString();
            }
        }
        else if (errno == ENOENT)
        {
            if (::mkdir(native.constData(), 0700) != 0)
            {
                return QString();
            }
            if (!m_usingGoogleDrive && !m_usingOneDrive)
            {
                ::chmod(native.constData(), 0700);
            }
        }
        else
        {
            return QString();
        }
    }
    const QString canon = QFileInfo(cur).canonicalFilePath();
    if (canon.isEmpty() || !canon.startsWith(rootCanon + QLatin1Char('/')))
    {
        return QString();
    }
    return canon;
}

QString NotesStore::uniqueFileName(const QString& targetDir, const QString& baseName) const
{
    QString stem = baseName;
    QString ext = QStringLiteral(".md");
    if (baseName.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive))
    {
        stem = baseName.left(baseName.size() - 10);
        ext = baseName.right(10);
    }
    else if (baseName.endsWith(QLatin1String(".md"), Qt::CaseInsensitive))
    {
        stem = baseName.left(baseName.size() - 3);
        ext = baseName.right(3);
    }

    QString candidate = stem + ext;
    int n = 2;
    while (QFileInfo::exists(targetDir + QLatin1Char('/') + candidate))
    {
        candidate = QStringLiteral("%1-%2%3").arg(stem).arg(n).arg(ext);
        n += 1;
    }
    return candidate;
}

bool NotesStore::writeFileAtomically(const QString& path, const QByteArray& bytes) const
{
    return writePrivateAtomicFileLocal(path, bytes);
}

bool NotesStore::moveFileSafe(const QString& srcPath, const QString& dstPath) const
{
    if (QFile::rename(srcPath, dstPath))
    {
        return true;
    }
    if (copyFileSafe(srcPath, dstPath))
    {
        if (QFile::remove(srcPath))
        {
            return true;
        }
        QFile::remove(dstPath);
    }
    return false;
}

bool NotesStore::copyFileSafe(const QString& srcPath, const QString& dstPath) const
{
    QByteArray bytes;
    if (!readPrivateFileBoundedLocal(srcPath, kMaxNoteBytes, bytes))
    {
        return false;
    }
    return writeFileAtomically(dstPath, bytes);
}

void NotesStore::loadMetadata()
{
    m_pinnedPaths.clear();
    m_createdAt.clear();
    m_trashedAt.clear();
    m_trashedFrom.clear();

    QFile meta(m_rootDir + QLatin1Char('/') + QLatin1String(kMetaFileName));
    if (!meta.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(meta.readAll());
    if (!doc.isObject())
    {
        return;
    }
    const QJsonObject obj = doc.object();

    const QJsonArray arr = obj.value(QStringLiteral("pinned")).toArray();
    for (const QJsonValue& val : arr)
    {
        const QString p = val.toString();
        if (!p.isEmpty())
        {
            m_pinnedPaths.insert(p);
        }
    }

    const QJsonObject createdObj = obj.value(QStringLiteral("createdAt")).toObject();
    for (auto it = createdObj.begin(); it != createdObj.end(); ++it)
    {
        const qint64 epoch = static_cast<qint64>(it.value().toDouble(0));
        if (!it.key().isEmpty() && epoch > 0)
        {
            m_createdAt.insert(it.key(), epoch);
        }
    }

    const QJsonObject trashedObj = obj.value(QStringLiteral("trashedAt")).toObject();
    for (auto it = trashedObj.begin(); it != trashedObj.end(); ++it)
    {
        const qint64 epoch = static_cast<qint64>(it.value().toDouble(0));
        if (!it.key().isEmpty() && epoch > 0)
        {
            m_trashedAt.insert(it.key(), epoch);
        }
    }

    const QJsonObject trashedFromObj = obj.value(QStringLiteral("trashedFrom")).toObject();
    for (auto it = trashedFromObj.begin(); it != trashedFromObj.end(); ++it)
    {
        const QString orig = it.value().toString();
        if (!it.key().isEmpty() && !orig.isEmpty())
        {
            m_trashedFrom.insert(it.key(), orig);
        }
    }
}

bool NotesStore::saveMetadata() const
{
    QStringList sorted = m_pinnedPaths.values();
    sorted.sort();
    QJsonArray arr;
    for (const QString& p : sorted)
    {
        arr.append(p);
    }

    QJsonObject createdObj;
    for (auto it = m_createdAt.begin(); it != m_createdAt.end(); ++it)
    {
        if (it.value() > 0)
        {
            createdObj.insert(it.key(), static_cast<double>(it.value()));
        }
    }

    QJsonObject trashedObj;
    for (auto it = m_trashedAt.begin(); it != m_trashedAt.end(); ++it)
    {
        if (it.value() > 0)
        {
            trashedObj.insert(it.key(), static_cast<double>(it.value()));
        }
    }

    QJsonObject trashedFromObj;
    for (auto it = m_trashedFrom.begin(); it != m_trashedFrom.end(); ++it)
    {
        if (!it.value().isEmpty())
        {
            trashedFromObj.insert(it.key(), it.value());
        }
    }

    QJsonObject obj;
    obj.insert(QStringLiteral("pinned"), arr);
    obj.insert(QStringLiteral("createdAt"), createdObj);
    obj.insert(QStringLiteral("trashedAt"), trashedObj);
    obj.insert(QStringLiteral("trashedFrom"), trashedFromObj);
    return writeFileAtomically(m_rootDir + QLatin1Char('/') + QLatin1String(kMetaFileName),
                               QJsonDocument(obj).toJson(QJsonDocument::Indented));
}

void NotesStore::loadOcrIndex()
{
    m_ocrIndex.clear();
    QFile f(m_rootDir + QLatin1Char('/') + QLatin1String(kOcrFileName));
    if (!f.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
    {
        return;
    }
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
    {
        const QString val = it.value().toString();
        if (!it.key().isEmpty() && !val.isEmpty())
        {
            m_ocrIndex.insert(it.key(), val);
        }
    }
}

bool NotesStore::saveOcrIndex() const
{
    QJsonObject obj;
    for (auto it = m_ocrIndex.begin(); it != m_ocrIndex.end(); ++it)
    {
        if (!it.value().isEmpty())
        {
            obj.insert(it.key(), it.value());
        }
    }
    return writeFileAtomically(m_rootDir + QLatin1Char('/') + QLatin1String(kOcrFileName),
                               QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

void NotesStore::setOcrText(const QString& attRelPath, const QString& text)
{
    if (attRelPath.isEmpty())
    {
        return;
    }
    const QString clipped = text.trimmed().left(NotesAttachments::kMaxOcrChars);
    if (clipped.isEmpty())
    {
        m_ocrIndex.remove(attRelPath);
    }
    else
    {
        m_ocrIndex.insert(attRelPath, clipped);
    }
    saveOcrIndex();
    for (auto& entry : m_notes)
    {
        if (entry.locked)
        {
            continue;
        }
        const QStringList refs = NotesAttachments::extractAttachmentRelPaths(entry.content);
        if (refs.contains(attRelPath))
        {
            QStringList chunks;
            for (const QString& r : refs)
            {
                const QString t = m_ocrIndex.value(r);
                if (!t.isEmpty())
                {
                    chunks.append(t);
                }
            }
            entry.attachmentOcrText = chunks.join(QLatin1Char('\n'));
        }
    }
}

QString NotesStore::ocrTextFor(const QString& attRelPath) const
{
    return m_ocrIndex.value(attRelPath);
}

void NotesStore::scanFolder(const QString& dirPath, const QString& folderName, bool trashed,
                            QList<NotesStoreUtil::NoteEntry>& out) const
{
    QDir dir(dirPath);
    if (!dir.exists())
    {
        return;
    }
    const QString rootCanon = QFileInfo(m_rootDir).canonicalFilePath();
    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.md"), QStringLiteral("*.md.locked")}, QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo& info : files)
    {
        if (info.isSymLink() || info.size() > kMaxNoteBytes)
        {
            continue;
        }
        const QString fileCanon = info.canonicalFilePath();
        if (rootCanon.isEmpty() || fileCanon.isEmpty() || !fileCanon.startsWith(rootCanon + QLatin1Char('/')))
        {
            continue;
        }
        QFile file(fileCanon);
        if (!file.open(QIODevice::ReadOnly))
        {
            continue;
        }
        const QByteArray rawBytes = file.readAll();
        const bool isLocked = info.fileName().endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive);

        NotesStoreUtil::NoteEntry entry;
        if (trashed)
        {
            entry.relPath = QLatin1String(kTrashDirName) + QLatin1Char('/') + info.fileName();
        }
        else if (folderName.isEmpty())
        {
            entry.relPath = info.fileName();
        }
        else
        {
            entry.relPath = folderName + QLatin1Char('/') + info.fileName();
        }
        entry.folder = folderName;
        entry.modifiedEpoch = info.lastModified().toSecsSinceEpoch();
        entry.pinned = !trashed && m_pinnedPaths.contains(entry.relPath);
        entry.trashed = trashed;
        const qint64 birthEpoch = info.birthTime().isValid() ? info.birthTime().toSecsSinceEpoch() : entry.modifiedEpoch;
        entry.createdEpoch = m_createdAt.value(entry.relPath, birthEpoch > 0 ? birthEpoch : entry.modifiedEpoch);
        if (trashed)
        {
            entry.trashedEpoch = m_trashedAt.value(entry.relPath, entry.modifiedEpoch);
            entry.originalFolder = m_trashedFrom.value(entry.relPath);
        }

        if (isLocked)
        {
            const QString hint = NotesCrypto::peekTitleHint(rawBytes);
            entry.title = hint.isEmpty() ? QStringLiteral("Locked Note") : hint;
            entry.snippet = QStringLiteral("This note is locked");
            entry.locked = true;
        }
        else
        {
            const QString content = QString::fromUtf8(rawBytes);
            const auto titleAndSnippet = NotesStoreUtil::extractTitleAndSnippet(content);
            entry.title = titleAndSnippet.first;
            entry.snippet = titleAndSnippet.second;
            entry.content = content;
            entry.tags = NotesStoreUtil::extractTags(content);
            entry.firstImageRelPath = NotesStoreUtil::extractFirstImageRelPath(content);
            entry.hasChecklist = NotesStoreUtil::contentHasChecklist(content);
            entry.hasAttachments = NotesStoreUtil::contentHasAttachments(content);
            entry.locked = false;

            const QStringList refs = NotesAttachments::extractAttachmentRelPaths(content);
            if (!refs.isEmpty())
            {
                QStringList chunks;
                for (const QString& r : refs)
                {
                    const QString t = m_ocrIndex.value(r);
                    if (!t.isEmpty())
                    {
                        chunks.append(t);
                    }
                }
                entry.attachmentOcrText = chunks.join(QLatin1Char('\n'));
            }
        }
        out.append(entry);
    }
}

void NotesStore::scanSubtree(const QString& dirPath, const QString& relFolder, int depth, const QString& rootCanon,
                             QList<NotesStoreUtil::NoteEntry>& out, QStringList& customFolders) const
{
    if (depth >= kMaxFolderDepth)
    {
        return;
    }
    QDir dir(dirPath);
    const QFileInfoList subdirs =
        dir.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo& info : subdirs)
    {
        if (info.isSymLink())
        {
            continue;
        }
        const QString subCanon = info.canonicalFilePath();
        if (rootCanon.isEmpty() || subCanon.isEmpty() || !subCanon.startsWith(rootCanon + QLatin1Char('/')))
        {
            continue;
        }
        const QString dirName = info.fileName();
        if (depth == 0 && dirName == QLatin1String(kTrashDirName))
        {
            scanFolder(subCanon, QString(), true, out);
            continue;
        }
        if (dirName.startsWith(QLatin1Char('.')))
        {
            continue;
        }
        const QString nextRel = relFolder.isEmpty() ? dirName : (relFolder + QLatin1Char('/') + dirName);
        if (NotesStoreUtil::sanitizeFolderPath(nextRel).isEmpty())
        {
            continue;
        }
        customFolders.append(nextRel);
        scanFolder(subCanon, nextRel, false, out);
        scanSubtree(subCanon, nextRel, depth + 1, rootCanon, out, customFolders);
    }
}

int NotesStore::purgeExpiredTrashInternal(int retentionDays, qint64 nowEpoch,
                                          QList<NotesStoreUtil::NoteEntry>& scanned)
{
    if (retentionDays <= 0)
    {
        return 0;
    }
    const qint64 now = nowEpoch > 0 ? nowEpoch : QDateTime::currentSecsSinceEpoch();
    const qint64 cutoff = now - static_cast<qint64>(retentionDays) * kSecondsPerDay;

    int purged = 0;
    bool metaChanged = false;
    QList<NotesStoreUtil::NoteEntry> kept;
    kept.reserve(scanned.size());

    for (const NotesStoreUtil::NoteEntry& entry : scanned)
    {
        if (!entry.trashed)
        {
            kept.append(entry);
            continue;
        }
        const qint64 refEpoch = entry.trashedEpoch > 0 ? entry.trashedEpoch : entry.modifiedEpoch;
        if (refEpoch > 0 && refEpoch < cutoff)
        {
            const QString absPath = absolutePathFor(entry.relPath);
            if (!QFileInfo::exists(absPath) || QFile::remove(absPath))
            {
                if (m_trashedAt.remove(entry.relPath) > 0)
                {
                    metaChanged = true;
                }
                if (m_trashedFrom.remove(entry.relPath) > 0)
                {
                    metaChanged = true;
                }
                if (m_createdAt.remove(entry.relPath) > 0)
                {
                    metaChanged = true;
                }
                purged += 1;
                continue;
            }
        }
        kept.append(entry);
    }

    if (metaChanged)
    {
        saveMetadata();
    }
    scanned = kept;
    return purged;
}

void NotesStore::reload()
{
    loadMetadata();
    loadOcrIndex();
    QList<NotesStoreUtil::NoteEntry> scanned;
    QStringList customFolders;

    const QString rootCanon = QFileInfo(m_rootDir).canonicalFilePath();
    scanFolder(m_rootDir, QString(), false, scanned);
    if (!rootCanon.isEmpty())
    {
        scanSubtree(m_rootDir, QString(), 0, rootCanon, scanned, customFolders);
    }

    purgeExpiredTrashInternal(30, 0, scanned);

    customFolders.sort(Qt::CaseInsensitive);
    m_folders = customFolders;
    m_notes = scanned;
    emit notesChanged();
}

QString NotesStore::initialContentForStyle(const QString& startStyle)
{
    if (startStyle == QLatin1String("heading"))
    {
        return QStringLiteral("## New Note\n\n");
    }
    if (startStyle == QLatin1String("subheading"))
    {
        return QStringLiteral("### New Note\n\n");
    }
    if (startStyle == QLatin1String("body"))
    {
        return QString();
    }
    return QStringLiteral("# New Note\n\n");
}

QString NotesStore::createNote(const QString& folder, const QString& initialContent)
{
    QString safeFolder;
    if (!folder.isEmpty() && folder != QLatin1String("__ALL__") && folder != QLatin1String("__TRASH__"))
    {
        safeFolder = NotesStoreUtil::sanitizeFolderPath(folder);
        if (safeFolder.isEmpty())
        {
            return QString();
        }
    }

    const QString targetDir = ensurePrivateDirPath(safeFolder);
    if (targetDir.isEmpty())
    {
        return QString();
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString fileName = uniqueFileName(targetDir, stamp + QStringLiteral("-note.md"));
    const QString relPath = safeFolder.isEmpty() ? fileName : (safeFolder + QLatin1Char('/') + fileName);
    const QString absPath = resolveSafePath(relPath, false, false);
    if (absPath.isEmpty())
    {
        return QString();
    }
    const QString body = initialContent.isNull() ? QStringLiteral("# New Note\n\n")
                                                 : (initialContent.isEmpty() ? QString() : initialContent);
    const QString writeBody = body;

    if (!writeFileAtomically(absPath, writeBody.toUtf8()))
    {
        return QString();
    }

    m_createdAt.insert(relPath, QDateTime::currentSecsSinceEpoch());
    saveMetadata();
    reload();
    return relPath;
}

bool NotesStore::saveNote(const QString& relPath, const QString& content)
{
    if (!isSafeRelativePath(relPath) || relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive))
    {
        return false;
    }
    const QString absPath = resolveSafePath(relPath, false, false);
    if (absPath.isEmpty())
    {
        return false;
    }
    if (!writeFileAtomically(absPath, content.toUtf8()))
    {
        return false;
    }

    const QFileInfo info(absPath);
    const auto titleAndSnippet = NotesStoreUtil::extractTitleAndSnippet(content);
    for (NotesStoreUtil::NoteEntry& entry : m_notes)
    {
        if (entry.relPath == relPath)
        {
            entry.content = content;
            entry.title = titleAndSnippet.first;
            entry.snippet = titleAndSnippet.second;
            entry.modifiedEpoch = info.exists() ? info.lastModified().toSecsSinceEpoch()
                                                : QDateTime::currentSecsSinceEpoch();
            entry.tags = NotesStoreUtil::extractTags(content);
            entry.firstImageRelPath = NotesStoreUtil::extractFirstImageRelPath(content);
            entry.hasChecklist = NotesStoreUtil::contentHasChecklist(content);
            entry.hasAttachments = NotesStoreUtil::contentHasAttachments(content);
            break;
        }
    }
    emit notesChanged();
    return true;
}

bool NotesStore::setPinned(const QString& relPath, bool pinned)
{
    if (!isSafeRelativePath(relPath) || relPath.startsWith(QLatin1String(".Trash/")))
    {
        return false;
    }
    if (pinned)
    {
        m_pinnedPaths.insert(relPath);
    }
    else
    {
        m_pinnedPaths.remove(relPath);
    }
    const bool ok = saveMetadata();
    for (NotesStoreUtil::NoteEntry& entry : m_notes)
    {
        if (entry.relPath == relPath)
        {
            entry.pinned = pinned;
            break;
        }
    }
    emit notesChanged();
    return ok;
}

bool NotesStore::setTimestamps(const QString& relPath, qint64 createdEpoch, qint64 modifiedEpoch)
{
    if (!isSafeRelativePath(relPath))
    {
        return false;
    }
    const QString absPath = resolveSafePath(relPath, true, false);
    if (absPath.isEmpty())
    {
        return false;
    }

    bool ok = true;
    if (createdEpoch > 0)
    {
        m_createdAt.insert(relPath, createdEpoch);
        ok = saveMetadata() && ok;
    }
    if (modifiedEpoch > 0)
    {
        struct timespec times[2];
        times[0].tv_sec = static_cast<time_t>(modifiedEpoch);
        times[0].tv_nsec = 0;
        times[1].tv_sec = static_cast<time_t>(modifiedEpoch);
        times[1].tv_nsec = 0;
        if (::utimensat(AT_FDCWD, QFile::encodeName(absPath).constData(), times, AT_SYMLINK_NOFOLLOW) != 0)
        {
            ok = false;
        }
    }

    for (NotesStoreUtil::NoteEntry& entry : m_notes)
    {
        if (entry.relPath == relPath)
        {
            if (createdEpoch > 0)
            {
                entry.createdEpoch = createdEpoch;
            }
            if (modifiedEpoch > 0)
            {
                entry.modifiedEpoch = modifiedEpoch;
            }
            break;
        }
    }
    emit notesChanged();
    return ok;
}

bool NotesStore::createFolder(const QString& name)
{
    const QString safe = NotesStoreUtil::sanitizeFolderName(name);
    if (safe.isEmpty())
    {
        return false;
    }
    if (ensurePrivateDirPath(safe).isEmpty())
    {
        return false;
    }
    reload();
    return true;
}

bool NotesStore::createFolderPath(const QString& folderPath)
{
    const QString safe = NotesStoreUtil::sanitizeFolderPath(folderPath);
    if (safe.isEmpty())
    {
        return false;
    }
    if (ensurePrivateDirPath(safe).isEmpty())
    {
        return false;
    }
    reload();
    return true;
}

bool NotesStore::renameFolder(const QString& oldPath, const QString& newPath)
{
    const QString safeOld = NotesStoreUtil::sanitizeFolderPath(oldPath);
    const QString safeNew = NotesStoreUtil::sanitizeFolderPath(newPath);
    if (safeOld.isEmpty() || safeNew.isEmpty())
    {
        return false;
    }
    if (safeOld == safeNew)
    {
        return true;
    }
    // Reject moving a folder into one of its own descendants.
    if (safeNew.startsWith(safeOld + QLatin1Char('/')))
    {
        return false;
    }

    const QString srcAbs = resolveSafePath(safeOld, true, true);
    const QString dstAbs = resolveSafePath(safeNew, false, true);
    if (srcAbs.isEmpty() || !QFileInfo(srcAbs).isDir())
    {
        return false;
    }
    const int newSlash = safeNew.lastIndexOf(QLatin1Char('/'));
    const QString dstParentRel = (newSlash >= 0) ? safeNew.left(newSlash) : QString();
    const QString dstParentAbs = ensurePrivateDirPath(dstParentRel);
    if (dstParentAbs.isEmpty())
    {
        return false;
    }
    const QString dstFinal = resolveSafePath(safeNew, false, true);
    if (dstFinal.isEmpty() || QFileInfo::exists(dstFinal) || (!dstAbs.isEmpty() && QFileInfo::exists(dstAbs)))
    {
        return false;
    }

    if (!QDir().rename(srcAbs, dstFinal))
    {
        return false;
    }

    const QString oldPrefix = safeOld + QLatin1Char('/');
    const QString newPrefix = safeNew + QLatin1Char('/');

    QSet<QString> newPinned;
    for (const QString& p : m_pinnedPaths)
    {
        if (p.startsWith(oldPrefix))
        {
            newPinned.insert(newPrefix + p.mid(oldPrefix.size()));
        }
        else
        {
            newPinned.insert(p);
        }
    }
    m_pinnedPaths = newPinned;

    QHash<QString, qint64> newCreated;
    for (auto it = m_createdAt.begin(); it != m_createdAt.end(); ++it)
    {
        if (it.key().startsWith(oldPrefix))
        {
            newCreated.insert(newPrefix + it.key().mid(oldPrefix.size()), it.value());
        }
        else
        {
            newCreated.insert(it.key(), it.value());
        }
    }
    m_createdAt = newCreated;

    saveMetadata();
    reload();
    return true;
}

bool NotesStore::deleteFolder(const QString& folderPath)
{
    const QString safe = NotesStoreUtil::sanitizeFolderPath(folderPath);
    if (safe.isEmpty())
    {
        return false;
    }
    const QString dirAbs = resolveSafePath(safe, true, true);
    if (dirAbs.isEmpty() || !QFileInfo(dirAbs).isDir())
    {
        return false;
    }

    const QString prefix = safe + QLatin1Char('/');
    QList<NotesStoreUtil::NoteEntry> toTrash;
    for (const auto& note : m_notes)
    {
        if (!note.trashed && (note.folder == safe || note.folder.startsWith(prefix)))
        {
            toTrash.append(note);
        }
    }

    const QString trashDir = ensurePrivateDirPath(QLatin1String(kTrashDirName));
    if (trashDir.isEmpty())
    {
        return false;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    for (const auto& note : toTrash)
    {
        const QString srcAbs = resolveSafePath(note.relPath, true, false);
        if (srcAbs.isEmpty())
        {
            continue;
        }
        const QFileInfo srcInfo(srcAbs);
        const QString dstName = uniqueFileName(trashDir, srcInfo.fileName());
        const QString trashRel = QLatin1String(kTrashDirName) + QLatin1Char('/') + dstName;
        const QString dstAbs = resolveSafePath(trashRel, false, false);
        if (dstAbs.isEmpty() || !moveFileSafe(srcAbs, dstAbs))
        {
            return false;
        }
        m_pinnedPaths.remove(note.relPath);
        m_trashedAt.insert(trashRel, now);
        m_trashedFrom.insert(trashRel, note.folder);
        if (m_createdAt.contains(note.relPath))
        {
            m_createdAt.insert(trashRel, m_createdAt.take(note.relPath));
        }
    }

    removeEmptyDirTree(dirAbs);
    saveMetadata();
    reload();
    return true;
}

QString NotesStore::duplicateNote(const QString& relPath)
{
    if (!isSafeRelativePath(relPath) || relPath.startsWith(QLatin1String(".Trash/")))
    {
        return QString();
    }
    const QString srcAbs = resolveSafePath(relPath, true, false);
    if (srcAbs.isEmpty())
    {
        return QString();
    }
    const QFileInfo srcInfo(srcAbs);

    const QString targetDir = srcInfo.absolutePath();
    QString baseName = srcInfo.fileName();
    if (baseName.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive))
    {
        baseName = baseName.left(baseName.size() - 10) + QStringLiteral("-copy.md.locked");
    }
    else if (baseName.endsWith(QLatin1String(".md"), Qt::CaseInsensitive))
    {
        baseName = baseName.left(baseName.size() - 3) + QStringLiteral("-copy.md");
    }
    const QString dstName = uniqueFileName(targetDir, baseName);
    const int slash = relPath.lastIndexOf(QLatin1Char('/'));
    const QString newRel = (slash >= 0) ? (relPath.left(slash + 1) + dstName) : dstName;
    const QString dstAbs = resolveSafePath(newRel, false, false);
    if (dstAbs.isEmpty() || !copyFileSafe(srcAbs, dstAbs))
    {
        return QString();
    }

    m_createdAt.insert(newRel, QDateTime::currentSecsSinceEpoch());
    saveMetadata();
    reload();
    return newRel;
}

QString NotesStore::moveNoteToFolder(const QString& relPath, const QString& targetFolder)
{
    if (!isSafeRelativePath(relPath) || relPath.startsWith(QLatin1String(".Trash/")))
    {
        return QString();
    }
    QString safeFolder;
    if (!targetFolder.isEmpty())
    {
        safeFolder = NotesStoreUtil::sanitizeFolderPath(targetFolder);
        if (safeFolder.isEmpty())
        {
            return QString();
        }
    }

    const QString srcAbs = resolveSafePath(relPath, true, false);
    if (srcAbs.isEmpty())
    {
        return QString();
    }
    const QFileInfo srcInfo(srcAbs);

    const QString dstDir = ensurePrivateDirPath(safeFolder);
    if (dstDir.isEmpty())
    {
        return QString();
    }
    const QString dstName = uniqueFileName(dstDir, srcInfo.fileName());
    const QString newRel = safeFolder.isEmpty() ? dstName : (safeFolder + QLatin1Char('/') + dstName);
    const QString dstAbs = resolveSafePath(newRel, false, false);
    if (dstAbs.isEmpty())
    {
        return QString();
    }
    if (QDir::cleanPath(srcAbs) == QDir::cleanPath(dstAbs))
    {
        return relPath;
    }

    if (!moveFileSafe(srcAbs, dstAbs))
    {
        return QString();
    }

    bool metaChanged = false;
    if (m_pinnedPaths.remove(relPath))
    {
        m_pinnedPaths.insert(newRel);
        metaChanged = true;
    }
    if (m_createdAt.contains(relPath))
    {
        m_createdAt.insert(newRel, m_createdAt.take(relPath));
        metaChanged = true;
    }
    if (metaChanged)
    {
        saveMetadata();
    }
    reload();
    return newRel;
}

bool NotesStore::moveToTrash(const QString& relPath)
{
    if (!isSafeRelativePath(relPath) || relPath.startsWith(QLatin1String(".Trash/")))
    {
        return false;
    }
    const QString srcAbs = resolveSafePath(relPath, true, false);
    if (srcAbs.isEmpty())
    {
        return false;
    }
    const QFileInfo srcInfo(srcAbs);

    const int slash = relPath.lastIndexOf(QLatin1Char('/'));
    const QString origFolder = (slash >= 0) ? relPath.left(slash) : QString();

    const QString trashDir = ensurePrivateDirPath(QLatin1String(kTrashDirName));
    if (trashDir.isEmpty())
    {
        return false;
    }
    const QString dstName = uniqueFileName(trashDir, srcInfo.fileName());
    const QString trashRel = QLatin1String(kTrashDirName) + QLatin1Char('/') + dstName;
    const QString dstAbs = resolveSafePath(trashRel, false, false);
    if (dstAbs.isEmpty() || !moveFileSafe(srcAbs, dstAbs))
    {
        return false;
    }

    m_pinnedPaths.remove(relPath);
    m_trashedAt.insert(trashRel, QDateTime::currentSecsSinceEpoch());
    if (!origFolder.isEmpty())
    {
        m_trashedFrom.insert(trashRel, origFolder);
    }
    if (m_createdAt.contains(relPath))
    {
        m_createdAt.insert(trashRel, m_createdAt.take(relPath));
    }
    saveMetadata();
    reload();
    return true;
}

QString NotesStore::restoreFromTrash(const QString& relPath)
{
    if (!isSafeRelativePath(relPath) || !relPath.startsWith(QLatin1String(".Trash/")))
    {
        return QString();
    }
    const QString srcAbs = resolveSafePath(relPath, true, false);
    if (srcAbs.isEmpty())
    {
        return QString();
    }
    const QFileInfo srcInfo(srcAbs);

    const QString rawOrig = m_trashedFrom.value(relPath);
    const QString safeOrig = rawOrig.isEmpty() ? QString() : NotesStoreUtil::sanitizeFolderPath(rawOrig);
    const QString targetDir = ensurePrivateDirPath(safeOrig);
    if (targetDir.isEmpty())
    {
        return QString();
    }

    const QString dstName = uniqueFileName(targetDir, srcInfo.fileName());
    const QString newRel = safeOrig.isEmpty() ? dstName : (safeOrig + QLatin1Char('/') + dstName);
    const QString dstAbs = resolveSafePath(newRel, false, false);
    if (dstAbs.isEmpty() || !moveFileSafe(srcAbs, dstAbs))
    {
        return QString();
    }

    m_trashedAt.remove(relPath);
    m_trashedFrom.remove(relPath);
    if (m_createdAt.contains(relPath))
    {
        m_createdAt.insert(newRel, m_createdAt.take(relPath));
    }
    saveMetadata();
    reload();
    return newRel;
}

bool NotesStore::deletePermanently(const QString& relPath)
{
    if (!isSafeRelativePath(relPath) || !relPath.startsWith(QLatin1String(".Trash/")))
    {
        return false;
    }
    const QString absPath = resolveSafePath(relPath, true, false);
    if (absPath.isEmpty())
    {
        return false;
    }
    const bool ok = QFile::remove(absPath);
    if (ok)
    {
        m_trashedAt.remove(relPath);
        m_trashedFrom.remove(relPath);
        m_createdAt.remove(relPath);
        saveMetadata();
        reload();
    }
    return ok;
}

int NotesStore::purgeExpiredTrash(int retentionDays, qint64 nowEpoch)
{
    loadMetadata();
    QList<NotesStoreUtil::NoteEntry> trashed;
    const QString trashDir = m_rootDir + QLatin1Char('/') + QLatin1String(kTrashDirName);
    if (QFileInfo(trashDir).isDir())
    {
        scanFolder(trashDir, QString(), true, trashed);
    }
    const int purged = purgeExpiredTrashInternal(retentionDays, nowEpoch, trashed);
    reload();
    return purged;
}

int NotesStore::emptyTrash()
{
    int deleted = 0;
    QList<QString> trashPaths;
    for (const auto& note : m_notes)
    {
        if (note.trashed)
        {
            trashPaths.append(note.relPath);
        }
    }
    for (const QString& rel : trashPaths)
    {
        const QString absPath = resolveSafePath(rel, true, false);
        if (!absPath.isEmpty() && QFile::remove(absPath))
        {
            m_trashedAt.remove(rel);
            m_trashedFrom.remove(rel);
            m_createdAt.remove(rel);
            deleted += 1;
        }
    }
    if (deleted > 0)
    {
        saveMetadata();
        reload();
    }
    return deleted;
}

QString NotesStore::lockNote(const QString& relPath, const QString& password, bool lightKdfForTest)
{
    if (!isSafeRelativePath(relPath) || relPath.startsWith(QLatin1String(".Trash/")) ||
        !relPath.endsWith(QLatin1String(".md"), Qt::CaseInsensitive) || password.isEmpty())
    {
        return QString();
    }
    const QString srcAbs = resolveSafePath(relPath, true, false);
    if (srcAbs.isEmpty())
    {
        return QString();
    }
    QByteArray rawPlain;
    if (!readPrivateFileBoundedLocal(srcAbs, kMaxNoteBytes, rawPlain))
    {
        return QString();
    }
    const QString plaintext = QString::fromUtf8(rawPlain);

    const QString titleHint = NotesStoreUtil::extractTitleAndSnippet(plaintext).first;
    const auto env = NotesCrypto::encryptNote(plaintext, titleHint, password, lightKdfForTest);
    if (!env.ok || env.jsonBytes.isEmpty())
    {
        return QString();
    }

    const QString newRel = relPath + QStringLiteral(".locked");
    const QString dstAbs = resolveSafePath(newRel, false, false);
    if (dstAbs.isEmpty() || !writeFileAtomically(dstAbs, env.jsonBytes))
    {
        return QString();
    }
    // Verify encrypted file exists and is non-empty before removing plaintext.
    const QFileInfo verify(dstAbs);
    if (!verify.exists() || verify.size() <= 0)
    {
        return QString();
    }
    QFile::remove(srcAbs);

    // Purge any plaintext OCR index entries for attachments referenced by this now-locked note.
    bool ocrChanged = false;
    for (const QString& attRel : NotesAttachments::extractAttachmentRelPaths(plaintext))
    {
        if (m_ocrIndex.remove(attRel) > 0)
        {
            ocrChanged = true;
        }
    }
    if (ocrChanged)
    {
        saveOcrIndex();
    }

    if (m_pinnedPaths.remove(relPath))
    {
        m_pinnedPaths.insert(newRel);
    }
    if (m_createdAt.contains(relPath))
    {
        m_createdAt.insert(newRel, m_createdAt.take(relPath));
    }
    saveMetadata();
    reload();
    return newRel;
}

bool NotesStore::readLockedNoteBytes(const QString& relPath, QByteArray* rawOut) const
{
    if (!rawOut || !isSafeRelativePath(relPath) ||
        !relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive))
    {
        return false;
    }
    const QString absPath = resolveSafePath(relPath, true, false);
    if (absPath.isEmpty())
    {
        return false;
    }
    return readPrivateFileBoundedLocal(absPath, kMaxNoteBytes, *rawOut);
}

bool NotesStore::unlockNoteContent(const QString& relPath, const QString& password, QString* plaintextOut) const
{
    if (password.isEmpty())
    {
        return false;
    }
    QByteArray raw;
    if (!readLockedNoteBytes(relPath, &raw))
    {
        return false;
    }
    const auto dec = NotesCrypto::decryptNote(raw, password);
    if (!dec.ok)
    {
        return false;
    }
    if (plaintextOut)
    {
        *plaintextOut = dec.plaintext;
    }
    return true;
}

bool NotesStore::saveLockedNote(const QString& relPath, const QString& plaintext, const QString& password,
                                bool lightKdfForTest)
{
    if (!isSafeRelativePath(relPath) || !relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive) ||
        password.isEmpty())
    {
        return false;
    }
    const QString absPath = resolveSafePath(relPath, false, false);
    if (absPath.isEmpty())
    {
        return false;
    }
    const QString titleHint = NotesStoreUtil::extractTitleAndSnippet(plaintext).first;
    const auto env = NotesCrypto::encryptNote(plaintext, titleHint, password, lightKdfForTest);
    if (!env.ok || env.jsonBytes.isEmpty())
    {
        return false;
    }
    if (!writeFileAtomically(absPath, env.jsonBytes))
    {
        return false;
    }
    for (auto& entry : m_notes)
    {
        if (entry.relPath == relPath)
        {
            entry.title = titleHint;
            entry.modifiedEpoch = QDateTime::currentSecsSinceEpoch();
            break;
        }
    }
    emit notesChanged();
    return true;
}

QString NotesStore::removeLock(const QString& relPath, const QString& password)
{
    if (!isSafeRelativePath(relPath) || !relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive) ||
        password.isEmpty())
    {
        return QString();
    }
    const QString srcAbs = resolveSafePath(relPath, true, false);
    if (srcAbs.isEmpty())
    {
        return QString();
    }
    QString plaintext;
    if (!unlockNoteContent(relPath, password, &plaintext))
    {
        return QString();
    }

    const QString newRel = relPath.left(relPath.size() - 7); // strip ".locked"
    const QString dstAbs = resolveSafePath(newRel, false, false);
    const QByteArray ptBytes = plaintext.toUtf8();
    if (dstAbs.isEmpty() || !writeFileAtomically(dstAbs, ptBytes))
    {
        return QString();
    }
    const QFileInfo verify(dstAbs);
    if (!verify.exists() || verify.size() != ptBytes.size())
    {
        return QString();
    }
    QFile::remove(srcAbs);

    if (m_pinnedPaths.remove(relPath))
    {
        m_pinnedPaths.insert(newRel);
    }
    if (m_createdAt.contains(relPath))
    {
        m_createdAt.insert(newRel, m_createdAt.take(relPath));
    }
    saveMetadata();
    reload();
    return newRel;
}
