#include "desktop-volumes.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QVariantMap>
#include <algorithm>
#include <unistd.h>

namespace
{

constexpr qint64 kMaxFinderJsonBytes = 4 * 1024 * 1024;
constexpr int kPollIntervalMs = 3000;

QString unescapeMountField(const QString& raw)
{
    QString out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i)
    {
        if (raw[i] == QLatin1Char('\\') && i + 3 < raw.size())
        {
            const QString oct = raw.mid(i + 1, 3);
            bool ok = false;
            const uint code = oct.toUInt(&ok, 8);
            if (ok && code <= 0xFF)
            {
                out.append(QChar(code));
                i += 3;
                continue;
            }
        }
        out.append(raw[i]);
    }
    return out;
}

QString sanitizeLabel(const QString& raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw)
    {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7F)
        {
            continue;
        }
        out.append(ch);
    }
    return out.trimmed();
}

bool isVirtualFsType(const QString& fsType)
{
    static const QSet<QString> kIgnored = {
        QStringLiteral("proc"),
        QStringLiteral("sysfs"),
        QStringLiteral("devtmpfs"),
        QStringLiteral("devpts"),
        QStringLiteral("tmpfs"),
        QStringLiteral("cgroup"),
        QStringLiteral("cgroup2"),
        QStringLiteral("squashfs"),
        QStringLiteral("overlay"),
        QStringLiteral("pstore"),
        QStringLiteral("efivarfs"),
        QStringLiteral("bpf"),
        QStringLiteral("securityfs"),
        QStringLiteral("tracefs"),
        QStringLiteral("debugfs"),
        QStringLiteral("configfs"),
        QStringLiteral("fusectl"),
        QStringLiteral("hugetlbfs"),
        QStringLiteral("mqueue"),
        QStringLiteral("binfmt_misc"),
        QStringLiteral("nsfs"),
        QStringLiteral("fuse.portal"),
        QStringLiteral("fuse.gvfsd-fuse"),
        QStringLiteral("ramfs"),
        QStringLiteral("rpc_pipefs"),
        QStringLiteral("sunrpc"),
        QStringLiteral("autofs"),
    };
    return kIgnored.contains(fsType);
}

bool isNetworkFsType(const QString& fsType)
{
    static const QSet<QString> kNet = {
        QStringLiteral("cifs"),
        QStringLiteral("smb3"),
        QStringLiteral("smbfs"),
        QStringLiteral("nfs"),
        QStringLiteral("nfs4"),
        QStringLiteral("sshfs"),
        QStringLiteral("fuse.sshfs"),
        QStringLiteral("davfs"),
        QStringLiteral("fuse.davfs"),
        QStringLiteral("afpfs"),
        QStringLiteral("9p"),
        QStringLiteral("ceph"),
        QStringLiteral("glusterfs"),
        QStringLiteral("fuse.rclone"),
    };
    return kNet.contains(fsType);
}

bool isOpticalMount(const QString& device, const QString& fsType)
{
    return fsType == QLatin1String("iso9660") || fsType == QLatin1String("udf") ||
           device.startsWith(QLatin1String("/dev/sr"));
}

int volumeSortTier(const DesktopVolumeEntry& entry)
{
    if (entry.volumeKind == QLatin1String("hard_disk"))
    {
        return 0;
    }
    if (entry.volumeKind == QLatin1String("external_disk"))
    {
        return 1;
    }
    if (entry.volumeKind == QLatin1String("optical_disk"))
    {
        return 2;
    }
    return 3;
}

QString resolveLabel(const QString& path, const QString& fallback, const QMap<QString, QString>& customLabels)
{
    const auto it = customLabels.constFind(path);
    if (it != customLabels.cend())
    {
        const QString custom = sanitizeLabel(it.value());
        if (!custom.isEmpty())
        {
            return custom;
        }
    }
    const QString cleanedFallback = sanitizeLabel(fallback);
    return cleanedFallback.isEmpty() ? path : cleanedFallback;
}

QString friendlyGvfsName(const QString& entryName)
{
    static const QRegularExpression kShareRe(QStringLiteral("(?:^|,)share=([^,]+)"));
    static const QRegularExpression kHostRe(QStringLiteral("(?:^|,)host=([^,]+)"));
    static const QRegularExpression kServerRe(QStringLiteral("(?:^|,)server=([^,]+)"));

    const int colon = entryName.indexOf(QLatin1Char(':'));
    const QString params = colon >= 0 ? entryName.mid(colon + 1) : entryName;

    const auto shareMatch = kShareRe.match(params);
    if (shareMatch.hasMatch())
    {
        const QString val = sanitizeLabel(shareMatch.captured(1));
        if (!val.isEmpty())
        {
            return val;
        }
    }
    const auto serverMatch = kServerRe.match(params);
    if (serverMatch.hasMatch())
    {
        const QString val = sanitizeLabel(serverMatch.captured(1));
        if (!val.isEmpty())
        {
            return val;
        }
    }
    const auto hostMatch = kHostRe.match(params);
    if (hostMatch.hasMatch())
    {
        const QString val = sanitizeLabel(hostMatch.captured(1));
        if (!val.isEmpty())
        {
            return val;
        }
    }
    return sanitizeLabel(entryName);
}

bool probeSysfsRemovable(const QString& device)
{
    if (!device.startsWith(QLatin1String("/dev/")))
    {
        return false;
    }
    const QString parent = blockDeviceParentName(device);
    if (parent.isEmpty() || parent.contains(QLatin1Char('/')) || parent.contains(QStringLiteral("..")))
    {
        return false;
    }

    const QString sysBlock = QStringLiteral("/sys/block/") + parent;
    QFile remFile(sysBlock + QStringLiteral("/removable"));
    if (remFile.open(QIODevice::ReadOnly))
    {
        if (remFile.readAll().trimmed() == "1")
        {
            return true;
        }
    }

    // External USB SSDs/HDDs commonly report removable == 0; check bus path.
    const QString canon = QFileInfo(sysBlock).canonicalFilePath();
    return canon.contains(QLatin1String("/usb"));
}

QString formatFreeBytes(qint64 bytes)
{
    if (bytes <= 0) return {};
    const double b = static_cast<double>(bytes);
    if (b >= 1000.0 * 1000.0 * 1000.0 * 1000.0)
        return QStringLiteral("%1 TB free").arg(b / (1000.0 * 1000.0 * 1000.0 * 1000.0), 0, 'f', 1);
    if (b >= 1000.0 * 1000.0 * 1000.0)
        return QStringLiteral("%1 GB free").arg(b / (1000.0 * 1000.0 * 1000.0), 0, 'f', 0);
    if (b >= 1000.0 * 1000.0)
        return QStringLiteral("%1 MB free").arg(b / (1000.0 * 1000.0), 0, 'f', 0);
    return QStringLiteral("%1 KB free").arg(b / 1000.0, 0, 'f', 0);
}

QVariantMap entryToVariant(const DesktopVolumeEntry& entry)
{
    QVariantMap map;
    map.insert(QStringLiteral("name"), entry.name);
    map.insert(QStringLiteral("path"), entry.path);
    map.insert(QStringLiteral("icon"), entry.icon);
    map.insert(QStringLiteral("genericIcon"), entry.genericIcon);
    map.insert(QStringLiteral("isFolder"), true);
    map.insert(QStringLiteral("isLauncher"), false);
    map.insert(QStringLiteral("isVolume"), true);
    map.insert(QStringLiteral("volumeKind"), entry.volumeKind);
    map.insert(QStringLiteral("device"), entry.device);
    map.insert(QStringLiteral("ejectable"), entry.ejectable);
    if (entry.volumeKind != QLatin1String("connected_server") && QFileInfo::exists(entry.path))
    {
        const QStorageInfo st(entry.path);
        if (st.isValid() && st.isReady() && st.bytesTotal() > 0)
        {
            map.insert(QStringLiteral("infoText"), formatFreeBytes(st.bytesAvailable()));
        }
    }
    return map;
}

} // namespace

QString blockDeviceParentName(const QString& devicePath)
{
    QString name = devicePath.trimmed();
    if (name.startsWith(QLatin1String("/dev/")))
    {
        name = name.mid(5);
    }
    if (name.isEmpty() || name.contains(QLatin1Char('/')))
    {
        return {};
    }

    static const QRegularExpression kNvmeMmcRe(QStringLiteral("^((?:nvme\\d+n\\d+|mmcblk\\d+|loop\\d+))p\\d+$"));
    const auto nm = kNvmeMmcRe.match(name);
    if (nm.hasMatch())
    {
        return nm.captured(1);
    }

    static const QRegularExpression kDiskPartRe(QStringLiteral("^([a-z]+)\\d+$"));
    const auto dp = kDiskPartRe.match(name);
    if (dp.hasMatch() && !dp.captured(1).startsWith(QLatin1String("sr")))
    {
        return dp.captured(1);
    }

    return name;
}

QMap<QString, QString> loadFinderCustomLabels(const QString& jsonPath)
{
    QMap<QString, QString> labels;
    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return labels;
    }
    if (file.size() > kMaxFinderJsonBytes)
    {
        return labels;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return labels;
    }
    const QJsonObject customObj = doc.object().value(QStringLiteral("custom_labels")).toObject();
    for (auto it = customObj.constBegin(); it != customObj.constEnd(); ++it)
    {
        const QString key = QDir::cleanPath(it.key());
        const QString val = sanitizeLabel(it.value().toString());
        if (!key.isEmpty() && !val.isEmpty())
        {
            labels.insert(key, val);
        }
    }
    return labels;
}

QVector<DesktopVolumeEntry> parseDesktopVolumes(
    const QString& procMountsText,
    const QString& homeDir,
    const QMap<QString, QString>& customLabels,
    const QStringList& gvfsEntries,
    const QString& gvfsRoot,
    const std::function<bool(const QString& device)>& isRemovableDevice)
{
    const QString cleanedHome = QDir::cleanPath(homeDir);
    const QString gdrivePath = QDir::cleanPath(cleanedHome + QStringLiteral("/Google Drive"));
    const QString onedrivePath = QDir::cleanPath(cleanedHome + QStringLiteral("/OneDrive"));

    QMap<QString, DesktopVolumeEntry> byPath;

    // Always include root "/" as a hard disk.
    DesktopVolumeEntry rootEntry;
    rootEntry.path = QStringLiteral("/");
    rootEntry.name = resolveLabel(rootEntry.path, QStringLiteral("Macintosh HD"), customLabels);
    rootEntry.icon = QStringLiteral("drive-harddisk-root");
    rootEntry.genericIcon = QStringLiteral("drive-harddisk");
    rootEntry.volumeKind = QStringLiteral("hard_disk");
    rootEntry.ejectable = false;
    byPath.insert(rootEntry.path, rootEntry);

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

        if (mountPoint.isEmpty() || mountPoint == QLatin1String("/"))
        {
            continue;
        }
        if (isVirtualFsType(fsType))
        {
            continue;
        }

        const bool inMnt = mountPoint.startsWith(QLatin1String("/mnt/"));
        const bool inMedia = mountPoint.startsWith(QLatin1String("/media/"));
        const bool inRunMedia = mountPoint.startsWith(QLatin1String("/run/media/"));
        const bool isNet = isNetworkFsType(fsType);
        const bool isOptical = isOpticalMount(device, fsType);

        if (!inMnt && !inMedia && !inRunMedia && !isNet && !isOptical)
        {
            continue;
        }
        if (fsType == QLatin1String("fuse.rclone") && (mountPoint == gdrivePath || mountPoint == onedrivePath))
        {
            continue;
        }
        if (byPath.contains(mountPoint))
        {
            continue;
        }

        DesktopVolumeEntry entry;
        entry.path = mountPoint;
        entry.device = device;
        entry.name = resolveLabel(mountPoint, QFileInfo(mountPoint).fileName(), customLabels);

        if (isOptical)
        {
            entry.volumeKind = QStringLiteral("optical_disk");
            entry.icon = QStringLiteral("media-optical");
            entry.genericIcon = QStringLiteral("drive-optical");
            entry.ejectable = true;
        }
        else if (isNet)
        {
            entry.volumeKind = QStringLiteral("connected_server");
            entry.icon = QStringLiteral("network-server");
            entry.genericIcon = QStringLiteral("folder-remote");
            entry.ejectable = true;
        }
        else if (inMedia || inRunMedia || (isRemovableDevice && isRemovableDevice(device)))
        {
            entry.volumeKind = QStringLiteral("external_disk");
            entry.icon = QStringLiteral("drive-removable-media");
            entry.genericIcon = QStringLiteral("drive-harddisk");
            entry.ejectable = true;
        }
        else
        {
            entry.volumeKind = QStringLiteral("hard_disk");
            entry.icon = QStringLiteral("drive-harddisk");
            entry.genericIcon = QStringLiteral("drive-harddisk");
            entry.ejectable = false;
        }

        byPath.insert(mountPoint, entry);
    }

    // GVFS user mounts (MTP/iPod/camera devices and smb/sftp/dav/nfs shares).
    if (!gvfsRoot.isEmpty() && !gvfsEntries.isEmpty())
    {
        const QString cleanRoot = QDir::cleanPath(gvfsRoot);
        for (const QString& entryName : gvfsEntries)
        {
            if (entryName.isEmpty() || entryName == QLatin1String(".") || entryName == QLatin1String(".."))
            {
                continue;
            }
            const QString fullPath = QDir::cleanPath(cleanRoot + QLatin1Char('/') + entryName);
            if (byPath.contains(fullPath))
            {
                continue;
            }

            DesktopVolumeEntry entry;
            entry.path = fullPath;
            entry.name = resolveLabel(fullPath, friendlyGvfsName(entryName), customLabels);

            if (entryName.startsWith(QLatin1String("mtp:")) || entryName.startsWith(QLatin1String("gphoto2:")) ||
                entryName.startsWith(QLatin1String("afc:")))
            {
                entry.volumeKind = QStringLiteral("optical_disk");
                entry.icon = QStringLiteral("multimedia-player");
                entry.genericIcon = QStringLiteral("drive-removable-media");
                entry.ejectable = true;
                byPath.insert(fullPath, entry);
            }
            else if (entryName.startsWith(QLatin1String("smb-share:")) ||
                     entryName.startsWith(QLatin1String("sftp:")) || entryName.startsWith(QLatin1String("ftp:")) ||
                     entryName.startsWith(QLatin1String("dav:")) || entryName.startsWith(QLatin1String("davs:")) ||
                     entryName.startsWith(QLatin1String("nfs:")) || entryName.startsWith(QLatin1String("afp:")))
            {
                entry.volumeKind = QStringLiteral("connected_server");
                entry.icon = QStringLiteral("network-server");
                entry.genericIcon = QStringLiteral("folder-remote");
                entry.ejectable = true;
                byPath.insert(fullPath, entry);
            }
        }
    }

    QVector<DesktopVolumeEntry> out;
    out.reserve(byPath.size());
    for (auto it = byPath.cbegin(); it != byPath.cend(); ++it)
    {
        out.push_back(it.value());
    }

    std::sort(out.begin(), out.end(), [](const DesktopVolumeEntry& a, const DesktopVolumeEntry& b) {
        const int tierA = volumeSortTier(a);
        const int tierB = volumeSortTier(b);
        if (tierA != tierB)
        {
            return tierA < tierB;
        }
        if (tierA == 0)
        {
            const bool aRoot = (a.path == QLatin1String("/"));
            const bool bRoot = (b.path == QLatin1String("/"));
            if (aRoot != bRoot)
            {
                return aRoot;
            }
        }
        const QString la = a.name.toLower();
        const QString lb = b.name.toLower();
        if (la != lb)
        {
            return la < lb;
        }
        return a.path < b.path;
    });

    return out;
}

DesktopVolumes::DesktopVolumes(QObject* parent) : QObject(parent)
{
    m_configDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/mavernix");
    m_finderJsonPath = m_configDir + QStringLiteral("/finder.json");

    m_timer.setInterval(kPollIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &DesktopVolumes::refresh);

    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        ensureConfigWatched();
        if (m_active)
        {
            refresh();
        }
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString&) {
        ensureConfigWatched();
        if (m_active)
        {
            refresh();
        }
    });
}

bool DesktopVolumes::active() const
{
    return m_active;
}

void DesktopVolumes::setActive(bool active)
{
    if (m_active == active)
    {
        return;
    }
    m_active = active;
    emit activeChanged();

    if (m_active)
    {
        ensureConfigWatched();
        refresh();
        m_timer.start();
    }
    else
    {
        m_timer.stop();
        if (!m_volumes.isEmpty())
        {
            m_volumes.clear();
            emit volumesChanged();
        }
    }
}

QVariantList DesktopVolumes::volumes() const
{
    return m_volumes;
}

void DesktopVolumes::ensureConfigWatched()
{
    if (QFileInfo::exists(m_configDir) && !m_watcher.directories().contains(m_configDir))
    {
        m_watcher.addPath(m_configDir);
    }
    if (QFileInfo::exists(m_finderJsonPath) && !m_watcher.files().contains(m_finderJsonPath))
    {
        m_watcher.addPath(m_finderJsonPath);
    }
}

void DesktopVolumes::refresh()
{
    QFile mountsFile(QStringLiteral("/proc/mounts"));
    QString procMountsText;
    if (mountsFile.open(QIODevice::ReadOnly))
    {
        procMountsText = QString::fromUtf8(mountsFile.readAll());
    }

    const QMap<QString, QString> customLabels = loadFinderCustomLabels(m_finderJsonPath);

    const QString gvfsRoot = QStringLiteral("/run/user/%1/gvfs").arg(static_cast<qulonglong>(::getuid()));
    QStringList gvfsEntries;
    const QDir gvfsDir(gvfsRoot);
    if (gvfsDir.exists())
    {
        gvfsEntries = gvfsDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    }

    const QVector<DesktopVolumeEntry> entries =
        parseDesktopVolumes(procMountsText, QDir::homePath(), customLabels, gvfsEntries, gvfsRoot,
                            probeSysfsRemovable);

    QVariantList next;
    next.reserve(entries.size());
    for (const DesktopVolumeEntry& entry : entries)
    {
        next.append(entryToVariant(entry));
    }

    if (next != m_volumes)
    {
        m_volumes = next;
        emit volumesChanged();
    }
}

void DesktopVolumes::eject(const QString& mountPath, const QString& device)
{
    const QString cleanedPath = QDir::cleanPath(mountPath);
    if (cleanedPath.isEmpty() || cleanedPath == QLatin1String("/") || !cleanedPath.startsWith(QLatin1Char('/')) ||
        cleanedPath.contains(QStringLiteral("..")))
    {
        return;
    }

    const bool useUdisks = device.startsWith(QLatin1String("/dev/")) && !device.contains(QStringLiteral("..")) &&
                           !cleanedPath.startsWith(QLatin1String("/run/user/"));

    auto* proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc, device, useUdisks](int exitCode, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (useUdisks && status == QProcess::NormalExit && exitCode == 0 &&
            device.startsWith(QLatin1String("/dev/sr")))
        {
            QProcess::startDetached(QStringLiteral("eject"), {device});
        }
        refresh();
    });
    connect(proc, &QProcess::errorOccurred, this, [proc](QProcess::ProcessError) {
        proc->deleteLater();
    });

    if (useUdisks)
    {
        proc->start(QStringLiteral("udisksctl"), {QStringLiteral("unmount"), QStringLiteral("-b"), device});
    }
    else
    {
        proc->start(QStringLiteral("gio"), {QStringLiteral("mount"), QStringLiteral("-u"), cleanedPath});
    }
}
