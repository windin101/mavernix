#include "folder-contents.hpp"

#include "file-moment.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QMimeDatabase>
#include <QMimeType>
#include <QStandardPaths>

#include <algorithm>
#include <optional>
#include <sys/xattr.h>

namespace
{

constexpr const char* kXattrTagsKey = "user.xdg.tags";
constexpr ssize_t kMaxXattrBytes = 64 * 1024;
constexpr qint64 kMaxTagsJsonBytes = 4LL * 1024 * 1024;

QString resolveTagsJsonPath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg).filePath(QStringLiteral("mavernix/finder-tags.json"));
}

QMap<QString, QStringList> readAllTagsFromJson(const QString& jsonPath)
{
    QMap<QString, QStringList> out;
    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxTagsJsonBytes)
    {
        return out;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.read(kMaxTagsJsonBytes));
    if (!doc.isObject())
    {
        return out;
    }
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
    {
        if (it.key().startsWith(QLatin1Char('_')) || !it.value().isArray())
        {
            continue;
        }
        QStringList tags;
        for (const QJsonValue& v : it.value().toArray())
        {
            const QString t = v.toString().trimmed();
            if (!t.isEmpty() && !tags.contains(t))
            {
                tags.append(t);
            }
        }
        if (!tags.isEmpty())
        {
            out.insert(QDir::cleanPath(it.key()), tags);
        }
    }
    return out;
}

QStringList readTagsXattr(const QString& path)
{
    const QByteArray enc = QFile::encodeName(path);
    const ssize_t needed = ::lgetxattr(enc.constData(), kXattrTagsKey, nullptr, 0);
    if (needed <= 0 || needed > kMaxXattrBytes)
    {
        return {};
    }
    QByteArray buf(static_cast<int>(needed), '\0');
    const ssize_t n = ::lgetxattr(enc.constData(), kXattrTagsKey, buf.data(), static_cast<size_t>(buf.size()));
    if (n <= 0)
    {
        return {};
    }
    buf.truncate(static_cast<int>(n));
    QStringList out;
    for (const QString& part : QString::fromUtf8(buf).split(QLatin1Char(','), Qt::SkipEmptyParts))
    {
        const QString t = part.trimmed();
        if (!t.isEmpty() && !out.contains(t))
        {
            out.append(t);
        }
    }
    return out;
}

QString formatHumanSize(qint64 bytes)
{
    if (bytes < 0) return {};
    const double b = static_cast<double>(bytes);
    if (b >= 1024.0 * 1024.0 * 1024.0) return QStringLiteral("%1 GB").arg(b / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
    if (b >= 1024.0 * 1024.0) return QStringLiteral("%1 MB").arg(b / (1024.0 * 1024.0), 0, 'f', 1);
    if (b >= 1024.0) return QStringLiteral("%1 KB").arg(b / 1024.0, 0, 'f', 0);
    return QStringLiteral("%1 B").arg(bytes);
}

QString buildInfoText(const QFileInfo& file, bool isFolder, const QMimeType& kind, int& itemCountOut)
{
    itemCountOut = 0;
    if (isFolder)
    {
        const QDir sub(file.absoluteFilePath());
        const qsizetype count = sub.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size();
        itemCountOut = static_cast<int>(count);
        return count == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(count);
    }
    if (kind.name().startsWith(QLatin1String("image/")))
    {
        QImageReader reader(file.absoluteFilePath());
        const QSize sz = reader.size();
        if (sz.isValid() && !sz.isEmpty())
        {
            return QStringLiteral("%1 × %2").arg(sz.width()).arg(sz.height());
        }
    }
    return formatHumanSize(file.size());
}

} // namespace

FolderContents::FolderContents(QObject* parent) : QObject(parent), tagsJsonPath(resolveTagsJsonPath())
{
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, &FolderContents::look);
    connect(&tagsWatcher, &QFileSystemWatcher::fileChanged, this, [this]() {
        ensureTagsWatched();
        look();
    });
    connect(&tagsWatcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        ensureTagsWatched();
        look();
    });
    ensureTagsWatched();
}

void FolderContents::ensureTagsWatched()
{
    if (tagsJsonPath.isEmpty())
    {
        return;
    }
    const QString parentDir = QFileInfo(tagsJsonPath).absolutePath();
    if (QFileInfo::exists(parentDir) && !tagsWatcher.directories().contains(parentDir))
    {
        tagsWatcher.addPath(parentDir);
    }
    if (QFileInfo::exists(tagsJsonPath) && !tagsWatcher.files().contains(tagsJsonPath))
    {
        tagsWatcher.addPath(tagsJsonPath);
    }
}

QString FolderContents::path() const
{
    return folderPath;
}

void FolderContents::setPath(const QString& path)
{
    if (path == folderPath)
    {
        return;
    }

    folderPath = path;
    emit pathChanged();
    look();
}

QString FolderContents::order() const
{
    return wantedOrder;
}

void FolderContents::setOrder(const QString& order)
{
    if (order == wantedOrder)
    {
        return;
    }

    wantedOrder = order;
    emit orderChanged();
    look();
}

QVariantList FolderContents::entries() const
{
    return found;
}

void FolderContents::refresh()
{
    ensureTagsWatched();
    look();
}

// By name alone: quick, and enough for an icon.
static QMimeType kind_of(const QFileInfo& file)
{
    static const QMimeDatabase kinds;
    return kinds.mimeTypeForFile(file.fileName(), QMimeDatabase::MatchExtension);
}

// A launcher's name and icon from its [Desktop Entry] group. Only executable
// files count, so a downloaded launcher does nothing until the user allows it.
struct launcher_t
{
    QString name;
    QString icon;
};

static std::optional<launcher_t> launcher_in(const QFileInfo& file)
{
    if (file.suffix() != QLatin1String("desktop") || !file.isFile() || !file.isExecutable())
    {
        return std::nullopt;
    }
    QFile entry(file.absoluteFilePath());
    if (!entry.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return std::nullopt;
    }

    launcher_t launcher;
    bool in_entry_group = false;
    bool is_application = false;
    while (!entry.atEnd())
    {
        const QString line = QString::fromUtf8(entry.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('[')))
        {
            in_entry_group = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        if (!in_entry_group)
        {
            continue;
        }
        if (line.startsWith(QLatin1String("Name=")))
        {
            launcher.name = line.mid(5);
        }
        else if (line.startsWith(QLatin1String("Icon=")))
        {
            launcher.icon = line.mid(5);
        }
        else if (line == QLatin1String("Type=Application"))
        {
            is_application = true;
        }
    }
    if (!is_application || launcher.name.isEmpty())
    {
        return std::nullopt;
    }
    return launcher;
}

void FolderContents::look()
{
    if (!watcher.directories().isEmpty())
    {
        watcher.removePaths(watcher.directories());
    }

    QFileInfoList files;
    const QDir folder(folderPath);
    if (!folderPath.isEmpty() && folder.exists())
    {
        watcher.addPath(folderPath);
        files = folder.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
    }

    const QMap<QString, QStringList> jsonTags = readAllTagsFromJson(tagsJsonPath);
    auto tagsFor = [&jsonTags](const QString& fullPath) -> QStringList {
        const QString cleaned = QDir::cleanPath(fullPath);
        QStringList tags = jsonTags.value(cleaned);
        for (const QString& xt : readTagsXattr(cleaned))
        {
            if (!tags.contains(xt))
            {
                tags.append(xt);
            }
        }
        return tags;
    };

    const QString order = wantedOrder;
    const bool by_time =
        order == QLatin1String("added") || order == QLatin1String("modified") || order == QLatin1String("created");
    std::sort(files.begin(), files.end(), [&](const QFileInfo& first, const QFileInfo& second) {
        if (by_time)
        {
            return moment_for(first, order) > moment_for(second, order);
        }
        if (order == QLatin1String("size"))
        {
            const qint64 s1 = first.isDir() ? -1 : first.size();
            const qint64 s2 = second.isDir() ? -1 : second.size();
            if (s1 != s2)
            {
                return s1 > s2;
            }
        }
        if (order == QLatin1String("tags"))
        {
            const QStringList t1 = tagsFor(first.absoluteFilePath());
            const QStringList t2 = tagsFor(second.absoluteFilePath());
            const QString k1 = t1.isEmpty() ? QString() : t1.first();
            const QString k2 = t2.isEmpty() ? QString() : t2.first();
            if (k1.isEmpty() != k2.isEmpty())
            {
                return !k1.isEmpty();
            }
            if (k1 != k2)
            {
                return k1.localeAwareCompare(k2) < 0;
            }
        }
        if (order == QLatin1String("kind") && first.suffix() != second.suffix())
        {
            return first.suffix().localeAwareCompare(second.suffix()) < 0;
        }
        return first.fileName().localeAwareCompare(second.fileName()) < 0;
    });

    QVariantList entries;
    for (const QFileInfo& file : files)
    {
        const bool is_folder = file.isDir();
        const QString absPath = file.absoluteFilePath();
        const QStringList tags = tagsFor(absPath);
        const qint64 modMs = moment_for(file, QStringLiteral("modified")).toMSecsSinceEpoch();
        const qint64 creMs = moment_for(file, QStringLiteral("created")).toMSecsSinceEpoch();
        const qint64 addMs = moment_for(file, QStringLiteral("added")).toMSecsSinceEpoch();
        const QMimeType kind = kind_of(file);
        int itemCount = 0;
        const QString infoText = buildInfoText(file, is_folder, kind, itemCount);

        if (const auto launcher = launcher_in(file))
        {
            entries.append(QVariantMap{
                {QStringLiteral("name"), launcher->name},
                {QStringLiteral("path"), absPath},
                {QStringLiteral("icon"), launcher->icon},
                {QStringLiteral("genericIcon"), QStringLiteral("application-x-executable")},
                {QStringLiteral("isFolder"), false},
                {QStringLiteral("isLauncher"), true},
                {QStringLiteral("size"), file.size()},
                {QStringLiteral("itemCount"), 0},
                {QStringLiteral("infoText"), formatHumanSize(file.size())},
                {QStringLiteral("tags"), tags},
                {QStringLiteral("modifiedMs"), modMs},
                {QStringLiteral("createdMs"), creMs},
                {QStringLiteral("addedMs"), addMs},
            });
            continue;
        }
        entries.append(QVariantMap{
            {QStringLiteral("name"), file.fileName()},
            {QStringLiteral("path"), absPath},
            {QStringLiteral("icon"), is_folder ? QStringLiteral("folder") : kind.iconName()},
            {QStringLiteral("genericIcon"), is_folder ? QStringLiteral("folder") : kind.genericIconName()},
            {QStringLiteral("isFolder"), is_folder},
            {QStringLiteral("isLauncher"), false},
            {QStringLiteral("size"), is_folder ? qint64(0) : file.size()},
            {QStringLiteral("itemCount"), itemCount},
            {QStringLiteral("infoText"), infoText},
            {QStringLiteral("tags"), tags},
            {QStringLiteral("modifiedMs"), modMs},
            {QStringLiteral("createdMs"), creMs},
            {QStringLiteral("addedMs"), addMs},
        });
    }

    found = entries;
    emit entriesChanged();
}
