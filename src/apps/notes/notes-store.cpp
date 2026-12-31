#include "notes-store.hpp"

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
const char* const kTrashDirName = ".Trash";
constexpr qint64 kMaxNoteBytes = 5 * 1024 * 1024;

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
    return name;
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

QList<NoteEntry> filterAndSortNotes(const QList<NoteEntry>& notes, const QString& folderFilter,
                                    const QString& query, bool trashOnly)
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
            if (folderFilter != QLatin1String("__ALL__") && note.folder != folderFilter)
            {
                continue;
            }
        }

        if (!needle.isEmpty())
        {
            const bool match = note.title.toLower().contains(needle) || note.content.toLower().contains(needle) ||
                               note.folder.toLower().contains(needle);
            if (!match)
            {
                continue;
            }
        }
        out.append(note);
    }

    std::sort(out.begin(), out.end(), [trashOnly](const NoteEntry& a, const NoteEntry& b) {
        if (!trashOnly && a.pinned != b.pinned)
        {
            return a.pinned;
        }
        if (a.modifiedEpoch != b.modifiedEpoch)
        {
            return a.modifiedEpoch > b.modifiedEpoch;
        }
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    return out;
}

} // namespace NotesStoreUtil

NotesStore::NotesStore(const QString& overrideRoot, QObject* parent) : QObject(parent)
{
    if (!overrideRoot.trimmed().isEmpty())
    {
        m_rootDir = QDir::cleanPath(overrideRoot.trimmed());
        m_usingGoogleDrive = false;
    }
    else
    {
        const QString gdriveMount = QDir::homePath() + QStringLiteral("/Google Drive");
        if (NotesStoreUtil::isMountPointActive(gdriveMount, readProcMounts()))
        {
            m_rootDir = gdriveMount + QStringLiteral("/Notes");
            m_usingGoogleDrive = true;
        }
        else
        {
            m_rootDir = QDir::homePath() + QStringLiteral("/.local/share/mavernix/notes");
            m_usingGoogleDrive = false;
        }
    }

    QDir().mkpath(m_rootDir);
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

QString NotesStore::uniqueFileName(const QString& targetDir, const QString& baseName) const
{
    QString stem = baseName;
    QString ext = QStringLiteral(".md");
    if (baseName.endsWith(QLatin1String(".md"), Qt::CaseInsensitive))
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

bool NotesStore::moveFileSafe(const QString& srcPath, const QString& dstPath) const
{
    if (QFile::rename(srcPath, dstPath))
    {
        return true;
    }
    if (QFile::copy(srcPath, dstPath))
    {
        if (QFile::remove(srcPath))
        {
            return true;
        }
        QFile::remove(dstPath);
    }
    return false;
}

void NotesStore::loadMetadata()
{
    m_pinnedPaths.clear();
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
    const QJsonArray arr = doc.object().value(QStringLiteral("pinned")).toArray();
    for (const QJsonValue& val : arr)
    {
        const QString p = val.toString();
        if (!p.isEmpty())
        {
            m_pinnedPaths.insert(p);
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
    QJsonObject obj;
    obj.insert(QStringLiteral("pinned"), arr);
    return writeFileAtomically(m_rootDir + QLatin1Char('/') + QLatin1String(kMetaFileName),
                               QJsonDocument(obj).toJson(QJsonDocument::Indented));
}

void NotesStore::scanFolder(const QString& dirPath, const QString& folderName, bool trashed,
                            QList<NotesStoreUtil::NoteEntry>& out) const
{
    QDir dir(dirPath);
    if (!dir.exists())
    {
        return;
    }
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.md")}, QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo& info : files)
    {
        if (info.isSymLink() || info.size() > kMaxNoteBytes)
        {
            continue;
        }
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly))
        {
            continue;
        }
        const QString content = QString::fromUtf8(file.readAll());
        const auto titleAndSnippet = NotesStoreUtil::extractTitleAndSnippet(content);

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
        entry.title = titleAndSnippet.first;
        entry.snippet = titleAndSnippet.second;
        entry.content = content;
        entry.modifiedEpoch = info.lastModified().toSecsSinceEpoch();
        entry.pinned = !trashed && m_pinnedPaths.contains(entry.relPath);
        entry.trashed = trashed;
        out.append(entry);
    }
}

void NotesStore::reload()
{
    loadMetadata();
    QList<NotesStoreUtil::NoteEntry> scanned;
    QStringList customFolders;

    scanFolder(m_rootDir, QString(), false, scanned);

    QDir root(m_rootDir);
    const QString rootCanon = QFileInfo(m_rootDir).canonicalFilePath();
    const QFileInfoList subdirs =
        root.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks);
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
        if (dirName == QLatin1String(kTrashDirName))
        {
            scanFolder(subCanon, QString(), true, scanned);
            continue;
        }
        if (dirName.startsWith(QLatin1Char('.')))
        {
            continue;
        }
        customFolders.append(dirName);
        scanFolder(subCanon, dirName, false, scanned);
    }

    customFolders.sort(Qt::CaseInsensitive);
    m_folders = customFolders;
    m_notes = scanned;
    emit notesChanged();
}

QString NotesStore::createNote(const QString& folder, const QString& initialContent)
{
    QString safeFolder;
    if (!folder.isEmpty() && folder != QLatin1String("__ALL__") && folder != QLatin1String("__TRASH__"))
    {
        safeFolder = NotesStoreUtil::sanitizeFolderName(folder);
        if (safeFolder.isEmpty())
        {
            return QString();
        }
    }

    const QString targetDir = safeFolder.isEmpty() ? m_rootDir : (m_rootDir + QLatin1Char('/') + safeFolder);
    QDir().mkpath(targetDir);

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString fileName = uniqueFileName(targetDir, stamp + QStringLiteral("-note.md"));
    const QString body = initialContent.isEmpty() ? QStringLiteral("# New Note\n\n") : initialContent;

    if (!writeFileAtomically(targetDir + QLatin1Char('/') + fileName, body.toUtf8()))
    {
        return QString();
    }

    reload();
    return safeFolder.isEmpty() ? fileName : (safeFolder + QLatin1Char('/') + fileName);
}

bool NotesStore::saveNote(const QString& relPath, const QString& content)
{
    if (!isSafeRelativePath(relPath))
    {
        return false;
    }
    const QString absPath = absolutePathFor(relPath);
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

bool NotesStore::createFolder(const QString& name)
{
    const QString safe = NotesStoreUtil::sanitizeFolderName(name);
    if (safe.isEmpty())
    {
        return false;
    }
    const QString path = m_rootDir + QLatin1Char('/') + safe;
    if (!QDir().mkpath(path))
    {
        return false;
    }
    reload();
    return true;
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
        safeFolder = NotesStoreUtil::sanitizeFolderName(targetFolder);
        if (safeFolder.isEmpty())
        {
            return QString();
        }
    }

    const QString srcAbs = absolutePathFor(relPath);
    const QFileInfo srcInfo(srcAbs);
    if (!srcInfo.exists())
    {
        return QString();
    }

    const QString dstDir = safeFolder.isEmpty() ? m_rootDir : (m_rootDir + QLatin1Char('/') + safeFolder);
    QDir().mkpath(dstDir);
    const QString dstName = uniqueFileName(dstDir, srcInfo.fileName());
    const QString dstAbs = dstDir + QLatin1Char('/') + dstName;
    if (QDir::cleanPath(srcAbs) == QDir::cleanPath(dstAbs))
    {
        return relPath;
    }

    if (!moveFileSafe(srcAbs, dstAbs))
    {
        return QString();
    }

    const QString newRel = safeFolder.isEmpty() ? dstName : (safeFolder + QLatin1Char('/') + dstName);
    if (m_pinnedPaths.remove(relPath))
    {
        m_pinnedPaths.insert(newRel);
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
    const QString srcAbs = absolutePathFor(relPath);
    const QFileInfo srcInfo(srcAbs);
    if (!srcInfo.exists())
    {
        return false;
    }

    const QString trashDir = m_rootDir + QLatin1Char('/') + QLatin1String(kTrashDirName);
    QDir().mkpath(trashDir);
    const QString dstName = uniqueFileName(trashDir, srcInfo.fileName());
    if (!moveFileSafe(srcAbs, trashDir + QLatin1Char('/') + dstName))
    {
        return false;
    }

    if (m_pinnedPaths.remove(relPath))
    {
        saveMetadata();
    }
    reload();
    return true;
}

QString NotesStore::restoreFromTrash(const QString& relPath)
{
    if (!isSafeRelativePath(relPath) || !relPath.startsWith(QLatin1String(".Trash/")))
    {
        return QString();
    }
    const QString srcAbs = absolutePathFor(relPath);
    const QFileInfo srcInfo(srcAbs);
    if (!srcInfo.exists())
    {
        return QString();
    }

    const QString dstName = uniqueFileName(m_rootDir, srcInfo.fileName());
    if (!moveFileSafe(srcAbs, m_rootDir + QLatin1Char('/') + dstName))
    {
        return QString();
    }
    reload();
    return dstName;
}

bool NotesStore::deletePermanently(const QString& relPath)
{
    if (!isSafeRelativePath(relPath) || !relPath.startsWith(QLatin1String(".Trash/")))
    {
        return false;
    }
    const QString absPath = absolutePathFor(relPath);
    if (!QFileInfo::exists(absPath))
    {
        return false;
    }
    const bool ok = QFile::remove(absPath);
    if (ok)
    {
        reload();
    }
    return ok;
}
