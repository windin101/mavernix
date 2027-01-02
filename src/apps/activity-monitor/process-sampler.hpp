#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <cstdint>

struct CpuTicks
{
    uint64_t user = 0;
    uint64_t nice = 0;
    uint64_t system = 0;
    uint64_t idle = 0;
    uint64_t iowait = 0;
    uint64_t irq = 0;
    uint64_t softirq = 0;
    uint64_t steal = 0;

    uint64_t total() const { return user + nice + system + idle + iowait + irq + softirq + steal; }
    uint64_t busy() const { return total() - idle - iowait; }
};

struct MemSnapshot
{
    uint64_t totalKb = 0;
    uint64_t availableKb = 0;
    uint64_t freeKb = 0;
    uint64_t buffersKb = 0;
    uint64_t cachedKb = 0;
    uint64_t swapTotalKb = 0;
    uint64_t swapFreeKb = 0;

    uint64_t usedKb() const { return totalKb > availableKb ? (totalKb - availableKb) : 0; }
    double usedPercent() const { return totalKb > 0 ? (100.0 * static_cast<double>(usedKb()) / static_cast<double>(totalKb)) : 0.0; }
};

struct NetSnapshot
{
    uint64_t rxBytes = 0;
    uint64_t txBytes = 0;
};

struct DiskSnapshot
{
    uint64_t readBytes = 0;
    uint64_t writeBytes = 0;
};

struct ProcessRow
{
    int pid = 0;
    QString name;
    QString user;
    QString state;
    double cpuPercent = 0.0;
    uint64_t memRssKb = 0;
    uint64_t cpuTicks = 0;
    int threads = 1;
    QString cmdline;
};

namespace ProcessSampler
{

CpuTicks parseProcStat(const QString& content);
MemSnapshot parseProcMeminfo(const QString& content);
NetSnapshot parseProcNetDev(const QString& content);
DiskSnapshot parseProcDiskStats(const QString& content);

CpuTicks readCpuTicks();
MemSnapshot readMemSnapshot();
NetSnapshot readNetSnapshot();
DiskSnapshot readDiskSnapshot();

QList<ProcessRow> scanProcesses(const QMap<int, uint64_t>& prevProcTicks, uint64_t totalTickDelta);
QString formatBytes(uint64_t bytes);
QString formatKb(uint64_t kb);

} // namespace ProcessSampler
