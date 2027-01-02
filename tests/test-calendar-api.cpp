#include <QDate>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include <QTime>
#include <QTimeZone>

#include "calendar-alerts.hpp"
#include "calendar-api.hpp"
#include "calendar-prefs.hpp"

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

    void prefsRoundTripAndClamping()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("calendar.json"));

        CalendarPrefs p;
        p.daysPerWeek = 5;
        p.startWeekOn = 7;
        p.weekScrollMode = WeekScrollMode::WeekStopToday;
        p.dayStartHour = 9;
        p.dayEndHour = 17;
        p.hoursShown = 10;
        p.defaultCalendarId = QStringLiteral("work@example.com");
        p.showBirthdays = false;
        p.showHolidays = true;
        p.googleDescription = QStringLiteral("Personal Google");
        p.refreshIntervalMinutes = 30;
        p.timeZoneSupport = true;
        p.displayTimeZoneId = QStringLiteral("Pacific/Auckland");
        p.showEventsInYearView = true;
        p.showWeekNumbers = true;
        p.lastViewMode = CalendarViewMode::Year;
        p.hiddenCalendars = {QStringLiteral("c1"), QStringLiteral("c2")};
        QVERIFY(CalendarPrefsUtil::saveCalendarPrefs(p, path));

        const QFileInfo fi(path);
        QVERIFY(fi.exists());
        QVERIFY((fi.permissions() & QFile::ReadGroup) == 0);
        QVERIFY((fi.permissions() & QFile::ReadOther) == 0);

        const CalendarPrefs loaded = CalendarPrefsUtil::loadCalendarPrefs(path);
        QCOMPARE(loaded.daysPerWeek, 5);
        QCOMPARE(loaded.startWeekOn, 7);
        QCOMPARE(loaded.weekScrollMode, WeekScrollMode::WeekStopToday);
        QCOMPARE(loaded.dayStartHour, 9);
        QCOMPARE(loaded.dayEndHour, 17);
        QCOMPARE(loaded.hoursShown, 10);
        QCOMPARE(loaded.defaultCalendarId, QStringLiteral("work@example.com"));
        QCOMPARE(loaded.showBirthdays, false);
        QCOMPARE(loaded.showHolidays, true);
        QCOMPARE(loaded.googleDescription, QStringLiteral("Personal Google"));
        QCOMPARE(loaded.refreshIntervalMinutes, 30);
        QCOMPARE(loaded.timeZoneSupport, true);
        QCOMPARE(loaded.displayTimeZoneId, QStringLiteral("Pacific/Auckland"));
        QCOMPARE(loaded.showWeekNumbers, true);
        QCOMPARE(loaded.lastViewMode, CalendarViewMode::Year);
        QCOMPARE(loaded.hiddenCalendars, (QStringList{QStringLiteral("c1"), QStringLiteral("c2")}));

        QFile bad(path);
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{\"daysPerWeek\":99,\"startWeekOn\":0,\"dayStartHour\":22,\"dayEndHour\":5,"
                  "\"hoursShown\":2,\"refreshIntervalMinutes\":7,\"lastViewMode\":99}");
        bad.close();
        const CalendarPrefs clamped = CalendarPrefsUtil::loadCalendarPrefs(path);
        QCOMPARE(clamped.daysPerWeek, 7);
        QCOMPARE(clamped.startWeekOn, 1);
        QCOMPARE(clamped.dayStartHour, 22);
        QCOMPARE(clamped.dayEndHour, 23);
        QCOMPARE(clamped.hoursShown, 6);
        QCOMPARE(clamped.refreshIntervalMinutes, 15);
        QCOMPARE(clamped.lastViewMode, CalendarViewMode::Month);
    }

    void weekMathAndNavigation()
    {
        // Wednesday Dec 30, 2026
        const QDate wed(2026, 12, 30);
        QCOMPARE(CalendarPrefsUtil::startOfWeekFor(wed, 1), QDate(2026, 12, 28)); // Monday
        QCOMPARE(CalendarPrefsUtil::startOfWeekFor(wed, 7), QDate(2026, 12, 27)); // Sunday

        const auto workWeek = CalendarPrefsUtil::visibleWeekDates(wed, 7, 5);
        QCOMPARE(workWeek.size(), 5);
        QCOMPARE(workWeek.first(), QDate(2026, 12, 28));
        QCOMPARE(workWeek.last(), QDate(2027, 1, 1));

        const auto fullSun = CalendarPrefsUtil::visibleWeekDates(wed, 7, 7);
        QCOMPARE(fullSun.size(), 7);
        QCOMPARE(fullSun.first(), QDate(2026, 12, 27));
        QCOMPARE(fullSun.last(), QDate(2027, 1, 2));

        const QDate today(2026, 12, 31);
        QCOMPARE(CalendarPrefsUtil::navigateWeekAnchor(QDate(2026, 12, 28), 1, WeekScrollMode::Week, today),
                 QDate(2027, 1, 4));
        QCOMPARE(CalendarPrefsUtil::navigateWeekAnchor(QDate(2026, 12, 28), 1, WeekScrollMode::Day, today),
                 QDate(2026, 12, 29));
        QCOMPARE(CalendarPrefsUtil::navigateWeekAnchor(QDate(2026, 12, 28), 1, WeekScrollMode::WeekStopToday, today),
                 today);
        QCOMPARE(CalendarPrefsUtil::navigateWeekAnchor(QDate(2027, 1, 4), -1, WeekScrollMode::WeekStopToday, today),
                 today);
    }

    void specialCalendarDetectionAndTimeZone()
    {
        CalendarApiUtil::CalendarInfo bday;
        bday.id = QStringLiteral("addressbook#contacts@group.v.calendar.google.com");
        QVERIFY(CalendarPrefsUtil::isBirthdayCalendar(bday));
        QVERIFY(!CalendarPrefsUtil::isHolidayCalendar(bday));

        CalendarApiUtil::CalendarInfo hol;
        hol.id = QStringLiteral("en.new_zealand#holiday@group.v.calendar.google.com");
        QVERIFY(CalendarPrefsUtil::isHolidayCalendar(hol));
        QVERIFY(!CalendarPrefsUtil::isBirthdayCalendar(hol));

        QCOMPARE(CalendarPrefsUtil::isoWeekNumber(QDate(2026, 12, 31)), 53);

        CalendarApiUtil::CalendarEvent ev;
        ev.allDay = false;
        ev.startDateTime = QDateTime(QDate(2026, 12, 30), QTime(12, 0), QTimeZone::UTC);
        QCOMPARE(CalendarPrefsUtil::formatEventTimeForZone(ev, QTimeZone::UTC), QStringLiteral("12:00 PM"));
        QCOMPARE(CalendarPrefsUtil::formatEventTimeForZone(ev, QTimeZone("Pacific/Auckland")),
                 QStringLiteral("1:00 AM"));
        ev.allDay = true;
        QCOMPARE(CalendarPrefsUtil::formatEventTimeForZone(ev, QTimeZone("Pacific/Auckland")),
                 QStringLiteral("All day"));
    }

    void parseEventsRecurrenceRemindersAttendees()
    {
        CalendarApiUtil::CalendarInfo cal;
        cal.id = QStringLiteral("c1");
        cal.title = QStringLiteral("Work");
        cal.writable = true;

        const QByteArray raw =
            "{\"items\":[{"
            "\"id\":\"ev1\",\"summary\":\"Sprint Sync\","
            "\"start\":{\"dateTime\":\"2026-12-30T09:00:00Z\",\"timeZone\":\"Pacific/Auckland\"},"
            "\"end\":{\"dateTime\":\"2026-12-30T10:00:00Z\",\"timeZone\":\"Pacific/Auckland\"},"
            "\"recurringEventId\":\"series1\","
            "\"recurrence\":[\"RRULE:FREQ=WEEKLY\"],"
            "\"reminders\":{\"useDefault\":false,\"overrides\":[{\"method\":\"popup\",\"minutes\":30},{\"method\":\"popup\",\"minutes\":5}]},"
            "\"attendees\":["
            "{\"email\":\"me@example.com\",\"self\":true,\"responseStatus\":\"needsAction\"},"
            "{\"email\":\"lead@example.com\",\"displayName\":\"Lead\",\"organizer\":true,\"responseStatus\":\"accepted\"}"
            "]}]}";

        const auto events = CalendarApiUtil::parseEventsJson(raw, cal);
        QCOMPARE(events.size(), 1);
        const auto& ev = events.first();
        QCOMPARE(ev.timeZoneId, QStringLiteral("Pacific/Auckland"));
        QCOMPARE(ev.recurringEventId, QStringLiteral("series1"));
        QCOMPARE(ev.recurrence, (QStringList{QStringLiteral("RRULE:FREQ=WEEKLY")}));
        QCOMPARE(ev.useDefaultReminders, false);
        QCOMPARE(ev.reminderMinutes, (QList<int>{5, 30}));
        QCOMPARE(ev.attendees.size(), 2);
        QCOMPARE(ev.hasPendingInvitation, true);
    }

    void buildEventDraftPayload()
    {
        CalendarApiUtil::EventDraft d;
        d.title = QStringLiteral("Standup");
        d.startDate = QDate(2026, 12, 30);
        d.endDate = QDate(2026, 12, 30);
        d.startTime = QTime(9, 0);
        d.endTime = QTime(9, 30);
        d.timeZone = QTimeZone::UTC;
        d.recurrenceRule = QStringLiteral("rrule:FREQ=DAILY");
        d.useDefaultReminders = false;
        d.includeRemindersField = true;
        d.reminderMinutes = {15, 5};

        const QJsonObject obj = QJsonDocument::fromJson(CalendarApiUtil::buildEventPayload(d)).object();
        QCOMPARE(obj.value(QStringLiteral("recurrence")).toArray().first().toString(),
                 QStringLiteral("RRULE:FREQ=DAILY"));
        const QJsonObject rem = obj.value(QStringLiteral("reminders")).toObject();
        QCOMPARE(rem.value(QStringLiteral("useDefault")).toBool(), false);
        QCOMPARE(rem.value(QStringLiteral("overrides")).toArray().size(), 2);

        // Explicit None reminder clears overrides.
        d.reminderMinutes.clear();
        d.recurrenceRule = QStringLiteral("INVALID\r\nINJECT:1");
        const QJsonObject obj2 = QJsonDocument::fromJson(CalendarApiUtil::buildEventPayload(d)).object();
        QVERIFY(!obj2.contains(QStringLiteral("recurrence")));
        QCOMPARE(obj2.value(QStringLiteral("reminders")).toObject().value(QStringLiteral("overrides")).toArray().size(), 0);
    }

    void icsRoundTripAndLimits()
    {
        CalendarApiUtil::CalendarEvent timed;
        timed.id = QStringLiteral("ev-1");
        timed.title = QStringLiteral("Review; Q4, Plan");
        timed.location = QStringLiteral("Room A\\B");
        timed.description = QStringLiteral("Line 1\nLine 2");
        timed.allDay = false;
        timed.startDate = QDate(2026, 12, 30);
        timed.endDate = QDate(2026, 12, 30);
        timed.startDateTime = QDateTime(QDate(2026, 12, 30), QTime(14, 0), QTimeZone::UTC);
        timed.endDateTime = QDateTime(QDate(2026, 12, 30), QTime(15, 0), QTimeZone::UTC);
        timed.recurrence = {QStringLiteral("RRULE:FREQ=WEEKLY")};
        timed.useDefaultReminders = false;
        timed.reminderMinutes = {30};

        CalendarApiUtil::CalendarEvent allDay;
        allDay.id = QStringLiteral("ev-2");
        allDay.title = QStringLiteral("Holiday");
        allDay.allDay = true;
        allDay.startDate = QDate(2026, 12, 25);
        allDay.endDate = QDate(2026, 12, 26);

        const QByteArray ics = CalendarApiUtil::exportEventsToIcs({timed, allDay}, QStringLiteral("Test"));
        const auto parsed = CalendarApiUtil::parseIcsEvents(ics);
        QCOMPARE(parsed.size(), 2);
        QCOMPARE(parsed[0].title, QStringLiteral("Review; Q4, Plan"));
        QCOMPARE(parsed[0].location, QStringLiteral("Room A\\B"));
        QCOMPARE(parsed[0].description, QStringLiteral("Line 1\nLine 2"));
        QCOMPARE(parsed[0].recurrenceRule, QStringLiteral("RRULE:FREQ=WEEKLY"));
        QCOMPARE(parsed[0].useDefaultReminders, false);
        QCOMPARE(parsed[0].reminderMinutes, (QList<int>{30}));

        QCOMPARE(parsed[1].allDay, true);
        QCOMPARE(parsed[1].startDate, QDate(2026, 12, 25));
        QCOMPARE(parsed[1].endDate, QDate(2026, 12, 26));

        // Oversized input rejected.
        QByteArray huge(4 * 1024 * 1024 + 10, 'A');
        QVERIFY(CalendarApiUtil::parseIcsEvents(huge).isEmpty());
    }

    void alertSchedulingLogic()
    {
        CalendarPrefs prefs;
        prefs.timeZoneSupport = true;
        prefs.displayTimeZoneId = QStringLiteral("UTC");
        prefs.defaultEventAlertMinutes = 15;
        prefs.defaultAllDayAlertMinutes = 1440;
        prefs.defaultBirthdayAlertMinutes = 0;
        prefs.notifyInvitations = true;

        CalendarApiUtil::CalendarEvent ev;
        ev.id = QStringLiteral("e1");
        ev.calendarId = QStringLiteral("work");
        ev.title = QStringLiteral("Meeting");
        ev.allDay = false;
        ev.startDate = QDate(2026, 12, 30);
        ev.endDate = QDate(2026, 12, 30);
        ev.startDateTime = QDateTime(QDate(2026, 12, 30), QTime(10, 0), QTimeZone::UTC);
        ev.endDateTime = QDateTime(QDate(2026, 12, 30), QTime(11, 0), QTimeZone::UTC);
        ev.hasPendingInvitation = true;

        QCOMPARE(CalendarAlertsUtil::computeAlertTriggerTime(ev, 15, QTimeZone::UTC),
                 QDateTime(QDate(2026, 12, 30), QTime(9, 45), QTimeZone::UTC));

        CalendarApiUtil::CalendarEvent bday;
        bday.id = QStringLiteral("b1");
        bday.calendarId = QStringLiteral("addressbook#contacts@group.v.calendar.google.com");
        bday.title = QStringLiteral("Sam's Birthday");
        bday.allDay = true;
        bday.startDate = QDate(2026, 12, 31);
        bday.endDate = QDate(2026, 12, 31);
        bday.startDateTime = QDateTime(QDate(2026, 12, 31), QTime(0, 0), QTimeZone::UTC);
        bday.endDateTime = QDateTime(QDate(2027, 1, 1), QTime(0, 0), QTimeZone::UTC);

        QCOMPARE(CalendarAlertsUtil::effectiveReminderMinutes(bday, true, prefs), (QList<int>{0}));
        QCOMPARE(CalendarAlertsUtil::computeAlertTriggerTime(bday, 1440, QTimeZone::UTC),
                 QDateTime(QDate(2026, 12, 30), QTime(9, 0), QTimeZone::UTC));

        const QDateTime now(QDate(2026, 12, 30), QTime(9, 45), QTimeZone::UTC);
        const auto due = CalendarAlertsUtil::collectDueAlerts({ev, bday}, {bday.calendarId}, {}, prefs, now, {});
        QCOMPARE(due.size(), 2); // 15m event alert + pending invitation

        // Deduplication suppresses already-notified keys.
        QSet<QString> seen;
        for (const auto& a : due) seen.insert(a.key);
        QVERIFY(CalendarAlertsUtil::collectDueAlerts({ev, bday}, {bday.calendarId}, {}, prefs, now, seen).isEmpty());

        // Hidden calendars suppress alerts.
        QVERIFY(CalendarAlertsUtil::collectDueAlerts({ev}, {}, {QStringLiteral("work")}, prefs, now, {}).isEmpty());
    }

    void toggleCalendarEnabledPreservesSecretStorage()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        const QByteArray oldDisable = qgetenv("MAVERNIX_DISABLE_SECRET_SERVICE");
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        qputenv("MAVERNIX_DISABLE_SECRET_SERVICE", "1");

        GoogleTokenStore store;
        const QString oauthPath = store.oauthFilePath();
        const QJsonObject initial{
            {QStringLiteral("secret_storage"), QStringLiteral("secret-service")},
            {QStringLiteral("email"), QStringLiteral("lee@example.com")},
            {QStringLiteral("calendar_enabled"), true},
            {QStringLiteral("refresh_token"), QStringLiteral("tok")},
        };
        QVERIFY(writePrivateAtomicFile(oauthPath, QJsonDocument(initial).toJson(QJsonDocument::Indented)));
        store.reload();
        QVERIFY(store.calendarEnabled());

        QVERIFY(store.setCalendarEnabled(false));
        QVERIFY(!store.calendarEnabled());
        QFile f(oauthPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject after = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(after.value(QStringLiteral("calendar_enabled")).toBool(true), false);
        QCOMPARE(after.value(QStringLiteral("secret_storage")).toString(), QStringLiteral("secret-service"));
        const QFileInfo fi(oauthPath);
        QVERIFY((fi.permissions() & QFile::ReadGroup) == 0);
        QVERIFY((fi.permissions() & QFile::ReadOther) == 0);

        QVERIFY(store.setCalendarEnabled(true));
        QVERIFY(store.calendarEnabled());

        if (oldXdg.isEmpty()) qunsetenv("XDG_CONFIG_HOME");
        else qputenv("XDG_CONFIG_HOME", oldXdg);
        if (oldDisable.isEmpty()) qunsetenv("MAVERNIX_DISABLE_SECRET_SERVICE");
        else qputenv("MAVERNIX_DISABLE_SECRET_SERVICE", oldDisable);
    }

    void parseMicrosoftCalendarList()
    {
        const QByteArray raw =
            "{\"value\":["
            "{\"id\":\"ms-work\",\"name\":\"Work\",\"color\":\"lightGreen\",\"hexColor\":\"\",\"isDefaultCalendar\":false,\"canEdit\":true},"
            "{\"id\":\"ms-def\",\"name\":\"Calendar\",\"color\":\"auto\",\"hexColor\":\"#123456\",\"isDefaultCalendar\":true,\"canEdit\":true},"
            "{\"id\":\"ms-ro\",\"name\":\"Holidays\",\"color\":\"lightRed\",\"isDefaultCalendar\":false,\"canEdit\":false}"
            "]}";
        const auto list = CalendarApiUtil::parseMicrosoftCalendarListJson(raw);
        QCOMPARE(list.size(), 3);
        QCOMPARE(list[0].id, QStringLiteral("ms:ms-def"));
        QCOMPARE(list[0].provider, CalendarApiUtil::CalendarProvider::Microsoft);
        QCOMPARE(list[0].primary, true);
        QCOMPARE(list[0].writable, true);
        QCOMPARE(list[0].color, QStringLiteral("#123456"));
        QCOMPARE(list[1].id, QStringLiteral("ms:ms-ro"));
        QCOMPARE(list[1].writable, false);
        QCOMPARE(list[1].color, QStringLiteral("#ff453a"));
        QCOMPARE(list[2].id, QStringLiteral("ms:ms-work"));
        QCOMPARE(list[2].color, QStringLiteral("#30d158"));
    }

    void parseMicrosoftEvents()
    {
        CalendarApiUtil::CalendarInfo cal;
        cal.id = QStringLiteral("ms:cal1");
        cal.title = QStringLiteral("Calendar");
        cal.provider = CalendarApiUtil::CalendarProvider::Microsoft;
        cal.color = QStringLiteral("#0078d4");
        cal.writable = true;

        const QByteArray raw =
            "{\"value\":["
            "{\"id\":\"e1\",\"subject\":\"Offsite\",\"isAllDay\":true,\"isCancelled\":false,"
            "\"start\":{\"dateTime\":\"2026-12-28T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"end\":{\"dateTime\":\"2026-12-30T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"location\":{\"displayName\":\"Wellington\"},\"bodyPreview\":\"Team retreat\","
            "\"body\":{\"contentType\":\"text\",\"content\":\"Full text notes\"},"
            "\"isReminderOn\":true,\"reminderMinutesBeforeStart\":30,"
            "\"responseStatus\":{\"response\":\"notResponded\"},"
            "\"attendees\":[{\"emailAddress\":{\"name\":\"Alex\",\"address\":\"alex@contoso.com\"},"
            "\"status\":{\"response\":\"tentativelyAccepted\"}}]},"
            "{\"id\":\"e2\",\"subject\":\"Cancelled\",\"isCancelled\":true,"
            "\"start\":{\"dateTime\":\"2026-12-29T09:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"end\":{\"dateTime\":\"2026-12-29T10:00:00.0000000\",\"timeZone\":\"UTC\"}},"
            "{\"id\":\"e3\",\"subject\":\"Sync\",\"isAllDay\":false,"
            "\"start\":{\"dateTime\":\"2026-12-30T09:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"end\":{\"dateTime\":\"2026-12-30T10:00:00.0000000\",\"timeZone\":\"UTC\"},"
            "\"body\":{\"contentType\":\"html\",\"content\":\"<p>Hi</p>\"},\"bodyPreview\":\"Hi preview\"}"
            "]}";

        const auto events = CalendarApiUtil::parseMicrosoftEventsJson(raw, cal);
        QCOMPARE(events.size(), 2);

        QCOMPARE(events[0].startDate, QDate(2026, 12, 28));
        QCOMPARE(events[0].endDate, QDate(2026, 12, 29));
        QCOMPARE(events[0].allDay, true);
        QCOMPARE(events[0].description, QStringLiteral("Full text notes"));
        QCOMPARE(events[0].location, QStringLiteral("Wellington"));
        QCOMPARE(events[0].useDefaultReminders, false);
        QCOMPARE(events[0].reminderMinutes, QList<int>{30});
        QCOMPARE(events[0].hasPendingInvitation, true);
        QCOMPARE(events[0].attendees.size(), 1);
        QCOMPARE(events[0].attendees[0].responseStatus, QStringLiteral("tentative"));

        QCOMPARE(events[1].id, QStringLiteral("e3"));
        QCOMPARE(events[1].allDay, false);
        QCOMPARE(events[1].description, QStringLiteral("Hi preview"));
    }

    void buildMicrosoftEventPayload()
    {
        CalendarApiUtil::EventDraft allDay;
        allDay.title = QStringLiteral("Leave");
        allDay.location = QStringLiteral("Home");
        allDay.description = QStringLiteral("Annual leave");
        allDay.allDay = true;
        allDay.startDate = QDate(2026, 12, 25);
        allDay.endDate = QDate(2026, 12, 26);
        const QJsonObject ad = QJsonDocument::fromJson(CalendarApiUtil::buildMicrosoftEventPayload(allDay)).object();
        QCOMPARE(ad.value(QStringLiteral("subject")).toString(), QStringLiteral("Leave"));
        QCOMPARE(ad.value(QStringLiteral("isAllDay")).toBool(false), true);
        QCOMPARE(ad.value(QStringLiteral("start")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-25T00:00:00"));
        QCOMPARE(ad.value(QStringLiteral("end")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-27T00:00:00"));

        CalendarApiUtil::EventDraft timed;
        timed.title = QStringLiteral("Standup");
        timed.allDay = false;
        timed.startDate = QDate(2026, 12, 28); // Monday
        timed.endDate = QDate(2026, 12, 28);
        timed.startTime = QTime(9, 0);
        timed.endTime = QTime(9, 30);
        timed.timeZone = QTimeZone::UTC;
        timed.includeRemindersField = true;
        timed.useDefaultReminders = false;
        timed.reminderMinutes = {15};
        timed.recurrenceRule = QStringLiteral("RRULE:FREQ=WEEKLY;INTERVAL=1;COUNT=4");

        const QJsonObject td = QJsonDocument::fromJson(CalendarApiUtil::buildMicrosoftEventPayload(timed)).object();
        QCOMPARE(td.value(QStringLiteral("start")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-28T09:00:00"));
        QCOMPARE(td.value(QStringLiteral("end")).toObject().value(QStringLiteral("dateTime")).toString(),
                 QStringLiteral("2026-12-28T09:30:00"));
        QCOMPARE(td.value(QStringLiteral("isReminderOn")).toBool(false), true);
        QCOMPARE(td.value(QStringLiteral("reminderMinutesBeforeStart")).toInt(-1), 15);
        QCOMPARE(td.value(QStringLiteral("recurrence")).toObject().value(QStringLiteral("pattern")).toObject().value(QStringLiteral("type")).toString(),
                 QStringLiteral("weekly"));
        QCOMPARE(td.value(QStringLiteral("recurrence")).toObject().value(QStringLiteral("range")).toObject().value(QStringLiteral("numberOfOccurrences")).toInt(0),
                 4);
    }

    void localOnMyMacCrudAndPersistence()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString storePath = dir.filePath(QStringLiteral("calendar-local.json"));

        CalendarClient c1;
        c1.setLocalStorePath(storePath);
        QVERIFY(c1.isEnabled());
        QVERIFY(c1.calendars().size() >= 2);
        const QString calId = c1.createLocalCalendar(QStringLiteral("Personal"), QStringLiteral("#bf5af2"));
        QVERIFY(CalendarApiUtil::isLocalCalendarId(calId));

        CalendarApiUtil::EventDraft d;
        d.title = QStringLiteral("Dentist");
        d.location = QStringLiteral("Queen St");
        d.description = QStringLiteral("Annual checkup");
        d.allDay = false;
        d.startDate = QDate(2027, 2, 10);
        d.endDate = QDate(2027, 2, 10);
        d.startTime = QTime(10, 0);
        d.endTime = QTime(11, 0);
        d.timeZone = QTimeZone::UTC;
        bool createdOk = false;
        c1.createEvent(calId, d, false, [&createdOk](bool ok) { createdOk = ok; });
        QVERIFY(createdOk);
        QCOMPARE(c1.events().size(), 1);
        const QString evId = c1.events().first().id;

        // Reload in fresh client instance
        CalendarClient c2;
        c2.setLocalStorePath(storePath);
        QCOMPARE(c2.events().size(), 1);
        QCOMPARE(c2.events().first().title, QStringLiteral("Dentist"));

        d.title = QStringLiteral("Dentist (Rescheduled)");
        c2.updateEvent(calId, evId, d);
        QCOMPARE(c2.events().first().title, QStringLiteral("Dentist (Rescheduled)"));

        c2.deleteEvent(calId, evId);
        QVERIFY(c2.events().isEmpty());
        QVERIFY(c2.deleteLocalCalendar(calId));
    }
};

QTEST_MAIN(TestCalendarApi)
#include "test-calendar-api.moc"
