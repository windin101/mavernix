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

    void testMemorySlotsParsing()
    {
        // 4 × 16 GB DDR5 DIMM (all slots populated, /run/udev/data/+dmi:id format).
        const QStringList four_full = {
            QStringLiteral("E:MEMORY_ARRAY_MAX_CAPACITY=274877906944"),
            QStringLiteral("E:MEMORY_DEVICE_10_SIZE=17179869184"),
            QStringLiteral("E:MEMORY_DEVICE_10_TYPE=DDR5"),
            QStringLiteral("E:MEMORY_DEVICE_10_SPEED_MTS=4800"),
            QStringLiteral("E:MEMORY_DEVICE_10_CONFIGURED_SPEED_MTS=6000"),
            QStringLiteral("E:MEMORY_DEVICE_10_FORM_FACTOR=DIMM"),
            QStringLiteral("E:MEMORY_DEVICE_10_LOCATOR=DIMM 1"),
            QStringLiteral("E:MEMORY_DEVICE_10_BANK_LOCATOR=P0 CHANNEL B"),
            QStringLiteral("E:MEMORY_DEVICE_0_SIZE=17179869184"),
            QStringLiteral("E:MEMORY_DEVICE_0_TYPE=DDR5"),
            QStringLiteral("E:MEMORY_DEVICE_0_SPEED_MTS=4800"),
            QStringLiteral("E:MEMORY_DEVICE_0_CONFIGURED_SPEED_MTS=6000"),
            QStringLiteral("E:MEMORY_DEVICE_0_FORM_FACTOR=DIMM"),
            QStringLiteral("E:MEMORY_DEVICE_0_LOCATOR=DIMM 0"),
            QStringLiteral("E:MEMORY_DEVICE_0_BANK_LOCATOR=P0 CHANNEL A"),
            QStringLiteral("E:MEMORY_DEVICE_0_MANUFACTURER=Corsair"),
            QStringLiteral("E:MEMORY_DEVICE_0_PART_NUMBER=CMH32GX5M2E6000C36"),
            QStringLiteral("E:MEMORY_DEVICE_1_SIZE=17179869184"),
            QStringLiteral("E:MEMORY_DEVICE_1_TYPE=DDR5"),
            QStringLiteral("E:MEMORY_DEVICE_1_SPEED_MTS=4800"),
            QStringLiteral("E:MEMORY_DEVICE_1_CONFIGURED_SPEED_MTS=6000"),
            QStringLiteral("E:MEMORY_DEVICE_1_FORM_FACTOR=DIMM"),
            QStringLiteral("E:MEMORY_DEVICE_1_LOCATOR=DIMM 1"),
            QStringLiteral("E:MEMORY_DEVICE_1_BANK_LOCATOR=P0 CHANNEL A"),
            QStringLiteral("E:MEMORY_DEVICE_2_SIZE=17179869184"),
            QStringLiteral("E:MEMORY_DEVICE_2_TYPE=DDR5"),
            QStringLiteral("E:MEMORY_DEVICE_2_SPEED_MTS=4800"),
            QStringLiteral("E:MEMORY_DEVICE_2_CONFIGURED_SPEED_MTS=6000"),
            QStringLiteral("E:MEMORY_DEVICE_2_FORM_FACTOR=DIMM"),
            QStringLiteral("E:MEMORY_DEVICE_2_LOCATOR=DIMM 0"),
            QStringLiteral("E:MEMORY_DEVICE_2_BANK_LOCATOR=P0 CHANNEL B"),
        };
        const QVariantMap full = Machine::parseMemorySlots(four_full);
        QCOMPARE(full.value(QStringLiteral("slot_count")).toInt(), 4);
        QCOMPARE(full.value(QStringLiteral("used_slots")).toInt(), 4);
        QCOMPARE(full.value(QStringLiteral("total_installed_gb")).toInt(), 64);
        QCOMPARE(full.value(QStringLiteral("max_capacity_gb")).toInt(), 256);
        QCOMPARE(full.value(QStringLiteral("speed_mts")).toString(), QStringLiteral("6000"));
        QCOMPARE(full.value(QStringLiteral("type")).toString(), QStringLiteral("DDR5"));
        QCOMPARE(full.value(QStringLiteral("form_factor")).toString(), QStringLiteral("DIMM"));
        const QVariantList full_slots = full.value(QStringLiteral("slots")).toList();
        QCOMPARE(full_slots.size(), 4);
        // Numeric sort places index 10 last, not after 1.
        QCOMPARE(full_slots.at(0).toMap().value(QStringLiteral("index")).toInt(), 0);
        QCOMPARE(full_slots.at(1).toMap().value(QStringLiteral("index")).toInt(), 1);
        QCOMPARE(full_slots.at(2).toMap().value(QStringLiteral("index")).toInt(), 2);
        QCOMPARE(full_slots.at(3).toMap().value(QStringLiteral("index")).toInt(), 10);
        QCOMPARE(full_slots.at(0).toMap().value(QStringLiteral("size_text")).toString(), QStringLiteral("16 GB"));
        QCOMPARE(full_slots.at(0).toMap().value(QStringLiteral("manufacturer")).toString(), QStringLiteral("Corsair"));

        // 2 × 16 GB + 2 empty DDR4 SO-DIMM (udevadm spaced format + PRESENT=0).
        const QStringList partial_lines = {
            QStringLiteral("E: MEMORY_DEVICE_0_SIZE=17179869184"),
            QStringLiteral("E: MEMORY_DEVICE_0_PRESENT=1"),
            QStringLiteral("E: MEMORY_DEVICE_0_TYPE=DDR4"),
            QStringLiteral("E: MEMORY_DEVICE_0_SPEED_MTS=2400"),
            QStringLiteral("E: MEMORY_DEVICE_0_FORM_FACTOR=SODIMM"),
            QStringLiteral("E: MEMORY_DEVICE_0_LOCATOR=ChannelA-DIMM0"),
            QStringLiteral("E: MEMORY_DEVICE_1_PRESENT=0"),
            QStringLiteral("E: MEMORY_DEVICE_1_SIZE=0"),
            QStringLiteral("E: MEMORY_DEVICE_1_TYPE=Unknown"),
            QStringLiteral("E: MEMORY_DEVICE_1_FORM_FACTOR=SODIMM"),
            QStringLiteral("E: MEMORY_DEVICE_1_LOCATOR=ChannelA-DIMM1"),
            QStringLiteral("E: MEMORY_DEVICE_2_SIZE=17179869184"),
            QStringLiteral("E: MEMORY_DEVICE_2_PRESENT=1"),
            QStringLiteral("E: MEMORY_DEVICE_2_TYPE=DDR4"),
            QStringLiteral("E: MEMORY_DEVICE_2_SPEED_MTS=2400"),
            QStringLiteral("E: MEMORY_DEVICE_2_FORM_FACTOR=SODIMM"),
            QStringLiteral("E: MEMORY_DEVICE_2_LOCATOR=ChannelB-DIMM0"),
            QStringLiteral("E: MEMORY_DEVICE_3_PRESENT=0"),
            QStringLiteral("E: MEMORY_DEVICE_3_SIZE=17179869184"),
            QStringLiteral("E: MEMORY_DEVICE_3_FORM_FACTOR=SODIMM"),
            QStringLiteral("E: MEMORY_DEVICE_3_LOCATOR=ChannelB-DIMM1"),
        };
        const QVariantMap partial = Machine::parseMemorySlots(partial_lines);
        QCOMPARE(partial.value(QStringLiteral("slot_count")).toInt(), 4);
        QCOMPARE(partial.value(QStringLiteral("used_slots")).toInt(), 2);
        QCOMPARE(partial.value(QStringLiteral("total_installed_gb")).toInt(), 32);
        QCOMPARE(partial.value(QStringLiteral("speed_mts")).toString(), QStringLiteral("2400"));
        QCOMPARE(partial.value(QStringLiteral("type")).toString(), QStringLiteral("DDR4"));
        QCOMPARE(partial.value(QStringLiteral("form_factor")).toString(), QStringLiteral("SODIMM"));
        const QVariantList p_slots = partial.value(QStringLiteral("slots")).toList();
        QCOMPARE(p_slots.at(0).toMap().value(QStringLiteral("populated")).toBool(), true);
        QCOMPARE(p_slots.at(1).toMap().value(QStringLiteral("populated")).toBool(), false);
        QCOMPARE(p_slots.at(1).toMap().value(QStringLiteral("size_text")).toString(), QStringLiteral("Empty"));
        QCOMPARE(p_slots.at(3).toMap().value(QStringLiteral("populated")).toBool(), false);

        // Empty input fallback.
        const QVariantMap empty = Machine::parseMemorySlots({});
        QCOMPARE(empty.value(QStringLiteral("slot_count")).toInt(), 0);
        QCOMPARE(empty.value(QStringLiteral("used_slots")).toInt(), 0);
        QCOMPARE(empty.value(QStringLiteral("total_installed_gb")).toInt(), 0);
        QVERIFY(empty.value(QStringLiteral("slots")).toList().isEmpty());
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
