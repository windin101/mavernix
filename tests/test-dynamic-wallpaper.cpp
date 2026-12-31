#include "dynamic-wallpaper.hpp"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace DynamicWallpaper;

namespace
{
void touchFile(const QString& path)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("img");
    f.close();
}
} // namespace

class TestDynamicWallpaper : public QObject
{
    Q_OBJECT

  private slots:
    void testSolarPositionNorthernAndSouthern()
    {
        // Cupertino summer solstice near solar noon (~20:08 UTC = 13:08 PDT)
        const QDateTime cupertinoNoon(QDate(2026, 6, 21), QTime(20, 8, 0), QTimeZone::UTC);
        const SolarPosition cup = computeSolarPosition(cupertinoNoon, 37.3349, -122.0090);
        QVERIFY(cup.valid);
        QVERIFY2(cup.altitudeDeg > 70.0 && cup.altitudeDeg < 80.0, qPrintable(QString::number(cup.altitudeDeg)));
        QVERIFY2(cup.azimuthDeg > 150.0 && cup.azimuthDeg < 210.0, qPrintable(QString::number(cup.azimuthDeg)));

        // Auckland summer noon (~2026-12-21 00:30 UTC = 13:30 NZDT)
        const QDateTime aklSummerNoon(QDate(2026, 12, 21), QTime(0, 30, 0), QTimeZone::UTC);
        const SolarPosition aklS = computeSolarPosition(aklSummerNoon, -36.8485, 174.7633);
        QVERIFY(aklS.valid);
        QVERIFY2(aklS.altitudeDeg > 72.0 && aklS.altitudeDeg < 80.0, qPrintable(QString::number(aklS.altitudeDeg)));
        // Sun is due North in the Southern Hemisphere at solar noon
        QVERIFY2(aklS.azimuthDeg < 25.0 || aklS.azimuthDeg > 335.0, qPrintable(QString::number(aklS.azimuthDeg)));

        // Auckland winter noon (~2026-06-21 00:22 UTC = 12:22 NZST)
        const QDateTime aklWinterNoon(QDate(2026, 6, 21), QTime(0, 22, 0), QTimeZone::UTC);
        const SolarPosition aklW = computeSolarPosition(aklWinterNoon, -36.8485, 174.7633);
        QVERIFY(aklW.valid);
        QVERIFY2(aklW.altitudeDeg > 25.0 && aklW.altitudeDeg < 35.0, qPrintable(QString::number(aklW.altitudeDeg)));

        // Auckland midnight (~2026-12-21 12:30 UTC = 01:30 NZDT)
        const QDateTime aklMidnight(QDate(2026, 12, 21), QTime(12, 30, 0), QTimeZone::UTC);
        const SolarPosition aklM = computeSolarPosition(aklMidnight, -36.8485, 174.7633);
        QVERIFY(aklM.valid);
        QVERIFY(aklM.altitudeDeg < -20.0);

        // Invalid coordinates
        QVERIFY(!computeSolarPosition(cupertinoNoon, 95.0, 0.0).valid);
        QVERIFY(!computeSolarPosition(cupertinoNoon, 0.0, 200.0).valid);
    }

    void testAutoGroupingRules()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString d = tmp.path();

        const QStringList files = {
            QStringLiteral("26-Tahoe-Beach-Dawn.png"),
            QStringLiteral("26-Tahoe-Beach-Day.png"),
            QStringLiteral("26-Tahoe-Beach-Dusk.png"),
            QStringLiteral("26-Tahoe-Beach-Night.png"),
            QStringLiteral("10-14-Day-6k.jpg"),
            QStringLiteral("10-14-Night-6k.jpg"),
            QStringLiteral("15-Sequoia-Light-6K.jpg"),
            QStringLiteral("15-Sequoia-Dark-6K.jpg"),
            QStringLiteral("15-Sequoia-Sunrise.png"),
            QStringLiteral("27-Golden-Gate.png"),
            QStringLiteral("27-Golden-Gate-Dark.png"),
            QStringLiteral("27-Golden-Gate-Bridge.jpg"),
            QStringLiteral("10-5-Server-6k.jpg"),
        };
        for (const QString& f : files)
        {
            touchFile(d + QLatin1Char('/') + f);
        }

        QSet<QString> consumed;
        const auto sets = scanDirectoryForDynamicSets(d, &consumed);
        QCOMPARE(sets.size(), 4);

        // Sorted newest-first: 27 Golden Gate, 26 Tahoe Beach, 15 Sequoia, 10-14 Mojave
        QCOMPARE(sets[0].name, QStringLiteral("Golden Gate"));
        QCOMPARE(sets[0].kind, QStringLiteral("pair"));
        QVERIFY(sets[0].lightImagePath().endsWith(QStringLiteral("27-Golden-Gate.png")));
        QVERIFY(sets[0].darkImagePath().endsWith(QStringLiteral("27-Golden-Gate-Dark.png")));

        QCOMPARE(sets[1].name, QStringLiteral("Tahoe Beach"));
        QCOMPARE(sets[1].kind, QStringLiteral("phases"));
        QCOMPARE(sets[1].frames.size(), 4);
        QVERIFY(sets[1].lightImagePath().endsWith(QStringLiteral("26-Tahoe-Beach-Day.png")));
        QVERIFY(sets[1].darkImagePath().endsWith(QStringLiteral("26-Tahoe-Beach-Night.png")));

        QCOMPARE(sets[2].name, QStringLiteral("Sequoia"));
        QCOMPARE(sets[2].kind, QStringLiteral("pair"));

        QCOMPARE(sets[3].name, QStringLiteral("Mojave"));
        QCOMPARE(sets[3].kind, QStringLiteral("pair"));

        // Unrelated suffix files must NOT be consumed.
        QVERIFY(!consumed.contains(d + QStringLiteral("/15-Sequoia-Sunrise.png")));
        QVERIFY(!consumed.contains(d + QStringLiteral("/27-Golden-Gate-Bridge.jpg")));
        QVERIFY(!consumed.contains(d + QStringLiteral("/10-5-Server-6k.jpg")));
        QVERIFY(consumed.contains(d + QStringLiteral("/27-Golden-Gate.png")));

        // resolveDynamicSource round-trip and member mode lookup
        const auto resolved = resolveDynamicSource(sets[2].source);
        QVERIFY(resolved.isValid());
        QCOMPARE(resolved.name, QStringLiteral("Sequoia"));
        QCOMPARE(findMemberMode(resolved, d + QStringLiteral("/15-Sequoia-Light-6K.jpg")), QStringLiteral("light"));
        QCOMPARE(findMemberMode(resolved, d + QStringLiteral("/15-Sequoia-Dark-6K.jpg")), QStringLiteral("dark"));
        QCOMPARE(findMemberMode(resolved, d + QStringLiteral("/15-Sequoia-Sunrise.png")), QString());
    }

    void testFrameSelectionAllModes()
    {
        // Pair set (clock fallback + solar + still overrides)
        DynamicWallpaperSet pair;
        pair.source = QStringLiteral("auto:/tmp|pair");
        pair.kind = QStringLiteral("pair");
        pair.lightIndex = 0;
        pair.darkIndex = 1;
        pair.frames = {
            {QStringLiteral("/light.jpg"), 0, 0, false, -1, QStringLiteral("day")},
            {QStringLiteral("/dark.jpg"), 0, 0, false, -1, QStringLiteral("night")},
        };
        QCOMPARE(selectFrameIndex(pair, QStringLiteral("light"), QDateTime(QDate(2026, 6, 21), QTime(2, 0)), false), 0);
        QCOMPARE(selectFrameIndex(pair, QStringLiteral("dark"), QDateTime(QDate(2026, 6, 21), QTime(13, 0)), false), 1);
        QCOMPARE(selectFrameIndex(pair, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(12, 0)), false), 0);
        QCOMPARE(selectFrameIndex(pair, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(22, 0)), false), 1);
        // Solar: Auckland summer noon -> day, midnight -> night
        QCOMPARE(selectFrameIndex(pair, QStringLiteral("dynamic"),
                     QDateTime(QDate(2026, 12, 21), QTime(0, 30), QTimeZone::UTC), true, -36.8485, 174.7633),
            0);
        QCOMPARE(selectFrameIndex(pair, QStringLiteral("dynamic"),
                     QDateTime(QDate(2026, 12, 21), QTime(12, 30), QTimeZone::UTC), true, -36.8485, 174.7633),
            1);

        // Phases set (clock fallback + Auckland rising/setting solar check)
        DynamicWallpaperSet phases;
        phases.source = QStringLiteral("auto:/tmp|phases");
        phases.kind = QStringLiteral("phases");
        phases.lightIndex = 1;
        phases.darkIndex = 3;
        phases.frames = {
            {QStringLiteral("/dawn.png"), 0, 0, false, -1, QStringLiteral("dawn")},
            {QStringLiteral("/day.png"), 0, 0, false, -1, QStringLiteral("day")},
            {QStringLiteral("/dusk.png"), 0, 0, false, -1, QStringLiteral("dusk")},
            {QStringLiteral("/night.png"), 0, 0, false, -1, QStringLiteral("night")},
        };
        QCOMPARE(selectFrameIndex(phases, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(6, 30)), false), 0);
        QCOMPARE(selectFrameIndex(phases, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(12, 0)), false), 1);
        QCOMPARE(selectFrameIndex(phases, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(18, 30)), false), 2);
        QCOMPARE(selectFrameIndex(phases, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(23, 0)), false), 3);

        // h24 set
        DynamicWallpaperSet h24;
        h24.source = QStringLiteral("/tmp/dynamic.json");
        h24.kind = QStringLiteral("h24");
        h24.lightIndex = 1;
        h24.darkIndex = 0;
        h24.frames = {
            {QStringLiteral("/00.jpg"), 0, 0, false, 0.0, QString()},
            {QStringLiteral("/08.jpg"), 0, 0, false, 8.0 / 24.0, QString()},
            {QStringLiteral("/18.jpg"), 0, 0, false, 18.0 / 24.0, QString()},
        };
        QCOMPARE(selectFrameIndex(h24, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(7, 59)), false), 0);
        QCOMPARE(selectFrameIndex(h24, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(8, 0)), false), 1);
        QCOMPARE(selectFrameIndex(h24, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(20, 0)), false), 2);

        // Solar set (both with location and without location virtual arc)
        DynamicWallpaperSet solar;
        solar.source = QStringLiteral("/tmp/solar.json");
        solar.kind = QStringLiteral("solar");
        solar.lightIndex = 0;
        solar.darkIndex = 1;
        solar.frames = {
            {QStringLiteral("/noon.jpg"), 60.0, 180.0, true, -1, QString()},
            {QStringLiteral("/night.jpg"), -40.0, 0.0, true, -1, QString()},
        };
        QCOMPARE(selectFrameIndex(solar, QStringLiteral("dynamic"),
                     QDateTime(QDate(2026, 6, 21), QTime(20, 8), QTimeZone::UTC), true, 37.3349, -122.0090),
            0);
        QCOMPARE(selectFrameIndex(solar, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(12, 0)), false), 0);
        QCOMPARE(selectFrameIndex(solar, QStringLiteral("dynamic"), QDateTime(QDate(2026, 6, 21), QTime(0, 0)), false), 1);
    }

    void testDynamicManifestLoading()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString d = tmp.path();
        touchFile(d + QStringLiteral("/frame-00.jpg"));
        touchFile(d + QStringLiteral("/frame-01.jpg"));

        QJsonObject manifest;
        manifest.insert(QStringLiteral("version"), 1);
        manifest.insert(QStringLiteral("name"), QStringLiteral("Test Mojave"));
        manifest.insert(QStringLiteral("kind"), QStringLiteral("solar"));
        manifest.insert(QStringLiteral("light_index"), 0);
        manifest.insert(QStringLiteral("dark_index"), 1);
        QJsonArray frames;
        QJsonObject f0;
        f0.insert(QStringLiteral("file"), QStringLiteral("frame-00.jpg"));
        f0.insert(QStringLiteral("altitude"), 55.0);
        f0.insert(QStringLiteral("azimuth"), 180.0);
        QJsonObject f1;
        f1.insert(QStringLiteral("file"), QStringLiteral("frame-01.jpg"));
        f1.insert(QStringLiteral("altitude"), -30.0);
        f1.insert(QStringLiteral("azimuth"), 10.0);
        frames.append(f0);
        frames.append(f1);
        manifest.insert(QStringLiteral("frames"), frames);

        const QString manifestPath = d + QStringLiteral("/dynamic.json");
        QFile out(manifestPath);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(manifest).toJson());
        out.close();

        const DynamicWallpaperSet loaded = loadDynamicPack(manifestPath);
        QVERIFY(loaded.isValid());
        QCOMPARE(loaded.name, QStringLiteral("Test Mojave"));
        QCOMPARE(loaded.kind, QStringLiteral("solar"));
        QCOMPARE(loaded.frames.size(), 2);
        QVERIFY(loaded.frames[0].hasSolar);
        QCOMPARE(loaded.frames[0].altitude, 55.0);
        QCOMPARE(loaded.lightImagePath(), d + QStringLiteral("/frame-00.jpg"));
        QCOMPARE(loaded.darkImagePath(), d + QStringLiteral("/frame-01.jpg"));
    }

    void loadDynamicPackRejectsTraversalAbsolutePathsAndNonImages()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString d = dir.path();

        QFile secret(d + QStringLiteral("/../secret.png"));
        QFile txt(d + QStringLiteral("/notes.txt"));
        QVERIFY(txt.open(QIODevice::WriteOnly));
        txt.write("hello");
        txt.close();
        QFile good(d + QStringLiteral("/valid.jpg"));
        QVERIFY(good.open(QIODevice::WriteOnly));
        good.write("jpg");
        good.close();

        QJsonArray frames;
        for (const QString& candidate : {
                 QStringLiteral("/etc/passwd"),
                 QStringLiteral("../etc/passwd"),
                 QStringLiteral("notes.txt"),
                 QStringLiteral("valid.jpg"),
             })
        {
            QJsonObject f;
            f.insert(QStringLiteral("file"), candidate);
            f.insert(QStringLiteral("t"), 0.5);
            frames.append(f);
        }
        QJsonObject manifest;
        manifest.insert(QStringLiteral("name"), QStringLiteral("Evil Pack"));
        manifest.insert(QStringLiteral("frames"), frames);

        const QString manifestPath = d + QStringLiteral("/dynamic.json");
        QFile out(manifestPath);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(manifest).toJson());
        out.close();

        const DynamicWallpaperSet loaded = loadDynamicPack(manifestPath);
        QVERIFY(loaded.isValid());
        QCOMPARE(loaded.frames.size(), 1);
        QCOMPARE(loaded.frames[0].filePath, QFileInfo(d + QStringLiteral("/valid.jpg")).canonicalFilePath());
    }
};

QTEST_MAIN(TestDynamicWallpaper)
#include "test-dynamic-wallpaper.moc"
