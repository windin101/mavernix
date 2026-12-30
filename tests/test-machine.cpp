#include "machine.hpp"

#include <QTest>

class TestMachine : public QObject
{
    Q_OBJECT

  private slots:
    void testComputerName()
    {
        QCOMPARE(Machine::formatComputerName(QStringLiteral("ASUS"), QStringLiteral("System Product Name"),
                     QStringLiteral("System Version"), QStringLiteral("ASUSTeK COMPUTER INC."),
                     QStringLiteral("ProArt X870E-CREATOR WIFI")),
            QStringLiteral("ASUS ProArt X870E-CREATOR WIFI"));

        QCOMPARE(Machine::formatComputerName(QStringLiteral("LENOVO"), QStringLiteral("20XW00FPGE"),
                     QStringLiteral("ThinkPad X1 Carbon Gen 9"), QStringLiteral("LENOVO"), QStringLiteral("20XW00FPGE")),
            QStringLiteral("LENOVO ThinkPad X1 Carbon Gen 9"));

        QCOMPARE(Machine::formatComputerName(QStringLiteral("Dell Inc."), QStringLiteral("Dell Inc. XPS 15"),
                     QString(), QString(), QString()),
            QStringLiteral("Dell Inc. XPS 15"));

        QCOMPARE(Machine::formatComputerName(QStringLiteral("System manufacturer"),
                     QStringLiteral("System Product Name"), QStringLiteral("To be filled by O.E.M."),
                     QStringLiteral("Default string"), QStringLiteral("None")),
            QString());
    }

    void testUptimeFormatting()
    {
        QCOMPARE(Machine::formatUptimeSeconds(-1), QString());
        QCOMPARE(Machine::formatUptimeSeconds(0), QStringLiteral("Less than a minute"));
        QCOMPARE(Machine::formatUptimeSeconds(59), QStringLiteral("Less than a minute"));
        QCOMPARE(Machine::formatUptimeSeconds(60), QStringLiteral("1 minute"));
        QCOMPARE(Machine::formatUptimeSeconds(120), QStringLiteral("2 minutes"));
        QCOMPARE(Machine::formatUptimeSeconds(3600), QStringLiteral("1 hour"));
        QCOMPARE(Machine::formatUptimeSeconds(3660), QStringLiteral("1 hour, 1 minute"));
        QCOMPARE(Machine::formatUptimeSeconds(86400 + 7200 + 180), QStringLiteral("1 day, 2 hours, 3 minutes"));
        QCOMPARE(Machine::formatUptimeSeconds(2 * 86400 + 300), QStringLiteral("2 days, 5 minutes"));
    }

    void testStorageSizeFormatting()
    {
        QCOMPARE(Machine::formatStorageSize(0.512), QStringLiteral("512 MB"));
        QCOMPARE(Machine::formatStorageSize(1.0), QStringLiteral("1.0 GB"));
        QCOMPARE(Machine::formatStorageSize(256.44), QStringLiteral("256.4 GB"));
        QCOMPARE(Machine::formatStorageSize(1000.0), QStringLiteral("1.00 TB"));
        QCOMPARE(Machine::formatStorageSize(3940.0), QStringLiteral("3.94 TB"));
    }

    void testCpuTopology()
    {
        QCOMPARE(Machine::formatCpuTopology(0, 0), QString());
        QCOMPARE(Machine::formatCpuTopology(1, 1), QStringLiteral("1 core"));
        QCOMPARE(Machine::formatCpuTopology(4, 4), QStringLiteral("4 cores"));
        QCOMPARE(Machine::formatCpuTopology(16, 32), QStringLiteral("16 cores (32 threads)"));
        QCOMPARE(Machine::formatCpuTopology(0, 8), QStringLiteral("8 cores"));

        const QStringList smt_cpuinfo = {
            QStringLiteral("processor\t: 0"),
            QStringLiteral("physical id\t: 0"),
            QStringLiteral("core id\t\t: 0"),
            QStringLiteral("cpu cores\t: 2"),
            QString(),
            QStringLiteral("processor\t: 1"),
            QStringLiteral("physical id\t: 0"),
            QStringLiteral("core id\t\t: 1"),
            QStringLiteral("cpu cores\t: 2"),
            QString(),
            QStringLiteral("processor\t: 2"),
            QStringLiteral("physical id\t: 0"),
            QStringLiteral("core id\t\t: 0"),
            QStringLiteral("cpu cores\t: 2"),
            QString(),
            QStringLiteral("processor\t: 3"),
            QStringLiteral("physical id\t: 0"),
            QStringLiteral("core id\t\t: 1"),
            QStringLiteral("cpu cores\t: 2"),
        };
        QCOMPARE(Machine::parseCpuTopology(smt_cpuinfo), QStringLiteral("2 cores (4 threads)"));

        const QStringList single_core = {
            QStringLiteral("processor\t: 0"),
            QStringLiteral("model name\t: Test CPU"),
        };
        QCOMPARE(Machine::parseCpuTopology(single_core), QStringLiteral("1 core"));

        const QStringList missing_core_id = {
            QStringLiteral("processor\t: 0"),
            QStringLiteral("cpu cores\t: 2"),
            QString(),
            QStringLiteral("processor\t: 1"),
            QStringLiteral("cpu cores\t: 2"),
            QString(),
            QStringLiteral("processor\t: 2"),
            QStringLiteral("cpu cores\t: 2"),
            QString(),
            QStringLiteral("processor\t: 3"),
            QStringLiteral("cpu cores\t: 2"),
        };
        QCOMPARE(Machine::parseCpuTopology(missing_core_id), QStringLiteral("2 cores (4 threads)"));
    }

    void testGraphicsSummary()
    {
        QCOMPARE(Machine::formatGraphicsSummary({}), QString());
        QCOMPARE(Machine::formatGraphicsSummary({QStringLiteral("AMD Radeon RX")}), QStringLiteral("AMD Radeon RX"));
        QCOMPARE(Machine::formatGraphicsSummary({QStringLiteral("AMD Radeon RX"), QStringLiteral("AMD Radeon RX")}),
            QStringLiteral("2 × AMD Radeon RX"));
        QCOMPARE(Machine::formatGraphicsSummary({QStringLiteral("NVIDIA RTX 4090"), QStringLiteral("AMD iGPU"),
                     QStringLiteral("NVIDIA RTX 4090")}),
            QStringLiteral("2 × NVIDIA RTX 4090, AMD iGPU"));
    }

    void testSystemReport()
    {
        Machine machine;
        const QString report =
            machine.formatSystemReport(QStringLiteral("Tahoe"), QStringLiteral("0.8.2"), {});
        QVERIFY(report.contains(QStringLiteral("System")));
        QVERIFY(report.contains(QStringLiteral("Hardware")));
        QVERIFY(report.contains(QStringLiteral("Mavernix 0.8.2 (Tahoe)")));
        QVERIFY(!report.contains(QStringLiteral("Network")));

        const QString with_net = machine.formatSystemReport(
            QStringLiteral("Tahoe"), QStringLiteral("0.8.2"), {QStringLiteral("enp5s0: 192.168.1.10")});
        QVERIFY(with_net.contains(QStringLiteral("Network")));
        QVERIFY(with_net.contains(QStringLiteral("enp5s0: 192.168.1.10")));
    }
};

QTEST_MAIN(TestMachine)
#include "test-machine.moc"
