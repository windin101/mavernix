#include "map-tile-cache.hpp"

#include <QTest>
#include <cmath>

class TestMapTileCache : public QObject
{
    Q_OBJECT

  private slots:
    void testLatLonToTileOrigin()
    {
        const MapTileUtil::TileCoord c = MapTileUtil::latLonToTile(0.0, 0.0, 1);
        QCOMPARE(c.x, 1);
        QCOMPARE(c.y, 1);
        QVERIFY(std::abs(c.fracX) < 1e-6);
        QVERIFY(std::abs(c.fracY) < 1e-6);
    }

    void testLatLonToTileAucklandAndBounds()
    {
        const MapTileUtil::TileCoord akl = MapTileUtil::latLonToTile(-36.8485, 174.7633, 12);
        QCOMPARE(akl.x, 4036);
        QCOMPARE(akl.y, 2499);

        const MapTileUtil::TileCoord clamped = MapTileUtil::latLonToTile(95.0, -181.0, 2);
        QCOMPARE(clamped.y, 0);
        QVERIFY(clamped.x >= 0 && clamped.x < 4);
    }

    void testHaversineDistance()
    {
        QVERIFY(std::abs(MapTileUtil::haversineKm(-36.85, 174.76, -36.85, 174.76)) < 1e-6);
        const double oneDegLat = MapTileUtil::haversineKm(0.0, 0.0, 1.0, 0.0);
        QVERIFY(oneDegLat > 110.5 && oneDegLat < 112.0);
    }

    void testChooseViewport()
    {
        const MapTileUtil::Viewport empty = MapTileUtil::chooseViewport({}, 200, 160);
        QCOMPARE(empty.zoom, 2);

        const MapTileUtil::Viewport single = MapTileUtil::chooseViewport({{-36.85, 174.76}}, 200, 160);
        QCOMPARE(single.zoom, 14);
        QVERIFY(std::abs(single.centerLat - (-36.85)) < 1e-5);

        const MapTileUtil::Viewport nearby =
            MapTileUtil::chooseViewport({{-36.85, 174.76}, {-36.86, 174.77}}, 200, 160);
        const MapTileUtil::Viewport far =
            MapTileUtil::chooseViewport({{-36.85, 174.76}, {-41.29, 174.78}}, 200, 160);
        QVERIFY(nearby.zoom > far.zoom);
        QVERIFY(far.zoom >= 3);
    }

    void testTileUrls()
    {
        QVERIFY(MapTileUtil::tileUrlForStyle(QStringLiteral("dark"), 12, 1, 2).contains(QStringLiteral("openstreetmap.org/12/1/2.png")));
        QVERIFY(MapTileUtil::tileUrlForStyle(QStringLiteral("light"), 12, 1, 2).contains(QStringLiteral("openstreetmap.org/12/1/2.png")));
        QVERIFY(MapTileUtil::tileUrlForStyle(QStringLiteral("osm"), 12, 1, 2).contains(QStringLiteral("openstreetmap.org/12/1/2.png")));
    }

    void testProjectPointCenter()
    {
        MapTileCache cache;
        cache.setMapWidth(240);
        cache.setMapHeight(180);
        cache.setZoom(13);
        cache.setCenterLat(-36.85);
        cache.setCenterLon(174.76);

        const QVariantMap pt = cache.projectPoint(-36.85, 174.76);
        QVERIFY(pt.value(QStringLiteral("visible")).toBool());
        QVERIFY(std::abs(pt.value(QStringLiteral("x")).toDouble() - 120.0) < 0.01);
        QVERIFY(std::abs(pt.value(QStringLiteral("y")).toDouble() - 90.0) < 0.01);
    }
};

QTEST_MAIN(TestMapTileCache)
#include "test-map-tile-cache.moc"
