#include "system-stats.hpp"

#include <QSet>
#include <QTest>

class TestSystemStats : public QObject
{
    Q_OBJECT

  private slots:
    void parseCpuLineAndPercent()
    {
        const auto s1 =
            SystemStatsUtil::parseProcStatCpuLine(QStringLiteral("cpu  1000 0 500 8000 500 0 0 0 0 0"));
        QVERIFY(s1.valid);
        QCOMPARE(s1.idle, quint64(8500));
        QCOMPARE(s1.total, quint64(10000));

        const auto s2 =
            SystemStatsUtil::parseProcStatCpuLine(QStringLiteral("cpu  1200 0 550 8700 550 0 0 0 0 0"));
        QVERIFY(s2.valid);
        // Delta total = 1000, delta idle = 750 -> busy = 25%.
        QVERIFY(qAbs(SystemStatsUtil::computeCpuPercent(s1, s2) - 25.0) < 0.01);

        // Zero delta returns 0 cleanly.
        QCOMPARE(SystemStatsUtil::computeCpuPercent(s1, s1), 0.0);

        // Malformed lines are invalid.
        QVERIFY(!SystemStatsUtil::parseProcStatCpuLine(QStringLiteral("cpu0 1 2 3 4")).valid);
        QVERIFY(!SystemStatsUtil::parseProcStatCpuLine(QStringLiteral("cpu bad values here")).valid);
    }

    void parseMeminfoCases()
    {
        const QString meminfo = QStringLiteral(
            "MemTotal:       67108864 kB\n"
            "MemFree:        10000000 kB\n"
            "MemAvailable:   50331648 kB\n");
        const auto sample = SystemStatsUtil::parseProcMeminfo(meminfo);
        QVERIFY(sample.valid);
        QVERIFY(qAbs(sample.totalGb - 64.0) < 0.01);
        QVERIFY(qAbs(sample.usedGb - 16.0) < 0.01);
        QVERIFY(qAbs(sample.percent - 25.0) < 0.01);

        const QString fallbackInfo = QStringLiteral(
            "MemTotal:       8388608 kB\n"
            "MemFree:        4194304 kB\n");
        const auto fallback = SystemStatsUtil::parseProcMeminfo(fallbackInfo);
        QVERIFY(fallback.valid);
        QVERIFY(qAbs(fallback.percent - 50.0) < 0.01);

        QVERIFY(!SystemStatsUtil::parseProcMeminfo(QStringLiteral("MemTotal: 0 kB\n")).valid);
        QVERIFY(!SystemStatsUtil::parseProcMeminfo(QString()).valid);
    }

    void liveStorageSmokeCheck()
    {
        SystemStats stats;
        stats.refreshStorage();
        const QVariantList volumes = stats.storageVolumes();
        QVERIFY(!volumes.isEmpty());
        QVERIFY(volumes.first().toMap().value(QStringLiteral("is_startup")).toBool());

        QSet<QString> seenDevices;
        for (const QVariant& item : volumes)
        {
            const QVariantMap map = item.toMap();
            const QString dev = map.value(QStringLiteral("device")).toString();
            const QString fs = map.value(QStringLiteral("fs_type")).toString();
            QVERIFY(!seenDevices.contains(dev));
            seenDevices.insert(dev);
            QVERIFY(fs != QLatin1String("tmpfs"));
            QVERIFY(fs != QLatin1String("squashfs"));
            QVERIFY(fs != QLatin1String("cifs"));
            QVERIFY(map.value(QStringLiteral("total_gb")).toDouble() > 0.0);
        }
    }
};

QTEST_MAIN(TestSystemStats)
#include "test-system-stats.moc"
