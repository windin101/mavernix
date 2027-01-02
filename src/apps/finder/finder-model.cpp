#include "finder-model.hpp"
#include "finder-ops.hpp"
#include "finder-tags.hpp"
#include "finder-thumbs.hpp"
#include "unified-chrome.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRunnable>
#include <QStorageInfo>
#include <QThreadPool>
#include <QUrl>
#include <QXmlStreamReader>
#include <algorithm>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

QString unescapeMountField(const QString& raw)
{
    QString out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i)
    {
        if (raw[i] == QLatin1Char('\\') && i + 3 < raw.size())
        {
            const QString oct = raw.mid(i + 1, 3);
            if (oct == QLatin1String("040")) { out += QLatin1Char(' '); i += 3; continue; }
            if (oct == QLatin1String("011")) { out += QLatin1Char('\t'); i += 3; continue; }
            if (oct == QLatin1String("012")) { out += QLatin1Char('\n'); i += 3; continue; }
            if (oct == QLatin1String("134")) { out += QLatin1Char('\\'); i += 3; continue; }
        }
        out += raw[i];
    }
    return out;
}

bool isNetworkFsType(const QString& fsType)
{
    return fsType == QLatin1String("cifs") ||
           fsType == QLatin1String("smb3") ||
           fsType == QLatin1String("nfs") ||
           fsType == QLatin1String("nfs4") ||
           fsType == QLatin1String("autofs") ||
           fsType == QLatin1String("sshfs") ||
           fsType == QLatin1String("fuse.sshfs");
}

QMap<QString, QIcon>& finderIconCache()
{
    static QMap<QString, QIcon> cache;
    return cache;
}

QString iconNameForMime(const QMimeType& mime, bool isDir)
{
    if (isDir)
    {
        return QStringLiteral("folder");
    }
    const QString name = mime.iconName();
    if (!name.isEmpty())
    {
        return name;
    }
    return QStringLiteral("text-x-generic");
}

class DirectoryLoadTask : public QRunnable
{
  public:
    DirectoryLoadTask(QPointer<FinderDirModel> target,
                      quint64 generation,
                      QString path,
                      bool showHidden,
                      std::function<void(QVector<FinderEntry>, qint64, QString)> onDone)
        : m_target(std::move(target)),
          m_generation(generation),
          m_path(std::move(path)),
          m_showHidden(showHidden),
          m_onDone(std::move(onDone))
    {
        setAutoDelete(true);
    }

    void run() override
    {
        QVector<FinderEntry> results;
        QString error;
        qint64 freeBytes = -1;

        QDir dir(m_path);
        if (!dir.exists())
        {
            error = QStringLiteral("The folder “%1” cannot be found.").arg(sanitizeDisplayName(m_path));
        }
        else if (!QFileInfo(m_path).isReadable())
        {
            error = QStringLiteral("You don’t have permission to view “%1”.").arg(sanitizeDisplayName(m_path));
        }
        else
        {
            QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
            if (m_showHidden)
            {
                filters |= QDir::Hidden;
            }
            const QFileInfoList list = dir.entryInfoList(filters, QDir::NoSort);
            results.reserve(list.size());
            QMimeDatabase mimeDb;
            const QMap<QString, QStringList> tagMap = loadAllTags(finderTagsJsonPath());

            for (const QFileInfo& fi : list)
            {
                FinderEntry e;
                e.name = fi.fileName();
                e.displayName = sanitizeDisplayName(e.name);
                e.fullPath = fi.absoluteFilePath();
                e.isSymlink = fi.isSymLink();
                // For symlinks, avoid stat-ing remote/broken targets during bulk directory listing.
                e.isDir = e.isSymlink ? false : fi.isDir();
                if (e.isSymlink && !e.fullPath.startsWith(QLatin1String("/mnt/")))
                {
                    const QFileInfo targetInfo(fi.symLinkTarget());
                    if (targetInfo.exists() && targetInfo.isDir())
                    {
                        e.isDir = true;
                    }
                }
                e.isHidden = e.name.startsWith(QLatin1Char('.'));
                e.isExecutable = !e.isDir && fi.isExecutable();
                e.size = e.isDir ? -1 : fi.size();
                e.modified = fi.lastModified();

                if (e.isDir)
                {
                    e.kind = e.isSymlink ? QStringLiteral("Alias (Folder)") : QStringLiteral("Folder");
                    e.iconName = folderIconNameForPath(e.fullPath, QDir::homePath());
                }
                else if (e.isSymlink)
                {
                    e.kind = QStringLiteral("Alias");
                    e.iconName = QStringLiteral("emblem-symbolic-link");
                }
                else
                {
                    const QMimeType mime = mimeDb.mimeTypeForFile(fi.fileName(), QMimeDatabase::MatchExtension);
                    e.kind = mime.comment().isEmpty() ? QStringLiteral("Document") : mime.comment();
                    e.iconName = iconNameForMime(mime, false);
                }
                e.tags = tagsForPath(e.fullPath, tagMap);
                results.push_back(std::move(e));
            }

            const QStorageInfo storage(m_path);
            if (storage.isValid() && storage.isReady())
            {
                freeBytes = storage.bytesAvailable();
            }
        }

        if (QCoreApplication* app = QCoreApplication::instance())
        {
            auto cb = std::move(m_onDone);
            QMetaObject::invokeMethod(
                app,
                [target = m_target, cb = std::move(cb), results = std::move(results), freeBytes, error = std::move(error)]() mutable {
                    if (!target)
                    {
                        return;
                    }
                    cb(std::move(results), freeBytes, std::move(error));
                },
                Qt::QueuedConnection);
        }
    }

  private:
    QPointer<FinderDirModel> m_target;
    quint64 m_generation = 0;
    QString m_path;
    bool m_showHidden = false;
    std::function<void(QVector<FinderEntry>, qint64, QString)> m_onDone;
};

} // namespace

QString sanitizeDisplayName(const QString& raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw)
    {
        const ushort u = ch.unicode();
        // Strip Unicode BiDi overrides / isolates (spoofing defense for U+202E etc.).
        if ((u >= 0x202a && u <= 0x202e) ||
            (u >= 0x2066 && u <= 0x2069) ||
            u == 0x200e || u == 0x200f || u == 0x061c)
        {
            continue;
        }
        if (u < 0x20 || u == 0x7f)
        {
            out += QLatin1Char('?');
            continue;
        }
        out += ch;
    }
    return out;
}

namespace
{

QString extractTrailingExtension(const QString& name)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot >= name.size() - 1)
    {
        return {};
    }
    const QString ext = name.mid(dot + 1);
    if (ext.size() > 10 || ext.contains(QLatin1Char(' ')))
    {
        return {};
    }
    return ext;
}

} // namespace

QString formatDisplayFileName(const QString& rawName, bool isDir, bool showExtensions)
{
    const QString clean = sanitizeDisplayName(rawName);
    if (showExtensions || isDir)
    {
        return clean;
    }
    const QString ext = extractTrailingExtension(clean);
    if (ext.isEmpty())
    {
        return clean;
    }
    return clean.left(clean.size() - ext.size() - 1);
}

bool isExtensionChange(const QString& oldName,
                       const QString& newName,
                       QString* oldExtOut,
                       QString* newExtOut)
{
    const QString oldExt = extractTrailingExtension(oldName);
    const QString newExt = extractTrailingExtension(newName);
    if (oldExtOut) *oldExtOut = oldExt;
    if (newExtOut) *newExtOut = newExt;
    return !oldExt.isEmpty() && oldExt.compare(newExt, Qt::CaseInsensitive) != 0;
}

QVector<MountLocation> parseProcMounts(const QString& procMountsText, const QString& homeDir)
{
    const QString cleanedHome = QDir::cleanPath(homeDir);
    const QString gdrivePath = QDir::cleanPath(cleanedHome + QStringLiteral("/Google Drive"));
    const QString onedrivePath = QDir::cleanPath(cleanedHome + QStringLiteral("/OneDrive"));

    QMap<QString, MountLocation> byPath;
    const QStringList lines = procMountsText.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& line : lines)
    {
        const QStringList fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (fields.size() < 3)
        {
            continue;
        }
        const QString device = unescapeMountField(fields[0]);
        const QString mountPoint = QDir::cleanPath(unescapeMountField(fields[1]));
        const QString fsType = unescapeMountField(fields[2]);

        const bool inMnt = mountPoint.startsWith(QLatin1String("/mnt/"));
        const bool inMedia = mountPoint.startsWith(QLatin1String("/media/"));
        const bool inRunMedia = mountPoint.startsWith(QLatin1String("/run/media/"));
        const bool isRclone = fsType == QLatin1String("fuse.rclone");

        if (!inMnt && !inMedia && !inRunMedia && !isRclone)
        {
            continue;
        }
        if (isRclone && (mountPoint == gdrivePath || mountPoint == onedrivePath))
        {
            continue;
        }

        MountLocation loc;
        loc.path = mountPoint;
        loc.fsType = fsType;
        loc.device = device;
        loc.name = sanitizeDisplayName(QFileInfo(mountPoint).fileName());
        if (loc.name.isEmpty())
        {
            loc.name = mountPoint;
        }
        loc.isNetwork = isNetworkFsType(fsType) || isRclone;
        loc.isRemovable = inMedia || inRunMedia;

        auto it = byPath.find(mountPoint);
        if (it == byPath.end())
        {
            byPath.insert(mountPoint, loc);
        }
        else if (it->fsType == QLatin1String("autofs") && fsType != QLatin1String("autofs"))
        {
            // Prefer the concrete mounted filesystem over its autofs trigger entry.
            loc.isNetwork = loc.isNetwork || it->isNetwork;
            it.value() = loc;
        }
    }

    QVector<MountLocation> out;
    out.reserve(byPath.size());
    for (auto it = byPath.cbegin(); it != byPath.cend(); ++it)
    {
        out.push_back(it.value());
    }
    return out;
}

bool isUntrustedDesktopFile(const QString& filePath)
{
    auto hasDesktopExt = [](const QString& p) {
        return p.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive) ||
               p.endsWith(QLatin1String(".kdelnk"), Qt::CaseInsensitive) ||
               p.endsWith(QLatin1String(".directory"), Qt::CaseInsensitive);
    };

    const QFileInfo fi(filePath);
    const QString canonFile = fi.exists() ? fi.canonicalFilePath() : QString();
    bool isDesktop = hasDesktopExt(filePath) || (!canonFile.isEmpty() && hasDesktopExt(canonFile));

    if (!isDesktop && fi.exists() && !fi.isDir())
    {
        const QString inspectPath = canonFile.isEmpty() ? filePath : canonFile;
        const int fd = ::open(QFile::encodeName(inspectPath).constData(),
                              O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0)
        {
            struct stat st{};
            if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
            {
                char buf[256];
                const ssize_t n = ::read(fd, buf, sizeof(buf));
                if (n > 0)
                {
                    QByteArray head(buf, static_cast<int>(n));
                    if (head.startsWith("\xEF\xBB\xBF"))
                    {
                        head = head.mid(3);
                    }
                    const QByteArray trimmed = head.trimmed();
                    if (trimmed.startsWith("[Desktop Entry]"))
                    {
                        isDesktop = true;
                    }
                    else
                    {
                        QMimeDatabase db;
                        if (db.mimeTypeForData(head).name() == QLatin1String("application/x-desktop"))
                        {
                            isDesktop = true;
                        }
                    }
                }
            }
            ::close(fd);
        }
    }

    if (!isDesktop)
    {
        return false;
    }

    QString dirPath;
    if (fi.exists())
    {
        dirPath = canonFile.isEmpty() ? QDir::cleanPath(fi.absolutePath())
                                      : QDir::cleanPath(QFileInfo(canonFile).absolutePath());
    }
    else
    {
        dirPath = QDir::cleanPath(fi.absolutePath());
    }

    const QString userApps = QDir::cleanPath(QDir::homePath() + QStringLiteral("/.local/share/applications"));
    const QStringList trustedRoots = {
        QStringLiteral("/usr/share/applications"),
        QStringLiteral("/usr/local/share/applications"),
        userApps,
    };

    for (const QString& root : trustedRoots)
    {
        if (dirPath == root || dirPath.startsWith(root + QLatin1Char('/')))
        {
            return false;
        }
        const QString canonRoot = QFileInfo(root).canonicalFilePath();
        if (!canonRoot.isEmpty() && (dirPath == canonRoot || dirPath.startsWith(canonRoot + QLatin1Char('/'))))
        {
            return false;
        }
    }
    return true;
}

QString formatByteSize(qint64 bytes)
{
    if (bytes < 0)
    {
        return QStringLiteral("--");
    }
    static constexpr double kUnit = 1000.0;
    if (bytes < 1000)
    {
        return QStringLiteral("%1 B").arg(bytes);
    }
    const double kb = bytes / kUnit;
    if (kb < kUnit)
    {
        return QStringLiteral("%1 KB").arg(QString::number(kb, 'f', kb < 10.0 ? 1 : 0));
    }
    const double mb = kb / kUnit;
    if (mb < kUnit)
    {
        return QStringLiteral("%1 MB").arg(QString::number(mb, 'f', mb < 10.0 ? 1 : 0));
    }
    const double gb = mb / kUnit;
    if (gb < kUnit)
    {
        return QStringLiteral("%1 GB").arg(QString::number(gb, 'f', 1));
    }
    const double tb = gb / kUnit;
    return QStringLiteral("%1 TB").arg(QString::number(tb, 'f', 2));
}

QString formatFinderDate(const QDateTime& dt, bool relative, const QDateTime& now)
{
    if (!dt.isValid())
    {
        return QStringLiteral("--");
    }
    if (relative && now.isValid())
    {
        const QDate d = dt.date();
        const QDate today = now.date();
        if (d == today)
        {
            return QStringLiteral("Today at %1").arg(dt.toString(QStringLiteral("HH:mm")));
        }
        if (d == today.addDays(-1))
        {
            return QStringLiteral("Yesterday at %1").arg(dt.toString(QStringLiteral("HH:mm")));
        }
    }
    return dt.toString(QStringLiteral("d MMM yyyy, HH:mm"));
}

QString folderIconNameForPath(const QString& fullPath, const QString& homeDir)
{
    const QString cleanedHome = QDir::cleanPath(homeDir);
    const QString cleanedPath = QDir::cleanPath(fullPath);
    if (!cleanedHome.isEmpty() && QFileInfo(cleanedPath).path() == cleanedHome)
    {
        const QString name = QFileInfo(cleanedPath).fileName();
        if (name == QLatin1String("Desktop")) return QStringLiteral("user-desktop");
        if (name == QLatin1String("Documents")) return QStringLiteral("folder-documents");
        if (name == QLatin1String("Downloads")) return QStringLiteral("folder-download");
        if (name == QLatin1String("Music")) return QStringLiteral("folder-music");
        if (name == QLatin1String("Pictures")) return QStringLiteral("folder-pictures");
        if (name == QLatin1String("Videos")) return QStringLiteral("folder-videos");
        if (name == QLatin1String("Public")) return QStringLiteral("folder-publicshare");
        if (name == QLatin1String("Google Drive")) return QStringLiteral("folder-cloud");
        if (name == QLatin1String("Applications") || name == QLatin1String("Apps"))
        {
            return QStringLiteral("folder-applications");
        }
    }
    return QStringLiteral("folder");
}

QString entryKindLabel(const QString& path, bool isDir, bool isSymlink)
{
    if (isDir)
    {
        return isSymlink ? QStringLiteral("Alias (Folder)") : QStringLiteral("Folder");
    }
    if (isSymlink)
    {
        return QStringLiteral("Alias");
    }
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(QFileInfo(path).fileName(), QMimeDatabase::MatchExtension);
    return mime.comment().isEmpty() ? QStringLiteral("Document") : mime.comment();
}

void openEntrySafely(const FinderEntry& entry, QWidget* parent)
{
    if (isUntrustedDesktopFile(entry.fullPath))
    {
        QMessageBox box(parent);
        box.setIcon(QMessageBox::Warning);
        box.setTextFormat(Qt::PlainText);
        box.setWindowTitle(QStringLiteral("Untrusted Application Launcher"));
        box.setText(QStringLiteral("“%1” is a desktop launcher outside your trusted application folders.")
                        .arg(entry.displayName));
        box.setInformativeText(
            QStringLiteral("Launching untrusted .desktop files is blocked for your safety. "
                           "You can copy its path to inspect it in a text editor."));
        auto* copyBtn = box.addButton(QStringLiteral("Copy Path"), QMessageBox::ActionRole);
        box.addButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() == copyBtn)
        {
            QApplication::clipboard()->setText(entry.fullPath);
        }
        return;
    }

    QProcess proc;
    if (entry.fullPath.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive))
    {
        proc.setProgram(QStringLiteral("gio"));
        proc.setArguments({QStringLiteral("launch"), entry.fullPath});
    }
    else
    {
        proc.setProgram(QStringLiteral("xdg-open"));
        proc.setArguments({QString::fromLatin1(QUrl::fromLocalFile(entry.fullPath).toEncoded())});
    }
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    proc.startDetached();
}

FinderDirModel::FinderDirModel(QObject* parent)
    : QAbstractTableModel(parent)
{
    m_watchDebounce.setSingleShot(true);
    m_watchDebounce.setInterval(250);
    connect(&m_watchDebounce, &QTimer::timeout, this, &FinderDirModel::refresh);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        if (!m_recursiveSearchActive)
        {
            m_watchDebounce.start();
        }
    });
    connect(FinderThumbnailManager::instance(), &FinderThumbnailManager::thumbnailReady,
            this, [this](const QString& path) {
                if (!m_thumbnailsEnabled)
                {
                    return;
                }
                const int row = rowForPath(path);
                if (row >= 0)
                {
                    const QModelIndex idx = index(row, ColName);
                    emit dataChanged(idx, idx, {Qt::DecorationRole});
                }
            });
}

int FinderDirModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
}

int FinderDirModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColCount;
}

QVariant FinderDirModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
    {
        return {};
    }
    const FinderEntry& e = m_entries[index.row()];

    if (role == Qt::DisplayRole)
    {
        switch (index.column())
        {
          case ColName:     return formatDisplayFileName(e.name, e.isDir, m_showExtensions);
          case ColModified: return formatFinderDate(e.modified, m_useRelativeDates);
          case ColSize:     return e.isDir ? QStringLiteral("--") : formatByteSize(e.size);
          case ColKind:     return e.kind;
          default:          return {};
        }
    }
    if (role == Qt::EditRole && index.column() == ColName)
    {
        return e.name;
    }
    if (role == Qt::DecorationRole && index.column() == ColName)
    {
        if (m_thumbnailsEnabled && !e.isDir && !e.isSymlink && isThumbnailEligiblePath(e.fullPath))
        {
            const PreviewKind pk = classifyPreviewPath(e.fullPath, false, false);
            if (pk == PreviewKind::Image || pk == PreviewKind::Svg ||
                pk == PreviewKind::Pdf || pk == PreviewKind::Video)
            {
                const qint64 mtimeSecs = e.modified.isValid() ? e.modified.toSecsSinceEpoch() : 0;
                QIcon thumb = FinderThumbnailManager::instance()->cachedThumbnail(e.fullPath, mtimeSecs, e.size);
                if (!thumb.isNull())
                {
                    return thumb;
                }
                FinderThumbnailManager::instance()->requestThumbnail(e.fullPath, mtimeSecs, e.size, true);
            }
        }
        return iconForEntry(e);
    }
    if (role == Qt::TextAlignmentRole && index.column() == ColSize)
    {
        return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    }
    if (role == Qt::ToolTipRole && index.column() == ColName)
    {
        if (!m_activeTag.isEmpty())
        {
            return sanitizeDisplayName(QFileInfo(e.fullPath).absolutePath());
        }
        if (m_recursiveSearchActive && !m_currentPath.isEmpty())
        {
            return sanitizeDisplayName(QDir(m_currentPath).relativeFilePath(e.fullPath));
        }
        return e.displayName;
    }

    switch (role)
    {
      case RolePath:      return e.fullPath;
      case RoleIsDir:     return e.isDir;
      case RoleIsSymlink: return e.isSymlink;
      case RoleSize:      return e.size;
      case RoleKind:      return e.kind;
      case RoleRawName:   return e.name;
      case RoleModified:  return e.modified;
      case RoleIconName:  return e.iconName;
      case RoleTags:      return e.tags;
      default:            return {};
    }
}

QVariant FinderDirModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
    {
        return {};
    }
    switch (section)
    {
      case ColName:     return QStringLiteral("Name");
      case ColModified: return QStringLiteral("Date Modified");
      case ColSize:     return QStringLiteral("Size");
      case ColKind:     return QStringLiteral("Kind");
      default:          return {};
    }
}

Qt::ItemFlags FinderDirModel::flags(const QModelIndex& index) const
{
    if (!index.isValid())
    {
        return Qt::ItemIsDropEnabled;
    }
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
    if (index.row() >= 0 && index.row() < m_entries.size() && m_entries[index.row()].isDir)
    {
        f |= Qt::ItemIsDropEnabled;
    }
    if (index.column() == ColName &&
        m_virtualMode.isEmpty() &&
        QDir::cleanPath(m_currentPath) != trashFilesDir())
    {
        f |= Qt::ItemIsEditable;
    }
    return f;
}

bool FinderDirModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != Qt::EditRole || !index.isValid() || index.column() != ColName ||
        index.row() < 0 || index.row() >= m_entries.size())
    {
        return false;
    }
    if (QDir::cleanPath(m_currentPath) == trashFilesDir())
    {
        return false;
    }
    const QString newName = value.toString().trimmed();
    const QString oldName = m_entries[index.row()].name;
    const QString oldPath = m_entries[index.row()].fullPath;
    const bool isDir = m_entries[index.row()].isDir;
    const bool isSymlink = m_entries[index.row()].isSymlink;
    if (newName.isEmpty() || newName == oldName)
    {
        return false;
    }
    if (!isDir && !isSymlink && m_warnExtensionChange)
    {
        QString oldExt;
        QString newExt;
        if (isExtensionChange(oldName, newName, &oldExt, &newExt))
        {
            QMessageBox box;
            box.setTextFormat(Qt::PlainText);
            box.setIcon(QMessageBox::Warning);
            box.setWindowTitle(QStringLiteral("Change Extension"));
            const QString msg = newExt.isEmpty()
                ? QStringLiteral("Are you sure you want to remove the extension “.%1”?").arg(oldExt)
                : QStringLiteral("Are you sure you want to change the extension from “.%1” to “.%2”?").arg(oldExt, newExt);
            box.setText(msg);
            box.setInformativeText(QStringLiteral("If you make this change, your file may open in a different application."));
            auto* keepBtn = box.addButton(QStringLiteral("Keep .%1").arg(oldExt), QMessageBox::RejectRole);
            auto* useBtn = box.addButton(newExt.isEmpty()
                                             ? QStringLiteral("Remove")
                                             : QStringLiteral("Use .%1").arg(newExt),
                                         QMessageBox::AcceptRole);
            box.setDefaultButton(keepBtn);
            box.exec();
            if (box.clickedButton() != useBtn)
            {
                return false;
            }
        }
    }
    QString newPath;
    QString err;
    if (!renameEntrySafe(oldPath, newName, &newPath, &err))
    {
        emit renameFailed(err);
        return false;
    }
    const int row = rowForPath(oldPath);
    if (row >= 0 && row < m_entries.size())
    {
        m_entries[row].name = newName;
        m_entries[row].displayName = sanitizeDisplayName(newName);
        m_entries[row].fullPath = newPath;
        const QModelIndex liveIdx = this->index(row, ColName);
        emit dataChanged(liveIdx, liveIdx, {Qt::DisplayRole, Qt::EditRole, RolePath, RoleRawName});
    }
    updateTagPathOnRename(finderTagsJsonPath(), oldPath, newPath);
    emit entryRenamed(oldPath, newPath);
    refresh();
    return true;
}

QStringList FinderDirModel::mimeTypes() const
{
    return {QStringLiteral("text/uri-list")};
}

QMimeData* FinderDirModel::mimeData(const QModelIndexList& indexes) const
{
    auto* mime = new QMimeData();
    QList<QUrl> urls;
    QStringList seen;
    for (const QModelIndex& idx : indexes)
    {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= m_entries.size())
        {
            continue;
        }
        const QString p = m_entries[idx.row()].fullPath;
        if (!seen.contains(p))
        {
            seen.append(p);
            urls.append(QUrl::fromLocalFile(p));
        }
    }
    mime->setUrls(urls);
    return mime;
}

Qt::DropActions FinderDirModel::supportedDragActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

Qt::DropActions FinderDirModel::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

bool FinderDirModel::canDropMimeData(const QMimeData* data, Qt::DropAction, int, int, const QModelIndex&) const
{
    if (!data || !data->hasUrls() || m_currentPath.isEmpty())
    {
        return false;
    }
    for (const QUrl& url : data->urls())
    {
        if (url.isLocalFile())
        {
            return true;
        }
    }
    return false;
}

bool FinderDirModel::dropMimeData(const QMimeData* data,
                                  Qt::DropAction action,
                                  int,
                                  int,
                                  const QModelIndex& parent)
{
    if (!canDropMimeData(data, action, -1, -1, parent))
    {
        return false;
    }

    QString targetDir = m_currentPath;
    if (parent.isValid() && parent.row() >= 0 && parent.row() < m_entries.size() && m_entries[parent.row()].isDir)
    {
        targetDir = m_entries[parent.row()].fullPath;
    }

    QStringList srcPaths;
    for (const QUrl& url : data->urls())
    {
        if (url.isLocalFile())
        {
            const QString local = QDir::cleanPath(url.toLocalFile());
            if (!local.isEmpty() && !srcPaths.contains(local))
            {
                srcPaths.append(local);
            }
        }
    }
    if (srcPaths.isEmpty())
    {
        return false;
    }

    const bool isMove = (action == Qt::MoveAction) && isSameFilesystem(srcPaths.first(), targetDir);
    emit filesDropped(srcPaths, QDir::cleanPath(targetDir), isMove);
    return true;
}

namespace
{

QColor s_folderTintColor;
double s_folderTintStrength = 0.0;

QIcon makeTintedFolderIcon(const QIcon& base, const QColor& tint, double strength)
{
    if (base.isNull() || !tint.isValid() || strength <= 0.01)
    {
        return base;
    }
    QIcon out;
    for (const int sz : {16, 24, 32, 48, 64, 128})
    {
        QPixmap pm = base.pixmap(sz, sz);
        if (!pm.isNull())
        {
            out.addPixmap(UnifiedChrome::tintFolderPixmap(pm, tint, strength));
        }
    }
    return out.isNull() ? base : out;
}

} // namespace

void FinderDirModel::clearIconCache()
{
    finderIconCache().clear();
}

void FinderDirModel::setFolderTint(const QColor& tint, double strength)
{
    const double clamped = qBound(0.0, strength, 1.0);
    if (s_folderTintColor == tint && qAbs(s_folderTintStrength - clamped) < 0.005)
    {
        return;
    }
    s_folderTintColor = tint;
    s_folderTintStrength = clamped;
    finderIconCache().clear();
}

void FinderDirModel::notifyIconsChanged()
{
    if (!m_entries.isEmpty())
    {
        emit dataChanged(index(0, ColName), index(rowCount() - 1, ColName), {Qt::DecorationRole});
    }
}

QIcon FinderDirModel::iconForEntry(const FinderEntry& entry)
{
    auto& cache = finderIconCache();
    const QString key = entry.iconName.isEmpty()
        ? (entry.isDir ? QStringLiteral("folder") : QStringLiteral("text-x-generic"))
        : entry.iconName;
    auto it = cache.find(key);
    if (it != cache.end())
    {
        return it.value();
    }
    QIcon icon = QIcon::fromTheme(key);
    if (icon.isNull() && key == QLatin1String("folder-cloud"))
    {
        icon = QIcon::fromTheme(QStringLiteral("folder-remote"));
    }
    if (icon.isNull())
    {
        icon = QIcon::fromTheme(entry.isDir ? QStringLiteral("folder") : QStringLiteral("text-x-generic"));
    }
    if (icon.isNull())
    {
        icon = QIcon::fromTheme(entry.isDir ? QStringLiteral("inode-directory") : QStringLiteral("text-x-generic"));
    }
    if (entry.isDir && s_folderTintStrength > 0.01 && s_folderTintColor.isValid())
    {
        icon = makeTintedFolderIcon(icon, s_folderTintColor, s_folderTintStrength);
    }
    cache.insert(key, icon);
    return icon;
}

void FinderDirModel::loadDirectory(const QString& path, bool showHidden)
{
    if (m_searchCancel)
    {
        m_searchCancel->store(true, std::memory_order_relaxed);
        m_searchCancel.reset();
    }
    m_recursiveSearchActive = false;
    m_activeTag.clear();
    m_virtualMode.clear();

    const QString cleaned = QDir::cleanPath(path);
    m_currentPath = cleaned;
    m_showHidden = showHidden;
    m_loading = true;
    const quint64 gen = ++m_generation;

    updateWatcher(cleaned);

    QPointer<FinderDirModel> self(this);
    auto* task = new DirectoryLoadTask(
        self,
        gen,
        cleaned,
        showHidden,
        [this, gen](QVector<FinderEntry> entries, qint64 freeBytes, QString error) {
            if (gen != m_generation)
            {
                return;
            }
            m_loading = false;
            m_freeBytes = freeBytes;
            m_allEntries = std::move(entries);
            rebuildView();
            emit loadFinished(static_cast<int>(m_entries.size()), m_freeBytes, error);
        });
    QThreadPool::globalInstance()->start(task);
}

void FinderDirModel::setThumbnailsEnabled(bool enabled)
{
    if (m_thumbnailsEnabled == enabled)
    {
        return;
    }
    m_thumbnailsEnabled = enabled;
    if (!m_entries.isEmpty())
    {
        emit dataChanged(index(0, ColName), index(rowCount() - 1, ColName), {Qt::DecorationRole});
    }
}

void FinderDirModel::setShowExtensions(bool show)
{
    if (m_showExtensions == show)
    {
        return;
    }
    m_showExtensions = show;
    if (!m_entries.isEmpty())
    {
        emit dataChanged(index(0, ColName), index(rowCount() - 1, ColName), {Qt::DisplayRole});
    }
}

void FinderDirModel::setUseRelativeDates(bool enabled)
{
    if (m_useRelativeDates == enabled)
    {
        return;
    }
    m_useRelativeDates = enabled;
    if (!m_entries.isEmpty())
    {
        emit dataChanged(index(0, ColModified), index(rowCount() - 1, ColModified), {Qt::DisplayRole});
    }
}

void FinderDirModel::loadRecents()
{
    stopRecursiveSearch();
    m_activeTag.clear();
    m_virtualMode = QStringLiteral("recents");
    m_currentPath = QStringLiteral("recents:///");
    m_loading = true;
    m_freeBytes = -1;
    updateWatcher({});
    const quint64 gen = ++m_generation;

    QPointer<FinderDirModel> self(this);
    class RecentsTask : public QRunnable
    {
      public:
        RecentsTask(QPointer<FinderDirModel> target, std::function<void(QVector<FinderEntry>)> onDone)
            : m_target(std::move(target)), m_onDone(std::move(onDone))
        {
            setAutoDelete(true);
        }
        void run() override
        {
            QVector<QPair<QDateTime, QString>> items;
            const QString xbelPath = QDir::homePath() + QStringLiteral("/.local/share/recently-used.xbel");
            QFile f(xbelPath);
            if (f.open(QIODevice::ReadOnly))
            {
                QXmlStreamReader xml(&f);
                while (!xml.atEnd())
                {
                    xml.readNext();
                    if (xml.isStartElement() && xml.name() == QLatin1String("bookmark"))
                    {
                        const QString href = xml.attributes().value(QLatin1String("href")).toString();
                        const QString vis = xml.attributes().value(QLatin1String("visited")).toString();
                        const QString mod = xml.attributes().value(QLatin1String("modified")).toString();
                        const QUrl url(href);
                        if (!url.isLocalFile()) continue;
                        const QString local = url.toLocalFile();
                        QDateTime ts = QDateTime::fromString(vis.isEmpty() ? mod : vis, Qt::ISODate);
                        items.append({ts, local});
                    }
                }
            }
            std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
                return a.first > b.first;
            });
            QVector<FinderEntry> results;
            QMimeDatabase mimeDb;
            QSet<QString> seen;
            const QMap<QString, QStringList> tagMap = loadAllTags(finderTagsJsonPath());
            for (const auto& pair : items)
            {
                if (results.size() >= 100) break;
                const QString cleaned = QDir::cleanPath(pair.second);
                if (seen.contains(cleaned)) continue;
                const QFileInfo fi(cleaned);
                if (!fi.exists() || fi.isDir()) continue;
                seen.insert(cleaned);
                FinderEntry e;
                e.name = fi.fileName();
                e.displayName = sanitizeDisplayName(e.name);
                e.fullPath = cleaned;
                e.isSymlink = fi.isSymLink();
                e.isDir = false;
                e.isHidden = e.name.startsWith(QLatin1Char('.'));
                e.isExecutable = fi.isExecutable();
                e.size = fi.size();
                e.modified = pair.first.isValid() ? pair.first : fi.lastModified();
                const QMimeType mime = mimeDb.mimeTypeForFile(fi.fileName(), QMimeDatabase::MatchExtension);
                e.kind = mime.comment().isEmpty() ? QStringLiteral("Document") : mime.comment();
                e.iconName = iconNameForMime(mime, false);
                e.tags = tagsForPath(cleaned, tagMap);
                results.push_back(std::move(e));
            }
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                auto cb = std::move(m_onDone);
                QMetaObject::invokeMethod(app, [target = m_target, cb = std::move(cb), results = std::move(results)]() mutable {
                    if (!target) return;
                    cb(std::move(results));
                }, Qt::QueuedConnection);
            }
        }
      private:
        QPointer<FinderDirModel> m_target;
        std::function<void(QVector<FinderEntry>)> m_onDone;
    };

    QThreadPool::globalInstance()->start(new RecentsTask(self, [this, gen](QVector<FinderEntry> results) {
        if (gen != m_generation) return;
        m_loading = false;
        m_allEntries = std::move(results);
        rebuildView();
        emit loadFinished(static_cast<int>(m_entries.size()), -1, QString());
    }));
}

void FinderDirModel::loadApplications(bool utilitiesOnly)
{
    stopRecursiveSearch();
    m_activeTag.clear();
    m_virtualMode = utilitiesOnly ? QStringLiteral("utilities") : QStringLiteral("applications");
    m_currentPath = utilitiesOnly ? QStringLiteral("utilities:///") : QStringLiteral("applications:///");
    m_loading = true;
    m_freeBytes = -1;
    updateWatcher({});
    const quint64 gen = ++m_generation;

    QPointer<FinderDirModel> self(this);
    class AppsTask : public QRunnable
    {
      public:
        AppsTask(QPointer<FinderDirModel> target, bool utilOnly, std::function<void(QVector<FinderEntry>)> onDone)
            : m_target(std::move(target)), m_utilOnly(utilOnly), m_onDone(std::move(onDone))
        {
            setAutoDelete(true);
        }
        void run() override
        {
            const QStringList roots = {
                QDir::homePath() + QStringLiteral("/.local/share/applications"),
                QStringLiteral("/usr/local/share/applications"),
                QStringLiteral("/usr/share/applications"),
            };
            QSet<QString> seenIds;
            QVector<FinderEntry> results;
            for (const QString& root : roots)
            {
                QDir dir(root);
                if (!dir.exists()) continue;
                const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable);
                for (const QFileInfo& fi : files)
                {
                    if (seenIds.contains(fi.fileName())) continue;
                    QFile f(fi.absoluteFilePath());
                    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
                    const QString content = QString::fromUtf8(f.read(256 * 1024));
                    bool inEntry = false;
                    bool noDisplay = false;
                    bool hidden = false;
                    QString name;
                    QString icon;
                    QString categories;
                    for (const QString& rawLine : content.split(QLatin1Char('\n')))
                    {
                        const QString line = rawLine.trimmed();
                        if (line.startsWith(QLatin1Char('[')))
                        {
                            inEntry = (line == QLatin1String("[Desktop Entry]"));
                            continue;
                        }
                        if (!inEntry) continue;
                        if (line.startsWith(QLatin1String("Name=")) && name.isEmpty()) name = line.mid(5).trimmed();
                        else if (line.startsWith(QLatin1String("Icon=")) && icon.isEmpty()) icon = line.mid(5).trimmed();
                        else if (line.startsWith(QLatin1String("Categories=")) && categories.isEmpty()) categories = line.mid(11).trimmed();
                        else if (line.startsWith(QLatin1String("NoDisplay="))) noDisplay = (line.mid(10).trimmed().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
                        else if (line.startsWith(QLatin1String("Hidden="))) hidden = (line.mid(7).trimmed().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
                    }
                    if (noDisplay || hidden || name.isEmpty()) continue;
                    if (m_utilOnly)
                    {
                        const QStringList cats = categories.split(QLatin1Char(';'), Qt::SkipEmptyParts);
                        if (!cats.contains(QStringLiteral("System")) && !cats.contains(QStringLiteral("Utility")))
                        {
                            continue;
                        }
                    }
                    seenIds.insert(fi.fileName());
                    FinderEntry e;
                    e.name = name;
                    e.displayName = sanitizeDisplayName(name);
                    e.fullPath = fi.absoluteFilePath();
                    e.isDir = false;
                    e.isSymlink = false;
                    e.isHidden = false;
                    e.isExecutable = true;
                    e.size = fi.size();
                    e.modified = fi.lastModified();
                    e.kind = QStringLiteral("Application");
                    e.iconName = icon.isEmpty() ? QStringLiteral("application-x-executable") : icon;
                    results.push_back(std::move(e));
                }
            }
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                auto cb = std::move(m_onDone);
                QMetaObject::invokeMethod(app, [target = m_target, cb = std::move(cb), results = std::move(results)]() mutable {
                    if (!target) return;
                    cb(std::move(results));
                }, Qt::QueuedConnection);
            }
        }
      private:
        QPointer<FinderDirModel> m_target;
        bool m_utilOnly = false;
        std::function<void(QVector<FinderEntry>)> m_onDone;
    };

    QThreadPool::globalInstance()->start(new AppsTask(self, utilitiesOnly, [this, gen](QVector<FinderEntry> results) {
        if (gen != m_generation) return;
        m_loading = false;
        m_allEntries = std::move(results);
        rebuildView();
        emit loadFinished(static_cast<int>(m_entries.size()), -1, QString());
    }));
}

void FinderDirModel::setWarnExtensionChange(bool warn)
{
    m_warnExtensionChange = warn;
}

void FinderDirModel::startRecursiveSearch(const QString& rootPath, const QString& query, bool showHidden)
{
    if (m_searchCancel)
    {
        m_searchCancel->store(true, std::memory_order_relaxed);
        m_searchCancel.reset();
    }
    const QString cleaned = QDir::cleanPath(rootPath);
    const QString trimmed = query.trimmed();
    if (cleaned.isEmpty() || trimmed.isEmpty())
    {
        stopRecursiveSearch();
        return;
    }

    m_currentPath = cleaned;
    m_showHidden = showHidden;
    m_recursiveSearchActive = true;
    m_loading = true;
    m_filterText.clear();
    const quint64 gen = ++m_generation;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_searchCancel = cancel;

    const bool isNet = cleaned.startsWith(QLatin1String("/mnt/"));
    const int maxDepth = isNet ? 3 : 6;
    const int maxResults = 500;
    const int maxVisited = isNet ? 4000 : 30000;

    QPointer<FinderDirModel> self(this);
    class RecursiveSearchTask : public QRunnable
    {
      public:
        RecursiveSearchTask(QPointer<FinderDirModel> target,
                            quint64 g,
                            std::shared_ptr<std::atomic_bool> c,
                            QString root,
                            QString q,
                            bool hidden,
                            int depth,
                            int results,
                            int visited,
                            std::function<void(QVector<FinderEntry>, bool)> onDone)
            : m_target(std::move(target)),
              m_gen(g),
              m_cancel(std::move(c)),
              m_root(std::move(root)),
              m_query(std::move(q)),
              m_showHidden(hidden),
              m_maxDepth(depth),
              m_maxResults(results),
              m_maxVisited(visited),
              m_onDone(std::move(onDone))
        {
            setAutoDelete(true);
        }

        void run() override
        {
            bool truncated = false;
            QVector<FinderEntry> found = searchDirectoryRecursiveSafe(
                m_root, m_query, m_showHidden, m_cancel.get(),
                m_maxDepth, m_maxResults, m_maxVisited, &truncated);
            if (m_cancel->load(std::memory_order_relaxed))
            {
                return;
            }
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                auto cb = std::move(m_onDone);
                QMetaObject::invokeMethod(
                    app,
                    [target = m_target, cb = std::move(cb), found = std::move(found), truncated]() mutable {
                        if (!target)
                        {
                            return;
                        }
                        cb(std::move(found), truncated);
                    },
                    Qt::QueuedConnection);
            }
        }

      private:
        QPointer<FinderDirModel> m_target;
        quint64 m_gen = 0;
        std::shared_ptr<std::atomic_bool> m_cancel;
        QString m_root;
        QString m_query;
        bool m_showHidden = false;
        int m_maxDepth = 6;
        int m_maxResults = 500;
        int m_maxVisited = 30000;
        std::function<void(QVector<FinderEntry>, bool)> m_onDone;
    };

    QThreadPool::globalInstance()->start(new RecursiveSearchTask(
        self, gen, cancel, cleaned, trimmed, showHidden, maxDepth, maxResults, maxVisited,
        [this, gen](QVector<FinderEntry> found, bool truncated) {
            if (gen != m_generation)
            {
                return;
            }
            m_loading = false;
            m_allEntries = std::move(found);
            rebuildView();
            emit recursiveSearchFinished(static_cast<int>(m_entries.size()), truncated);
            emit loadFinished(static_cast<int>(m_entries.size()), m_freeBytes, QString());
        }));
}

void FinderDirModel::stopRecursiveSearch()
{
    if (m_searchCancel)
    {
        m_searchCancel->store(true, std::memory_order_relaxed);
        m_searchCancel.reset();
    }
    m_recursiveSearchActive = false;
}

void FinderDirModel::refresh()
{
    if (m_virtualMode == QLatin1String("recents"))
    {
        loadRecents();
        return;
    }
    if (m_virtualMode == QLatin1String("applications"))
    {
        loadApplications(false);
        return;
    }
    if (m_virtualMode == QLatin1String("utilities"))
    {
        loadApplications(true);
        return;
    }
    if (!m_currentPath.isEmpty())
    {
        loadDirectory(m_currentPath, m_showHidden);
    }
}

void FinderDirModel::setSort(int column, Qt::SortOrder order, bool foldersFirst)
{
    m_sortColumn = column;
    m_sortOrder = order;
    m_foldersFirst = foldersFirst;
    rebuildView();
}

void FinderDirModel::setFilterText(const QString& filter)
{
    const QString trimmed = filter.trimmed();
    if (trimmed == m_filterText)
    {
        return;
    }
    m_filterText = trimmed;
    rebuildView();
}

void FinderDirModel::loadTaggedEntries(const QString& tagName, const QStringList& paths)
{
    stopRecursiveSearch();
    m_currentPath.clear();
    m_activeTag = tagName;
    m_loading = true;
    m_freeBytes = -1;
    updateWatcher({});
    const quint64 gen = ++m_generation;

    QPointer<FinderDirModel> self(this);
    class TaggedLoadTask : public QRunnable
    {
      public:
        TaggedLoadTask(QPointer<FinderDirModel> target,
                       QStringList paths,
                       std::function<void(QVector<FinderEntry>)> onDone)
            : m_target(std::move(target)), m_paths(std::move(paths)), m_onDone(std::move(onDone))
        {
            setAutoDelete(true);
        }
        void run() override
        {
            QVector<FinderEntry> results;
            QMimeDatabase mimeDb;
            const QMap<QString, QStringList> tagMap = loadAllTags(finderTagsJsonPath());
            const QString homeDir = QDir::homePath();
            for (const QString& p : m_paths)
            {
                const QFileInfo fi(p);
                if (!fi.exists()) continue;
                FinderEntry e;
                e.name = fi.fileName();
                e.displayName = sanitizeDisplayName(e.name);
                e.fullPath = fi.absoluteFilePath();
                e.isSymlink = fi.isSymLink();
                e.isDir = !e.isSymlink && fi.isDir();
                e.isHidden = e.name.startsWith(QLatin1Char('.'));
                e.isExecutable = !e.isDir && fi.isExecutable();
                e.size = e.isDir ? -1 : fi.size();
                e.modified = fi.lastModified();
                if (e.isDir)
                {
                    e.kind = QStringLiteral("Folder");
                    e.iconName = folderIconNameForPath(e.fullPath, homeDir);
                }
                else if (e.isSymlink)
                {
                    e.kind = QStringLiteral("Alias");
                    e.iconName = QStringLiteral("emblem-symbolic-link");
                }
                else
                {
                    const QMimeType mime = mimeDb.mimeTypeForFile(fi.fileName(), QMimeDatabase::MatchExtension);
                    e.kind = mime.comment().isEmpty() ? QStringLiteral("Document") : mime.comment();
                    e.iconName = iconNameForMime(mime, false);
                }
                e.tags = tagsForPath(e.fullPath, tagMap);
                results.push_back(std::move(e));
            }
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                auto cb = std::move(m_onDone);
                QMetaObject::invokeMethod(
                    app,
                    [target = m_target, cb = std::move(cb), results = std::move(results)]() mutable {
                        if (!target)
                        {
                            return;
                        }
                        cb(std::move(results));
                    },
                    Qt::QueuedConnection);
            }
        }

      private:
        QPointer<FinderDirModel> m_target;
        QStringList m_paths;
        std::function<void(QVector<FinderEntry>)> m_onDone;
    };

    QThreadPool::globalInstance()->start(new TaggedLoadTask(
        self, paths, [this, gen](QVector<FinderEntry> results) {
            if (gen != m_generation) return;
            m_loading = false;
            m_allEntries = std::move(results);
            rebuildView();
            emit loadFinished(static_cast<int>(m_entries.size()), -1, QString());
        }));
}

void FinderDirModel::reloadTags()
{
    const QMap<QString, QStringList> tagMap = loadAllTags(finderTagsJsonPath());
    for (FinderEntry& e : m_allEntries)
    {
        e.tags = tagsForPath(e.fullPath, tagMap);
    }
    for (FinderEntry& e : m_entries)
    {
        e.tags = tagsForPath(e.fullPath, tagMap);
    }
    if (!m_entries.isEmpty())
    {
        emit dataChanged(index(0, ColName), index(rowCount() - 1, ColName), {RoleTags});
    }
}

void FinderDirModel::clear()
{
    stopRecursiveSearch();
    m_activeTag.clear();
    ++m_generation;
    m_loading = false;
    m_currentPath.clear();
    m_freeBytes = -1;
    updateWatcher({});
    beginResetModel();
    m_allEntries.clear();
    m_entries.clear();
    endResetModel();
}

FinderEntry FinderDirModel::entryAt(int row) const
{
    if (row < 0 || row >= m_entries.size())
    {
        return {};
    }
    return m_entries[row];
}

int FinderDirModel::rowForPath(const QString& path) const
{
    const QString cleaned = QDir::cleanPath(path);
    for (int i = 0; i < m_entries.size(); ++i)
    {
        if (QDir::cleanPath(m_entries[i].fullPath) == cleaned)
        {
            return i;
        }
    }
    return -1;
}

void FinderDirModel::rebuildView()
{
    QVector<FinderEntry> next;
    next.reserve(m_allEntries.size());
    const QString needle = m_filterText.toLower();
    for (const FinderEntry& e : m_allEntries)
    {
        if (needle.isEmpty() || e.displayName.toLower().contains(needle))
        {
            next.push_back(e);
        }
    }

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);

    std::sort(next.begin(), next.end(), [this, &collator](const FinderEntry& a, const FinderEntry& b) {
        if (m_foldersFirst && a.isDir != b.isDir)
        {
            return a.isDir;
        }
        int cmp = 0;
        switch (m_sortColumn)
        {
          case ColModified:
            cmp = (a.modified < b.modified) ? -1 : (a.modified > b.modified ? 1 : 0);
            break;
          case ColSize:
            cmp = (a.size < b.size) ? -1 : (a.size > b.size ? 1 : 0);
            break;
          case ColKind:
            cmp = collator.compare(a.kind, b.kind);
            break;
          case ColName:
          default:
            cmp = collator.compare(a.displayName, b.displayName);
            break;
        }
        if (cmp == 0)
        {
            cmp = collator.compare(a.displayName, b.displayName);
        }
        return (m_sortOrder == Qt::AscendingOrder) ? (cmp < 0) : (cmp > 0);
    });

    beginResetModel();
    m_entries = std::move(next);
    endResetModel();
}

void FinderDirModel::updateWatcher(const QString& path)
{
    const QStringList existing = m_watcher.directories();
    if (!existing.isEmpty())
    {
        m_watcher.removePaths(existing);
    }
    // Skip watching CIFS/autofs mountpoints under /mnt/ to avoid blocking or noisy watches.
    if (path.isEmpty() || path.startsWith(QLatin1String("/mnt/")))
    {
        return;
    }
    if (QFileInfo(path).isDir())
    {
        m_watcher.addPath(path);
    }
}
