#include <QDir>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "finder-actions.hpp"
#include "finder-connect.hpp"
#include "finder-gallery.hpp"
#include "finder-info.hpp"
#include "finder-model.hpp"
#include "finder-ops.hpp"
#include "finder-prefs.hpp"
#include "finder-sidebar.hpp"
#include "finder-tags.hpp"
#include "finder-theme.hpp"
#include "finder-thumbs.hpp"
#include "finder-undo.hpp"
#include "finder-view-options.hpp"
#include "finder-views.hpp"
#include "finder-window.hpp"
#include "unified-chrome.hpp"
#include <QAction>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenuBar>
#include <sys/stat.h>
#include <unistd.h>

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
            "mavernix-onedrive: /home/leeo/OneDrive fuse.rclone rw 0 0\n"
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
        QVERIFY(findByPath(QStringLiteral("/home/leeo/OneDrive")) == nullptr);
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

    void resolveFinderLaunchPathHandlesUrlsTrashTildeAndFiles()
    {
        const QString expectedTrash = trashFilesDir();
        QCOMPARE(resolveFinderLaunchPath(QStringLiteral("trash:///")), expectedTrash);
        QCOMPARE(resolveFinderLaunchPath(QStringLiteral("trash:/")), expectedTrash);
        QCOMPARE(resolveFinderLaunchPath(QStringLiteral("file:///tmp/some%20dir")),
                 QStringLiteral("/tmp/some dir"));
        QCOMPARE(resolveFinderLaunchPath(QStringLiteral("~")), QDir::cleanPath(QDir::homePath()));
        QCOMPARE(resolveFinderLaunchPath(QStringLiteral("~/Desktop")),
                 QDir::cleanPath(QDir::homePath() + QStringLiteral("/Desktop")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fpath = dir.filePath(QStringLiteral("doc.txt"));
        QFile f(fpath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("ok");
        f.close();
        QCOMPARE(resolveFinderLaunchPath(fpath), QDir::cleanPath(dir.path()));
    }

    void windowPrefsAndPinnedFavoritesCoexistInJson()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("finder.json"));

        const QStringList favs = {QStringLiteral("/home/leeo/Code"), QStringLiteral("/home/leeo/Docs")};
        QVERIFY(savePinnedFavorites(cfgPath, favs));

        FinderWindowPrefs prefs;
        prefs.width = 1280;
        prefs.height = 800;
        prefs.viewMode = 1;
        prefs.iconSize = 96;
        prefs.showPathBar = false;
        prefs.showStatusBar = true;
        prefs.showSidebar = false;
        prefs.showHidden = true;
        QVERIFY(saveFinderWindowPrefs(cfgPath, prefs));

        const QStringList favs2 = {QStringLiteral("/home/leeo/Projects")};
        QVERIFY(savePinnedFavorites(cfgPath, favs2));

        const QStringList loadedFavs = loadPinnedFavorites(cfgPath);
        QCOMPARE(loadedFavs, favs2);

        const FinderWindowPrefs loadedPrefs = loadFinderWindowPrefs(cfgPath);
        QCOMPARE(loadedPrefs.width, 1280);
        QCOMPARE(loadedPrefs.height, 800);
        QCOMPARE(loadedPrefs.viewMode, 1);
        QCOMPARE(loadedPrefs.iconSize, 96);
        QCOMPARE(loadedPrefs.showPathBar, false);
        QCOMPARE(loadedPrefs.showStatusBar, true);
        QCOMPARE(loadedPrefs.showSidebar, false);
        QCOMPARE(loadedPrefs.showHidden, true);
    }

    void favoritesOrderingAndReorderPreservesAllItems()
    {
        const QStringList defaults = {
            QStringLiteral("/home/leeo"),
            QStringLiteral("/home/leeo/Desktop"),
            QStringLiteral("/home/leeo/Documents"),
        };
        const QStringList pinned = {QStringLiteral("/home/leeo/Code")};
        const QStringList saved = {
            QStringLiteral("/home/leeo/Code"),
            QStringLiteral("/home/leeo/Removed"),
            QStringLiteral("/home/leeo/Documents"),
        };
        const QStringList ordered = buildOrderedFavorites(defaults, pinned, saved);
        QCOMPARE(ordered, (QStringList{
            QStringLiteral("/home/leeo/Code"),
            QStringLiteral("/home/leeo/Documents"),
            QStringLiteral("/home/leeo"),
            QStringLiteral("/home/leeo/Desktop"),
        }));

        // Move item down: index 0 -> target 3 (after index 2)
        const QStringList movedDown = reorderFavoritePath(ordered, QStringLiteral("/home/leeo/Code"), 3);
        QCOMPARE(movedDown, (QStringList{
            QStringLiteral("/home/leeo/Documents"),
            QStringLiteral("/home/leeo"),
            QStringLiteral("/home/leeo/Code"),
            QStringLiteral("/home/leeo/Desktop"),
        }));

        // Move item up: index 3 -> target 0
        const QStringList movedUp = reorderFavoritePath(movedDown, QStringLiteral("/home/leeo/Desktop"), 0);
        QCOMPARE(movedUp, (QStringList{
            QStringLiteral("/home/leeo/Desktop"),
            QStringLiteral("/home/leeo/Documents"),
            QStringLiteral("/home/leeo"),
            QStringLiteral("/home/leeo/Code"),
        }));

        // Unknown item leaves list untouched
        QCOMPARE(reorderFavoritePath(movedUp, QStringLiteral("/nonexistent"), 0), movedUp);
    }

    void sidebarCollapsedAndOrderCoexistWithWindowPrefs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("finder.json"));

        FinderWindowPrefs prefs;
        prefs.viewMode = 1;
        prefs.favoritesCollapsed = true;
        prefs.devicesCollapsed = false;
        QVERIFY(saveFinderWindowPrefs(cfgPath, prefs));
        QVERIFY(savePinnedFavorites(cfgPath, {QStringLiteral("/home/leeo/Work")}));
        QVERIFY(saveFavoritesOrder(cfgPath, {QStringLiteral("/home/leeo/Work"), QStringLiteral("/home/leeo")}));

        const FinderWindowPrefs loadedPrefs = loadFinderWindowPrefs(cfgPath);
        QCOMPARE(loadedPrefs.viewMode, 1);
        QCOMPARE(loadedPrefs.favoritesCollapsed, true);
        QCOMPARE(loadedPrefs.devicesCollapsed, false);
        QCOMPARE(loadPinnedFavorites(cfgPath), (QStringList{QStringLiteral("/home/leeo/Work")}));
        QCOMPARE(loadFavoritesOrder(cfgPath), (QStringList{QStringLiteral("/home/leeo/Work"), QStringLiteral("/home/leeo")}));
    }

    void finderWindowRestoresSavedViewModeOnStartup()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("finder.json"));

        FinderWindowPrefs prefs;
        prefs.viewMode = static_cast<int>(FinderWindow::ViewIcons);
        QVERIFY(saveFinderWindowPrefs(cfgPath, prefs));
        {
            FinderWindow win(nullptr, dir.path(), nullptr, cfgPath);
            QCOMPARE(win.activeViewMode(), FinderWindow::ViewIcons);
        }

        prefs.viewMode = static_cast<int>(FinderWindow::ViewList);
        QVERIFY(saveFinderWindowPrefs(cfgPath, prefs));
        {
            FinderWindow win(nullptr, dir.path(), nullptr, cfgPath);
            QCOMPARE(win.activeViewMode(), FinderWindow::ViewList);

            QAction* iconsAct = nullptr;
            for (QAction* m : win.menuBar()->actions())
            {
                if (m->menu())
                {
                    for (QAction* a : m->menu()->actions())
                    {
                        if (a->text() == QLatin1String("as Icons"))
                        {
                            iconsAct = a;
                        }
                    }
                }
            }
            QVERIFY(iconsAct != nullptr);
            iconsAct->trigger();
            QCOMPARE(win.activeViewMode(), FinderWindow::ViewIcons);
            QCOMPARE(loadFinderWindowPrefs(cfgPath).viewMode, static_cast<int>(FinderWindow::ViewIcons));
        }
    }

    void customLabelsPersistResetAndCoexistInJson()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("finder.json"));

        FinderWindowPrefs prefs;
        prefs.viewMode = 1;
        QVERIFY(saveFinderWindowPrefs(cfgPath, prefs));
        QVERIFY(savePinnedFavorites(cfgPath, {QStringLiteral("/home/leeo/Code")}));
        QVERIFY(saveFavoritesOrder(cfgPath, {QStringLiteral("/home/leeo/Code"), QStringLiteral("/home/leeo")}));
        QVERIFY(saveCustomLabel(cfgPath, QStringLiteral("/"), QStringLiteral("Mac SSD")));
        QVERIFY(saveCustomLabel(cfgPath, QStringLiteral("/mnt/storage/"), QStringLiteral("NAS")));

        const auto labels = loadCustomLabels(cfgPath);
        QCOMPARE(displayLabelForPath(QStringLiteral("/"), QStringLiteral("Macintosh HD"), labels),
                 QStringLiteral("Mac SSD"));
        QCOMPARE(displayLabelForPath(QStringLiteral("/mnt/storage"), QStringLiteral("storage"), labels),
                 QStringLiteral("NAS"));
        QCOMPARE(displayLabelForPath(QStringLiteral("/mnt/other"), QStringLiteral("other"), labels),
                 QStringLiteral("other"));

        QVERIFY(saveCustomLabel(cfgPath, QStringLiteral("/"), QString()));
        const auto afterReset = loadCustomLabels(cfgPath);
        QCOMPARE(displayLabelForPath(QStringLiteral("/"), QStringLiteral("Macintosh HD"), afterReset),
                 QStringLiteral("Macintosh HD"));
        QCOMPARE(loadFinderWindowPrefs(cfgPath).viewMode, 1);
        QCOMPARE(loadPinnedFavorites(cfgPath), (QStringList{QStringLiteral("/home/leeo/Code")}));
        QCOMPARE(loadFavoritesOrder(cfgPath), (QStringList{QStringLiteral("/home/leeo/Code"), QStringLiteral("/home/leeo")}));
    }

    void createAliasSafeCreatesUniqueSymlinkWithoutTouchingTarget()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString srcFile = dir.filePath(QStringLiteral("notes.txt"));
        QFile f(srcFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("content");
        f.close();

        QString alias1, alias2, err;
        QVERIFY(createAliasSafe(srcFile, &alias1, &err));
        QCOMPARE(QFileInfo(alias1).fileName(), QStringLiteral("notes alias.txt"));
        QVERIFY(QFileInfo(alias1).isSymLink());
        QCOMPARE(QFileInfo(alias1).symLinkTarget(), QDir::cleanPath(srcFile));

        QVERIFY(createAliasSafe(srcFile, &alias2, &err));
        QCOMPARE(QFileInfo(alias2).fileName(), QStringLiteral("notes alias copy.txt"));
        QVERIFY(QFileInfo(srcFile).exists());

        const QString subDir = dir.filePath(QStringLiteral("sub"));
        QVERIFY(QDir().mkpath(subDir));
        QString dirAlias;
        QVERIFY(createAliasSafe(subDir, &dirAlias, &err));
        QCOMPARE(QFileInfo(dirAlias).fileName(), QStringLiteral("sub alias"));
        QVERIFY(QFileInfo(dirAlias).isSymLink());
    }

    void modelSetDataRenamesFileOnDisk()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString orig = dir.filePath(QStringLiteral("old.txt"));
        QFile f(orig);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello");
        f.close();

        FinderDirModel model;
        QSignalSpy loaded(&model, &FinderDirModel::loadFinished);
        model.loadDirectory(dir.path(), false);
        QVERIFY(loaded.wait(3000));
        QCOMPARE(model.rowCount(), 1);

        const QModelIndex idx = model.index(0, FinderDirModel::ColName);
        QVERIFY(model.flags(idx).testFlag(Qt::ItemIsEditable));
        QCOMPARE(model.data(idx, Qt::EditRole).toString(), QStringLiteral("old.txt"));

        QVERIFY(model.setData(idx, QStringLiteral("new.txt"), Qt::EditRole));
        QVERIFY(!QFileInfo::exists(orig));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("new.txt"))));
    }

    void themeMenuStylesheetUsesOpaqueGlobalColors()
    {
        const QColor bg = parseCssHexColor(QStringLiteral("#fffffff2"), Qt::black);
        QCOMPARE(bg.red(), 255);
        QCOMPARE(bg.green(), 255);
        QCOMPARE(bg.blue(), 255);
        QCOMPARE(bg.alpha(), 0xf2);

        const QColor rim = parseCssHexColor(QStringLiteral("#00000030"), Qt::white);
        QCOMPARE(rim.red(), 0);
        QCOMPARE(rim.alpha(), 0x30);

        FinderThemeSpec spec;
        spec.menuBg = QColor(250, 250, 252, 255);
        spec.menuText = QColor(20, 20, 24, 255);
        spec.menuDisabledText = QColor(120, 120, 128, 255);
        spec.menuBorder = QColor(0, 0, 0, 48);
        spec.menuSeparator = QColor(0, 0, 0, 36);
        spec.menuHighlightBg = QColor(50, 118, 220, 255);
        spec.menuHighlightText = Qt::white;
        spec.menuRadius = 6;
        const QString qss = finderMenuStylesheet(spec);
        QVERIFY(qss.contains(QStringLiteral("background-color: rgb(250,250,252)")));
        QVERIFY(qss.contains(QStringLiteral("rgba(50,118,220,1.00)")));
        QVERIFY(qss.contains(QStringLiteral("combobox-popup: 0;")));
        QVERIFY(qss.contains(QStringLiteral("QComboBox QAbstractItemView::item")));
        QVERIFY(qss.contains(QStringLiteral("background-color: #fafafc;")));

        // Verify QMenuBar always gets an opaque background (never transparent under Kvantum).
        QVERIFY(!qss.contains(QStringLiteral("QMenuBar { background-color: transparent")));
        spec.dark = false;
        spec.toolbarTop = QColor(246, 246, 248, 220);
        const QString lightQss = finderMenuStylesheet(spec);
        QVERIFY(lightQss.contains(QStringLiteral("QMenuBar { background-color: rgb(246,246,248)")));
        QVERIFY(!lightQss.contains(QStringLiteral("QMenuBar { background-color: transparent")));

        spec.dark = true;
        spec.toolbarTop = QColor(38, 38, 42, 200);
        const QString darkQss = finderMenuStylesheet(spec);
        QVERIFY(darkQss.contains(QStringLiteral("QMenuBar { background-color: rgb(38,38,42)")));
        QVERIFY(!darkQss.contains(QStringLiteral("QMenuBar { background-color: transparent")));
    }

    void tagsTogglePersistQueryAndRename()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString tagsJson = dir.filePath(QStringLiteral("finder-tags.json"));
        const QString f1 = dir.filePath(QStringLiteral("a.txt"));
        const QString f2 = dir.filePath(QStringLiteral("b.txt"));
        for (const QString& p : {f1, f2})
        {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
            f.close();
        }

        bool added = false;
        QVERIFY(toggleTagForPaths(tagsJson, {f1}, QStringLiteral("Red"), &added));
        QVERIFY(added);
        QCOMPARE(pathsForTag(tagsJson, QStringLiteral("Red")), (QStringList{QDir::cleanPath(f1)}));

        // Toggling across {f1, f2} adds Red to both since not all have it
        QVERIFY(toggleTagForPaths(tagsJson, {f1, f2}, QStringLiteral("Red"), &added));
        QVERIFY(added);
        QCOMPARE(pathsForTag(tagsJson, QStringLiteral("Red")).size(), 2);

        // Toggling again removes Red from both
        QVERIFY(toggleTagForPaths(tagsJson, {f1, f2}, QStringLiteral("Red"), &added));
        QVERIFY(!added);
        QVERIFY(pathsForTag(tagsJson, QStringLiteral("Red")).isEmpty());

        QVERIFY(setTagsForPath(tagsJson, f1, {QStringLiteral("Blue")}));
        const QString f1Renamed = dir.filePath(QStringLiteral("a-renamed.txt"));
        QVERIFY(QFile::rename(f1, f1Renamed));
        updateTagPathOnRename(tagsJson, f1, f1Renamed);
        QCOMPARE(pathsForTag(tagsJson, QStringLiteral("Blue")), (QStringList{QDir::cleanPath(f1Renamed)}));

        const QString cfgJson = dir.filePath(QStringLiteral("finder.json"));
        FinderWindowPrefs prefs;
        prefs.tagsCollapsed = true;
        QVERIFY(saveFinderWindowPrefs(cfgJson, prefs));
        QCOMPARE(loadFinderWindowPrefs(cfgJson).tagsCollapsed, true);
    }

    void imageRotateAndConvertSafe()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pngPath = dir.filePath(QStringLiteral("sample.png"));
        QImage img(40, 20, QImage::Format_ARGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(pngPath, "PNG"));

        QString err;
        QVERIFY(rotateImageFileSafe(pngPath, 90, &err));
        const QImage rotated(pngPath);
        QCOMPARE(rotated.size(), QSize(20, 40));

        QString jpgPath;
        QVERIFY(convertImageFileSafe(pngPath, QStringLiteral("jpg"), &jpgPath, &err));
        QVERIFY(QFileInfo::exists(jpgPath));
        QVERIFY(QFileInfo::exists(pngPath));
        QCOMPARE(QImage(jpgPath).size(), QSize(20, 40));

        QString webpPath;
        QVERIFY(convertImageFileSafe(pngPath, QStringLiteral("webp"), &webpPath, &err));
        QVERIFY(QFileInfo::exists(webpPath));
    }

    void computeFileChecksumsSafeMatchesKnownHashAndRejectsSymlink()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fp = dir.filePath(QStringLiteral("hello.txt"));
        QFile f(fp);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello\n");
        f.close();

        const FileChecksums r = computeFileChecksumsSafe(fp);
        QVERIFY(r.ok);
        QCOMPARE(r.bytes, 6);
        QCOMPARE(r.sha256, QStringLiteral("5891b5b522d5df086d0ff0b110fbd9d21bb4fc7163af34d08286a2e846f6be03"));
        QCOMPARE(r.md5, QStringLiteral("b1946ac92492d2347c6235b4d2611184"));

        const QString lp = dir.filePath(QStringLiteral("hello-link"));
        QVERIFY(QFile::link(fp, lp));
        const FileChecksums lr = computeFileChecksumsSafe(lp);
        QVERIFY(!lr.ok);
    }

    void createFileFromClipboardSafeWritesTextAndImage()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QMimeData textMime;
        textMime.setText(QStringLiteral("copied note"));
        QString txtPath;
        QString err;
        QVERIFY(createFileFromClipboardSafe(dir.path(), &textMime, &txtPath, &err));
        QCOMPARE(QFileInfo(txtPath).fileName(), QStringLiteral("Clipboard.txt"));

        QMimeData imgMime;
        QImage img(16, 16, QImage::Format_ARGB32);
        img.fill(Qt::blue);
        imgMime.setImageData(img);
        QString imgPath;
        QVERIFY(createFileFromClipboardSafe(dir.path(), &imgMime, &imgPath, &err));
        QCOMPARE(QFileInfo(imgPath).fileName(), QStringLiteral("Clipboard.png"));
        QCOMPARE(QImage(imgPath).size(), QSize(16, 16));
    }

    void tagDefinitionsCustomTagsAndAllTaggedPaths()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString tagsJson = dir.filePath(QStringLiteral("finder-tags.json"));
        const QString fp = dir.filePath(QStringLiteral("work.txt"));
        QFile f(fp);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("data");
        f.close();

        QVector<FinderTagDef> defs = loadTagDefinitions(tagsJson);
        QCOMPARE(defs.size(), 7);
        defs[0].visibleInSidebar = false; // hide Red
        FinderTagDef work;
        work.name = QStringLiteral("Work");
        work.color = QColor(142, 142, 147);
        work.hasColor = false;
        work.visibleInSidebar = true;
        defs.append(work);
        QVERIFY(saveTagDefinitions(tagsJson, defs));

        const auto loadedDefs = loadTagDefinitions(tagsJson);
        QCOMPARE(loadedDefs.size(), 8);
        QCOMPARE(loadedDefs.last().name, QStringLiteral("Work"));
        QCOMPARE(loadedDefs.last().hasColor, false);
        QCOMPARE(loadedDefs[0].visibleInSidebar, false);

        // Tagging a file with Red re-enables visibleInSidebar
        QVERIFY(toggleTagForPaths(tagsJson, {fp}, QStringLiteral("Red")));
        QCOMPARE(loadTagDefinitions(tagsJson)[0].visibleInSidebar, true);
        QCOMPARE(allTaggedPaths(tagsJson), (QStringList{QDir::cleanPath(fp)}));
    }

    void windowPrefsExtendedFieldsRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("finder.json"));

        QVERIFY(savePinnedFavorites(cfgPath, {QStringLiteral("/home/leeo/Code")}));
        QVERIFY(saveCustomLabel(cfgPath, QStringLiteral("/"), QStringLiteral("System SSD")));

        FinderWindowPrefs prefs;
        prefs.newWindowPath = QStringLiteral("/home/leeo/Downloads");
        prefs.foldersFirst = false;
        prefs.confirmEmptyTrash = false;
        prefs.confirmDeleteImmediately = false;
        prefs.defaultSearchRecursive = true;
        prefs.showThumbnails = false;
        prefs.showExtensions = false;
        prefs.warnExtensionChange = false;
        prefs.openFoldersInNewWindow = true;
        prefs.showMacintoshHd = false;
        prefs.showExternalDisks = false;
        prefs.showNetworkServers = true;
        prefs.showMountedDevices = false;
        prefs.showSidebarTags = false;
        prefs.hiddenSidebarKeys = {QStringLiteral("music"), QStringLiteral("videos")};
        QVERIFY(saveFinderWindowPrefs(cfgPath, prefs));

        const FinderWindowPrefs got = loadFinderWindowPrefs(cfgPath);
        QCOMPARE(got.newWindowPath, QStringLiteral("/home/leeo/Downloads"));
        QCOMPARE(got.foldersFirst, false);
        QCOMPARE(got.confirmEmptyTrash, false);
        QCOMPARE(got.confirmDeleteImmediately, false);
        QCOMPARE(got.defaultSearchRecursive, true);
        QCOMPARE(got.showThumbnails, false);
        QCOMPARE(got.showExtensions, false);
        QCOMPARE(got.warnExtensionChange, false);
        QCOMPARE(got.openFoldersInNewWindow, true);
        QCOMPARE(got.showMacintoshHd, false);
        QCOMPARE(got.showExternalDisks, false);
        QCOMPARE(got.showNetworkServers, true);
        QCOMPARE(got.showSidebarTags, false);
        QCOMPARE(got.hiddenSidebarKeys, (QStringList{QStringLiteral("music"), QStringLiteral("videos")}));
        QCOMPARE(loadPinnedFavorites(cfgPath), (QStringList{QStringLiteral("/home/leeo/Code")}));
        QCOMPARE(loadCustomLabels(cfgPath).value(QStringLiteral("/")), QStringLiteral("System SSD"));
    }

    void prefsDialogConstructsAndThemesCleanly()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FinderPrefsDialog dlg(nullptr,
                              dir.filePath(QStringLiteral("finder.json")),
                              dir.filePath(QStringLiteral("finder-tags.json")),
                              dir.filePath(QStringLiteral("plain.json")));
        FinderThemeSpec light;
        light.dark = false;
        light.era = FinderEra::SnowLeopard;
        dlg.applyTheme(light);
        QCOMPARE(dlg.windowTitle(), QStringLiteral("Finder Preferences"));
        QVERIFY(dlg.styleSheet().contains(QStringLiteral("combobox-popup: 0;")));
        QVERIFY(dlg.styleSheet().contains(QStringLiteral("QComboBox QAbstractItemView::item")));

        FinderThemeSpec dark;
        dark.dark = true;
        dark.era = FinderEra::LiquidGlass;
        dlg.applyTheme(dark);
        QCOMPARE(dlg.windowTitle(), QStringLiteral("Finder Settings"));
        QVERIFY(dlg.styleSheet().contains(QStringLiteral("combobox-popup: 0;")));
        QVERIFY(dlg.styleSheet().contains(QStringLiteral("QComboBox QAbstractItemView::item")));
    }

    void comboStylesheetCoversAllEras()
    {
        QVERIFY(QFile::exists(QStringLiteral(":/mavernix/controls/icons/combo-chevrons-light.svg")));
        QVERIFY(QFile::exists(QStringLiteral(":/mavernix/controls/icons/combo-chevrons-dark.svg")));
        QVERIFY(QFile::exists(QStringLiteral(":/mavernix/controls/icons/combo-chevrons-white.svg")));

        const QList<FinderEra> whiteArrowEras = {
            FinderEra::Cheetah,
            FinderEra::TigerAqua,
            FinderEra::TigerMetal,
            FinderEra::SnowLeopard,
            FinderEra::MountainLion,
            FinderEra::Yosemite,
        };
        for (const FinderEra era : whiteArrowEras)
        {
            FinderThemeSpec spec;
            spec.era = era;
            spec.dark = false;
            const QString qss = finderComboStylesheet(spec);
            QVERIFY(qss.contains(QStringLiteral("combobox-popup: 0;")));
            QVERIFY(qss.contains(QStringLiteral("QComboBox::drop-down")));
            QVERIFY(qss.contains(QStringLiteral("QComboBox::down-arrow")));
            QVERIFY(qss.contains(QStringLiteral("QComboBox QAbstractItemView::item")));
            QVERIFY(qss.contains(QStringLiteral("combo-chevrons-white.svg")));
        }

        FinderThemeSpec bigSur;
        bigSur.era = FinderEra::BigSur;
        bigSur.desktopName = QStringLiteral("big-sur");
        bigSur.dark = false;
        const QString bigSurQss = finderComboStylesheet(bigSur);
        QVERIFY(bigSurQss.contains(QStringLiteral("combobox-popup: 0;")));
        QVERIFY(bigSurQss.contains(QStringLiteral("QComboBox::drop-down")));
        QVERIFY(bigSurQss.contains(QStringLiteral("QComboBox::down-arrow")));
        QVERIFY(bigSurQss.contains(QStringLiteral("QComboBox QAbstractItemView::item")));
        QVERIFY(bigSurQss.contains(QStringLiteral("combo-chevrons-white.svg")));

        FinderThemeSpec sequoiaLight;
        sequoiaLight.era = FinderEra::BigSur;
        sequoiaLight.desktopName = QStringLiteral("sequoia");
        sequoiaLight.dark = false;
        QVERIFY(finderComboStylesheet(sequoiaLight).contains(QStringLiteral("combo-chevrons-light.svg")));

        FinderThemeSpec sequoiaDark = sequoiaLight;
        sequoiaDark.dark = true;
        QVERIFY(finderComboStylesheet(sequoiaDark).contains(QStringLiteral("combo-chevrons-dark.svg")));

        FinderThemeSpec glassLight;
        glassLight.era = FinderEra::LiquidGlass;
        glassLight.dark = false;
        const QString glassLightQss = finderComboStylesheet(glassLight);
        QVERIFY(glassLightQss.contains(QStringLiteral("combobox-popup: 0;")));
        QVERIFY(glassLightQss.contains(QStringLiteral("QComboBox::drop-down")));
        QVERIFY(glassLightQss.contains(QStringLiteral("QComboBox::down-arrow")));
        QVERIFY(glassLightQss.contains(QStringLiteral("QComboBox QAbstractItemView::item")));
        QVERIFY(glassLightQss.contains(QStringLiteral("combo-chevrons-light.svg")));

        FinderThemeSpec glassDark = glassLight;
        glassDark.dark = true;
        QVERIFY(finderComboStylesheet(glassDark).contains(QStringLiteral("combo-chevrons-dark.svg")));
    }

    void filenameExtensionDisplayAndChangeDetection()
    {
        QCOMPARE(formatDisplayFileName(QStringLiteral("photo.png"), false, true), QStringLiteral("photo.png"));
        QCOMPARE(formatDisplayFileName(QStringLiteral("photo.png"), false, false), QStringLiteral("photo"));
        QCOMPARE(formatDisplayFileName(QStringLiteral("my.folder"), true, false), QStringLiteral("my.folder"));
        QCOMPARE(formatDisplayFileName(QStringLiteral(".bashrc"), false, false), QStringLiteral(".bashrc"));

        QString oldExt;
        QString newExt;
        QVERIFY(isExtensionChange(QStringLiteral("a.png"), QStringLiteral("a.jpg"), &oldExt, &newExt));
        QCOMPARE(oldExt, QStringLiteral("png"));
        QCOMPARE(newExt, QStringLiteral("jpg"));
        QVERIFY(!isExtensionChange(QStringLiteral("a.PNG"), QStringLiteral("a.png")));
        QVERIFY(!isExtensionChange(QStringLiteral("notes"), QStringLiteral("notes2")));
        QVERIFY(isExtensionChange(QStringLiteral("a.txt"), QStringLiteral("a")));
    }

    void favoriteTagNamesPersistWithoutClobberingTagsOrDefs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString tagsJson = dir.filePath(QStringLiteral("finder-tags.json"));
        const QString fp = dir.filePath(QStringLiteral("doc.txt"));
        QFile f(fp);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();

        QVERIFY(toggleTagForPaths(tagsJson, {fp}, QStringLiteral("Work")));
        QVERIFY(saveFavoriteTagNames(tagsJson, {QStringLiteral("Red"), QStringLiteral("Work"), QStringLiteral("Blue")}));
        QCOMPARE(loadFavoriteTagNames(tagsJson), (QStringList{QStringLiteral("Red"), QStringLiteral("Work"), QStringLiteral("Blue")}));
        QCOMPARE(pathsForTag(tagsJson, QStringLiteral("Work")), (QStringList{QDir::cleanPath(fp)}));
        QVERIFY(loadTagDefinitions(tagsJson).size() >= 8);
    }

    void archiveListingBlocksDelimiterInjectionChainsSpecialsAndMalformed()
    {
        QString err;
        // Symlink delimiter injection
        QVERIFY(!validateArchiveListing(
            QStringLiteral("lrwxrwxrwx  0 0 0 0 Jan  1 00:00 foo -> a -> /etc/passwd\n"), &err));
        // Hardlink delimiter injection
        QVERIFY(!validateArchiveListing(
            QStringLiteral("hrw-r--r--  0 0 0 0 Jan  1 00:00 foo link to a link to /etc/passwd\n"), &err));
        // Chained symlink parent traversal
        QVERIFY(!validateArchiveListing(
            QStringLiteral("lrwxrwxrwx  0 0 0 0 Jan  1 00:00 a/b/link1 -> ../..\n"
                           "-rw-r--r--  0 0 0 5 Jan  1 00:00 a/b/link1/pwn.txt\n"), &err));
        // Special files: char device, block device, FIFO
        QVERIFY(!validateArchiveListing(
            QStringLiteral("crw-rw-rw-  0 0 0 1, 3 Jan  1 00:00 dev/null\n"), &err));
        QVERIFY(!validateArchiveListing(
            QStringLiteral("brw-rw----  0 0 0 8, 0 Jan  1 00:00 dev/sda\n"), &err));
        QVERIFY(!validateArchiveListing(
            QStringLiteral("prw-r--r--  0 0 0 0 Jan  1 00:00 myfifo\n"), &err));
        // Fail-closed on malformed lines (<8 fields)
        QVERIFY(!validateArchiveListing(QStringLiteral("garbage line\n"), &err));
        // Control chars blocked
        QVERIFY(!validateArchiveListing(
            QStringLiteral("-rw-r--r--  0 0 0 1 Jan  1 00:00 bad\x01name\n"), &err));
    }

    void untrustedDesktopCatchesSymlinksAndDisguisedContent()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString evil = dir.filePath(QStringLiteral("evil.desktop"));
        {
            QFile f(evil);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[Desktop Entry]\nType=Application\nExec=/bin/id\n");
        }
        const QString linkPath = dir.filePath(QStringLiteral("Invoice.pdf"));
        QVERIFY(::symlink(QFile::encodeName(evil).constData(),
                          QFile::encodeName(linkPath).constData()) == 0);
        QVERIFY(isUntrustedDesktopFile(linkPath));

        const QString noExt = dir.filePath(QStringLiteral("readme"));
        {
            QFile f(noExt);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[Desktop Entry]\nType=Application\nExec=/bin/id\n");
        }
        QVERIFY(isUntrustedDesktopFile(noExt));

        const QString kdelnk = dir.filePath(QStringLiteral("app.kdelnk"));
        {
            QFile f(kdelnk);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }
        QVERIFY(isUntrustedDesktopFile(kdelnk));
    }

    void restoreFromTrashPreserves0700ParentAndGuardsTrashSelf()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString secretDir = dir.filePath(QStringLiteral("private"));
        QVERIFY(::mkdir(QFile::encodeName(secretDir).constData(), 0700) == 0);
        const QString origFile = secretDir + QStringLiteral("/secret.txt");
        {
            QFile f(origFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("topsecret");
        }

        // Trash the file and capture its trashed path by checking trashFilesDir()
        const QStringList beforeList =
            QDir(trashFilesDir()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        const QSet<QString> before(beforeList.cbegin(), beforeList.cend());
        QString err;
        QVERIFY2(moveToTrashSafe(origFile, nullptr, {}, &err), qPrintable(err));
        const QStringList afterList =
            QDir(trashFilesDir()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        const QSet<QString> after(afterList.cbegin(), afterList.cend());
        const QSet<QString> diff = after - before;
        QCOMPARE(diff.size(), 1);
        const QString trashedPath = trashFilesDir() + QLatin1Char('/') + *diff.begin();

        // Restore and verify 0700 mode was NOT loosened to 0755
        QVERIFY2(restoreFromTrashSafe(trashedPath, nullptr, {}, &err), qPrintable(err));
        struct stat st{};
        QVERIFY(::lstat(QFile::encodeName(secretDir).constData(), &st) == 0);
        QCOMPARE(static_cast<int>(st.st_mode & 0777), 0700);
        QVERIFY(QFileInfo::exists(origFile));

        // Refuse trashing Trash itself
        QVERIFY(!moveToTrashSafe(trashFilesDir(), nullptr, {}, &err));
        QVERIFY(!moveToTrashSafe(QDir::homePath() + QStringLiteral("/.local/share/Trash"), nullptr, {}, &err));
    }

    void copyRefusesSymlinkDstDirRenameNoReplaceAndDescendantSymlink()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString srcDir = dir.filePath(QStringLiteral("src"));
        const QString victimDir = dir.filePath(QStringLiteral("victim"));
        QVERIFY(QDir().mkpath(srcDir));
        QVERIFY(QDir().mkpath(victimDir));
        {
            QFile f(srcDir + QStringLiteral("/a.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("data");
        }
        const QString dstLink = dir.filePath(QStringLiteral("dst"));
        QVERIFY(::symlink(QFile::encodeName(victimDir).constData(),
                          QFile::encodeName(dstLink).constData()) == 0);
        QString err;
        QVERIFY(!copyEntrySafe(srcDir, dstLink, nullptr, {}, &err));
        QVERIFY(!QFileInfo::exists(victimDir + QStringLiteral("/a.txt")));

        // Symlink inside srcDir pointing back to srcDir -> isDescendantOrSamePath must catch it
        const QString loopLink = srcDir + QStringLiteral("/loop");
        QVERIFY(::symlink(QFile::encodeName(srcDir).constData(),
                          QFile::encodeName(loopLink).constData()) == 0);
        QVERIFY(isDescendantOrSamePath(loopLink, srcDir));

        // renameEntrySafe refuses overwrite
        const QString f1 = srcDir + QStringLiteral("/one.txt");
        const QString f2 = srcDir + QStringLiteral("/two.txt");
        for (const QString& p : {f1, f2})
        {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }
        QString outPath;
        QVERIFY(!renameEntrySafe(f1, QStringLiteral("two.txt"), &outPath, &err));
        QVERIFY(QFileInfo::exists(f1));
        QVERIFY(QFileInfo::exists(f2));

        // renameEntrySafe renames directories and refuses overwrite
        const QString d1 = srcDir + QStringLiteral("/dirA");
        const QString d2 = srcDir + QStringLiteral("/dirB");
        QVERIFY(QDir().mkdir(d1));
        QVERIFY(QDir().mkdir(d2));
        QVERIFY(!renameEntrySafe(d1, QStringLiteral("dirB"), &outPath, &err));
        QVERIFY(QFileInfo::exists(d1));
        QVERIFY(QFileInfo::exists(d2));
        QVERIFY(renameEntrySafe(d1, QStringLiteral("dirRenamed"), &outPath, &err));
        QCOMPARE(outPath, srcDir + QStringLiteral("/dirRenamed"));
        QVERIFY(!QFileInfo::exists(d1));
        QVERIFY(QFileInfo::exists(outPath));
    }

    void tagsSanitizeCommasAndControlChars()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString tagsJson = dir.filePath(QStringLiteral("finder-tags.json"));
        const QString fp = dir.filePath(QStringLiteral("note.txt"));
        {
            QFile f(fp);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }
        QVERIFY(toggleTagForPaths(tagsJson, {fp}, QStringLiteral("Work,Urgent\nBad")));
        const QStringList tags = loadAllTags(tagsJson).value(QDir::cleanPath(fp));
        QCOMPARE(tags, (QStringList{QStringLiteral("WorkUrgentBad")}));
    }

    void liquidGlassCssColorsPreserveAlpha()
    {
        const QString lightDiv = finderCssColor(QColor(0, 0, 0, 20));
        QVERIFY(lightDiv.startsWith(QStringLiteral("rgba(0,0,0,")));
        QVERIFY(lightDiv != QStringLiteral("#000000"));

        const QString darkDiv = finderCssColor(QColor(255, 255, 255, 24));
        QVERIFY(darkDiv.startsWith(QStringLiteral("rgba(255,255,255,")));
        QVERIFY(darkDiv != QStringLiteral("#ffffff"));

        QCOMPARE(finderCssColor(QColor(0x1d, 0x1d, 0x1f)), QStringLiteral("#1d1d1f"));
        QVERIFY(finderScaledAlpha(QColor(0, 0, 0, 26), 0.75).alpha() <= 20);
    }

    void eraScrollBarStylesheetMatchesEachEra()
    {
        for (const FinderEra era : {FinderEra::Cheetah, FinderEra::TigerAqua, FinderEra::TigerMetal,
                                    FinderEra::SnowLeopard})
        {
            FinderThemeSpec spec;
            spec.era = era;
            spec.accent = QColor(0x28, 0x74, 0xdc);
            const QString css = finderScrollBarStylesheet(spec);
            QVERIFY(css.contains(QStringLiteral("width: 12px")));
            QVERIFY(css.contains(QStringLiteral("qlineargradient")));
            QVERIFY(css.contains(QStringLiteral("QScrollBar::add-line:vertical")));
            QVERIFY(css.contains(QStringLiteral("QAbstractScrollArea::corner")));
            QVERIFY(finderMenuStylesheet(spec).contains(QStringLiteral("QScrollBar::handle:vertical")));
            QVERIFY(finderDialogStylesheet(spec).contains(QStringLiteral("QScrollBar::handle:vertical")));
        }

        FinderThemeSpec ml;
        ml.era = FinderEra::MountainLion;
        const QString mlCss = finderScrollBarStylesheet(ml);
        QVERIFY(mlCss.contains(QStringLiteral("width: 9px")));
        QVERIFY(mlCss.contains(QStringLiteral("rgba(0,0,0,0.34)")));

        FinderThemeSpec yos;
        yos.era = FinderEra::Yosemite;
        QVERIFY(finderScrollBarStylesheet(yos).contains(QStringLiteral("border-radius: 3px")));

        FinderThemeSpec bs;
        bs.era = FinderEra::BigSur;
        QVERIFY(finderScrollBarStylesheet(bs).contains(QStringLiteral("border-radius: 4px")));

        FinderThemeSpec lg;
        lg.era = FinderEra::LiquidGlass;
        lg.dark = false;
        const QString lgLight = finderScrollBarStylesheet(lg);
        QVERIFY(lgLight.contains(QStringLiteral("background: transparent")));
        QVERIFY(lgLight.contains(QStringLiteral("rgba(0,0,0,0.22)")));
        lg.dark = true;
        QVERIFY(finderScrollBarStylesheet(lg).contains(QStringLiteral("rgba(255,255,255,0.28)")));
    }

    void locationsOrderTiersAndCustomReorder()
    {
        QCOMPARE(locationSortTier(true, false, false), 0);
        QCOMPARE(locationSortTier(false, false, false), 0);
        QCOMPARE(locationSortTier(false, true, false), 1);
        QCOMPARE(locationSortTier(false, false, true), 2);
        QCOMPARE(locationSortTier(false, true, true), 2);

        const QVector<SidebarLocationItem> items = {
            {QStringLiteral("/mnt/net-fast"), QStringLiteral("Network Fast Storage"), false, false, true},
            {QStringLiteral("/mnt/personal"), QStringLiteral("Personal Storage HD"), false, false, false},
            {QStringLiteral("/"), QStringLiteral("System HD"), true, false, false},
            {QStringLiteral("/mnt/net-bulk"), QStringLiteral("Network Bulk Storage"), false, false, true},
            {QStringLiteral("/mnt/large"), QStringLiteral("Large Storage HD"), false, false, false},
            {QStringLiteral("/run/media/leeo/USB"), QStringLiteral("USB Stick"), false, true, false},
        };

        const QStringList defaultOrder = buildOrderedLocations(items, {});
        QCOMPARE(defaultOrder, (QStringList{
                                   QStringLiteral("/"),
                                   QStringLiteral("/mnt/large"),
                                   QStringLiteral("/mnt/personal"),
                                   QStringLiteral("/run/media/leeo/USB"),
                                   QStringLiteral("/mnt/net-bulk"),
                                   QStringLiteral("/mnt/net-fast"),
                               }));

        const QStringList custom = reorderFavoritePath(defaultOrder, QStringLiteral("/mnt/personal"), 1);
        QCOMPARE(custom.at(1), QStringLiteral("/mnt/personal"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfg = dir.filePath(QStringLiteral("finder.json"));
        QVERIFY(saveDevicesOrder(cfg, custom));
        const QStringList loaded = loadDevicesOrder(cfg);
        QCOMPARE(loaded, custom);

        // Plugging in a new USB drive inserts it after local drives and before network drives.
        QVector<SidebarLocationItem> withNewUsb = items;
        withNewUsb.push_back({QStringLiteral("/run/media/leeo/SDCARD"), QStringLiteral("SD Card"), false, true, false});
        const QStringList merged = buildOrderedLocations(withNewUsb, loaded);
        const int sdIdx = merged.indexOf(QStringLiteral("/run/media/leeo/SDCARD"));
        const int netBulkIdx = merged.indexOf(QStringLiteral("/mnt/net-bulk"));
        const int netFastIdx = merged.indexOf(QStringLiteral("/mnt/net-fast"));
        const int personalIdx = merged.indexOf(QStringLiteral("/mnt/personal"));
        QVERIFY(sdIdx > personalIdx);
        QVERIFY(sdIdx < netBulkIdx);
        QVERIFY(sdIdx < netFastIdx);

        // Clearing saved order restores automatic Local -> Removable -> Network ordering.
        QVERIFY(saveDevicesOrder(cfg, {}));
        QCOMPARE(loadDevicesOrder(cfg), QStringList{});
        QCOMPARE(buildOrderedLocations(items, loadDevicesOrder(cfg)), defaultOrder);
    }

    void prefsDialogDesktopVolumeCheckboxesPersistWithoutClobbering()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString choicesPath = dir.filePath(QStringLiteral("plain.json"));
        {
            QFile f(choicesPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({"panel":{"clock_format":"HH:mm"},"desktop_files":{"show":true}})");
        }

        FinderPrefsDialog dlg(nullptr,
                              dir.filePath(QStringLiteral("finder.json")),
                              dir.filePath(QStringLiteral("finder-tags.json")),
                              choicesPath);

        auto* hard = dlg.findChild<QCheckBox*>(QStringLiteral("desktop_show_hard_disks"));
        auto* ext = dlg.findChild<QCheckBox*>(QStringLiteral("desktop_show_external_disks"));
        auto* opt = dlg.findChild<QCheckBox*>(QStringLiteral("desktop_show_optical_disks"));
        auto* srv = dlg.findChild<QCheckBox*>(QStringLiteral("desktop_show_connected_servers"));
        QVERIFY(hard && ext && opt && srv);

        // Defaults match plain.toml.
        QCOMPARE(hard->isChecked(), false);
        QCOMPARE(ext->isChecked(), true);
        QCOMPARE(opt->isChecked(), true);
        QCOMPARE(srv->isChecked(), false);

        hard->setChecked(true);
        ext->setChecked(false);
        opt->setChecked(false);
        srv->setChecked(true);

        QFile rf(choicesPath);
        QVERIFY(rf.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(rf.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("panel")).toObject().value(QStringLiteral("clock_format")).toString(),
                 QStringLiteral("HH:mm"));
        const QJsonObject df = root.value(QStringLiteral("desktop_files")).toObject();
        QCOMPARE(df.value(QStringLiteral("show")).toBool(), true);
        QCOMPARE(df.value(QStringLiteral("show_hard_disks")).toBool(), true);
        QCOMPARE(df.value(QStringLiteral("show_external_disks")).toBool(), false);
        QCOMPARE(df.value(QStringLiteral("show_optical_disks")).toBool(), false);
        QCOMPARE(df.value(QStringLiteral("show_connected_servers")).toBool(), true);
    }

    void appThemeEngineReadsAppsOverridesFromShellJson()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString settingsPath = dir.filePath(QStringLiteral("shell.json"));
        QFile f(settingsPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QJsonObject apps{
            {QStringLiteral("chrome_style"), QStringLiteral("unified")},
            {QStringLiteral("sidebar_bg"), QStringLiteral("#112233")},
            {QStringLiteral("toolbar_height"), 56},
            {QStringLiteral("sidebar_icon_size"), 20},
            {QStringLiteral("menu_radius"), 14},
        };
        const QJsonObject controls{
            {QStringLiteral("dark"), false},
            {QStringLiteral("highlight_color"), QStringLiteral("#007aff")},
        };
        const QJsonObject theme{
            {QStringLiteral("controls"), controls},
            {QStringLiteral("apps"), apps},
        };
        const QJsonObject root{
            {QStringLiteral("desktop"), QStringLiteral("tahoe")},
            {QStringLiteral("theme"), theme},
        };
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        f.close();

        const QByteArray oldEnv = qgetenv("DESKTOP_SHELL_SETTINGS");
        qputenv("DESKTOP_SHELL_SETTINGS", settingsPath.toUtf8());
        AppThemeEngine engine;
        if (oldEnv.isNull()) qunsetenv("DESKTOP_SHELL_SETTINGS");
        else qputenv("DESKTOP_SHELL_SETTINGS", oldEnv);

        const AppThemeSpec& spec = engine.spec();
        QCOMPARE(spec.chromeStyle, QStringLiteral("unified"));
        QCOMPARE(spec.sidebarBg, QColor(0x11, 0x22, 0x33));
        QCOMPARE(spec.toolbarHeight, 56);
        QCOMPARE(spec.sidebarIconSize, 20);
        QCOMPARE(spec.menuRadius, 14);
    }

    void finderHasAppMenuAndHelpMenu()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("finder.json"));
        FinderWindow win(nullptr, dir.path(), nullptr, cfgPath);
        const QList<QAction*> menus = win.menuBar()->actions();
        QVERIFY(menus.size() >= 6);
        QCOMPARE(menus.first()->text(), QStringLiteral("Finder"));
        bool hasPrefs = false;
        for (QAction* a : menus.first()->menu()->actions())
        {
            if (a->text() == QStringLiteral("Settings…") || a->text() == QStringLiteral("Preferences…"))
            {
                hasPrefs = true;
            }
        }
        QVERIFY(hasPrefs);
        QCOMPARE(menus.last()->text(), QStringLiteral("&Help"));
    }

    void appThemeEngineParsesPhase2ChromeMaterialsAndFolderTint()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString settingsPath = dir.filePath(QStringLiteral("shell.json"));
        QFile f(settingsPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QJsonObject apps{{QStringLiteral("chrome_style"), QStringLiteral("separate")}};
        const QJsonObject sidebarMat{{QStringLiteral("translucent"), true}, {QStringLiteral("opacity"), 0.72}};
        const QJsonObject glassMat{{QStringLiteral("enabled"), true}, {QStringLiteral("specular_rim_width"), 2}};
        const QJsonObject materials{{QStringLiteral("sidebar"), sidebarMat}, {QStringLiteral("glass"), glassMat}};
        const QJsonObject controls{{QStringLiteral("dark"), false}, {QStringLiteral("highlight_color"), QStringLiteral("#007aff")}};
        const QJsonObject theme{
            {QStringLiteral("controls"), controls},
            {QStringLiteral("apps"), apps},
            {QStringLiteral("materials"), materials},
        };
        const QJsonObject config{
            {QStringLiteral("window"), QJsonObject{{QStringLiteral("chrome_style"), QStringLiteral("unified")}}},
            {QStringLiteral("blur"), QJsonObject{{QStringLiteral("app_windows"), true}}},
            {QStringLiteral("appearance"), QJsonObject{
                {QStringLiteral("reduce_transparency"), false},
                {QStringLiteral("folder_color"), QStringLiteral("purple")},
            }},
        };
        const QJsonObject root{
            {QStringLiteral("desktop"), QStringLiteral("snow-leopard")},
            {QStringLiteral("theme"), theme},
            {QStringLiteral("config"), config},
        };
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        f.close();

        const QByteArray oldEnv = qgetenv("DESKTOP_SHELL_SETTINGS");
        qputenv("DESKTOP_SHELL_SETTINGS", settingsPath.toUtf8());
        AppThemeEngine engine;
        const AppThemeSpec& spec = engine.spec();
        QVERIFY(spec.unifiedChrome);
        QVERIFY(spec.sidebarTranslucent);
        QVERIFY(spec.glassRimEnabled);
        QCOMPARE(spec.glassRimWidth, 2);
        QCOMPARE(spec.folderTintColor, QColor(0x95, 0x3d, 0x96));
        QVERIFY(spec.folderTintStrength > 0.3);

        // Verify reduce_transparency disables translucency and glass rim.
        QJsonObject cfg2 = config;
        QJsonObject app2 = cfg2.value(QStringLiteral("appearance")).toObject();
        app2.insert(QStringLiteral("reduce_transparency"), true);
        cfg2.insert(QStringLiteral("appearance"), app2);
        QJsonObject root2 = root;
        root2.insert(QStringLiteral("config"), cfg2);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QJsonDocument(root2).toJson(QJsonDocument::Compact));
        f.close();
        engine.reload();
        QVERIFY(!engine.spec().sidebarTranslucent);
        QVERIFY(!engine.spec().glassRimEnabled);

        if (oldEnv.isNull()) qunsetenv("DESKTOP_SHELL_SETTINGS");
        else qputenv("DESKTOP_SHELL_SETTINGS", oldEnv);
    }

    void unifiedTrafficLightsAndFolderTintHelpers()
    {
        AppThemeSpec spec;
        spec.unifiedChrome = false;
        UnifiedChrome::TrafficLightsWidget lights;
        lights.setTheme(spec);
        QVERIFY(!lights.isUnifiedVisible());
        spec.unifiedChrome = true;
        lights.setTheme(spec);
        QVERIFY(lights.isUnifiedVisible());

        QImage src(8, 8, QImage::Format_ARGB32_Premultiplied);
        src.fill(Qt::transparent);
        for (int y = 2; y < 6; ++y)
        {
            for (int x = 2; x < 6; ++x)
            {
                src.setPixelColor(x, y, QColor(120, 180, 240, 255));
            }
        }
        const QPixmap tinted = UnifiedChrome::tintFolderPixmap(QPixmap::fromImage(src), QColor(220, 50, 50), 0.6);
        const QImage out = tinted.toImage();
        QCOMPARE(qAlpha(out.pixel(0, 0)), 0);
        QVERIFY(qRed(out.pixel(3, 3)) > qBlue(out.pixel(3, 3)));
    }

    void phase5RelativeDatesBatchRenameUndoConnectAndViews()
    {
        // Relative dates
        const QDateTime now(QDate(2027, 1, 2), QTime(14, 30));
        QCOMPARE(formatFinderDate(QDateTime(QDate(2027, 1, 2), QTime(9, 15)), true, now),
                 QStringLiteral("Today at 09:15"));
        QCOMPARE(formatFinderDate(QDateTime(QDate(2027, 1, 1), QTime(22, 5)), true, now),
                 QStringLiteral("Yesterday at 22:05"));
        QCOMPARE(formatFinderDate(QDateTime(QDate(2026, 12, 20), QTime(8, 0)), true, now),
                 QStringLiteral("20 Dec 2026, 08:00"));
        QCOMPARE(formatFinderDate(QDateTime(QDate(2027, 1, 2), QTime(9, 15)), false, now),
                 QStringLiteral("2 Jan 2027, 09:15"));

        // Connect to Server URI validation
        QString norm;
        QVERIFY(isAllowedServerUri(QStringLiteral("smb://nas.local/media"), &norm));
        QVERIFY(isAllowedServerUri(QStringLiteral("sftp://user@host.example/home")));
        QVERIFY(isAllowedServerUri(QStringLiteral("davs://cloud.example/remote.php/dav")));
        QVERIFY(isAllowedServerUri(QStringLiteral("nfs://server/export")));
        QVERIFY(!isAllowedServerUri(QStringLiteral("http://example.com")));
        QVERIFY(!isAllowedServerUri(QStringLiteral("file:///etc/passwd")));
        QVERIFY(!isAllowedServerUri(QStringLiteral("smb://bad host/share")));
        QVERIFY(!isAllowedServerUri(QStringLiteral("smb://")));

        // Batch rename + FinderUndoStack
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString f1 = dir.filePath(QStringLiteral("photo_old_1.jpg"));
        const QString f2 = dir.filePath(QStringLiteral("photo_old_2.jpg"));
        for (const QString& p : {f1, f2})
        {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("img");
            f.close();
        }

        BatchRenameSpec rep;
        rep.mode = BatchRenameMode::ReplaceText;
        rep.findText = QStringLiteral("old");
        rep.replaceText = QStringLiteral("new");
        const BatchRenameResult repRes = computeBatchRenamePlan({f1, f2}, rep);
        QVERIFY(repRes.ok);
        QCOMPARE(repRes.plan.size(), 2);
        QCOMPARE(repRes.plan[0].second, QStringLiteral("photo_new_1.jpg"));
        QCOMPARE(repRes.plan[1].second, QStringLiteral("photo_new_2.jpg"));

        BatchRenameSpec add;
        add.mode = BatchRenameMode::AddText;
        add.addText = QStringLiteral("_draft");
        add.addBeforeName = false;
        const BatchRenameResult addRes = computeBatchRenamePlan({f1}, add);
        QVERIFY(addRes.ok);
        QCOMPARE(addRes.plan[0].second, QStringLiteral("photo_old_1_draft.jpg"));

        BatchRenameSpec fmt;
        fmt.mode = BatchRenameMode::Format;
        fmt.formatKind = BatchFormatKind::NameAndCounter;
        fmt.customFormat = QStringLiteral("Trip");
        fmt.startNumber = 3;
        const BatchRenameResult fmtRes = computeBatchRenamePlan({f1, f2}, fmt);
        QVERIFY(fmtRes.ok);
        QCOMPARE(fmtRes.plan[0].second, QStringLiteral("Trip 00003.jpg"));
        QCOMPARE(fmtRes.plan[1].second, QStringLiteral("Trip 00004.jpg"));

        // Duplicate target rejected
        BatchRenameSpec dup;
        dup.mode = BatchRenameMode::Format;
        dup.formatKind = BatchFormatKind::NameAndDate;
        dup.customFormat = QStringLiteral("Same");
        QVERIFY(!computeBatchRenamePlan({f1, f2}, dup, QStringLiteral("2027-01-02")).ok);

        // Execute rename + undo + redo
        QString np1, np2, err;
        QVERIFY(renameEntrySafe(f1, repRes.plan[0].second, &np1, &err));
        QVERIFY(renameEntrySafe(f2, repRes.plan[1].second, &np2, &err));
        FinderUndoStack undo;
        undo.push({FinderUndoKind::BatchRename, QStringLiteral("Rename Items"), {{f1, np1}, {f2, np2}}});
        QVERIFY(undo.canUndo());
        QVERIFY(undo.applyUndo(&err));
        QVERIFY(QFileInfo::exists(f1) && QFileInfo::exists(f2));
        QVERIFY(undo.canRedo());
        QVERIFY(undo.applyRedo(&err));
        QVERIFY(QFileInfo::exists(np1) && QFileInfo::exists(np2));

        // Move undo/redo
        const QString sub = dir.filePath(QStringLiteral("dest"));
        QVERIFY(QDir().mkpath(sub));
        const QString moved = QDir(sub).filePath(QFileInfo(np1).fileName());
        QVERIFY(moveEntrySafe(np1, moved, nullptr, {}, &err));
        undo.push({FinderUndoKind::Move, QStringLiteral("Move"), {{np1, moved}}});
        QVERIFY(undo.applyUndo(&err));
        QVERIFY(QFileInfo::exists(np1));
        QVERIFY(undo.applyRedo(&err));
        QVERIFY(QFileInfo::exists(moved));

        // View Options round-trip
        const QString voPath = dir.filePath(QStringLiteral("finder-folder-views.json"));
        FinderFolderViewOptions opts;
        opts.viewMode = 3;
        opts.iconSize = 80;
        opts.gridSpacing = 60;
        opts.textSize = 14;
        opts.labelPosition = QStringLiteral("right");
        opts.showItemInfo = true;
        opts.useRelativeDates = false;
        QVERIFY(saveFolderViewOptions(voPath, dir.path(), opts));
        FinderFolderViewOptions loaded;
        QVERIFY(loadFolderViewOptions(voPath, dir.path(), loaded));
        QCOMPARE(loaded.viewMode, 3);
        QCOMPARE(loaded.iconSize, 80);
        QCOMPARE(loaded.gridSpacing, 60);
        QCOMPARE(loaded.textSize, 14);
        QCOMPARE(loaded.labelPosition, QStringLiteral("right"));
        QCOMPARE(loaded.showItemInfo, true);
        QCOMPARE(loaded.useRelativeDates, false);

        // FinderIconView grid spacing & label position updates
        FinderIconView iconView;
        const QSize defaultGrid = iconView.gridSize();
        iconView.setGridSpacing(64);
        QVERIFY(iconView.gridSize().width() > defaultGrid.width());
        iconView.setLabelPosition(true);
        QVERIFY(iconView.isLabelRight());
        QCOMPARE(iconView.viewMode(), QListView::ListMode);

        // Column view selectAll + Gallery view reflects model
        FinderColumnView colView;
        colView.navigateTo(sub, false);
        QTest::qWait(150);
        colView.selectAll();
        QCOMPARE(colView.selectedEntries().size(), 1);

        FinderDirModel model;
        QSignalSpy loadedSpy(&model, &FinderDirModel::loadFinished);
        FinderGalleryView gallery;
        gallery.setModel(&model);
        model.loadDirectory(sub, false);
        QVERIFY(loadedSpy.wait(3000));
        gallery.selectAll();
        QCOMPARE(gallery.selectedEntries().size(), 1);
    }

    void getInfoDialogShowsTrafficLightsWhenStandaloneUnified()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString filePath = dir.filePath(QStringLiteral("sample.txt"));
        QFile f(filePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello");
        f.close();

        FinderThemeSpec unifiedSpec;
        unifiedSpec.unifiedChrome = true;
        unifiedSpec.buttonSide = QStringLiteral("left");
        unifiedSpec.buttonOrder = {QStringLiteral("close"), QStringLiteral("minimize"), QStringLiteral("maximize")};

        FinderThemeSpec separateSpec = unifiedSpec;
        separateSpec.unifiedChrome = false;

        // Standalone Get Info (Desktop launch path)
        FinderInfoDialog standalone(filePath, nullptr);
        standalone.setAttribute(Qt::WA_DeleteOnClose, false);
        standalone.applyTheme(unifiedSpec);
        auto* bar = standalone.findChild<QWidget*>(QStringLiteral("infoTitleBar"));
        auto* lights = standalone.findChild<UnifiedChrome::TrafficLightsWidget*>();
        QVERIFY(bar != nullptr);
        QVERIFY(lights != nullptr);
        QVERIFY(!bar->isHidden());
        QVERIFY(!lights->isHidden());

        standalone.applyTheme(separateSpec);
        QVERIFY(bar->isHidden());
        QVERIFY(lights->isHidden());

        // Parented Get Info (opened from a Finder window; compositor decorates child dialogs)
        QWidget parentWin;
        FinderInfoDialog child(filePath, &parentWin);
        child.setAttribute(Qt::WA_DeleteOnClose, false);
        child.applyTheme(unifiedSpec);
        auto* childBar = child.findChild<QWidget*>(QStringLiteral("infoTitleBar"));
        auto* childLights = child.findChild<UnifiedChrome::TrafficLightsWidget*>();
        QVERIFY(childBar != nullptr);
        QVERIFY(childLights != nullptr);
        QVERIFY(childBar->isHidden());
        QVERIFY(childLights->isHidden());
    }
};

QTEST_MAIN(TestFinderLogic)
#include "test-finder-logic.moc"
