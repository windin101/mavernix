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

    void nbspSizesAndFlatpakParsing()
    {
        QCOMPARE(PkgBackend::parseHumanSize(QString::fromUtf8("42.4\xc2\xa0MB")), 42400000LL);
        QCOMPARE(PkgBackend::parseHumanSize(QString::fromUtf8("137.7\xe2\x80\xafMB")), 137700000LL);

        const QString fpText = QString::fromUtf8(
            "org.prismlauncher.PrismLauncher\tPrism Launcher\t12.0.0\tstable\tflathub\t42.4\xc2\xa0MB\n"
            "ai.storyteller.lightcraft\tlightcraft\t\tstable\tartcraft-oci\t174.1\xc2\xa0MB\n");
        const auto items = PkgBackend::parseFlatpakUpdates(fpText, false);
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].downloadBytes, 42400000LL);
        QCOMPARE(items[1].downloadBytes, 174100000LL);
    }

    void packageAndFlatpakValidators()
    {
        QVERIFY(PkgBackend::isValidPkgName(QStringLiteral("antigravity")));
        QVERIFY(PkgBackend::isValidPkgName(QStringLiteral("visual-studio-code-bin")));
        QVERIFY(PkgBackend::isValidPkgName(QStringLiteral("lib32-tdb")));
        QVERIFY(PkgBackend::isValidPkgName(QStringLiteral("python@3.14+git_1")));
        QVERIFY(!PkgBackend::isValidPkgName(QString()));
        QVERIFY(!PkgBackend::isValidPkgName(QStringLiteral("--no-confirm")));
        QVERIFY(!PkgBackend::isValidPkgName(QStringLiteral("foo bar")));
        QVERIFY(!PkgBackend::isValidPkgName(QStringLiteral("foo;rm")));
        QVERIFY(!PkgBackend::isValidPkgName(QStringLiteral(" pkg")));
        QVERIFY(!PkgBackend::isValidPkgName(QStringLiteral("..")));
        QVERIFY(!PkgBackend::isValidPkgName(QStringLiteral(".hidden")));
        QVERIFY(!PkgBackend::isValidPkgName(QStringLiteral("a..b")));

        QVERIFY(PkgBackend::isValidFlatpakAppId(QStringLiteral("org.prismlauncher.PrismLauncher")));
        QVERIFY(PkgBackend::isValidFlatpakAppId(QStringLiteral("ai.storyteller.lightcraft")));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QString()));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QStringLiteral("-y")));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QStringLiteral("nodots")));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QStringLiteral("org.foo/bar")));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QStringLiteral("..")));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QStringLiteral("a.b")));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QStringLiteral("-a.b.c")));
        QVERIFY(!PkgBackend::isValidFlatpakAppId(QStringLiteral("a..b.c")));

        const QString gzipBin = PkgBackend::findTrustedSystemBinary(QStringLiteral("gzip"));
        QVERIFY(!gzipBin.isEmpty());
        QVERIFY(gzipBin.startsWith(QStringLiteral("/usr/bin/")) || gzipBin.startsWith(QStringLiteral("/bin/")));
        QVERIFY(PkgBackend::findTrustedSystemBinary(QStringLiteral("../bin/sh")).isEmpty());
    }

    void planAllUpdateStepsSplitsRepoAurAndFlatpak()
    {
        PkgBackend::UpdateCheckResult res;
        res.items.push_back({QStringLiteral("firefox"), QStringLiteral("Firefox"), QString(), QString(),
                             QStringLiteral("132"), QStringLiteral("133"), 0,
                             PkgBackend::PkgSource::Repo, QStringLiteral("extra"), false, false});
        res.items.push_back({QStringLiteral("antigravity"), QStringLiteral("antigravity"), QString(), QString(),
                             QStringLiteral("2.36"), QStringLiteral("2.43"), 0,
                             PkgBackend::PkgSource::Aur, QStringLiteral("aur"), false, false});
        res.items.push_back({QStringLiteral("antigravity"), QStringLiteral("antigravity"), QString(), QString(),
                             QStringLiteral("2.36"), QStringLiteral("2.43"), 0,
                             PkgBackend::PkgSource::Aur, QStringLiteral("aur"), false, false});
        res.items.push_back({QStringLiteral("codeburn"), QStringLiteral("codeburn"), QString(), QString(),
                             QStringLiteral("0.9"), QStringLiteral("0.10"), 0,
                             PkgBackend::PkgSource::Aur, QStringLiteral("aur"), false, false});
        res.items.push_back({QStringLiteral("org.prismlauncher.PrismLauncher"), QStringLiteral("Prism"), QString(), QString(),
                             QStringLiteral("branch stable"), QStringLiteral("12.0.0"), 0,
                             PkgBackend::PkgSource::Flatpak, QStringLiteral("flathub"), false, false});
        res.items.push_back({QStringLiteral("ai.storyteller.lightcraft"), QStringLiteral("lightcraft"), QString(), QString(),
                             QStringLiteral("branch stable"), QString(), 0,
                             PkgBackend::PkgSource::Flatpak, QStringLiteral("artcraft-oci"), false, true});

        QVector<PkgBackend::PkgErrorInfo> errs;
        const auto steps = PkgBackend::planAllUpdateSteps(
            res, true, QStringLiteral("/usr/bin/pamac"), QStringLiteral("/usr/bin/pkexec"),
            QStringLiteral("/usr/bin/pacman"), QStringLiteral("/usr/bin/flatpak"),
            QStringLiteral("/usr/bin/fwupdmgr"), &errs);
        QVERIFY(errs.isEmpty());
        QCOMPARE(steps.size(), 4);
        QVERIFY(steps[0].isSystemRepo);
        QCOMPARE(steps[0].args, (QStringList{QStringLiteral("upgrade"), QStringLiteral("--no-confirm"), QStringLiteral("--no-aur")}));
        QVERIFY(steps[1].isAur);
        QCOMPARE(steps[1].args, (QStringList{QStringLiteral("build"), QStringLiteral("--no-confirm"),
                                             QStringLiteral("antigravity"), QStringLiteral("codeburn")}));
        QVERIFY(steps[2].isFlatpakSystem);
        QVERIFY(steps[2].args.contains(QStringLiteral("--noninteractive")));
        QVERIFY(steps[3].isFlatpakUser);
        QVERIFY(steps[3].args.contains(QStringLiteral("--noninteractive")));

        // includeAur = false omits AUR build step.
        const auto noAurSteps = PkgBackend::planAllUpdateSteps(
            res, false, QStringLiteral("/usr/bin/pamac"), QStringLiteral("/usr/bin/pkexec"),
            QStringLiteral("/usr/bin/pacman"), QStringLiteral("/usr/bin/flatpak"),
            QStringLiteral("/usr/bin/fwupdmgr"), &errs);
        QVERIFY(errs.isEmpty());
        QCOMPARE(noAurSteps.size(), 3);
        QVERIFY(!noAurSteps[1].isAur);

        // Missing pamac reports planning error for AUR while still planning Flatpak.
        PkgBackend::UpdateCheckResult aurAndFp;
        aurAndFp.items.push_back(res.items[1]);
        aurAndFp.items.push_back(res.items[5]);
        QVector<PkgBackend::PkgErrorInfo> missingErrs;
        const auto partialSteps = PkgBackend::planAllUpdateSteps(
            aurAndFp, true, QString(), QStringLiteral("/usr/bin/pkexec"),
            QStringLiteral("/usr/bin/pacman"), QStringLiteral("/usr/bin/flatpak"),
            QString(), &missingErrs);
        QCOMPARE(missingErrs.size(), 1);
        QCOMPARE(partialSteps.size(), 1);
        QVERIFY(partialSteps[0].isFlatpakUser);
    }

    void filtersPhantomFlatpakOciUpdatesByAltId()
    {
        const QString fpText = QStringLiteral(
            "ai.storyteller.deckcraft\tDeckCraft\t0.21.0\tstable\tartcraft-oci\t137.7 MB\t5b690b6c526d\n"
            "ai.storyteller.photocraft\tPhotoCraft\t0.26.0\tstable\tartcraft-oci\t260 MB\tdeadbeef1234\n"
            "org.gimp.GIMP\tGIMP\t3.0.0\tstable\tflathub\t95 MB\tabcdef012345\n"
            "org.mozilla.Firefox\tFirefox\t135.0\tstable\tflathub\t80 MB\n");

        const auto parsed = PkgBackend::parseFlatpakUpdates(fpText, true);
        QCOMPARE(parsed.size(), 4);
        QCOMPARE(parsed[0].branch, QStringLiteral("stable"));
        QCOMPARE(parsed[0].remoteCommit, QStringLiteral("5b690b6c526d"));
        QCOMPARE(parsed[3].branch, QStringLiteral("stable"));
        QVERIFY(parsed[3].remoteCommit.isEmpty());

        const QString ociInfo = QStringLiteral(
            "        ID: ai.storyteller.deckcraft\n"
            "    Commit: bf0443407f771717906d1d774df5454091ecbaf7abcc05755485e4a1c3d0d843\n"
            "    Alt-id: 5b690b6c526d167b74ed8dc666d47ebc360e807e1b819922e6845112918aefc6\n");
        QCOMPARE(PkgBackend::parseFlatpakInfoAltId(ociInfo),
                 QStringLiteral("5b690b6c526d167b74ed8dc666d47ebc360e807e1b819922e6845112918aefc6"));

        const QString flathubInfo = QStringLiteral(
            "        ID: org.gimp.GIMP\n"
            "    Commit: 1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef\n");
        QVERIFY(PkgBackend::parseFlatpakInfoAltId(flathubInfo).isEmpty());

        QVector<PkgBackend::PkgUpdateItem> items = parsed;
        items.push_back({QStringLiteral("mesa"), QStringLiteral("Mesa"), QString(), QString(),
                         QStringLiteral("24.2"), QStringLiteral("24.3"), 0,
                         PkgBackend::PkgSource::Repo, QStringLiteral("extra"), false, false});

        const auto filtered = PkgBackend::filterAlreadyInstalledFlatpakOciUpdates(
            items, [](const PkgBackend::PkgUpdateItem& item) -> QString {
                if (item.id == QLatin1String("ai.storyteller.deckcraft"))
                {
                    return QStringLiteral("5b690b6c526d167b74ed8dc666d47ebc360e807e1b819922e6845112918aefc6");
                }
                if (item.id == QLatin1String("ai.storyteller.photocraft"))
                {
                    return QStringLiteral("ad9eb94da6c56afefbcd624dea929a1205999e43971685609f564e24c8954321");
                }
                return {};
            });

        // DeckCraft (matching Alt-id) dropped; PhotoCraft (new digest), both Flathub apps, and Mesa kept.
        QCOMPARE(filtered.size(), 4);
        QCOMPARE(filtered[0].id, QStringLiteral("ai.storyteller.photocraft"));
        QCOMPARE(filtered[1].id, QStringLiteral("org.gimp.GIMP"));
        QCOMPARE(filtered[2].id, QStringLiteral("org.mozilla.Firefox"));
        QCOMPARE(filtered[3].id, QStringLiteral("mesa"));
    }
};

QTEST_MAIN(TestPkgBackend)
#include "test-pkg-backend.moc"
