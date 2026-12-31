#include "calendar-prefs.hpp"
#include "google-token.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace
{

int clampRefreshInterval(int minutes)
{
    static constexpr int kAllowed[] = {0, 1, 5, 15, 30, 60};
    for (int v : kAllowed)
    {
        if (minutes == v)
        {
            return v;
        }
    }
    return 15;
}

void clampPrefs(CalendarPrefs& p)
{
    p.daysPerWeek = (p.daysPerWeek == 5) ? 5 : 7;
    p.startWeekOn = qBound(1, p.startWeekOn, 7);

    const int scrollVal = static_cast<int>(p.weekScrollMode);
    if (scrollVal < 0 || scrollVal > 2)
    {
        p.weekScrollMode = WeekScrollMode::Week;
    }

    p.dayStartHour = qBound(0, p.dayStartHour, 22);
    p.dayEndHour = qBound(1, p.dayEndHour, 24);
    if (p.dayEndHour <= p.dayStartHour)
    {
        p.dayEndHour = qMin(24, p.dayStartHour + 1);
    }
    p.hoursShown = qBound(6, p.hoursShown, 24);

    p.googleDescription = p.googleDescription.trimmed();
    if (p.googleDescription.isEmpty())
    {
        p.googleDescription = QStringLiteral("Google");
    }
    p.refreshIntervalMinutes = clampRefreshInterval(p.refreshIntervalMinutes);

    p.defaultEventAlertMinutes = qBound(-1, p.defaultEventAlertMinutes, 40320);
    if (p.defaultAllDayAlertMinutes == 540)
    {
        p.defaultAllDayAlertMinutes = 0;
    }
    if (p.defaultBirthdayAlertMinutes == 540)
    {
        p.defaultBirthdayAlertMinutes = 0;
    }
    p.defaultAllDayAlertMinutes = qBound(-1, p.defaultAllDayAlertMinutes, 40320);
    p.defaultBirthdayAlertMinutes = qBound(-1, p.defaultBirthdayAlertMinutes, 40320);

    const int modeVal = static_cast<int>(p.lastViewMode);
    if (modeVal < 0 || modeVal > 3)
    {
        p.lastViewMode = CalendarViewMode::Month;
    }

    p.windowWidth = qBound(820, p.windowWidth, 4096);
    p.windowHeight = qBound(540, p.windowHeight, 2560);
    p.sidebarWidth = qBound(200, p.sidebarWidth, 380);
    p.hiddenCalendars.removeDuplicates();
}

} // namespace

namespace CalendarPrefsUtil
{

QString defaultConfigPath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg).filePath(QStringLiteral("mavernix/calendar.json"));
}

CalendarPrefs loadCalendarPrefs(const QString& path)
{
    CalendarPrefs p;
    const QString target = path.isEmpty() ? defaultConfigPath() : path;
    QFile file(target);
    if (!file.open(QIODevice::ReadOnly))
    {
        return p;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return p;
    }
    const QJsonObject o = doc.object();

    if (o.contains(QStringLiteral("daysPerWeek")))
        p.daysPerWeek = o.value(QStringLiteral("daysPerWeek")).toInt(p.daysPerWeek);
    if (o.contains(QStringLiteral("startWeekOn")))
        p.startWeekOn = o.value(QStringLiteral("startWeekOn")).toInt(p.startWeekOn);
    if (o.contains(QStringLiteral("weekScrollMode")))
        p.weekScrollMode = static_cast<WeekScrollMode>(o.value(QStringLiteral("weekScrollMode")).toInt(0));
    if (o.contains(QStringLiteral("dayStartHour")))
        p.dayStartHour = o.value(QStringLiteral("dayStartHour")).toInt(p.dayStartHour);
    if (o.contains(QStringLiteral("dayEndHour")))
        p.dayEndHour = o.value(QStringLiteral("dayEndHour")).toInt(p.dayEndHour);
    if (o.contains(QStringLiteral("hoursShown")))
        p.hoursShown = o.value(QStringLiteral("hoursShown")).toInt(p.hoursShown);
    if (o.contains(QStringLiteral("defaultCalendarId")))
        p.defaultCalendarId = o.value(QStringLiteral("defaultCalendarId")).toString();
    if (o.contains(QStringLiteral("showBirthdays")))
        p.showBirthdays = o.value(QStringLiteral("showBirthdays")).toBool(p.showBirthdays);
    if (o.contains(QStringLiteral("showHolidays")))
        p.showHolidays = o.value(QStringLiteral("showHolidays")).toBool(p.showHolidays);

    if (o.contains(QStringLiteral("googleDescription")))
        p.googleDescription = o.value(QStringLiteral("googleDescription")).toString(p.googleDescription);
    if (o.contains(QStringLiteral("refreshIntervalMinutes")))
        p.refreshIntervalMinutes = o.value(QStringLiteral("refreshIntervalMinutes")).toInt(p.refreshIntervalMinutes);

    if (o.contains(QStringLiteral("defaultEventAlertMinutes")))
        p.defaultEventAlertMinutes =
            o.value(QStringLiteral("defaultEventAlertMinutes")).toInt(p.defaultEventAlertMinutes);
    if (o.contains(QStringLiteral("defaultAllDayAlertMinutes")))
        p.defaultAllDayAlertMinutes =
            o.value(QStringLiteral("defaultAllDayAlertMinutes")).toInt(p.defaultAllDayAlertMinutes);
    if (o.contains(QStringLiteral("defaultBirthdayAlertMinutes")))
        p.defaultBirthdayAlertMinutes =
            o.value(QStringLiteral("defaultBirthdayAlertMinutes")).toInt(p.defaultBirthdayAlertMinutes);
    if (o.contains(QStringLiteral("alertsLocalOnly")))
        p.alertsLocalOnly = o.value(QStringLiteral("alertsLocalOnly")).toBool(p.alertsLocalOnly);
    if (o.contains(QStringLiteral("notifySharedMessages")))
        p.notifySharedMessages = o.value(QStringLiteral("notifySharedMessages")).toBool(p.notifySharedMessages);
    if (o.contains(QStringLiteral("notifyInvitations")))
        p.notifyInvitations = o.value(QStringLiteral("notifyInvitations")).toBool(p.notifyInvitations);

    if (o.contains(QStringLiteral("timeZoneSupport")))
        p.timeZoneSupport = o.value(QStringLiteral("timeZoneSupport")).toBool(p.timeZoneSupport);
    if (o.contains(QStringLiteral("displayTimeZoneId")))
        p.displayTimeZoneId = o.value(QStringLiteral("displayTimeZoneId")).toString();
    if (o.contains(QStringLiteral("showEventsInYearView")))
        p.showEventsInYearView = o.value(QStringLiteral("showEventsInYearView")).toBool(p.showEventsInYearView);
    if (o.contains(QStringLiteral("showWeekNumbers")))
        p.showWeekNumbers = o.value(QStringLiteral("showWeekNumbers")).toBool(p.showWeekNumbers);
    if (o.contains(QStringLiteral("openEventsInSeparateWindows")))
        p.openEventsInSeparateWindows =
            o.value(QStringLiteral("openEventsInSeparateWindows")).toBool(p.openEventsInSeparateWindows);
    if (o.contains(QStringLiteral("askBeforeSendingChanges")))
        p.askBeforeSendingChanges =
            o.value(QStringLiteral("askBeforeSendingChanges")).toBool(p.askBeforeSendingChanges);

    if (o.contains(QStringLiteral("lastViewMode")))
        p.lastViewMode = static_cast<CalendarViewMode>(o.value(QStringLiteral("lastViewMode")).toInt(2));
    if (o.contains(QStringLiteral("windowWidth")))
        p.windowWidth = o.value(QStringLiteral("windowWidth")).toInt(p.windowWidth);
    if (o.contains(QStringLiteral("windowHeight")))
        p.windowHeight = o.value(QStringLiteral("windowHeight")).toInt(p.windowHeight);
    if (o.contains(QStringLiteral("sidebarWidth")))
        p.sidebarWidth = o.value(QStringLiteral("sidebarWidth")).toInt(p.sidebarWidth);
    if (o.contains(QStringLiteral("showSidebar")))
        p.showSidebar = o.value(QStringLiteral("showSidebar")).toBool(p.showSidebar);
    if (o.contains(QStringLiteral("hiddenCalendars")))
    {
        for (const QJsonValue& v : o.value(QStringLiteral("hiddenCalendars")).toArray())
        {
            const QString id = v.toString().trimmed();
            if (!id.isEmpty())
            {
                p.hiddenCalendars.append(id);
            }
        }
    }
    if (o.contains(QStringLiteral("selectedCalendarId")))
        p.selectedCalendarId = o.value(QStringLiteral("selectedCalendarId")).toString();

    clampPrefs(p);
    return p;
}

bool saveCalendarPrefs(const CalendarPrefs& prefs, const QString& path)
{
    CalendarPrefs p = prefs;
    clampPrefs(p);

    QJsonObject o;
    o.insert(QStringLiteral("daysPerWeek"), p.daysPerWeek);
    o.insert(QStringLiteral("startWeekOn"), p.startWeekOn);
    o.insert(QStringLiteral("weekScrollMode"), static_cast<int>(p.weekScrollMode));
    o.insert(QStringLiteral("dayStartHour"), p.dayStartHour);
    o.insert(QStringLiteral("dayEndHour"), p.dayEndHour);
    o.insert(QStringLiteral("hoursShown"), p.hoursShown);
    o.insert(QStringLiteral("defaultCalendarId"), p.defaultCalendarId);
    o.insert(QStringLiteral("showBirthdays"), p.showBirthdays);
    o.insert(QStringLiteral("showHolidays"), p.showHolidays);

    o.insert(QStringLiteral("googleDescription"), p.googleDescription);
    o.insert(QStringLiteral("refreshIntervalMinutes"), p.refreshIntervalMinutes);

    o.insert(QStringLiteral("defaultEventAlertMinutes"), p.defaultEventAlertMinutes);
    o.insert(QStringLiteral("defaultAllDayAlertMinutes"), p.defaultAllDayAlertMinutes);
    o.insert(QStringLiteral("defaultBirthdayAlertMinutes"), p.defaultBirthdayAlertMinutes);
    o.insert(QStringLiteral("alertsLocalOnly"), p.alertsLocalOnly);
    o.insert(QStringLiteral("notifySharedMessages"), p.notifySharedMessages);
    o.insert(QStringLiteral("notifyInvitations"), p.notifyInvitations);

    o.insert(QStringLiteral("timeZoneSupport"), p.timeZoneSupport);
    o.insert(QStringLiteral("displayTimeZoneId"), p.displayTimeZoneId);
    o.insert(QStringLiteral("showEventsInYearView"), p.showEventsInYearView);
    o.insert(QStringLiteral("showWeekNumbers"), p.showWeekNumbers);
    o.insert(QStringLiteral("openEventsInSeparateWindows"), p.openEventsInSeparateWindows);
    o.insert(QStringLiteral("askBeforeSendingChanges"), p.askBeforeSendingChanges);

    o.insert(QStringLiteral("lastViewMode"), static_cast<int>(p.lastViewMode));
    o.insert(QStringLiteral("windowWidth"), p.windowWidth);
    o.insert(QStringLiteral("windowHeight"), p.windowHeight);
    o.insert(QStringLiteral("sidebarWidth"), p.sidebarWidth);
    o.insert(QStringLiteral("showSidebar"), p.showSidebar);
    o.insert(QStringLiteral("hiddenCalendars"), QJsonArray::fromStringList(p.hiddenCalendars));
    o.insert(QStringLiteral("selectedCalendarId"), p.selectedCalendarId);

    const QString target = path.isEmpty() ? defaultConfigPath() : path;
    return writePrivateAtomicFile(target, QJsonDocument(o).toJson(QJsonDocument::Indented));
}

QDate startOfWeekFor(const QDate& date, int startWeekOn)
{
    if (!date.isValid())
    {
        return date;
    }
    const int start = qBound(1, startWeekOn, 7);
    const int diff = (date.dayOfWeek() - start + 7) % 7;
    return date.addDays(-diff);
}

QVector<QDate> visibleWeekDates(const QDate& anchorDate, int startWeekOn, int daysPerWeek)
{
    QVector<QDate> out;
    if (!anchorDate.isValid())
    {
        return out;
    }
    if (daysPerWeek == 5)
    {
        const QDate mon = startOfWeekFor(anchorDate, 1);
        out.reserve(5);
        for (int i = 0; i < 5; ++i)
        {
            out.append(mon.addDays(i));
        }
        return out;
    }
    const QDate first = startOfWeekFor(anchorDate, startWeekOn);
    out.reserve(7);
    for (int i = 0; i < 7; ++i)
    {
        out.append(first.addDays(i));
    }
    return out;
}

QDate navigateWeekAnchor(const QDate& anchorDate, int delta, WeekScrollMode mode, const QDate& today)
{
    if (!anchorDate.isValid() || delta == 0)
    {
        return anchorDate;
    }
    if (mode == WeekScrollMode::Day)
    {
        return anchorDate.addDays(delta);
    }
    const QDate next = anchorDate.addDays(delta * 7);
    if (mode == WeekScrollMode::WeekStopToday && today.isValid())
    {
        if (delta > 0 && today > anchorDate && today < next)
        {
            return today;
        }
        if (delta < 0 && today < anchorDate && today > next)
        {
            return today;
        }
    }
    return next;
}

bool isBirthdayCalendar(const CalendarApiUtil::CalendarInfo& cal)
{
    const QString lower = cal.id.toLower();
    return lower.contains(QLatin1String("#contacts@group.v.calendar.google.com")) ||
           lower.contains(QLatin1String("addressbook#contacts"));
}

bool isHolidayCalendar(const CalendarApiUtil::CalendarInfo& cal)
{
    return cal.id.toLower().contains(QLatin1String("#holiday@group.v.calendar.google.com"));
}

int isoWeekNumber(const QDate& date)
{
    return date.isValid() ? date.weekNumber() : 0;
}

QTimeZone effectiveTimeZone(const CalendarPrefs& prefs)
{
    if (prefs.timeZoneSupport && !prefs.displayTimeZoneId.trimmed().isEmpty())
    {
        const QTimeZone tz(prefs.displayTimeZoneId.trimmed().toUtf8());
        if (tz.isValid())
        {
            return tz;
        }
    }
    return QTimeZone::systemTimeZone();
}

QString formatEventTimeForZone(const CalendarApiUtil::CalendarEvent& ev, const QTimeZone& tz)
{
    if (ev.allDay)
    {
        return QStringLiteral("All day");
    }
    if (!ev.startDateTime.isValid())
    {
        return ev.timeLabel;
    }
    const QTimeZone eff = tz.isValid() ? tz : QTimeZone::systemTimeZone();
    return ev.startDateTime.toTimeZone(eff).toString(QStringLiteral("h:mm AP"));
}

} // namespace CalendarPrefsUtil
