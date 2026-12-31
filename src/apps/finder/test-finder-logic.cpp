#include <QDir>
#include <QtTest>

#include "finder-model.hpp"
#include "finder-theme.hpp"

class TestFinderLogic : public QObject
{
    Q_OBJECT

  private slots:
    void eraDetectionAcrossAllThemes()
    {
        QCOMPARE(eraForDesktop(QStringLiteral("cheetah"), false), FinderEra::Cheetah);
        QCOMPARE(eraForDesktop(QStringLiteral("tiger"), false), FinderEra::TigerAqua);
        QCOMPARE(eraForDesktop(QStringLiteral("tiger-metal"), false), FinderEra::TigerMetal);
        QCOMPARE(eraForDesktop(QStringLiteral("tiger"), true), FinderEra::TigerMetal);
        QCOMPARE(eraForDesktop(QStringLiteral("snow-leopard"), false), FinderEra::SnowLeopard);
        QCOMPARE(eraForDesktop(QStringLiteral("mountain-lion"), false), FinderEra::MountainLion);
        QCOMPARE(eraForDesktop(QStringLiteral("yosemite"), false), FinderEra::Yosemite);
        QCOMPARE(eraForDesktop(QStringLiteral("yosemite-dark"), false), FinderEra::Yosemite);
        QCOMPARE(eraForDesktop(QStringLiteral("big-sur"), false), FinderEra::BigSur);
        QCOMPARE(eraForDesktop(QStringLiteral("monterey-dark"), false), FinderEra::BigSur);
        QCOMPARE(eraForDesktop(QStringLiteral("sequoia"), false), FinderEra::BigSur);
        QCOMPARE(eraForDesktop(QStringLiteral("tahoe"), false), FinderEra::LiquidGlass);
        QCOMPARE(eraForDesktop(QStringLiteral("tahoe-dark"), false), FinderEra::LiquidGlass);
        QCOMPARE(eraForDesktop(QStringLiteral("golden-gate"), false), FinderEra::LiquidGlass);
        QCOMPARE(eraForDesktop(QStringLiteral("golden-gate-dark"), false), FinderEra::LiquidGlass);
    }

    void sanitizeStripsBidiAndControlChars()
    {
        const QString evil = QStringLiteral("invoice") + QChar(0x202e) + QStringLiteral("fdp.exe");
        QCOMPARE(sanitizeDisplayName(evil), QStringLiteral("invoicefdp.exe"));

        const QString ctrl = QStringLiteral("foo\nbar\tbaz") + QChar(0x07);
        QCOMPARE(sanitizeDisplayName(ctrl), QStringLiteral("foo?bar?baz?"));

        const QString normal = QStringLiteral("My Photos (2026).jpg");
        QCOMPARE(sanitizeDisplayName(normal), normal);
    }

    void parseProcMountsDeduplicatesAndFlags()
    {
        const QString sample = QStringLiteral(
            "proc /proc proc rw,nosuid 0 0\n"
            "systemd-1 /mnt/storage autofs rw 0 0\n"
            "//192.168.0.2/storage /mnt/storage cifs rw 0 0\n"
            "systemd-1 /mnt/fast-storage autofs rw 0 0\n"
            "/dev/nvme1n1p1 /mnt/data4tb ext4 rw 0 0\n"
            "/dev/sdb1 /run/media/leeo/USB\\040Stick vfat rw 0 0\n"
            "mavernix-gdrive: /home/leeo/Google\\040Drive fuse.rclone rw 0 0\n"
            "other-rclone: /home/leeo/CloudDocs fuse.rclone rw 0 0\n");

        const auto mounts = parseProcMounts(sample, QStringLiteral("/home/leeo"));
        QCOMPARE(mounts.size(), 5);

        auto findByPath = [&](const QString& p) -> const MountLocation* {
            for (const auto& m : mounts)
            {
                if (m.path == p) return &m;
            }
            return nullptr;
        };

        const MountLocation* storage = findByPath(QStringLiteral("/mnt/storage"));
        QVERIFY(storage != nullptr);
        QCOMPARE(storage->fsType, QStringLiteral("cifs"));
        QVERIFY(storage->isNetwork);
        QVERIFY(!storage->isRemovable);

        const MountLocation* fast = findByPath(QStringLiteral("/mnt/fast-storage"));
        QVERIFY(fast != nullptr);
        QCOMPARE(fast->fsType, QStringLiteral("autofs"));
        QVERIFY(fast->isNetwork);

        const MountLocation* usb = findByPath(QStringLiteral("/run/media/leeo/USB Stick"));
        QVERIFY(usb != nullptr);
        QCOMPARE(usb->name, QStringLiteral("USB Stick"));
        QVERIFY(usb->isRemovable);

        QVERIFY(findByPath(QStringLiteral("/home/leeo/Google Drive")) == nullptr);
        QVERIFY(findByPath(QStringLiteral("/home/leeo/CloudDocs")) != nullptr);
    }

    void untrustedDesktopFileCheck()
    {
        const QString downloadsDesktop = QDir::homePath() + QStringLiteral("/Downloads/evil.desktop");
        QVERIFY(isUntrustedDesktopFile(downloadsDesktop));
        QVERIFY(!isUntrustedDesktopFile(QStringLiteral("/usr/share/applications/org.kde.dolphin.desktop")));
        QVERIFY(!isUntrustedDesktopFile(QStringLiteral("/usr/local/share/applications/custom.desktop")));
        QVERIFY(!isUntrustedDesktopFile(QDir::homePath() + QStringLiteral("/.local/share/applications/app.desktop")));
        QVERIFY(!isUntrustedDesktopFile(QDir::homePath() + QStringLiteral("/Downloads/notes.txt")));
    }

    void formatByteSizeDecimal()
    {
        QCOMPARE(formatByteSize(-1), QStringLiteral("--"));
        QCOMPARE(formatByteSize(512), QStringLiteral("512 B"));
        QCOMPARE(formatByteSize(1500), QStringLiteral("1.5 KB"));
        QCOMPARE(formatByteSize(25000), QStringLiteral("25 KB"));
        QCOMPARE(formatByteSize(1500000000LL), QStringLiteral("1.5 GB"));
    }

    void specialHomeFolderIcons()
    {
        const QString home = QStringLiteral("/home/leeo");
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Desktop"), home), QStringLiteral("user-desktop"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Documents"), home), QStringLiteral("folder-documents"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Downloads"), home), QStringLiteral("folder-download"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Music"), home), QStringLiteral("folder-music"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Pictures"), home), QStringLiteral("folder-pictures"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Videos"), home), QStringLiteral("folder-videos"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Public"), home), QStringLiteral("folder-publicshare"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Google Drive"), home), QStringLiteral("folder-cloud"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Apps"), home), QStringLiteral("folder-applications"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Projects"), home), QStringLiteral("folder"));
        QCOMPARE(folderIconNameForPath(QStringLiteral("/home/leeo/Code/Documents"), home), QStringLiteral("folder"));
    }

    void themeEngineReadsIconThemeFromShellJson()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonPath = dir.filePath(QStringLiteral("shell.json"));
        QFile file(jsonPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({
            "desktop": "snow-leopard",
            "theme": {
                "icons": { "theme": "MacOS-SnowLeopard" },
                "controls": { "dark": false }
            }
        })");
        file.close();

        const QByteArray oldEnv = qgetenv("DESKTOP_SHELL_SETTINGS");
        qputenv("DESKTOP_SHELL_SETTINGS", jsonPath.toUtf8());
        FinderThemeEngine engine;
        QCOMPARE(engine.spec().era, FinderEra::SnowLeopard);
        QCOMPARE(engine.spec().iconTheme, QStringLiteral("MacOS-SnowLeopard"));

        // Verify fallback to theme_icon_theme when theme.icons.theme is absent.
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(R"({
            "desktop": "golden-gate-dark",
            "theme_icon_theme": "GoldenGate",
            "theme": { "controls": { "dark": true } }
        })");
        file.close();
        engine.reload();
        QCOMPARE(engine.spec().era, FinderEra::LiquidGlass);
        QVERIFY(engine.spec().dark);
        QCOMPARE(engine.spec().iconTheme, QStringLiteral("GoldenGate"));

        if (oldEnv.isEmpty())
        {
            qunsetenv("DESKTOP_SHELL_SETTINGS");
        }
        else
        {
            qputenv("DESKTOP_SHELL_SETTINGS", oldEnv);
        }
    }

    void eraProgressionProperties()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonPath = dir.filePath(QStringLiteral("shell.json"));
        const QByteArray oldEnv = qgetenv("DESKTOP_SHELL_SETTINGS");
        auto loadDesktop = [&](const char* desktop) {
            QFile file(jsonPath);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                return FinderThemeSpec{};
            }
            const QByteArray payload = QByteArray("{\"desktop\":\"") + desktop +
                                       "\",\"theme\":{\"controls\":{\"dark\":false}}}";
            file.write(payload);
            file.close();
            qputenv("DESKTOP_SHELL_SETTINGS", jsonPath.toUtf8());
            FinderThemeEngine engine;
            return engine.spec();
        };

        const auto cheetah = loadDesktop("cheetah");
        QCOMPARE(cheetah.era, FinderEra::Cheetah);
        QVERIFY(!cheetah.hasSidebar);
        QVERIFY(cheetah.pinstripeToolbar);

        const auto tigerMetal = loadDesktop("tiger-metal");
        QCOMPARE(tigerMetal.era, FinderEra::TigerMetal);
        QVERIFY(tigerMetal.recessedBoxes);
        QVERIFY(!tigerMetal.showSidebarHeaders);
        QCOMPARE(tigerMetal.sidebarIconSize, 22);

        const auto sl = loadDesktop("snow-leopard");
        QCOMPARE(sl.era, FinderEra::SnowLeopard);
        QVERIFY(sl.sidebarDisclosureTriangles);
        QCOMPARE(sl.sidebarIconMode, SidebarIconMode::ColorTheme);

        const auto ml = loadDesktop("mountain-lion");
        QCOMPARE(ml.era, FinderEra::MountainLion);
        QCOMPARE(ml.sidebarIconMode, SidebarIconMode::EtchedGrey);
        QVERIFY(ml.uppercaseSidebarHeaders);

        const auto bs = loadDesktop("big-sur");
        QCOMPARE(bs.era, FinderEra::BigSur);
        QVERIFY(bs.fullHeightSidebar);
        QCOMPARE(bs.sidebarIconMode, SidebarIconMode::AccentOutline);
        QVERIFY(bs.showToolbarTitle);

        const auto gg = loadDesktop("golden-gate");
        QCOMPARE(gg.era, FinderEra::LiquidGlass);
        QCOMPARE(gg.sidebarIconMode, SidebarIconMode::MonoAdaptive);
        QCOMPARE(gg.sidebarCardRadius, 12);

        if (oldEnv.isEmpty())
        {
            qunsetenv("DESKTOP_SHELL_SETTINGS");
        }
        else
        {
            qputenv("DESKTOP_SHELL_SETTINGS", oldEnv);
        }
    }
};

QTEST_MAIN(TestFinderLogic)
#include "test-finder-logic.moc"
