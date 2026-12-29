#include "machine.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMap>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QStorageInfo>
#include <QSysInfo>

#include <algorithm>
#include <cmath>

// --- Reading small files ---------------------------------------------------------

// A whole file as text, without the white space around it; empty if it
// cannot be read.
static QString file_text(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return QString();
    }
    return QString::fromUtf8(file.readAll()).trimmed();
}

// The lines of a file; none if it cannot be read.
static QStringList file_lines(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return QStringList();
    }
    return QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
}

// A file of lines "KEY<separator>VALUE" as a table. Of a key that comes
// more than once the first value is kept (/proc/cpuinfo repeats its keys
// for every processor core). Quotes around a value are taken off.
static QMap<QString, QString> key_value_file(const QString& path, QChar separator)
{
    QMap<QString, QString> table;
    for (const QString& line : file_lines(path))
    {
        const int at = line.indexOf(separator);
        if (at < 0)
        {
            continue;
        }
        const QString key = line.left(at).trimmed();
        QString value = line.mid(at + 1).trimmed();
        if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
        {
            value = value.mid(1, value.size() - 2);
        }
        if (!table.contains(key))
        {
            table.insert(key, value);
        }
    }
    return table;
}

// A number with at most two places after the point and no zeros at its
// end: 2.1, 1.96, 3.
static QString short_number(double number)
{
    QString text = QString::number(number, 'f', 2);
    while (text.endsWith(QLatin1Char('0')))
    {
        text.chop(1);
    }
    if (text.endsWith(QLatin1Char('.')))
    {
        text.chop(1);
    }
    return text;
}

static const double bytes_in_a_gigabyte = 1024.0 * 1024.0 * 1024.0;

// --- Processor ---------------------------------------------------------------------

// A processor's name as its maker writes it into the chip, made short:
// "13th Gen Intel(R) Core(TM) i5-13420H" becomes "Intel Core i5-13420H",
// "AMD Ryzen 7 5800X 8-Core Processor" becomes "AMD Ryzen 7 5800X".
static QString short_processor_name(QString name)
{
    // The speed, where the name carries it, is told apart from the name.
    name.remove(QRegularExpression(QStringLiteral("@.*$")));
    name.remove(QRegularExpression(QStringLiteral("\\((R|TM|tm|r)\\)")));
    name.remove(QRegularExpression(QStringLiteral("\\b\\d+(st|nd|rd|th) Gen\\b")));
    name.remove(QRegularExpression(QStringLiteral("\\b\\d+-Core\\b")));
    name.remove(QRegularExpression(QStringLiteral("\\b(CPU|Processor)\\b")));
    return name.simplified();
}

// The processor's speed in gigahertz, or 0 if it cannot be found. In
// this order: the speed the maker wrote into the name ("@ 1.80GHz"), the
// speed the chip is rated for without its short bursts, the highest speed
// it can reach.
static double processor_gigahertz(const QString& full_name)
{
    const QRegularExpressionMatch in_name =
        QRegularExpression(QStringLiteral("@\\s*([0-9.]+)\\s*GHz")).match(full_name);
    if (in_name.hasMatch())
    {
        return in_name.captured(1).toDouble();
    }

    // Both files hold kilohertz.
    const double kilohertz_in_a_gigahertz = 1000000.0;
    const QString speed_folder = QStringLiteral("/sys/devices/system/cpu/cpu0/cpufreq/");
    for (const char* file : {"base_frequency", "cpuinfo_max_freq"})
    {
        const double kilohertz = file_text(speed_folder + QLatin1String(file)).toDouble();
        if (kilohertz > 0)
        {
            return kilohertz / kilohertz_in_a_gigahertz;
        }
    }
    return 0;
}

// How many processors are plugged into the board (not cores: chips).
static int processor_count()
{
    QSet<QString> chips;
    for (const QString& line : file_lines(QStringLiteral("/proc/cpuinfo")))
    {
        if (line.startsWith(QLatin1String("physical id")))
        {
            chips.insert(line.section(QLatin1Char(':'), 1).trimmed());
        }
    }
    return chips.isEmpty() ? 1 : chips.size();
}

QString Machine::processor() const
{
    const QMap<QString, QString> facts = key_value_file(QStringLiteral("/proc/cpuinfo"), QLatin1Char(':'));
    // "model name" on PCs; ARM boards say "Model" or "Hardware" or nothing.
    QString full_name = facts.value(QStringLiteral("model name"));
    if (full_name.isEmpty())
    {
        full_name = facts.value(QStringLiteral("Model"), facts.value(QStringLiteral("Hardware")));
    }
    if (full_name.isEmpty())
    {
        return QString();
    }

    QString line = short_processor_name(full_name);
    const double gigahertz = processor_gigahertz(full_name);
    if (gigahertz > 0)
    {
        line = short_number(gigahertz) + QStringLiteral(" GHz ") + line;
    }
    const int count = processor_count();
    if (count > 1)
    {
        line = QString::number(count) + QStringLiteral(" × ") + line;
    }
    return line;
}

// --- Memory ------------------------------------------------------------------------

// What the board's own description says about the memory modules. udev
// reads it at boot (it needs root for that) and leaves notes any user may
// read: lines like "E:MEMORY_DEVICE_0_SIZE=8589934592". No such file in a
// container or on a board without that description.
static QMap<QString, QString> memory_module_notes()
{
    QMap<QString, QString> notes;
    for (const QString& line : file_lines(QStringLiteral("/run/udev/data/+dmi:id")))
    {
        if (line.startsWith(QLatin1String("E:MEMORY_DEVICE_")))
        {
            notes.insert(line.mid(2).section(QLatin1Char('='), 0, 0), line.section(QLatin1Char('='), 1));
        }
    }
    return notes;
}

// The memory the system can use, rounded up to whole gigabytes: the
// kernel keeps a little of what is plugged in for itself, so its figure
// is always somewhat short of the modules' size.
static double usable_memory_gigabytes()
{
    const QMap<QString, QString> facts = key_value_file(QStringLiteral("/proc/meminfo"), QLatin1Char(':'));
    // "16098980 kB"
    const double kilobytes = facts.value(QStringLiteral("MemTotal")).section(QLatin1Char(' '), 0, 0).toDouble();
    return std::ceil(kilobytes * 1024.0 / bytes_in_a_gigabyte);
}

QString Machine::memory() const
{
    const QMap<QString, QString> notes = memory_module_notes();

    // The modules' sizes together, and the kind and speed of the first
    // module that tells them. A board has few sockets; 64 is far beyond.
    const int most_modules = 64;
    double module_bytes = 0;
    QString kind;
    QString speed;
    for (int module = 0; module < most_modules; module++)
    {
        const QString prefix = QStringLiteral("MEMORY_DEVICE_%1_").arg(module);
        module_bytes += notes.value(prefix + QStringLiteral("SIZE")).toDouble();
        if (kind.isEmpty())
        {
            kind = notes.value(prefix + QStringLiteral("TYPE"));
            // The speed the module runs at, or else the one it is made for.
            speed = notes.value(
                prefix + QStringLiteral("CONFIGURED_SPEED_MTS"), notes.value(prefix + QStringLiteral("SPEED_MTS")));
        }
    }

    const double gigabytes = module_bytes > 0 ? module_bytes / bytes_in_a_gigabyte : usable_memory_gigabytes();
    if (gigabytes <= 0)
    {
        return QString();
    }

    QString line = short_number(gigabytes) + QStringLiteral(" GB");
    if (kind.isEmpty() || kind == QLatin1String("Unknown") || kind == QLatin1String("Other"))
    {
        return line + QStringLiteral(" RAM");
    }
    if (!speed.isEmpty())
    {
        line += QStringLiteral(" ") + speed + QStringLiteral(" MHz");
    }
    return line + QStringLiteral(" ") + kind;
}

// --- Graphics ----------------------------------------------------------------------

// A maker's name from the list of PCI devices, made short: of
// "Advanced Micro Devices, Inc. [AMD/ATI]" the "AMD" in its brackets, of
// "Intel Corporation" and "NVIDIA Corporation" the first word.
static QString short_maker_name(const QString& name)
{
    const QRegularExpressionMatch bracket = QRegularExpression(QStringLiteral("\\[([^\\]/]+)")).match(name);
    if (bracket.hasMatch())
    {
        return bracket.captured(1).trimmed();
    }
    return name.section(QLatin1Char(' '), 0, 0);
}

// A device's name from that list, made short: the list writes a chip's
// code name first and the name it is sold under in brackets,
// "GP107M [GeForce GTX 1050 Ti Mobile]"; the bracket is what people know.
static QString short_device_name(const QString& name)
{
    const QRegularExpressionMatch bracket = QRegularExpression(QStringLiteral("\\[([^\\]]+)\\]")).match(name);
    return bracket.hasMatch() ? bracket.captured(1).trimmed() : name;
}

// The name of a PCI device from its maker's and its own number (four hex
// digits each, as /sys gives them without the "0x"), looked up in the
// list of the `hwdata` package. Empty if the list or the device is not
// there.
//
// The list's form: a maker is a line "8086  Intel Corporation" at the
// line's start, its devices follow with one tab before them,
// "\ta7a8  Raptor Lake-P [UHD Graphics]".
static QString pci_device_name(const QString& maker_number, const QString& device_number)
{
    QStringList lines;
    for (const char* path : {"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids"})
    {
        lines = file_lines(QLatin1String(path));
        if (!lines.isEmpty())
        {
            break;
        }
    }

    QString maker;
    for (const QString& line : lines)
    {
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
        {
            continue;
        }
        if (!line.startsWith(QLatin1Char('\t')))
        {
            if (!maker.isEmpty())
            {
                // The next maker begins: the device was not among ours.
                return maker;
            }
            if (line.startsWith(maker_number + QLatin1Char(' ')))
            {
                maker = short_maker_name(line.mid(maker_number.size()).trimmed());
            }
        }
        else if (!maker.isEmpty() && line.startsWith(QLatin1Char('\t') + device_number + QLatin1Char(' ')))
        {
            return maker + QLatin1Char(' ') + short_device_name(line.mid(1 + device_number.size()).trimmed());
        }
    }
    return maker;
}

QString Machine::graphics() const
{
    // The kernel lists every graphics card as /sys/class/drm/cardN (and
    // each card's plugs as cardN-NAME, which are not cards).
    const QDir cards_folder(QStringLiteral("/sys/class/drm"));
    const QRegularExpression card_name(QStringLiteral("^card[0-9]+$"));
    QStringList names;
    for (const QString& entry : cards_folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
    {
        if (!card_name.match(entry).hasMatch())
        {
            continue;
        }
        const QString device = cards_folder.filePath(entry) + QStringLiteral("/device/");
        // "0x8086": the list has the numbers without the "0x".
        const QString maker_number = file_text(device + QStringLiteral("vendor")).mid(2);
        const QString device_number = file_text(device + QStringLiteral("device")).mid(2);
        if (maker_number.isEmpty())
        {
            continue;
        }
        const QString name = pci_device_name(maker_number, device_number);
        if (name.isEmpty() || names.contains(name))
        {
            continue;
        }
        // The card the machine started its screen on comes first.
        if (file_text(device + QStringLiteral("boot_vga")) == QLatin1String("1"))
        {
            names.prepend(name);
        }
        else
        {
            names.append(name);
        }
    }
    return names.join(QStringLiteral(", "));
}

// --- The computer's model -------------------------------------------------------------

// Whether a text from the board's description says something. Makers of
// boards sold without a computer around them leave these in.
static bool says_something(const QString& text)
{
    static const char* empty_words[] = {"default string", "to be filled", "system product name", "system manufacturer",
        "system version", "not specified", "not applicable", "o.e.m", "none"};
    if (text.isEmpty())
    {
        return false;
    }
    for (const char* words : empty_words)
    {
        if (text.contains(QLatin1String(words), Qt::CaseInsensitive))
        {
            return false;
        }
    }
    return true;
}

QString Machine::computer() const
{
    const QString folder = QStringLiteral("/sys/class/dmi/id/");
    const QString maker = file_text(folder + QStringLiteral("sys_vendor"));
    QString model = file_text(folder + QStringLiteral("product_name"));
    // Lenovo writes a number of its own as the name ("20XW00FPGE") and the
    // name people know as the version ("ThinkPad X1 Carbon Gen 9").
    const QString version = file_text(folder + QStringLiteral("product_version"));
    if (maker.compare(QLatin1String("LENOVO"), Qt::CaseInsensitive) == 0 && says_something(version))
    {
        model = version;
    }

    QStringList parts;
    if (says_something(maker))
    {
        parts.append(maker);
    }
    // Some models' names begin with their maker's already.
    if (says_something(model))
    {
        parts.append(model.startsWith(maker, Qt::CaseInsensitive) ? model.mid(maker.size()).trimmed() : model);
    }
    return parts.join(QLatin1Char(' '));
}

// --- The disk the system started from -------------------------------------------------

QString Machine::startupDisk() const
{
    const QStorageInfo root = QStorageInfo::root();
    // The name its owner gave the file system, if any.
    if (!root.name().isEmpty())
    {
        return root.name();
    }

    // Else the model of the disk it is on. The kernel lists a partition
    // (nvme0n1p2) inside its disk's folder (…/block/nvme0n1/nvme0n1p2),
    // and the disk's folder has the model.
    const QString device = QFileInfo(QString::fromLocal8Bit(root.device())).fileName();
    const QString partition_folder = QFileInfo(QStringLiteral("/sys/class/block/") + device).canonicalFilePath();
    if (!partition_folder.isEmpty())
    {
        for (const QString& disk_folder : {QFileInfo(partition_folder).path(), partition_folder})
        {
            const QString model = file_text(disk_folder + QStringLiteral("/device/model"));
            if (!model.isEmpty())
            {
                return model;
            }
        }
    }
    // An encrypted or otherwise layered disk has no model of its own.
    return device;
}

QVariantMap Machine::storageStats() const
{
    const QStorageInfo root = QStorageInfo::root();
    const qint64 total = root.bytesTotal();
    const qint64 available = root.bytesAvailable();
    const qint64 used = qMax<qint64>(0, total - available);
    const double toGb = 1000.0 * 1000.0 * 1000.0;
    QVariantMap stats;
    stats.insert(QStringLiteral("name"), startupDisk());
    stats.insert(QStringLiteral("total_gb"), total > 0 ? total / toGb : 0.0);
    stats.insert(QStringLiteral("available_gb"), available > 0 ? available / toGb : 0.0);
    stats.insert(QStringLiteral("used_gb"), used > 0 ? used / toGb : 0.0);
    stats.insert(QStringLiteral("used_fraction"), total > 0 ? static_cast<double>(used) / total : 0.0);
    return stats;
}

static QString parent_disk_name(const QString& device_basename)
{
    if (device_basename.isEmpty())
    {
        return QString();
    }
    const QString canonical = QFileInfo(QStringLiteral("/sys/class/block/") + device_basename).canonicalFilePath();
    if (canonical.isEmpty())
    {
        return device_basename;
    }
    if (QFileInfo::exists(canonical + QStringLiteral("/partition")))
    {
        return QFileInfo(canonical).dir().dirName();
    }
    return QFileInfo(canonical).fileName();
}

static QString disk_model_for_device(const QString& device_basename)
{
    if (device_basename.isEmpty())
    {
        return QString();
    }
    const QString disk = parent_disk_name(device_basename);
    if (!disk.isEmpty())
    {
        const QString model = file_text(QStringLiteral("/sys/class/block/") + disk + QStringLiteral("/device/model"));
        if (!model.isEmpty())
        {
            return model;
        }
    }
    return file_text(QStringLiteral("/sys/class/block/") + device_basename + QStringLiteral("/device/model"));
}

static bool is_physical_disk_name(const QString& name)
{
    static const QRegularExpression re(QStringLiteral("^(nvme[0-9]+n[0-9]+|sd[a-z]+|vd[a-z]+|hd[a-z]+|mmcblk[0-9]+)$"));
    return re.match(name).hasMatch();
}

static int mount_preference_tier(const QString& mount)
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

static bool is_better_mount(const QString& candidate, const QString& current)
{
    const int cand_tier = mount_preference_tier(candidate);
    const int curr_tier = mount_preference_tier(current);
    if (cand_tier != curr_tier)
    {
        return cand_tier < curr_tier;
    }
    return candidate.size() < current.size();
}

static bool is_useful_screen_id(const QString& value)
{
    return !value.isEmpty() && value.compare(QLatin1String("Unknown"), Qt::CaseInsensitive) != 0;
}

QVariantList Machine::displays() const
{
    QVariantList result;
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()) == nullptr)
    {
        return result;
    }

    for (QScreen* screen : QGuiApplication::screens())
    {
        if (screen == nullptr)
        {
            continue;
        }
        const QString name = screen->name().trimmed();
        const QSize logical = screen->size();
        const double dpr = screen->devicePixelRatio();
        const int pixel_width = qRound(logical.width() * dpr);
        const int pixel_height = qRound(logical.height() * dpr);
        const double raw_rate = screen->refreshRate();
        const double refresh_rate = (std::isfinite(raw_rate) && raw_rate > 0.0) ? raw_rate : 0.0;

        int diagonal_inches = 0;
        const QSizeF phys = screen->physicalSize();
        if (phys.width() > 0.0 && phys.height() > 0.0)
        {
            const double diag = std::hypot(phys.width(), phys.height()) / 25.4;
            if (diag >= 7.0 && diag <= 120.0)
            {
                diagonal_inches = qRound(diag);
            }
        }

        const QString manufacturer = screen->manufacturer().trimmed();
        const QString model = screen->model().trimmed();
        QString title;
        if (is_useful_screen_id(model))
        {
            if (is_useful_screen_id(manufacturer) && !model.startsWith(manufacturer, Qt::CaseInsensitive))
            {
                title = manufacturer + QLatin1Char(' ') + model;
            }
            else
            {
                title = model;
            }
        }
        else if (diagonal_inches > 0)
        {
            title = QStringLiteral("%1-inch Display").arg(diagonal_inches);
        }
        else
        {
            title = name.isEmpty() ? QStringLiteral("Display") : name;
        }

        if (!name.isEmpty() && !title.contains(name, Qt::CaseInsensitive))
        {
            title += QStringLiteral(" (%1)").arg(name);
        }

        QVariantMap entry;
        entry.insert(QStringLiteral("name"), name);
        entry.insert(QStringLiteral("title"), title);
        entry.insert(QStringLiteral("logical_width"), logical.width());
        entry.insert(QStringLiteral("logical_height"), logical.height());
        entry.insert(QStringLiteral("pixel_width"), pixel_width);
        entry.insert(QStringLiteral("pixel_height"), pixel_height);
        entry.insert(QStringLiteral("device_pixel_ratio"), dpr);
        entry.insert(QStringLiteral("refresh_rate"), refresh_rate);
        entry.insert(QStringLiteral("diagonal_inches"), diagonal_inches);
        result.append(entry);
    }
    return result;
}

QVariantList Machine::storageVolumes() const
{
    static const QSet<QString> excluded_fs = {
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
        // Network filesystems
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
        QString canonical_device;
        QString device_basename;
        QString mount_point;
        QString fs_type;
        QString label;
        qint64 total = 0;
        qint64 available = 0;
    };

    QMap<QString, VolumeRecord> by_device;
    for (const QStorageInfo& vol : QStorageInfo::mountedVolumes())
    {
        if (!vol.isValid() || !vol.isReady() || vol.bytesTotal() <= 0)
        {
            continue;
        }
        const QString fs = QString::fromLatin1(vol.fileSystemType()).toLower();
        if (excluded_fs.contains(fs))
        {
            continue;
        }
        const QString raw_dev = QString::fromLocal8Bit(vol.device());
        if (!raw_dev.startsWith(QLatin1String("/dev/")))
        {
            continue;
        }
        const QString canonical = QFileInfo(raw_dev).canonicalFilePath();
        const QString dev_path = canonical.isEmpty() ? raw_dev : canonical;
        const QString dev_name = QFileInfo(dev_path).fileName();
        if (dev_name.startsWith(QLatin1String("loop")) || dev_name.startsWith(QLatin1String("zram")) ||
            dev_name.startsWith(QLatin1String("ram")) || dev_name.startsWith(QLatin1String("sr")))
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

        if (by_device.contains(dev_path) && !is_better_mount(mount, by_device[dev_path].mount_point))
        {
            continue;
        }

        VolumeRecord rec;
        rec.canonical_device = dev_path;
        rec.device_basename = dev_name;
        rec.mount_point = mount;
        rec.fs_type = fs;
        rec.label = vol.name().trimmed();
        rec.total = vol.bytesTotal();
        rec.available = vol.bytesAvailable();
        by_device.insert(dev_path, rec);
    }

    const double toGb = 1000.0 * 1000.0 * 1000.0;
    QSet<QString> covered_disks;
    QList<QVariantMap> entries;

    for (auto it = by_device.cbegin(); it != by_device.cend(); ++it)
    {
        const VolumeRecord& rec = it.value();
        const bool is_startup = (rec.mount_point == QLatin1String("/"));
        const QString model = disk_model_for_device(rec.device_basename);
        const QString parent = parent_disk_name(rec.device_basename);
        if (!parent.isEmpty())
        {
            covered_disks.insert(parent);
        }

        const QString name =
            !rec.label.isEmpty() ? rec.label : (!model.isEmpty() ? model : rec.device_basename);
        const qint64 used = qMax<qint64>(0, rec.total - rec.available);

        QVariantMap map;
        map.insert(QStringLiteral("name"), name);
        map.insert(QStringLiteral("model"), model);
        map.insert(QStringLiteral("mount_point"), rec.mount_point);
        map.insert(QStringLiteral("fs_type"), rec.fs_type);
        map.insert(QStringLiteral("device"), rec.canonical_device);
        map.insert(QStringLiteral("is_startup"), is_startup);
        map.insert(QStringLiteral("mounted"), true);
        map.insert(QStringLiteral("total_gb"), rec.total > 0 ? rec.total / toGb : 0.0);
        map.insert(QStringLiteral("available_gb"), rec.available > 0 ? rec.available / toGb : 0.0);
        map.insert(QStringLiteral("used_gb"), used > 0 ? used / toGb : 0.0);
        map.insert(QStringLiteral("used_fraction"), rec.total > 0 ? static_cast<double>(used) / rec.total : 0.0);
        entries.append(map);
    }

    // Include installed unmounted physical disks from /sys/class/block.
    const QDir block_dir(QStringLiteral("/sys/class/block"));
    for (const QString& disk_name : block_dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
    {
        if (!is_physical_disk_name(disk_name) || covered_disks.contains(disk_name))
        {
            continue;
        }
        const QString disk_path = block_dir.filePath(disk_name);
        if (QFileInfo::exists(disk_path + QStringLiteral("/partition")))
        {
            continue;
        }
        bool ok = false;
        const qint64 sectors = file_text(disk_path + QStringLiteral("/size")).toLongLong(&ok);
        if (!ok || sectors <= 0)
        {
            continue;
        }
        const double total_bytes = static_cast<double>(sectors) * 512.0;
        const QString model = disk_model_for_device(disk_name);

        QVariantMap map;
        map.insert(QStringLiteral("name"), !model.isEmpty() ? model : disk_name);
        map.insert(QStringLiteral("model"), model);
        map.insert(QStringLiteral("mount_point"), QString());
        map.insert(QStringLiteral("fs_type"), QString());
        map.insert(QStringLiteral("device"), QStringLiteral("/dev/") + disk_name);
        map.insert(QStringLiteral("is_startup"), false);
        map.insert(QStringLiteral("mounted"), false);
        map.insert(QStringLiteral("total_gb"), total_bytes / toGb);
        map.insert(QStringLiteral("available_gb"), 0.0);
        map.insert(QStringLiteral("used_gb"), 0.0);
        map.insert(QStringLiteral("used_fraction"), 0.0);
        entries.append(map);
    }

    std::sort(entries.begin(), entries.end(), [](const QVariantMap& a, const QVariantMap& b) {
        const bool a_startup = a.value(QStringLiteral("is_startup")).toBool();
        const bool b_startup = b.value(QStringLiteral("is_startup")).toBool();
        if (a_startup != b_startup)
        {
            return a_startup;
        }
        const bool a_mounted = a.value(QStringLiteral("mounted")).toBool();
        const bool b_mounted = b.value(QStringLiteral("mounted")).toBool();
        if (a_mounted != b_mounted)
        {
            return a_mounted;
        }
        const double a_total = a.value(QStringLiteral("total_gb")).toDouble();
        const double b_total = b.value(QStringLiteral("total_gb")).toDouble();
        if (a_total != b_total)
        {
            return a_total > b_total;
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
    return result;
}

// --- The system ----------------------------------------------------------------------

// The file in which a Linux system says what it is.
static QMap<QString, QString> system_description()
{
    QMap<QString, QString> description = key_value_file(QStringLiteral("/etc/os-release"), QLatin1Char('='));
    if (description.isEmpty())
    {
        description = key_value_file(QStringLiteral("/usr/lib/os-release"), QLatin1Char('='));
    }
    return description;
}

QString Machine::osName() const
{
    return system_description().value(QStringLiteral("NAME"), QStringLiteral("Linux"));
}

QString Machine::osVersion() const
{
    // Systems that are brought up to date continually (Arch) have none.
    return system_description().value(QStringLiteral("VERSION_ID"));
}

QString Machine::kernel() const
{
    return QSysInfo::kernelVersion();
}

QString Machine::hostName() const
{
    return QSysInfo::machineHostName();
}

QString Machine::fact(const QString& name) const
{
    if (name == QLatin1String("processor"))
        return processor();
    if (name == QLatin1String("memory"))
        return memory();
    if (name == QLatin1String("graphics"))
        return graphics();
    if (name == QLatin1String("computer"))
        return computer();
    if (name == QLatin1String("startup_disk"))
        return startupDisk();
    if (name == QLatin1String("os_name"))
        return osName();
    if (name == QLatin1String("os_version"))
        return osVersion();
    if (name == QLatin1String("kernel"))
        return kernel();
    if (name == QLatin1String("host_name"))
        return hostName();
    return QString();
}
