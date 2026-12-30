#include <QDate>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>
#include <QTime>
#include <QTimeZone>

#include "calendar-api.hpp"

class TestCalendarApi : public QObject
{
    Q_OBJECT

  private slots:
    void parseCalendarList()
    {
        const QByteArray raw =
            "{\"items\":["
            "{\"id\":\"work\",\"summary\":\"Work\",\"accessRole\":\"writer\",\"backgroundColor\":\"#30d158\"},"
            "{\"id\":\"holidays\",\"summary\":\"NZ Holidays\",\"summaryOverride\":\"Holidays\",\"accessRole\":\"reader\"},"
            "{\"id\":\"primary-cal\",\"summary\":\"Personal\",\"primary\":true,\"accessRole\":\"owner\",\"backgroundColor\":\"#0a84ff\"}"
            "]}";
        const auto list = CalendarApiUtil::parseCalendarListJson(raw);
        QCOMPARE(list.size(), 3);
        QCOMPARE(list[0].id, QStringLiteral("primary-cal"));
        QCOMPARE(list[0].primary, true);
        QCOMPARE(list[0].writable, true);
        QCOMPARE(list[1].id, QStringLiteral("holidays"));
        QCOMPARE(list[1].title, QStringLiteral("Holidays"));
        QCOMPARE(list[1].writable, false);
        QCOMPARE(list[1].color, QStringLiteral("#0a84ff"));
        QCOMPARE(list[2].id, QStringLiteral("work"));
        QCOMPARE(list[2].writable, true);
    }

    void parseEventsSpanAndFilter()
    {
        CalendarApiUtil::CalendarInfo cal;
        cal.id = QStringLiteral("c1");
        cal.title = QStringLiteral("Personal");
        cal.color = QStringLiteral("#ff9f0a");
        cal.writable = true;

        const QByteArray raw =
            "{\"items\":["
            "{\"id\":\"e1\",\"summary\":\"Conference\",\"start\":{\"date\":\"2026-12-28\"},\"end\":{\"date\":\"2026-12-31\"},\"location\":\"Auckland\"},"
            "{\"id\":\"e2\",\"summary\":\"Standup\",\"start\":{\"dateTime\":\"2026-12-30T09:00:00Z\"},\"end\":{\"dateTime\":\"2026-12-30T09:30:00Z\"},\"description\":\"Daily sync\"},"
            "{\"id\":\"e3\",\"summary\":\"\",\"start\":{\"date\":\"2026-12-30\"},\"end\":{\"date\":\"2026-12-31\"}},"
            "{\"id\":\"e4\",\"summary\":\"Cancelled\",\"status\":\"cancelled\",\"start\":{\"date\":\"2026-12-30\"},\"end\":{\"date\":\"2026-12-31\"}}"
            "]}";

        const auto events = CalendarApiUtil::parseEventsJson(raw, cal);
        QCOMPARE(events.size(), 3);

        // Multi-day exclusive end.date adjusted from Dec 31 to Dec 30.
        QCOMPARE(events[0].startDate, QDate(2026, 12, 28));
        QCOMPARE(events[0].endDate, QDate(2026, 12, 30));
        QCOMPARE(events[0].allDay, true);
        QCOMPARE(events[0].timeLabel, QStringLiteral("All day"));
        QVERIFY(CalendarApiUtil::eventSpansDate(events[0], QDate(2026, 12, 29)));
        QVERIFY(!CalendarApiUtil::eventSpansDate(events[0], QDate(2026, 12, 31)));

        // Blank summary becomes "(No title)".
        QCOMPARE(events[2].title, QStringLiteral("(No title)"));

        // Sorting: all-day before timed.
        const auto dec30 = CalendarApiUtil::eventsForDate(events, QDate(2026, 12, 30), {});
        QCOMPARE(dec30.size(), 3);
        QCOMPARE(dec30[0].allDay, true);
        QCOMPARE(dec30[1].allDay, true);
        QCOMPARE(dec30[2].id, QStringLiteral("e2"));

        // Hidden calendar filter.
        const auto hidden = CalendarApiUtil::eventsForDate(events, QDate(2026, 12, 30), QSet<QString>{QStringLiteral("c1")});
        QCOMPARE(hidden.size(), 0);

        // Search query filter.
        const auto byLocation = CalendarApiUtil::eventsForDate(events, QDate(2026, 12, 30), {}, QStringLiteral("auckland"));
        QCOMPARE(byLocation.size(), 1);
        QCOMPARE(byLocation[0].id, QStringLiteral("e1"));
    }

    void buildPayloads()
    {
        const QByteArray allDayRaw = CalendarApiUtil::buildEventPayload(
            QStringLiteral("Holiday"), QStringLiteral("NZ"), QStringLiteral("Day off"), true,
            QDate(2026, 12, 25), QDate(2026, 12, 26), QTime(), QTime(), QTimeZone::UTC);
        const QJsonObject allDayObj = QJsonDocument::fromJson(allDayRaw).object();
        QCOMPARE(allDayObj.value(QStringLiteral("summary")).toString(), QStringLiteral("Holiday"));
        QCOMPARE(allDayObj.value(QStringLiteral("start")).toObject().value(QStringLiteral("date")).toString(),
                 QStringLiteral("2026-12-25"));
        // Exclusive end date is Dec 27.
        QCOMPARE(allDayObj.value(QStringLiteral("end")).toObject().value(QStringLiteral("date")).toString(),
                 QStringLiteral("2026-12-27"));

        const QByteArray timedRaw = CalendarApiUtil::buildEventPayload(
            QStringLiteral("Dentist"), QStringLiteral("Clinic"), QStringLiteral("Checkup"), false,
            QDate(2026, 12, 30), QDate(2026, 12, 30), QTime(14, 0), QTime(15, 0), QTimeZone::UTC);
        const QJsonObject timedObj = QJsonDocument::fromJson(timedRaw).object();
        QCOMPARE(timedObj.value(QStringLiteral("start")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-30T14:00:00Z"));
        QCOMPARE(timedObj.value(QStringLiteral("end")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-30T15:00:00Z"));
        QCOMPARE(timedObj.value(QStringLiteral("start")).toObject().value(QStringLiteral("timeZone")).toString(),
                 QStringLiteral("UTC"));
    }
};

QTEST_MAIN(TestCalendarApi)
#include "test-calendar-api.moc"
