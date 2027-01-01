#include "google-calendar.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QTimeZone>

class TestGoogleCalendar : public QObject
{
    Q_OBJECT

  private slots:
    void testParseEventsJson()
    {
        const QByteArray raw =
            "{\"items\":["
            "{\"id\":\"e1\",\"summary\":\"Standup\",\"status\":\"confirmed\","
            "\"start\":{\"dateTime\":\"2026-12-30T09:30:00Z\"},"
            "\"end\":{\"dateTime\":\"2026-12-30T10:00:00Z\"},"
            "\"htmlLink\":\"https://calendar.google.com/e1\"},"
            "{\"id\":\"e2\",\"summary\":\"Holiday\",\"status\":\"confirmed\","
            "\"start\":{\"date\":\"2026-12-25\"},\"end\":{\"date\":\"2026-12-28\"}},"
            "{\"id\":\"e3\",\"summary\":\"Cancelled\",\"status\":\"cancelled\","
            "\"start\":{\"date\":\"2026-12-26\"},\"end\":{\"date\":\"2026-12-27\"}}"
            "]}";

        const auto events =
            GoogleCalendarUtil::parseEventsJson(raw, QStringLiteral("primary"), QStringLiteral("#34c759"));
        QCOMPARE(events.size(), 2);
        QCOMPARE(events[0].title, QStringLiteral("Standup"));
        QCOMPARE(events[0].color, QStringLiteral("#34c759"));
        QVERIFY(!events[0].allDay);
        QCOMPARE(events[1].title, QStringLiteral("Holiday"));
        QVERIFY(events[1].allDay);
        // Exclusive end 2026-12-28 -> inclusive 2026-12-27.
        QCOMPARE(events[1].startDateKey, QStringLiteral("2026-12-25"));
        QCOMPARE(events[1].endDateKey, QStringLiteral("2026-12-27"));
        QCOMPARE(events[1].timeLabel, QStringLiteral("All day"));

        // Fallback color when empty.
        const auto fallback = GoogleCalendarUtil::parseEventsJson(raw, QStringLiteral("primary"), QString());
        QCOMPARE(fallback[0].color, QStringLiteral("#0a84ff"));
    }

    void testEventDateKeys()
    {
        GoogleCalendarUtil::CalendarEvent single;
        single.startDateKey = QStringLiteral("2026-12-30");
        single.endDateKey = QStringLiteral("2026-12-30");
        QCOMPARE(GoogleCalendarUtil::eventDateKeys(single).size(), 1);

        GoogleCalendarUtil::CalendarEvent span;
        span.startDateKey = QStringLiteral("2026-12-25");
        span.endDateKey = QStringLiteral("2026-12-27");
        QCOMPARE(GoogleCalendarUtil::eventDateKeys(span),
                 QStringList({QStringLiteral("2026-12-25"), QStringLiteral("2026-12-26"), QStringLiteral("2026-12-27")}));

        GoogleCalendarUtil::CalendarEvent huge;
        huge.startDateKey = QStringLiteral("2026-01-01");
        huge.endDateKey = QStringLiteral("2026-12-31");
        QCOMPARE(GoogleCalendarUtil::eventDateKeys(huge).size(), 60);
    }

    void testBuildQuickAddPayload()
    {
        const QByteArray allDayRaw = GoogleCalendarUtil::buildQuickAddPayload(
            QStringLiteral("Trip"), QStringLiteral("2026-12-30"), QString(), 60, QTimeZone::UTC);
        const QJsonObject allDay = QJsonDocument::fromJson(allDayRaw).object();
        QCOMPARE(allDay.value(QStringLiteral("summary")).toString(), QStringLiteral("Trip"));
        QCOMPARE(allDay.value(QStringLiteral("start")).toObject().value(QStringLiteral("date")).toString(),
                 QStringLiteral("2026-12-30"));
        QCOMPARE(allDay.value(QStringLiteral("end")).toObject().value(QStringLiteral("date")).toString(),
                 QStringLiteral("2026-12-31"));

        const QByteArray timedRaw = GoogleCalendarUtil::buildQuickAddPayload(
            QStringLiteral("Dentist"), QStringLiteral("2026-12-30"), QStringLiteral("14:30"), 45, QTimeZone::UTC);
        const QJsonObject timed = QJsonDocument::fromJson(timedRaw).object();
        QVERIFY(timed.value(QStringLiteral("start")).toObject().value(QStringLiteral("dateTime")).toString().contains(
            QStringLiteral("14:30")));
        QVERIFY(timed.value(QStringLiteral("end")).toObject().value(QStringLiteral("dateTime")).toString().contains(
            QStringLiteral("15:15")));
    }

    void testBuildDayDotsMap()
    {
        QList<GoogleCalendarUtil::CalendarEvent> events;
        auto add = [&](const QString& day, const QString& color) {
            GoogleCalendarUtil::CalendarEvent ev;
            ev.startDateKey = day;
            ev.endDateKey = day;
            ev.color = color;
            events.append(ev);
        };
        add(QStringLiteral("2026-12-30"), QStringLiteral("#ff0000"));
        add(QStringLiteral("2026-12-30"), QStringLiteral("#ff0000"));
        add(QStringLiteral("2026-12-30"), QStringLiteral("#00ff00"));
        add(QStringLiteral("2026-12-30"), QStringLiteral("#0000ff"));
        add(QStringLiteral("2026-12-30"), QStringLiteral("#ffff00"));

        const QVariantMap dots = GoogleCalendarUtil::buildDayDotsMap(events);
        const QStringList list = dots.value(QStringLiteral("2026-12-30")).toStringList();
        QCOMPARE(list.size(), 3);
        QCOMPARE(list, QStringList({QStringLiteral("#ff0000"), QStringLiteral("#00ff00"), QStringLiteral("#0000ff")}));
    }

    void testMicrosoftEventsAndQuickAdd()
    {
        const QByteArray raw =
            "{\"value\":["
            "{\"id\":\"m1\",\"subject\":\"Summit\",\"isAllDay\":true,\"isCancelled\":false,"
            "\"webLink\":\"https://outlook.live.com/e1\","
            "\"start\":{\"dateTime\":\"2026-12-28T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"end\":{\"dateTime\":\"2026-12-30T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"location\":{\"displayName\":\"Wellington\"}},"
            "{\"id\":\"m2\",\"subject\":\"Cancelled\",\"isCancelled\":true,"
            "\"start\":{\"dateTime\":\"2026-12-29T09:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"end\":{\"dateTime\":\"2026-12-29T10:00:00.0000000\",\"timeZone\":\"UTC\"}},"
            "{\"id\":\"m3\",\"subject\":\"Review\",\"isAllDay\":false,"
            "\"webLink\":\"javascript:alert(1)\","
            "\"start\":{\"dateTime\":\"2026-12-30T10:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"end\":{\"dateTime\":\"2026-12-30T11:00:00.0000000\",\"timeZone\":\"UTC\"}}"
            "]}";
        const auto events = GoogleCalendarUtil::parseMicrosoftEventsJson(
            raw, QStringLiteral("ms:cal1"), QStringLiteral("#0078d4"));
        QCOMPARE(events.size(), 2);
        QCOMPARE(events[0].startDateKey, QStringLiteral("2026-12-28"));
        QCOMPARE(events[0].endDateKey, QStringLiteral("2026-12-29"));
        QVERIFY(events[0].allDay);
        QCOMPARE(events[0].htmlLink, QStringLiteral("https://outlook.live.com/e1"));
        QCOMPARE(events[1].id, QStringLiteral("m3"));
        QVERIFY(!events[1].allDay);
        QVERIFY(events[1].htmlLink.isEmpty());

        const QJsonObject qa = QJsonDocument::fromJson(
            GoogleCalendarUtil::buildMicrosoftQuickAddPayload(
                QStringLiteral("Call"), QStringLiteral("2026-12-30"), QStringLiteral("14:00"), 30, QTimeZone::UTC))
            .object();
        QCOMPARE(qa.value(QStringLiteral("subject")).toString(), QStringLiteral("Call"));
        QCOMPARE(qa.value(QStringLiteral("start")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-30T14:00:00"));
        QCOMPARE(qa.value(QStringLiteral("end")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-30T14:30:00"));
    }
};

QTEST_MAIN(TestGoogleCalendar)
#include "test-google-calendar.moc"
