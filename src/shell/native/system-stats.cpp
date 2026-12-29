#include "system-stats.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace
{

constexpr double kBytesPerGiB = 1024.0 * 1024.0 * 1024.0;
constexpr double kKiBPerGiB = 1024.0 * 1024.0;
constexpr double kBytesPerGB = 1000.0 * 1000.0 * 1000.0;
constexpr int kStoragePollMs = 15000;

QString readTextFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return QString();
    }
    return QString::fromUtf8(file.readAll()).trimmed();
}

QString parentDiskName(const QString& deviceBasename)
{
    if (deviceBasename.isEmpty())
    {
        return QString();
    }
    const QString canonical = QFileInfo(QStringLiteral("/sys/class/block/") + deviceBasename).canonicalFilePath();
    if (canonical.isEmpty())
    {
        return deviceBasename;
    }
    if (QFileInfo::exists(canonical + QStringLiteral("/partition")))
    {
        return QFileInfo(canonical).dir().dirName();
    }
    return QFileInfo(canonical).fileName();
}

QString diskModelForDevice(const QString& deviceBasename)
{
    if (deviceBasename.isEmpty())
    {
        return QString();
    }
    const QString disk = parentDiskName(deviceBasename);
    if (!disk.isEmpty())
    {
        const QString model = readTextFile(QStringLiteral("/sys/class/block/") + disk + QStringLiteral("/device/model"));
        if (!model.isEmpty())
        {
            return model;
        }
    }
    return readTextFile(QStringLiteral("/sys/class/block/") + deviceBasename + QStringLiteral("/device/model"));
}

int mountPreferenceTier(const QString& mount)
{
    if (mount == QLatin1String("/"))
    {
        return 0;
    }
    if (mount.startsWith(QLatin1String("/mnt/")) || mount.startsWith(QLatin1String("/media/")) ||
        mount.startsWith(QLatin1String("/run/media/")))
    {
        return 1;
    }
    if (mount.startsWith(QLatin1String("/home/")))
    {
        return 3;
    }
    return 2;
}

bool isBetterMount(const QString& candidate, const QString& current)
{
    const int candTier = mountPreferenceTier(candidate);
    const int currTier = mountPreferenceTier(current);
    if (candTier != currTier)
    {
        return candTier < currTier;
    }
    return candidate.size() < current.size();
}

} // namespace

namespace SystemStatsUtil
{

CpuSample parseProcStatCpuLine(const QString& line)
{
    CpuSample sample;
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    const QStringList parts = line.trimmed().split(ws, Qt::SkipEmptyParts);
    if (parts.size() < 5 || parts[0] != QLatin1String("cpu"))
    {
        return sample;
    }

    quint64 total = 0;
    quint64 idle = 0;
    for (int i = 1; i < parts.size(); ++i)
    {
        bool ok = false;
        const quint64 value = parts[i].toULongLong(&ok);
        if (!ok)
        {
            return CpuSample{};
        }
        total += value;
        if (i == 4 || i == 5)
        {
            // Column 4 is idle, column 5 is iowait.
            idle += value;
        }
    }

    sample.idle = idle;
    sample.total = total;
    sample.valid = true;
    return sample;
}

double computeCpuPercent(const CpuSample& prev, const CpuSample& curr)
{
    if (!prev.valid || !curr.valid || curr.total <= prev.total)
    {
        return 0.0;
    }
    const quint64 totalDelta = curr.total - prev.total;
    const quint64 idleDelta = (curr.idle >= prev.idle) ? (curr.idle - prev.idle) : 0ULL;
    const double busy = static_cast<double>(totalDelta > idleDelta ? (totalDelta - idleDelta) : 0ULL);
    return std::clamp((busy / static_cast<double>(totalDelta)) * 100.0, 0.0, 100.0);
}

MemSample parseProcMeminfo(const QString& content)
{
    MemSample sample;
    bool hasTotal = false;
    bool hasAvailable = false;
    bool hasFree = false;
    double totalKb = 0.0;
    double availableKb = 0.0;
    double freeKb = 0.0;

    static const QRegularExpression ws(QStringLiteral("\\s+"));
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& line : lines)
    {
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
        {
            continue;
        }
        const QString key = line.left(colon).trimmed();
        const QString rest = line.mid(colon + 1).trimmed();
        const QString numStr = rest.split(ws, Qt::SkipEmptyParts).value(0);
        bool ok = false;
        const double val = numStr.toDouble(&ok);
        if (!ok)
        {
            continue;
        }
        if (key == QLatin1String("MemTotal"))
        {
            totalKb = val;
            hasTotal = true;
        }
        else if (key == QLatin1String("MemAvailable"))
        {
            availableKb = val;
            hasAvailable = true;
        }
        else if (key == QLatin1String("MemFree"))
        {
            freeKb = val;
            hasFree = true;
        }
    }

    if (!hasTotal || totalKb <= 0.0)
    {
        return sample;
    }
    const double availKb = hasAvailable ? availableKb : (hasFree ? freeKb : 0.0);
    const double usedKb = std::max(0.0, totalKb - availKb);
    sample.totalGb = totalKb / kKiBPerGiB;
    sample.usedGb = usedKb / kKiBPerGiB;
    sample.percent = std::clamp((usedKb / totalKb) * 100.0, 0.0, 100.0);
    sample.valid = true;
    return sample;
}

} // namespace SystemStatsUtil

SystemStats::SystemStats(QObject* parent) : QObject(parent)
{
    pollTimer.setInterval(pollIntervalMs);
    connect(&pollTimer, &QTimer::timeout, this, &SystemStats::sampleAll);

    storageTimer.setInterval(kStoragePollMs);
    connect(&storageTimer, &QTimer::timeout, this, &SystemStats::refreshStorage);
}

void SystemStats::setActive(bool enabled)
{
    if (isActive == enabled)
    {
        return;
    }
    isActive = enabled;
    if (isActive)
    {
        discoverSensors();
        sampleAll();
        refreshStorage();
        pollTimer.start();
        storageTimer.start();
    }
    else
    {
        pollTimer.stop();
        storageTimer.stop();
    }
    emit activeChanged();
}

void SystemStats::setIntervalMs(int ms)
{
    const int clamped = std::clamp(ms, 500, 60000);
    if (pollIntervalMs == clamped)
    {
        return;
    }
    pollIntervalMs = clamped;
    pollTimer.setInterval(pollIntervalMs);
    emit intervalMsChanged();
}

void SystemStats::refreshNow()
{
    discoverSensors();
    sampleAll();
}

void SystemStats::discoverSensors()
{
    if (sensorsDiscovered)
    {
        return;
    }
    sensorsDiscovered = true;

    // CPU temperature sensor: prefer k10temp / coretemp / zenpower, fallback acpitz.
    QString fallbackCpuTemp;
    const QDir hwmonDir(QStringLiteral("/sys/class/hwmon"));
    for (const QString& entry : hwmonDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
    {
        const QString dirPath = hwmonDir.filePath(entry);
        const QString name = readTextFile(dirPath + QStringLiteral("/name")).toLower();
        const QString temp1 = dirPath + QStringLiteral("/temp1_input");
        if (!QFileInfo::exists(temp1))
        {
            continue;
        }
        if (name == QLatin1String("k10temp") || name == QLatin1String("coretemp") ||
            name.startsWith(QLatin1String("zenpower")))
        {
            cpuTempPath = temp1;
            break;
        }
        if (fallbackCpuTemp.isEmpty() && name == QLatin1String("acpitz"))
        {
            fallbackCpuTemp = temp1;
        }
    }
    if (cpuTempPath.isEmpty())
    {
        cpuTempPath = fallbackCpuTemp;
    }

    // GPU sensor: prefer boot_vga DRM card.
    const QDir drmDir(QStringLiteral("/sys/class/drm"));
    static const QRegularExpression cardRe(QStringLiteral("^card[0-9]+$"));
    QString fallbackCard;
    for (const QString& entry : drmDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
    {
        if (!cardRe.match(entry).hasMatch())
        {
            continue;
        }
        const QString devPath = drmDir.filePath(entry) + QStringLiteral("/device");
        if (!QFileInfo::exists(devPath + QStringLiteral("/gpu_busy_percent")))
        {
            continue;
        }
        if (readTextFile(devPath + QStringLiteral("/boot_vga")) == QLatin1String("1"))
        {
            gpuDevicePath = devPath;
            break;
        }
        if (fallbackCard.isEmpty())
        {
            fallbackCard = devPath;
        }
    }
    if (gpuDevicePath.isEmpty())
    {
        gpuDevicePath = fallbackCard;
    }

    if (!gpuDevicePath.isEmpty())
    {
        const QDir gpuHwmon(gpuDevicePath + QStringLiteral("/hwmon"));
        for (const QString& entry : gpuHwmon.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        {
            const QString temp1 = gpuHwmon.filePath(entry) + QStringLiteral("/temp1_input");
            if (QFileInfo::exists(temp1))
            {
                gpuTempPath = temp1;
                break;
            }
        }
    }
}

double SystemStats::readCpuTemp() const
{
    if (cpuTempPath.isEmpty())
    {
        return -1.0;
    }
    bool ok = false;
    const double milli = readTextFile(cpuTempPath).toDouble(&ok);
    return (ok && milli > 0.0) ? (milli / 1000.0) : -1.0;
}

void SystemStats::readGpuStats()
{
    if (gpuDevicePath.isEmpty())
    {
        mGpuPercent = -1.0;
        mGpuTempC = -1.0;
        mGpuVramUsedGb = 0.0;
        mGpuVramTotalGb = 0.0;
        mGpuVramPercent = 0.0;
        return;
    }

    bool busyOk = false;
    const double busy = readTextFile(gpuDevicePath + QStringLiteral("/gpu_busy_percent")).toDouble(&busyOk);
    mGpuPercent = busyOk ? std::clamp(busy, 0.0, 100.0) : -1.0;

    if (!gpuTempPath.isEmpty())
    {
        bool tempOk = false;
        const double milli = readTextFile(gpuTempPath).toDouble(&tempOk);
        mGpuTempC = (tempOk && milli > 0.0) ? (milli / 1000.0) : -1.0;
    }
    else
    {
        mGpuTempC = -1.0;
    }

    bool usedOk = false;
    bool totalOk = false;
    const double vramUsed = readTextFile(gpuDevicePath + QStringLiteral("/mem_info_vram_used")).toDouble(&usedOk);
    const double vramTotal = readTextFile(gpuDevicePath + QStringLiteral("/mem_info_vram_total")).toDouble(&totalOk);
    if (usedOk && totalOk && vramTotal > 0.0)
    {
        mGpuVramUsedGb = vramUsed / kBytesPerGiB;
        mGpuVramTotalGb = vramTotal / kBytesPerGiB;
        mGpuVramPercent = std::clamp((vramUsed / vramTotal) * 100.0, 0.0, 100.0);
    }
    else
    {
        mGpuVramUsedGb = 0.0;
        mGpuVramTotalGb = 0.0;
        mGpuVramPercent = 0.0;
    }
}

void SystemStats::sampleAll()
{
    // CPU utilization from /proc/stat first line.
    const QString statText = readTextFile(QStringLiteral("/proc/stat"));
    const QString firstLine = statText.section(QLatin1Char('\n'), 0, 0);
    const SystemStatsUtil::CpuSample curr = SystemStatsUtil::parseProcStatCpuLine(firstLine);
    if (curr.valid)
    {
        if (prevCpuSample.valid)
        {
            mCpuPercent = SystemStatsUtil::computeCpuPercent(prevCpuSample, curr);
        }
        prevCpuSample = curr;
    }

    mCpuTempC = readCpuTemp();

    const SystemStatsUtil::MemSample mem = SystemStatsUtil::parseProcMeminfo(readTextFile(QStringLiteral("/proc/meminfo")));
    if (mem.valid)
    {
        mMemoryUsedGb = mem.usedGb;
        mMemoryTotalGb = mem.totalGb;
        mMemoryPercent = mem.percent;
    }

    readGpuStats();
    emit updated();
}

void SystemStats::refreshStorage()
{
    static const QSet<QString> excludedFs = {
        QStringLiteral("tmpfs"),
        QStringLiteral("devtmpfs"),
        QStringLiteral("proc"),
        QStringLiteral("sysfs"),
        QStringLiteral("cgroup"),
        QStringLiteral("cgroup2"),
        QStringLiteral("squashfs"),
        QStringLiteral("overlay"),
        QStringLiteral("efivarfs"),
        QStringLiteral("ramfs"),
        QStringLiteral("autofs"),
        QStringLiteral("fusectl"),
        QStringLiteral("debugfs"),
        QStringLiteral("tracefs"),
        QStringLiteral("securityfs"),
        QStringLiteral("pstore"),
        QStringLiteral("mqueue"),
        QStringLiteral("hugetlbfs"),
        QStringLiteral("configfs"),
        QStringLiteral("bpf"),
        QStringLiteral("nsfs"),
        QStringLiteral("swap"),
        QStringLiteral("iso9660"),
        QStringLiteral("cifs"),
        QStringLiteral("smb3"),
        QStringLiteral("nfs"),
        QStringLiteral("nfs4"),
        QStringLiteral("sshfs"),
        QStringLiteral("fuse.sshfs"),
        QStringLiteral("davfs"),
        QStringLiteral("glusterfs"),
        QStringLiteral("ceph"),
        QStringLiteral("9p"),
    };

    struct VolumeRecord
    {
        QString canonicalDevice;
        QString deviceBasename;
        QString mountPoint;
        QString fsType;
        QString label;
        qint64 total = 0;
        qint64 available = 0;
    };

    QMap<QString, VolumeRecord> byDevice;
    for (const QStorageInfo& vol : QStorageInfo::mountedVolumes())
    {
        if (!vol.isValid() || !vol.isReady() || vol.bytesTotal() <= 0)
        {
            continue;
        }
        const QString fs = QString::fromLatin1(vol.fileSystemType()).toLower();
        if (excludedFs.contains(fs))
        {
            continue;
        }
        const QString rawDev = QString::fromLocal8Bit(vol.device());
        if (!rawDev.startsWith(QLatin1String("/dev/")))
        {
            continue;
        }
        const QString canonical = QFileInfo(rawDev).canonicalFilePath();
        const QString devPath = canonical.isEmpty() ? rawDev : canonical;
        const QString devName = QFileInfo(devPath).fileName();
        if (devName.startsWith(QLatin1String("loop")) || devName.startsWith(QLatin1String("zram")) ||
            devName.startsWith(QLatin1String("ram")) || devName.startsWith(QLatin1String("sr")))
        {
            continue;
        }
        const QString mount = vol.rootPath();
        if (mount == QLatin1String("/boot/efi") || mount == QLatin1String("/efi") || mount == QLatin1String("/boot") ||
            mount.startsWith(QLatin1String("/var/lib/snapd/")) || mount.startsWith(QLatin1String("/snap/")) ||
            mount.startsWith(QLatin1String("/run/docker/")) || mount.startsWith(QLatin1String("/run/credentials/")))
        {
            continue;
        }
        if (byDevice.contains(devPath) && !isBetterMount(mount, byDevice[devPath].mountPoint))
        {
            continue;
        }

        VolumeRecord rec;
        rec.canonicalDevice = devPath;
        rec.deviceBasename = devName;
        rec.mountPoint = mount;
        rec.fsType = fs;
        rec.label = vol.name().trimmed();
        rec.total = vol.bytesTotal();
        rec.available = vol.bytesAvailable();
        byDevice.insert(devPath, rec);
    }

    QList<QVariantMap> entries;
    for (auto it = byDevice.cbegin(); it != byDevice.cend(); ++it)
    {
        const VolumeRecord& rec = it.value();
        const bool isStartup = (rec.mountPoint == QLatin1String("/"));
        const QString model = diskModelForDevice(rec.deviceBasename);
        const QString name = !rec.label.isEmpty() ? rec.label : (!model.isEmpty() ? model : rec.deviceBasename);
        const qint64 used = std::max<qint64>(0, rec.total - rec.available);

        QVariantMap map;
        map.insert(QStringLiteral("name"), name);
        map.insert(QStringLiteral("model"), model);
        map.insert(QStringLiteral("mount_point"), rec.mountPoint);
        map.insert(QStringLiteral("fs_type"), rec.fsType);
        map.insert(QStringLiteral("device"), rec.canonicalDevice);
        map.insert(QStringLiteral("is_startup"), isStartup);
        map.insert(QStringLiteral("total_gb"), rec.total > 0 ? rec.total / kBytesPerGB : 0.0);
        map.insert(QStringLiteral("available_gb"), rec.available > 0 ? rec.available / kBytesPerGB : 0.0);
        map.insert(QStringLiteral("used_gb"), used > 0 ? used / kBytesPerGB : 0.0);
        map.insert(QStringLiteral("used_fraction"), rec.total > 0 ? static_cast<double>(used) / rec.total : 0.0);
        entries.append(map);
    }

    std::sort(entries.begin(), entries.end(), [](const QVariantMap& a, const QVariantMap& b) {
        const bool aStart = a.value(QStringLiteral("is_startup")).toBool();
        const bool bStart = b.value(QStringLiteral("is_startup")).toBool();
        if (aStart != bStart)
        {
            return aStart;
        }
        const double aTotal = a.value(QStringLiteral("total_gb")).toDouble();
        const double bTotal = b.value(QStringLiteral("total_gb")).toDouble();
        if (aTotal != bTotal)
        {
            return aTotal > bTotal;
        }
        return a.value(QStringLiteral("name")).toString().localeAwareCompare(
                   b.value(QStringLiteral("name")).toString()) < 0;
    });

    QVariantList result;
    result.reserve(entries.size());
    for (const QVariantMap& map : entries)
    {
        result.append(map);
    }
    mStorageVolumes = result;
    emit storageUpdated();
}
