#include <QColor>
#include <QDate>
#include <QImage>
#include <QTest>

#include "live-calendar-icon.hpp"

class TestLiveCalendarIcon : public QObject
{
    Q_OBJECT

  private slots:
    void parseDateIdCases()
    {
        QCOMPARE(LiveCalendarIcon::parseDateId(QStringLiteral("2026-12-30")), QDate(2026, 12, 30));
        QCOMPARE(LiveCalendarIcon::parseDateId(QStringLiteral("prefix/2027-01-05/extra")), QDate(2027, 1, 5));
        QCOMPARE(LiveCalendarIcon::parseDateId(QStringLiteral("not-a-date")), QDate::currentDate());
        QCOMPARE(LiveCalendarIcon::parseDateId(QString()), QDate::currentDate());
    }

    void renderGeometryColorsAndDistinctDates()
    {
        const QImage imgA = LiveCalendarIcon::render(QDate(2026, 12, 30), 128);
        QVERIFY(!imgA.isNull());
        QCOMPARE(imgA.width(), 128);
        QCOMPARE(imgA.height(), 128);

        // Squircle corner outside inset must be transparent.
        QCOMPARE(qAlpha(imgA.pixel(0, 0)), 0);

        // Top header band must be red.
        const QColor headerColor = imgA.pixelColor(64, 18);
        QVERIFY(headerColor.red() > 180);
        QVERIFY(headerColor.red() > headerColor.green() + 80);

        const QImage imgB = LiveCalendarIcon::render(QDate(2026, 12, 31), 128);
        const QImage imgC = LiveCalendarIcon::render(QDate(2027, 1, 1), 128);
        QVERIFY(imgA != imgB);
        QVERIFY(imgB != imgC);
    }
};

QTEST_MAIN(TestLiveCalendarIcon)
#include "test-live-calendar-icon.moc"
