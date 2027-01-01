#include <QTemporaryDir>
#include <QTest>

#include "pkg-backend.hpp"

class TestPkgBackend : public QObject
{
    Q_OBJECT

  private slots:
    void humanSizesAndFormatting()
    {
        QCOMPARE(PkgBackend::parseHumanSize(QStringLiteral("512 B")), 512LL);
        QCOMPARE(PkgBackend::parseHumanSize(QStringLiteral("1.5 MB")), 1500000LL);
        QCOMPARE(PkgBackend::parseHumanSize(QStringLiteral("2 MiB")), 2097152LL);
        QCOMPARE(PkgBackend::parseHumanSize(QStringLiteral("1.2 GB")), 1200000000LL);
        QCOMPARE(PkgBackend::formatByteSize(500), QStringLiteral("500 B"));
        QCOMPARE(PkgBackend::formatByteSize(1500000), QStringLiteral("1.5 MB"));
        QCOMPARE(PkgBackend::formatByteSize(1500000000), QStringLiteral("1.50 GB"));
    }

    void kernelPackageDetection()
    {
        QVERIFY(PkgBackend::isKernelPackageName(QStringLiteral("linux")));
        QVERIFY(PkgBackend::isKernelPackageName(QStringLiteral("linux-lts")));
        QVERIFY(PkgBackend::isKernelPackageName(QStringLiteral("linux612")));
        QVERIFY(PkgBackend::isKernelPackageName(QStringLiteral("linux618-rt")));
        QVERIFY(!PkgBackend::isKernelPackageName(QStringLiteral("linux612-headers")));
        QVERIFY(!PkgBackend::isKernelPackageName(QStringLiteral("linux-firmware")));
        QVERIFY(!PkgBackend::isKernelPackageName(QStringLiteral("linux-api-headers")));
        QVERIFY(!PkgBackend::isKernelPackageName(QStringLiteral("util-linux")));
    }

    void parsePamacCheckUpdatesDetailsAndFallback()
    {
        const QString tabText = QStringLiteral(
            "core\tlinux612\t6.12.1-1\t6.12.4-1\t145.2 MB\n"
            "extra\tfirefox\t132.0-1\t133.0-1\t71.5 MB\n"
            "AUR\tvisual-studio-code-bin\t1.95.0-1\t1.96.0-1\t120 MB\n");
        const auto items = PkgBackend::parsePamacCheckUpdates(tabText);
        QCOMPARE(items.size(), 3);
        QCOMPARE(items[0].id, QStringLiteral("linux612"));
        QVERIFY(items[0].isKernel);
        QCOMPARE(items[0].source, PkgBackend::PkgSource::Repo);
        QCOMPARE(items[0].downloadBytes, 145200000LL);
        QCOMPARE(items[1].id, QStringLiteral("firefox"));
        QVERIFY(!items[1].isKernel);
        QCOMPARE(items[2].source, PkgBackend::PkgSource::Aur);

        const QString archText = QStringLiteral(
            "linux 6.12.1.arch1-1 -> 6.12.2.arch1-1\n"
            "mesa 1:24.2.7-1 -> 1:24.2.8-1\n");
        const auto archItems = PkgBackend::parseCheckUpdatesOutput(archText);
        QCOMPARE(archItems.size(), 2);
        QVERIFY(archItems[0].isKernel);
        QCOMPARE(archItems[1].id, QStringLiteral("mesa"));
    }

    void parseFlatpakAndFwupdUpdates()
    {
        const QString fpText = QStringLiteral(
            "org.gimp.GIMP\tGNU Image Manipulation Program\t2.10.38\tstable\tflathub\t92.4 MB\n"
            "org.mozilla.Thunderbird\tThunderbird\t128.5\tstable\tflathub\t110 MB\n");
        const auto fpItems = PkgBackend::parseFlatpakUpdates(fpText, true);
        QCOMPARE(fpItems.size(), 2);
        QCOMPARE(fpItems[0].id, QStringLiteral("org.gimp.GIMP"));
        QCOMPARE(fpItems[0].displayName, QStringLiteral("GNU Image Manipulation Program"));
        QCOMPARE(fpItems[0].source, PkgBackend::PkgSource::Flatpak);
        QVERIFY(fpItems[0].isUserFlatpak);
        QCOMPARE(fpItems[0].downloadBytes, 92400000LL);

        const QByteArray fwJson = QByteArrayLiteral(
            "{\"Devices\":[{\"DeviceId\":\"abc123\",\"Name\":\"System Firmware\","
            "\"Version\":\"1.2.0\",\"Releases\":[{\"Version\":\"1.3.0\","
            "\"Summary\":\"Security fixes\",\"Size\":16777216}]}]}");
        const auto fwItems = PkgBackend::parseFwupdUpdatesJson(fwJson);
        QCOMPARE(fwItems.size(), 1);
        QCOMPARE(fwItems[0].source, PkgBackend::PkgSource::Firmware);
        QCOMPARE(fwItems[0].newVersion, QStringLiteral("1.3.0"));
        QCOMPARE(fwItems[0].downloadBytes, 16777216LL);
    }

    void cachePrefsAndDiagnosticReportRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString cachePath = dir.filePath(QStringLiteral("updates-status.json"));
        PkgBackend::UpdateCheckResult res;
        res.checkedEpoch = 1700000000LL;
        res.rebootRequired = true;
        res.backendName = QStringLiteral("pamac");
        res.items.push_back({QStringLiteral("firefox"), QStringLiteral("Firefox"), QStringLiteral("Web browser"),
                             QStringLiteral("firefox"), QStringLiteral("132.0"), QStringLiteral("133.0"),
                             70000000LL, PkgBackend::PkgSource::Repo, QStringLiteral("extra"), false, false});
        PkgBackend::PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("Flatpak update check failed (system)");
        err.command = QStringLiteral("flatpak remote-ls --updates --system");
        err.exitCode = 1;
        err.stderrText = QStringLiteral("error: Unable to load summary from remote flathub");
        err.stdoutText = QStringLiteral("partial output");
        err.timestamp = QStringLiteral("2027-01-01T17:40:00");
        res.errors.push_back(err);

        QVERIFY(PkgBackend::saveCachedUpdateStatus(res, cachePath));
        const auto loaded = PkgBackend::loadCachedUpdateStatus(cachePath);
        QCOMPARE(loaded.checkedEpoch, 1700000000LL);
        QVERIFY(loaded.rebootRequired);
        QCOMPARE(loaded.items.size(), 1);
        QCOMPARE(loaded.items[0].displayName, QStringLiteral("Firefox"));
        QCOMPARE(loaded.errors.size(), 1);
        QCOMPARE(loaded.errors[0].exitCode, 1);
        QVERIFY(loaded.errors[0].stderrText.contains(QStringLiteral("Unable to load summary")));

        const QString report = PkgBackend::formatDiagnosticReport(err, QStringLiteral("Manjaro Linux"));
        QVERIFY(report.contains(QStringLiteral("flatpak remote-ls --updates --system")));
        QVERIFY(report.contains(QStringLiteral("Exit code: 1")));
        QVERIFY(report.contains(QStringLiteral("Unable to load summary")));
        QVERIFY(report.contains(QStringLiteral("partial output")));

        const QString prefsPath = dir.filePath(QStringLiteral("updates.json"));
        PkgBackend::UpdatePrefs prefs;
        prefs.autoCheck = false;
        prefs.checkIntervalHours = 24;
        prefs.includeFlatpak = true;
        prefs.includeAur = true;
        prefs.includeFirmware = false;
        QVERIFY(PkgBackend::saveUpdatePrefs(prefs, prefsPath));
        const auto lp = PkgBackend::loadUpdatePrefs(prefsPath);
        QVERIFY(!lp.autoCheck);
        QCOMPARE(lp.checkIntervalHours, 24);
        QVERIFY(lp.includeFlatpak);
        QVERIFY(lp.includeAur);
        QVERIFY(!lp.includeFirmware);
    }
};

QTEST_MAIN(TestPkgBackend)
#include "test-pkg-backend.moc"
