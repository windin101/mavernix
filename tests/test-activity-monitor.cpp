#include "process-sampler.hpp"

#include <QtTest>

class TestActivityMonitor : public QObject
{
    Q_OBJECT

  private slots:
    void parsesProcStat()
    {
        const QString sample = QStringLiteral(
            "cpu  100 20 30 500 10 5 5 0 0 0\n"
            "cpu0 50 10 15 250 5 2 3 0 0 0\n");
        const CpuTicks t = ProcessSampler::parseProcStat(sample);
        QCOMPARE(t.user, uint64_t(100));
        QCOMPARE(t.nice, uint64_t(20));
        QCOMPARE(t.system, uint64_t(30));
        QCOMPARE(t.idle, uint64_t(500));
        QCOMPARE(t.total(), uint64_t(670));
        QCOMPARE(t.busy(), uint64_t(160));
    }

    void parsesProcMeminfo()
    {
        const QString sample = QStringLiteral(
            "MemTotal:       16000000 kB\n"
            "MemFree:         2000000 kB\n"
            "MemAvailable:   10000000 kB\n"
            "Buffers:          500000 kB\n"
            "Cached:          4000000 kB\n"
            "SwapTotal:       8000000 kB\n"
            "SwapFree:        7000000 kB\n");
        const MemSnapshot m = ProcessSampler::parseProcMeminfo(sample);
        QCOMPARE(m.totalKb, uint64_t(16000000));
        QCOMPARE(m.usedKb(), uint64_t(6000000));
        QVERIFY(qAbs(m.usedPercent() - 37.5) < 0.01);
        QCOMPARE(m.swapTotalKb, uint64_t(8000000));
        QCOMPARE(m.swapFreeKb, uint64_t(7000000));
    }

    void parsesProcNetDevSkippingLoopback()
    {
        const QString sample = QStringLiteral(
            "Inter-|   Receive                                                |  Transmit\n"
            " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets\n"
            "    lo: 99999 10 0 0 0 0 0 0 99999 10\n"
            "  eth0: 1024 1 0 0 0 0 0 0 2048 1\n"
            " wlan0: 512 1 0 0 0 0 0 0 256 1\n");
        const NetSnapshot n = ProcessSampler::parseProcNetDev(sample);
        QCOMPARE(n.rxBytes, uint64_t(1536));
        QCOMPARE(n.txBytes, uint64_t(2304));
    }

    void parsesProcDiskStatsWholeDisksOnly()
    {
        const QString sample = QStringLiteral(
            " 259       0 nvme0n1 10 0 100 0 5 0 200 0 0 0 0\n"
            " 259       1 nvme0n1p1 10 0 100 0 5 0 200 0 0 0 0\n"
            "   8       0 sda 1 0 20 0 2 0 40 0 0 0 0\n");
        const DiskSnapshot d = ProcessSampler::parseProcDiskStats(sample);
        QCOMPARE(d.readBytes, uint64_t(120 * 512));
        QCOMPARE(d.writeBytes, uint64_t(240 * 512));
    }

    void formatsByteUnits()
    {
        QCOMPARE(ProcessSampler::formatBytes(512), QStringLiteral("512 B"));
        QCOMPARE(ProcessSampler::formatBytes(2048), QStringLiteral("2.0 KB"));
        QCOMPARE(ProcessSampler::formatBytes(5ULL * 1024 * 1024), QStringLiteral("5.0 MB"));
    }
};

QTEST_MAIN(TestActivityMonitor)
#include "test-activity-monitor.moc"
