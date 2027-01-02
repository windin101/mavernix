#include "process-sampler.hpp"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <pwd.h>
#include <unistd.h>

namespace
{

QString readTextFile(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return {};
    }
    return QString::fromUtf8(f.readAll());
}

QString userNameForUid(uid_t uid)
{
    if (struct passwd* pw = getpwuid(uid))
    {
        return QString::fromLocal8Bit(pw->pw_name);
    }
    return QString::number(uid);
}

QString stateLabel(QChar s)
{
    switch (s.toLatin1())
    {
      case 'R': return QStringLiteral("Running");
      case 'S': return QStringLiteral("Sleeping");
      case 'D': return QStringLiteral("Disk Wait");
      case 'Z': return QStringLiteral("Zombie");
      case 'T': return QStringLiteral("Stopped");
      default: return QString(s);
    }
}

} // namespace

namespace ProcessSampler
{

CpuTicks parseProcStat(const QString& content)
{
    CpuTicks t;
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& line : lines)
    {
        if (line.startsWith(QLatin1String("cpu ")))
        {
            const QStringList parts = line.simplified().split(QLatin1Char(' '));
            if (parts.size() > 1) t.user = parts[1].toULongLong();
            if (parts.size() > 2) t.nice = parts[2].toULongLong();
            if (parts.size() > 3) t.system = parts[3].toULongLong();
            if (parts.size() > 4) t.idle = parts[4].toULongLong();
            if (parts.size() > 5) t.iowait = parts[5].toULongLong();
            if (parts.size() > 6) t.irq = parts[6].toULongLong();
            if (parts.size() > 7) t.softirq = parts[7].toULongLong();
            if (parts.size() > 8) t.steal = parts[8].toULongLong();
            break;
        }
    }
    return t;
}

MemSnapshot parseProcMeminfo(const QString& content)
{
    MemSnapshot m;
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& line : lines)
    {
        const qsizetype colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0) continue;
        const QString key = line.left(colon).trimmed();
        const QString valStr = line.mid(colon + 1).trimmed().section(QLatin1Char(' '), 0, 0);
        const uint64_t val = valStr.toULongLong();
        if (key == QLatin1String("MemTotal")) m.totalKb = val;
        else if (key == QLatin1String("MemAvailable")) m.availableKb = val;
        else if (key == QLatin1String("MemFree")) m.freeKb = val;
        else if (key == QLatin1String("Buffers")) m.buffersKb = val;
        else if (key == QLatin1String("Cached")) m.cachedKb = val;
        else if (key == QLatin1String("SwapTotal")) m.swapTotalKb = val;
        else if (key == QLatin1String("SwapFree")) m.swapFreeKb = val;
    }
    if (m.availableKb == 0 && m.freeKb > 0)
    {
        m.availableKb = m.freeKb + m.buffersKb + m.cachedKb;
    }
    return m;
}

NetSnapshot parseProcNetDev(const QString& content)
{
    NetSnapshot n;
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& line : lines)
    {
        const qsizetype colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0) continue;
        const QString iface = line.left(colon).trimmed();
        if (iface == QLatin1String("lo")) continue;
        const QStringList fields = line.mid(colon + 1).simplified().split(QLatin1Char(' '));
        if (fields.size() >= 9)
        {
            n.rxBytes += fields[0].toULongLong();
            n.txBytes += fields[8].toULongLong();
        }
    }
    return n;
}

DiskSnapshot parseProcDiskStats(const QString& content)
{
    DiskSnapshot d;
    static const QRegularExpression kWholeDisk(QStringLiteral("^(nvme\\d+n\\d+|sd[a-z]+|vd[a-z]+|mmcblk\\d+)$"));
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& line : lines)
    {
        const QStringList f = line.simplified().split(QLatin1Char(' '));
        if (f.size() < 10) continue;
        if (!kWholeDisk.match(f[2]).hasMatch()) continue;
        d.readBytes += f[5].toULongLong() * 512ULL;
        d.writeBytes += f[9].toULongLong() * 512ULL;
    }
    return d;
}

CpuTicks readCpuTicks()
{
    return parseProcStat(readTextFile(QStringLiteral("/proc/stat")));
}

MemSnapshot readMemSnapshot()
{
    return parseProcMeminfo(readTextFile(QStringLiteral("/proc/meminfo")));
}

NetSnapshot readNetSnapshot()
{
    return parseProcNetDev(readTextFile(QStringLiteral("/proc/net/dev")));
}

DiskSnapshot readDiskSnapshot()
{
    return parseProcDiskStats(readTextFile(QStringLiteral("/proc/diskstats")));
}

QList<ProcessRow> scanProcesses(const QMap<int, uint64_t>& prevProcTicks, uint64_t totalTickDelta)
{
    QList<ProcessRow> rows;
    QDir proc(QStringLiteral("/proc"));
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    const long pageSizeKb = qMax<long>(1, sysconf(_SC_PAGESIZE) / 1024);
    const int ncpus = qMax<int>(1, static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN)));

    for (const QString& name : entries)
    {
        bool ok = false;
        const int pid = name.toInt(&ok);
        if (!ok || pid <= 0) continue;

        const QString base = QStringLiteral("/proc/") + name;
        const QString stat = readTextFile(base + QStringLiteral("/stat"));
        if (stat.isEmpty()) continue;

        const qsizetype openParen = stat.indexOf(QLatin1Char('('));
        const qsizetype closeParen = stat.lastIndexOf(QLatin1Char(')'));
        if (openParen < 0 || closeParen <= openParen) continue;

        ProcessRow row;
        row.pid = pid;
        row.name = stat.mid(openParen + 1, closeParen - openParen - 1);
        const QStringList rest = stat.mid(closeParen + 2).simplified().split(QLatin1Char(' '));
        if (rest.size() < 22) continue;

        row.state = stateLabel(rest[0].isEmpty() ? QChar('?') : rest[0][0]);
        const uint64_t utime = rest[11].toULongLong();
        const uint64_t stime = rest[12].toULongLong();
        row.cpuTicks = utime + stime;
        row.threads = qMax(1, rest[17].toInt());
        const uint64_t rssPages = rest[21].toULongLong();
        row.memRssKb = rssPages * static_cast<uint64_t>(pageSizeKb);

        if (totalTickDelta > 0 && prevProcTicks.contains(pid))
        {
            const uint64_t prev = prevProcTicks.value(pid);
            if (row.cpuTicks >= prev)
            {
                row.cpuPercent = 100.0 * static_cast<double>(row.cpuTicks - prev) /
                                 static_cast<double>(totalTickDelta) * static_cast<double>(ncpus);
            }
        }

        const QString status = readTextFile(base + QStringLiteral("/status"));
        for (const QString& line : status.split(QLatin1Char('\n')))
        {
            if (line.startsWith(QLatin1String("Uid:")))
            {
                const QString uidStr = line.mid(4).simplified().section(QLatin1Char(' '), 0, 0);
                row.user = userNameForUid(static_cast<uid_t>(uidStr.toUInt()));
                break;
            }
        }

        QFile cmdFile(base + QStringLiteral("/cmdline"));
        if (cmdFile.open(QIODevice::ReadOnly))
        {
            QByteArray raw = cmdFile.readAll();
            raw.replace('\0', ' ');
            row.cmdline = QString::fromUtf8(raw).trimmed();
        }
        if (row.cmdline.isEmpty())
        {
            row.cmdline = row.name;
        }
        rows.append(row);
    }
    return rows;
}

QString formatBytes(uint64_t bytes)
{
    const double b = static_cast<double>(bytes);
    if (b >= 1024.0 * 1024.0 * 1024.0) return QStringLiteral("%1 GB").arg(b / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
    if (b >= 1024.0 * 1024.0) return QStringLiteral("%1 MB").arg(b / (1024.0 * 1024.0), 0, 'f', 1);
    if (b >= 1024.0) return QStringLiteral("%1 KB").arg(b / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 B").arg(bytes);
}

QString formatKb(uint64_t kb)
{
    return formatBytes(kb * 1024ULL);
}

} // namespace ProcessSampler
