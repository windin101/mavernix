#include <QtTest>

#include "window-tile-math.hpp"

class TestWindowTile : public QObject
{
    Q_OBJECT

  private slots:
    void zeroMarginHalvesAndQuartersCoverWorkarea()
    {
        const QRect work(0, 28, 1920, 1000);
        const QRect cur(100, 100, 800, 600);

        QCOMPARE(compute_tile_rect(QStringLiteral("fill"), work, cur, 0), work);

        const QRect left = compute_tile_rect(QStringLiteral("left"), work, cur, 0);
        const QRect right = compute_tile_rect(QStringLiteral("right"), work, cur, 0);
        QCOMPARE(left, QRect(0, 28, 960, 1000));
        QCOMPARE(right, QRect(960, 28, 960, 1000));
        QCOMPARE(left.united(right), work);
        QVERIFY(!left.intersects(right));

        const QRect top = compute_tile_rect(QStringLiteral("top"), work, cur, 0);
        const QRect bottom = compute_tile_rect(QStringLiteral("bottom"), work, cur, 0);
        QCOMPARE(top, QRect(0, 28, 1920, 500));
        QCOMPARE(bottom, QRect(0, 528, 1920, 500));
        QCOMPARE(top.united(bottom), work);

        const QRect tl = compute_tile_rect(QStringLiteral("top_left"), work, cur, 0);
        const QRect tr = compute_tile_rect(QStringLiteral("top_right"), work, cur, 0);
        const QRect bl = compute_tile_rect(QStringLiteral("bottom_left"), work, cur, 0);
        const QRect br = compute_tile_rect(QStringLiteral("bottom_right"), work, cur, 0);
        QCOMPARE(tl, QRect(0, 28, 960, 500));
        QCOMPARE(tr, QRect(960, 28, 960, 500));
        QCOMPARE(bl, QRect(0, 528, 960, 500));
        QCOMPARE(br, QRect(960, 528, 960, 500));
        QCOMPARE(tl.united(tr).united(bl).united(br), work);
    }

    void nonZeroMarginPreservesOuterAndInnerGaps()
    {
        const QRect work(10, 30, 1000, 600);
        const QRect cur(100, 100, 400, 300);

        const QRect fill = compute_tile_rect(QStringLiteral("fill"), work, cur, 8);
        QCOMPARE(fill, QRect(18, 38, 984, 584));

        const QRect left = compute_tile_rect(QStringLiteral("left"), work, cur, 8);
        const QRect right = compute_tile_rect(QStringLiteral("right"), work, cur, 8);
        QCOMPARE(left.left(), work.left() + 8);
        QCOMPARE(right.right(), work.right() - 8);
        QCOMPARE(left.top(), work.top() + 8);
        QCOMPARE(left.bottom(), work.bottom() - 8);
        QCOMPARE(right.left() - (left.right() + 1), 8);

        const QRect tl = compute_tile_rect(QStringLiteral("top_left"), work, cur, 8);
        const QRect br = compute_tile_rect(QStringLiteral("bottom_right"), work, cur, 8);
        QCOMPARE(tl.left(), work.left() + 8);
        QCOMPARE(tl.top(), work.top() + 8);
        QCOMPARE(br.right(), work.right() - 8);
        QCOMPARE(br.bottom(), work.bottom() - 8);
        QCOMPARE(br.left() - (tl.right() + 1), 8);
        QCOMPARE(br.top() - (tl.bottom() + 1), 8);
    }

    void centerPreservesSizeAndClampsOversized()
    {
        const QRect work(0, 28, 1280, 720);
        const QRect small(50, 50, 600, 400);
        QCOMPARE(compute_tile_rect(QStringLiteral("center"), work, small, 0), QRect(340, 188, 600, 400));

        const QRect huge(0, 0, 2000, 1200);
        QCOMPARE(compute_tile_rect(QStringLiteral("center"), work, huge, 8), QRect(8, 36, 1264, 704));
    }

    void invalidPresetAndWorkareaReturnInvalidRect()
    {
        const QRect work(0, 28, 1280, 720);
        const QRect cur(0, 0, 400, 300);
        QVERIFY(!compute_tile_rect(QStringLiteral("bogus"), work, cur, 0).isValid());
        QVERIFY(!compute_tile_rect(QStringLiteral("left"), QRect(), cur, 0).isValid());
    }
};

QTEST_GUILESS_MAIN(TestWindowTile)
#include "test-window-tile.moc"
