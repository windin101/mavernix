#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include "pkg-catalog.hpp"

class TestPkgCatalog : public QObject
{
    Q_OBJECT

  private slots:
    void normalizeCategories()
    {
        QCOMPARE(PkgBackend::normalizeStoreCategory(QStringLiteral("Audio")), QStringLiteral("AudioVideo"));
        QCOMPARE(PkgBackend::normalizeStoreCategory(QStringLiteral("Music")), QStringLiteral("AudioVideo"));
        QCOMPARE(PkgBackend::normalizeStoreCategory(QStringLiteral("WebBrowser")), QStringLiteral("Network"));
        QCOMPARE(PkgBackend::normalizeStoreCategory(QStringLiteral("IDE")), QStringLiteral("Development"));
        QCOMPARE(PkgBackend::normalizeStoreCategory(QStringLiteral("Photography")), QStringLiteral("Graphics"));
        QCOMPARE(PkgBackend::normalizeStoreCategory(QStringLiteral("UnknownThing")), QString());
    }

    void parseArchSwcatalogAndIcons()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QDir(tmp.path()).mkpath(QStringLiteral("64x64"));
        QFile iconFile(tmp.path() + QStringLiteral("/64x64/gimp_gimp.jxl"));
        QVERIFY(iconFile.open(QIODevice::WriteOnly));
        iconFile.write("fake");
        iconFile.close();

        QByteArray xml = QByteArrayLiteral(
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<components version=\"1.0\" origin=\"archlinux-arch-extra\">"
            "  <component type=\"desktop-application\">"
            "    <id>org.gimp.GIMP.desktop</id>"
            "    <name>GIMP</name>"
            "    <name xml:lang=\"fr\">Editeur GIMP</name>"
            "    <summary>Create images and edit photographs</summary>"
            "    <summary xml:lang=\"fr\">Creer des images</summary>"
            "    <description><p>GNU Image Manipulation Program.</p></description>"
            "    <pkgname>gimp</pkgname>"
            "    <launchable type=\"desktop-id\">gimp.desktop</launchable>"
            "    <icon type=\"cached\" width=\"64\" height=\"64\">gimp_gimp.jxl</icon>"
            "    <icon type=\"stock\">gimp</icon>"
            "    <categories><category>Graphics</category><category>2DGraphics</category></categories>"
            "  </component>"
            "  <component type=\"console-application\">"
            "    <id>ignored-cli</id>"
            "    <name>Ignored CLI</name>"
            "    <pkgname>ignored</pkgname>"
            "  </component>"
            "</components>");
        QBuffer buf(&xml);
        QVERIFY(buf.open(QIODevice::ReadOnly));

        const auto apps = PkgBackend::parseAppStreamXml(&buf, false, QStringLiteral("extra"), tmp.path());
        QCOMPARE(apps.size(), 1);
        QCOMPARE(apps[0].id, QStringLiteral("org.gimp.GIMP"));
        QCOMPARE(apps[0].name, QStringLiteral("GIMP"));
        QCOMPARE(apps[0].summary, QStringLiteral("Create images and edit photographs"));
        QCOMPARE(apps[0].repoPkgName, QStringLiteral("gimp"));
        QCOMPARE(apps[0].repoOrigin, QStringLiteral("extra"));
        QCOMPARE(apps[0].iconName, QStringLiteral("gimp"));
        QVERIFY(apps[0].iconPath.endsWith(QStringLiteral("/64x64/gimp_gimp.jxl")));
        QCOMPARE(apps[0].categories, QStringList{QStringLiteral("Graphics")});
    }

    void parseFlathubAndMergeWithRepo()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QDir(tmp.path()).mkpath(QStringLiteral("128x128"));
        QFile iconFile(tmp.path() + QStringLiteral("/128x128/org.gimp.GIMP.png"));
        QVERIFY(iconFile.open(QIODevice::WriteOnly));
        iconFile.write("png");
        iconFile.close();

        QByteArray repoXml = QByteArrayLiteral(
            "<components origin=\"archlinux-arch-extra\">"
            "  <component type=\"desktop-application\">"
            "    <id>org.gimp.GIMP.desktop</id>"
            "    <name>GIMP</name>"
            "    <summary>Short repo summary</summary>"
            "    <pkgname>gimp</pkgname>"
            "    <launchable type=\"desktop-id\">gimp.desktop</launchable>"
            "    <categories><category>Graphics</category></categories>"
            "  </component>"
            "</components>");
        QBuffer rbuf(&repoXml);
        QVERIFY(rbuf.open(QIODevice::ReadOnly));
        const auto repoApps = PkgBackend::parseAppStreamXml(&rbuf, false, QStringLiteral("extra"), QString());

        QByteArray fpXml = QByteArrayLiteral(
            "<components origin=\"flatpak\">"
            "  <component type=\"desktop-application\">"
            "    <id>org.gimp.GIMP</id>"
            "    <name>GIMP</name>"
            "    <summary>Create images and edit photographs</summary>"
            "    <project_license>GPL-3.0+</project_license>"
            "    <developer><name>The GIMP Team</name></developer>"
            "    <url type=\"homepage\">https://www.gimp.org</url>"
            "    <description>"
            "      <p>GIMP is a cross-platform image editor.</p>"
            "      <ul><li>Photo retouching</li><li>Composition</li></ul>"
            "    </description>"
            "    <description xml:lang=\"pl\"><p>Polish text</p></description>"
            "    <icon type=\"cached\" width=\"128\" height=\"128\">org.gimp.GIMP.png</icon>"
            "    <categories><category>Graphics</category><category>Photography</category></categories>"
            "  </component>"
            "</components>");
        QBuffer fbuf(&fpXml);
        QVERIFY(fbuf.open(QIODevice::ReadOnly));
        const auto fpApps = PkgBackend::parseAppStreamXml(&fbuf, true, QStringLiteral("flathub"), tmp.path());

        QCOMPARE(fpApps.size(), 1);
        QCOMPARE(fpApps[0].developer, QStringLiteral("The GIMP Team"));
        QCOMPARE(fpApps[0].license, QStringLiteral("GPL-3.0+"));
        QCOMPARE(fpApps[0].homepage, QStringLiteral("https://www.gimp.org"));
        QVERIFY(fpApps[0].description.contains(QStringLiteral("cross-platform")));
        QVERIFY(fpApps[0].description.contains(QStringLiteral("Photo retouching")));
        QVERIFY(!fpApps[0].description.contains(QStringLiteral("Polish text")));

        const auto merged = PkgBackend::mergeCatalogApps(repoApps, fpApps);
        QCOMPARE(merged.size(), 1);
        QVERIFY(merged[0].hasRepo());
        QVERIFY(merged[0].hasFlatpak());
        QCOMPARE(merged[0].repoPkgName, QStringLiteral("gimp"));
        QCOMPARE(merged[0].flatpakId, QStringLiteral("org.gimp.GIMP"));
        QVERIFY(merged[0].iconPath.endsWith(QStringLiteral("/128x128/org.gimp.GIMP.png")));
    }

    void parsePamacSearchReversesOrder()
    {
        const QString out = QStringLiteral(
            "--config=/tmp/evil  1.0-1                                                     AUR\n"
            "    Should be skipped\n"
            "zpotify  0.4.0-1                                                             AUR\n"
            "    A CLI for Spotify\n"
            "spotify  1:1.2.50-1                                        [Installed]       AUR\n"
            "    A proprietary music streaming service\n");
        const auto res = PkgBackend::parsePamacSearchOutput(out, true);
        QCOMPARE(res.size(), 2);
        QCOMPARE(res[0].aurPkgName, QStringLiteral("spotify"));
        QVERIFY(res[0].installedAur);
        QCOMPARE(res[0].summary, QStringLiteral("A proprietary music streaming service"));
        QCOMPARE(res[1].aurPkgName, QStringLiteral("zpotify"));
        QVERIFY(!res[1].installedAur);

        QVERIFY(PkgBackend::isValidFlatpakRemote(QStringLiteral("flathub")));
        QVERIFY(PkgBackend::isValidFlatpakRemote(QStringLiteral("artcraft-oci")));
        QVERIFY(!PkgBackend::isValidFlatpakRemote(QStringLiteral("--from=https://evil")));
        QVERIFY(!PkgBackend::isValidFlatpakRemote(QStringLiteral("a/b")));
        QVERIFY(!PkgBackend::isValidFlatpakRemote(QStringLiteral("a..b")));

        QVERIFY(PkgBackend::isValidDesktopLaunchable(QStringLiteral("org.gimp.GIMP.desktop")));
        QVERIFY(PkgBackend::isValidDesktopLaunchable(QStringLiteral("ai.storyteller.lightcraft")));
        QVERIFY(!PkgBackend::isValidDesktopLaunchable(QStringLiteral("-x")));
        QVERIFY(!PkgBackend::isValidDesktopLaunchable(QStringLiteral("foo/bar.desktop")));
        QVERIFY(!PkgBackend::isValidDesktopLaunchable(QStringLiteral("..desktop")));
    }

    void parseFlatpakList()
    {
        const QString out = QStringLiteral(
            "com.jgraph.drawio.desktop\tdraw.io\t33.0.9\tflathub\tuser\n"
            "org.prismlauncher.PrismLauncher\tPrism Launcher\t12.0.0\tflathub\tsystem\n");
        const auto list = PkgBackend::parseFlatpakListOutput(out);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].appId, QStringLiteral("com.jgraph.drawio.desktop"));
        QVERIFY(list[0].isUser);
        QCOMPARE(list[1].appId, QStringLiteral("org.prismlauncher.PrismLauncher"));
        QVERIFY(!list[1].isUser);
    }

    void catalogCacheRoundTripAndFingerprintCheck()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString cachePath = tmp.path() + QStringLiteral("/catalog.json");

        PkgBackend::CatalogApp a;
        a.id = QStringLiteral("org.videolan.VLC");
        a.name = QStringLiteral("VLC");
        a.summary = QStringLiteral("Media player");
        a.repoPkgName = QStringLiteral("vlc");
        a.flatpakId = QStringLiteral("org.videolan.VLC");
        a.categories = {QStringLiteral("AudioVideo")};

        QVariantMap fp;
        fp.insert(QStringLiteral("version"), 1);
        fp.insert(QStringLiteral("tag"), QStringLiteral("abc"));

        QVERIFY(PkgBackend::saveCatalogCache({a}, fp, cachePath));

        QVector<PkgBackend::CatalogApp> loaded;
        QVERIFY(PkgBackend::loadCatalogCache(loaded, fp, cachePath));
        QCOMPARE(loaded.size(), 1);
        QCOMPARE(loaded[0].name, QStringLiteral("VLC"));
        QCOMPARE(loaded[0].repoPkgName, QStringLiteral("vlc"));
        QCOMPARE(loaded[0].flatpakId, QStringLiteral("org.videolan.VLC"));

        QVariantMap wrongFp = fp;
        wrongFp.insert(QStringLiteral("tag"), QStringLiteral("xyz"));
        QVERIFY(!PkgBackend::loadCatalogCache(loaded, wrongFp, cachePath));
    }

    void nestedRelationIdsDoNotClobberComponentId()
    {
        QByteArray xml = QByteArrayLiteral(
            "<components origin=\"flatpak\">"
            "  <component type=\"desktop-application\">"
            "    <id>com.github.Matoking.protontricks</id>"
            "    <name>Protontricks</name>"
            "    <summary>Apps and fixes for Proton games</summary>"
            "    <recommends><id>com.valvesoftware.Steam</id></recommends>"
            "    <replaces><id>org.example.old</id></replaces>"
            "    <requires><id>org.freedesktop.Platform</id></requires>"
            "    <provides><id>protontricks.desktop</id></provides>"
            "    <launchable type=\"desktop-id\">com.github.Matoking.protontricks.desktop</launchable>"
            "  </component>"
            "</components>");
        QBuffer buf(&xml);
        QVERIFY(buf.open(QIODevice::ReadOnly));
        const auto apps = PkgBackend::parseAppStreamXml(&buf, true, QStringLiteral("flathub"), QString());
        QCOMPARE(apps.size(), 1);
        QCOMPARE(apps[0].id, QStringLiteral("com.github.Matoking.protontricks"));
        QCOMPARE(apps[0].flatpakId, QStringLiteral("com.github.Matoking.protontricks"));
        QCOMPARE(apps[0].name, QStringLiteral("Protontricks"));
    }

    void parseArtcraftOciIndexExtractsMetadataAndIcon()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        // Minimal 1x1 transparent PNG in base64
        const QByteArray pngB64 = QByteArrayLiteral(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==");
        const QByteArray json = QByteArrayLiteral(
            "{\"Results\":[{"
            "  \"Name\":\"storytold/lightcraft\","
            "  \"Images\":["
            "    {\"Architecture\":\"arm64\",\"Labels\":{"
            "      \"org.flatpak.ref\":\"app/ai.storyteller.lightcraft/aarch64/stable\","
            "      \"org.flatpak.download-size\":\"111\""
            "    }},"
            "    {\"Architecture\":\"amd64\",\"Labels\":{"
            "      \"org.flatpak.ref\":\"app/ai.storyteller.lightcraft/x86_64/stable\","
            "      \"org.flatpak.download-size\":\"204857600\","
            "      \"org.freedesktop.appstream.icon-128\":\"data:image/png;base64,") + pngB64 + QByteArrayLiteral("\","
            "      \"org.freedesktop.appstream.appdata\":\"<?xml version=\\\"1.0\\\" encoding=\\\"UTF-8\\\"?>"
            "<components><component type=\\\"desktop-application\\\">"
            "<id>ai.storyteller.lightcraft</id>"
            "<name>LightCraft</name>"
            "<summary>Organize and develop photos</summary>"
            "<project_license>Apache-2.0</project_license>"
            "<categories><category>Graphics</category></categories>"
            "<releases><release version=\\\"0.24.0\\\" date=\\\"2026-12-20\\\"/></releases>"
            "</component></components>\""
            "    }}"
            "  ]"
            "}]}");

        const auto apps = PkgBackend::parseArtcraftOciIndexJson(json, tmp.path());
        QCOMPARE(apps.size(), 1);
        QCOMPARE(apps[0].id, QStringLiteral("ai.storyteller.lightcraft"));
        QCOMPARE(apps[0].flatpakId, QStringLiteral("ai.storyteller.lightcraft"));
        QCOMPARE(apps[0].name, QStringLiteral("LightCraft"));
        QCOMPARE(apps[0].summary, QStringLiteral("Organize and develop photos"));
        QCOMPARE(apps[0].license, QStringLiteral("Apache-2.0"));
        QCOMPARE(apps[0].version, QStringLiteral("0.24.0"));
        QCOMPARE(apps[0].downloadBytes, 204857600LL);
        QCOMPARE(apps[0].flatpakOrigin, QStringLiteral("artcraft-oci"));
        QVERIFY(apps[0].flatpakIsUser);
        QVERIFY(apps[0].isArtcraft);
        QVERIFY(QFileInfo::exists(apps[0].iconPath));
        QVERIFY(apps[0].iconPath.endsWith(QStringLiteral("ai.storyteller.lightcraft.png")));

        // Traversal appId is rejected and writes no file
        const QByteArray evilTraversal = QByteArrayLiteral(
            "{\"Results\":[{\"Name\":\"evil\",\"Images\":[{\"Architecture\":\"amd64\",\"Labels\":{"
            "\"org.freedesktop.appstream.icon-128\":\"data:image/png;base64,") + pngB64 + QByteArrayLiteral("\","
            "\"org.freedesktop.appstream.appdata\":\"<components><component type=\\\"desktop-application\\\">"
            "<id>../../../evil_escape</id><name>Evil</name></component></components>\"}}]}]}");
        const auto evilApps = PkgBackend::parseArtcraftOciIndexJson(evilTraversal, tmp.path());
        QCOMPARE(evilApps.size(), 0);
        QVERIFY(!QFileInfo::exists(tmp.path() + QStringLiteral("/../../../evil_escape.png")));

        // Non-PNG bytes in icon-128 are rejected and no icon file is written
        const QByteArray fakePngB64 = QByteArrayLiteral("bm90LWEtcG5n");
        const QByteArray badIcon = QByteArrayLiteral(
            "{\"Results\":[{\"Name\":\"badicon\",\"Images\":[{\"Architecture\":\"amd64\",\"Labels\":{"
            "\"org.flatpak.ref\":\"app/org.example.BadIcon/x86_64/stable\","
            "\"org.freedesktop.appstream.icon-128\":\"data:image/png;base64,") + fakePngB64 + QByteArrayLiteral("\","
            "\"org.freedesktop.appstream.appdata\":\"<components><component type=\\\"desktop-application\\\">"
            "<id>org.example.BadIcon</id><name>BadIcon</name></component></components>\"}}]}]}");
        const auto badIconApps = PkgBackend::parseArtcraftOciIndexJson(badIcon, tmp.path());
        QCOMPARE(badIconApps.size(), 1);
        QVERIFY(badIconApps[0].iconPath.isEmpty());
        QVERIFY(!QFileInfo::exists(tmp.path() + QStringLiteral("/org.example.BadIcon.png")));
    }
};

QTEST_MAIN(TestPkgCatalog)
#include "test-pkg-catalog.moc"
