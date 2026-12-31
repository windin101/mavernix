#include <QDir>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "finder-info.hpp"
#include "finder-model.hpp"
#include "finder-ops.hpp"
#include "finder-sidebar.hpp"
#include "finder-theme.hpp"
#include "finder-thumbs.hpp"
#include "finder-views.hpp"
#include <QCryptographicHash>
#include <sys/stat.h>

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

    void uniqueAvailableNameHandlesExtensionsAndCollisions()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString base = dir.path();

        QCOMPARE(uniqueAvailableName(base, QStringLiteral("report.txt")), QStringLiteral("report.txt"));

        QFile f1(base + QStringLiteral("/report.txt"));
        QVERIFY(f1.open(QIODevice::WriteOnly));
        f1.close();
        QCOMPARE(uniqueAvailableName(base, QStringLiteral("report.txt")), QStringLiteral("report copy.txt"));

        QFile f2(base + QStringLiteral("/report copy.txt"));
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.close();
        QCOMPARE(uniqueAvailableName(base, QStringLiteral("report.txt")), QStringLiteral("report copy 2.txt"));

        // Compound archive extension stays intact
        QFile a1(base + QStringLiteral("/backup.tar.gz"));
        QVERIFY(a1.open(QIODevice::WriteOnly));
        a1.close();
        QCOMPARE(uniqueAvailableName(base, QStringLiteral("backup.tar.gz")), QStringLiteral("backup copy.tar.gz"));

        // Folder without extension
        QVERIFY(QDir(base).mkdir(QStringLiteral("Notes")));
        QCOMPARE(uniqueAvailableName(base, QStringLiteral("Notes")), QStringLiteral("Notes copy"));
    }

    void descendantPathGuard()
    {
        QVERIFY(isDescendantOrSamePath(QStringLiteral("/home/leeo/Code"), QStringLiteral("/home/leeo/Code")));
        QVERIFY(isDescendantOrSamePath(QStringLiteral("/home/leeo/Code/sub/file"), QStringLiteral("/home/leeo/Code")));
        QVERIFY(!isDescendantOrSamePath(QStringLiteral("/home/leeo/Code2"), QStringLiteral("/home/leeo/Code")));
        QVERIFY(!isDescendantOrSamePath(QStringLiteral("/home/leeo/Docs"), QStringLiteral("/home/leeo/Code")));
    }

    void trashInfoEncodingAndTraversalDefense()
    {
        const QString pathWithSpaces = QStringLiteral("/home/leeo/My Folder/file 1.txt");
        QCOMPARE(decodeTrashInfoPath(encodeTrashInfoPath(pathWithSpaces)), pathWithSpaces);

        QString err;
        QVERIFY(validateTrashRestoreTarget(QStringLiteral("/home/leeo/Documents/note.txt"), &err));
        QVERIFY(!validateTrashRestoreTarget(QStringLiteral("relative/path.txt"), &err));
        QVERIFY(!validateTrashRestoreTarget(QStringLiteral("/home/leeo/../../.bashrc"), &err));
        QVERIFY(!validateTrashRestoreTarget(QStringLiteral("/"), &err));
        QVERIFY(!validateTrashRestoreTarget(QDir::homePath(), &err));
        QVERIFY(!validateTrashRestoreTarget(QStringLiteral("/home/leeo/bad\nname"), &err));
    }

    void archiveListingBlocksZipSlipAndSymlinkEscape()
    {
        QString err;
        const QString safe = QStringLiteral(
            "-rw-r--r--  0 1000 1000 12 Dec 31 12:00 hello.txt\n"
            "drwxr-xr-x  0 1000 1000  0 Dec 31 12:00 sub/\n"
            "-rw-r--r--  0 1000 1000  5 Dec 31 12:00 sub/inner.txt\n"
            "lrwxrwxrwx  0 1000 1000  0 Dec 31 12:00 sub/oklink -> ../hello.txt\n");
        QVERIFY2(validateArchiveListing(safe, &err), qPrintable(err));

        const QString zipSlip = QStringLiteral(
            "-rw-r--r--  0 1000 1000 12 Dec 31 12:00 ../evil.txt\n");
        QVERIFY(!validateArchiveListing(zipSlip, &err));

        const QString absEntry = QStringLiteral(
            "-rw-r--r--  0 1000 1000 12 Dec 31 12:00 /etc/passwd\n");
        QVERIFY(!validateArchiveListing(absEntry, &err));

        const QString symEscape = QStringLiteral(
            "lrwxrwxrwx  0 1000 1000  0 Dec 31 12:00 sub/escape -> ../../secret\n");
        QVERIFY(!validateArchiveListing(symEscape, &err));

        const QString hardEscape = QStringLiteral(
            "hrw-r--r--  0 1000 1000  0 Dec 31 12:00 dup link to ../../outside\n");
        QVERIFY(!validateArchiveListing(hardEscape, &err));
    }

    void removeRecursivelySafeNeverFollowsSymlinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString victimDir = dir.filePath(QStringLiteral("victim"));
        const QString sentinelDir = dir.filePath(QStringLiteral("sentinel"));
        QVERIFY(QDir().mkdir(victimDir));
        QVERIFY(QDir().mkdir(sentinelDir));

        const QString sentinelFile = sentinelDir + QStringLiteral("/keep.txt");
        QFile sf(sentinelFile);
        QVERIFY(sf.open(QIODevice::WriteOnly));
        sf.write("DO_NOT_DELETE");
        sf.close();

        const QString linkPath = victimDir + QStringLiteral("/link_to_sentinel");
        QVERIFY(QFile::link(sentinelDir, linkPath));

        QString err;
        QVERIFY2(removeRecursivelySafe(victimDir, &err), qPrintable(err));
        QVERIFY(!pathExistsNoFollow(victimDir));
        QVERIFY(QFileInfo::exists(sentinelFile));
    }

    void copyAndMovePreserveSymlinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString srcDir = dir.filePath(QStringLiteral("src"));
        const QString dstDir = dir.filePath(QStringLiteral("dst"));
        const QString movedDir = dir.filePath(QStringLiteral("moved"));
        QVERIFY(QDir().mkdir(srcDir));

        QFile rf(srcDir + QStringLiteral("/real.txt"));
        QVERIFY(rf.open(QIODevice::WriteOnly));
        rf.write("hello world");
        rf.close();
        QVERIFY(QFile::link(QStringLiteral("real.txt"), srcDir + QStringLiteral("/alias")));

        QString err;
        QVERIFY2(copyEntrySafe(srcDir, dstDir, nullptr, {}, &err), qPrintable(err));
        QVERIFY(QFileInfo(dstDir + QStringLiteral("/alias")).isSymLink());
        QCOMPARE(QFileInfo(dstDir + QStringLiteral("/alias")).symLinkTarget(),
                 QFileInfo(dstDir + QStringLiteral("/real.txt")).absoluteFilePath());

        QVERIFY2(moveEntrySafe(dstDir, movedDir, nullptr, {}, &err), qPrintable(err));
        QVERIFY(!pathExistsNoFollow(dstDir));
        QVERIFY(QFileInfo(movedDir + QStringLiteral("/alias")).isSymLink());
        QVERIFY(QFileInfo::exists(movedDir + QStringLiteral("/real.txt")));
    }

    void modelMimeDataAndDropEmission()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("sub")));
        QFile f(dir.filePath(QStringLiteral("a.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("data");
        f.close();

        FinderDirModel model;
        QSignalSpy loaded(&model, &FinderDirModel::loadFinished);
        model.loadDirectory(dir.path(), false);
        QVERIFY(loaded.wait(3000));
        QVERIFY(model.rowCount() >= 2);

        // Deduplicates multiple columns of the same row into one file:// URL.
        const QModelIndexList idxs = {model.index(0, 0), model.index(0, 1)};
        QMimeData* mime = model.mimeData(idxs);
        QVERIFY(mime != nullptr);
        QCOMPARE(mime->urls().size(), 1);
        QVERIFY(mime->urls().first().isLocalFile());

        QSignalSpy dropped(&model, &FinderDirModel::filesDropped);
        QVERIFY(model.dropMimeData(mime, Qt::MoveAction, -1, -1, QModelIndex()));
        QCOMPARE(dropped.count(), 1);
        const QList<QVariant> args = dropped.takeFirst();
        QCOMPARE(args.at(1).toString(), QDir::cleanPath(dir.path()));
        QVERIFY(args.at(2).toBool()); // same filesystem move
        delete mime;
    }

    void pinnedFavoritesRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("finder.json"));
        const QStringList input = {
            QStringLiteral("/home/leeo/Code"),
            QStringLiteral("/mnt/storage/Projects"),
            QStringLiteral("/home/leeo/Code/"), // duplicate
        };
        QVERIFY(savePinnedFavorites(cfgPath, input));
        const QStringList loaded = loadPinnedFavorites(cfgPath);
        QCOMPARE(loaded.size(), 2);
        QCOMPARE(loaded[0], QStringLiteral("/home/leeo/Code"));
        QCOMPARE(loaded[1], QStringLiteral("/mnt/storage/Projects"));
    }

    void iconAndListViewDoubleClickFiresOnce()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile f(dir.filePath(QStringLiteral("sample.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hi");
        f.close();

        FinderDirModel model;
        QSignalSpy loaded(&model, &FinderDirModel::loadFinished);
        model.loadDirectory(dir.path(), false);
        QVERIFY(loaded.wait(3000));
        QCOMPARE(model.rowCount(), 1);

        FinderIconView iconView;
        iconView.setModel(&model);
        QSignalSpy iconAct(&iconView, &FinderIconView::entryActivated);
        emit iconView.doubleClicked(model.index(0, 0));
        emit iconView.activated(model.index(0, 0));
        QCOMPARE(iconAct.count(), 1);

        FinderListView listView;
        listView.setModel(&model);
        QSignalSpy listAct(&listView, &FinderListView::entryActivated);
        emit listView.doubleClicked(model.index(0, 0));
        emit listView.activated(model.index(0, 0));
        QCOMPARE(listAct.count(), 1);
    }

    void freedesktopThumbPathMatchesSpec()
    {
        const QString p = QStringLiteral("/home/leeo/Pictures/My Photo.png");
        const QString uri = freedesktopThumbUri(p);
        QCOMPARE(uri, QStringLiteral("file:///home/leeo/Pictures/My%20Photo.png"));

        const QString md5 = QString::fromLatin1(
            QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex());
        const QString normal = freedesktopThumbPath(p, false);
        const QString large = freedesktopThumbPath(p, true);
        QVERIFY(normal.endsWith(QStringLiteral("/thumbnails/normal/") + md5 + QStringLiteral(".png")));
        QVERIFY(large.endsWith(QStringLiteral("/thumbnails/large/") + md5 + QStringLiteral(".png")));

        QVERIFY(!isThumbnailEligiblePath(QStringLiteral("/mnt/storage/a.jpg")));
        QVERIFY(!isThumbnailEligiblePath(QDir::homePath() + QStringLiteral("/Google Drive/a.jpg")));
        QVERIFY(!isThumbnailEligiblePath(QDir::homePath() + QStringLiteral("/.cache/thumbnails/normal/abc.png")));
        QVERIFY(isThumbnailEligiblePath(QDir::homePath() + QStringLiteral("/Pictures/a.jpg")));
    }

    void classifyPreviewPathCoversAllTypes()
    {
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/pic.png"), false, false), PreviewKind::Image);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/vec.svg"), false, false), PreviewKind::Svg);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/doc.pdf"), false, false), PreviewKind::Pdf);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/clip.mp4"), false, false), PreviewKind::Video);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/song.flac"), false, false), PreviewKind::Audio);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/main.cpp"), false, false), PreviewKind::Text);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/meson.build"), false, false), PreviewKind::Text);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/folder"), true, false), PreviewKind::Folder);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/link.png"), false, true), PreviewKind::Generic);
        QCOMPARE(classifyPreviewPath(QStringLiteral("/a/blob.bin"), false, false), PreviewKind::Generic);
    }

    void folderStatsSafeHandlesSymlinkCycles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString sub = dir.filePath(QStringLiteral("sub"));
        QVERIFY(QDir().mkpath(sub));

        QFile f1(dir.filePath(QStringLiteral("a.bin")));
        QVERIFY(f1.open(QIODevice::WriteOnly));
        f1.write(QByteArray(100, 'a'));
        f1.close();

        QFile f2(sub + QStringLiteral("/b.bin"));
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.write(QByteArray(250, 'b'));
        f2.close();

        QVERIFY(QFile::link(dir.path(), sub + QStringLiteral("/loop")));

        const FolderStats st = calculateFolderStatsSafe(dir.path());
        QVERIFY(!st.truncated);
        QCOMPARE(st.totalBytes, 350);
        QCOMPARE(st.fileCount, 2);
        QCOMPARE(st.dirCount, 1);
        QCOMPARE(st.symlinkCount, 1);
    }

    void readTextPreviewSafeTruncatesDetectsBinaryAndRejectsSymlink()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString txtPath = dir.filePath(QStringLiteral("note.txt"));
        QFile tf(txtPath);
        QVERIFY(tf.open(QIODevice::WriteOnly));
        tf.write("hello world 1234567890");
        tf.close();

        bool truncated = false;
        bool isBinary = false;
        const QString full = readTextPreviewSafe(txtPath, 64, &truncated, &isBinary);
        QCOMPARE(full, QStringLiteral("hello world 1234567890"));
        QVERIFY(!truncated);
        QVERIFY(!isBinary);

        const QString cut = readTextPreviewSafe(txtPath, 5, &truncated, &isBinary);
        QCOMPARE(cut, QStringLiteral("hello"));
        QVERIFY(truncated);
        QVERIFY(!isBinary);

        const QString binPath = dir.filePath(QStringLiteral("data.bin"));
        QFile bf(binPath);
        QVERIFY(bf.open(QIODevice::WriteOnly));
        bf.write(QByteArray("abc\0def", 7));
        bf.close();

        const QString binRes = readTextPreviewSafe(binPath, 64, &truncated, &isBinary);
        QVERIFY(binRes.isEmpty());
        QVERIFY(isBinary);

        const QString linkPath = dir.filePath(QStringLiteral("note-link.txt"));
        QVERIFY(QFile::link(txtPath, linkPath));
        const QString linkRes = readTextPreviewSafe(linkPath, 64, &truncated, &isBinary);
        QVERIFY(linkRes.isEmpty());
    }

    void applyPermissionsSafeUpdatesFileAndRejectsSymlink()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString filePath = dir.filePath(QStringLiteral("perm.txt"));
        QFile f(filePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();

        QString err;
        QVERIFY(applyPermissionsSafe(filePath, 0640, &err));
        struct stat st{};
        QCOMPARE(::lstat(QFile::encodeName(filePath).constData(), &st), 0);
        QCOMPARE(static_cast<int>(st.st_mode & 0777), 0640);

        const QString linkPath = dir.filePath(QStringLiteral("perm-link"));
        QVERIFY(QFile::link(filePath, linkPath));
        QVERIFY(!applyPermissionsSafe(linkPath, 0777, &err));
        QCOMPARE(::lstat(QFile::encodeName(filePath).constData(), &st), 0);
        QCOMPARE(static_cast<int>(st.st_mode & 0777), 0640);
    }

    void recursiveSearchSafeFindsNestedAndSkipsSymlinkLoops()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString deep = dir.filePath(QStringLiteral("level1/level2"));
        QVERIFY(QDir().mkpath(deep));

        QFile f1(deep + QStringLiteral("/TargetReport.md"));
        QVERIFY(f1.open(QIODevice::WriteOnly));
        f1.write("ok");
        f1.close();

        QFile hidden(deep + QStringLiteral("/.target-hidden.txt"));
        QVERIFY(hidden.open(QIODevice::WriteOnly));
        hidden.write("shh");
        hidden.close();

        QVERIFY(QFile::link(dir.path(), deep + QStringLiteral("/loop")));

        bool truncated = false;
        const auto res = searchDirectoryRecursiveSafe(
            dir.path(), QStringLiteral("target"), false, nullptr, 6, 50, 1000, &truncated);
        QVERIFY(!truncated);
        QCOMPARE(res.size(), 1);
        QCOMPARE(res.first().name, QStringLiteral("TargetReport.md"));

        const auto withHidden = searchDirectoryRecursiveSafe(
            dir.path(), QStringLiteral("target"), true, nullptr, 6, 50, 1000, &truncated);
        QCOMPARE(withHidden.size(), 2);
    }
};

QTEST_MAIN(TestFinderLogic)
#include "test-finder-logic.moc"
