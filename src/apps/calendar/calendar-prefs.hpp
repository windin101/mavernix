// Persistent preferences and date/week/time-zone helpers for mavernix-calendar.

#pragma once

#include <QDate>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QVector>

#include "calendar-api.hpp"

enum class CalendarViewMode
{
    Day = 0,
    Week = 1,
    Month = 2,
    Year = 3
};

enum class WeekScrollMode
{
    Week = 0,
    Day = 1,
    WeekStopToday = 2
};

struct CalendarPrefs
{
    // General
    int daysPerWeek = 7;                        // 5 or 7
    int startWeekOn = 1;                        // Qt dayOfWeek: 1=Mon .. 7=Sun
    WeekScrollMode weekScrollMode = WeekScrollMode::Week;
    int dayStartHour = 8;                       // 0..22
    int dayEndHour = 18;                        // 1..24 (> dayStartHour)
    int hoursShown = 12;                        // 6..24
    QString defaultCalendarId;                  // empty = selected calendar
    bool showBirthdays = true;
    bool showHolidays = true;

    // Accounts
    QString googleDescription = QStringLiteral("Google");
    int refreshIntervalMinutes = 15;            // 0, 1, 5, 15, 30, 60

    // Alerts
    int defaultEventAlertMinutes = 15;
    int defaultAllDayAlertMinutes = 1440;
    int defaultBirthdayAlertMinutes = 1440;
    bool alertsLocalOnly = false;
    bool notifySharedMessages = true;
    bool notifyInvitations = true;

    // Advanced
    bool timeZoneSupport = false;
    QString displayTimeZoneId;
    bool showEventsInYearView = true;
    bool showWeekNumbers = false;
    bool openEventsInSeparateWindows = false;
    bool askBeforeSendingChanges = true;

    // UI State
    CalendarViewMode lastViewMode = CalendarViewMode::Month;
    int windowWidth = 1120;
    int windowHeight = 720;
    int sidebarWidth = 240;
    bool showSidebar = true;
    QStringList hiddenCalendars;
    QString selectedCalendarId;
};

namespace CalendarPrefsUtil
{

QString defaultConfigPath();
CalendarPrefs loadCalendarPrefs(const QString& path = QString());
bool saveCalendarPrefs(const CalendarPrefs& prefs, const QString& path = QString());

QDate startOfWeekFor(const QDate& date, int startWeekOn);
QVector<QDate> visibleWeekDates(const QDate& anchorDate, int startWeekOn, int daysPerWeek);
QDate navigateWeekAnchor(const QDate& anchorDate, int delta, WeekScrollMode mode,
                         const QDate& today = QDate::currentDate());

bool isBirthdayCalendar(const CalendarApiUtil::CalendarInfo& cal);
bool isHolidayCalendar(const CalendarApiUtil::CalendarInfo& cal);
int isoWeekNumber(const QDate& date);

QTimeZone effectiveTimeZone(const CalendarPrefs& prefs);
QString formatEventTimeForZone(const CalendarApiUtil::CalendarEvent& ev, const QTimeZone& tz);

} // namespace CalendarPrefsUtil
