// Alert scheduling and Notification Center D-Bus dispatch for mavernix-calendar.

#pragma once

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QTimeZone>

#include "calendar-api.hpp"
#include "calendar-prefs.hpp"

namespace CalendarAlertsUtil
{

struct PendingAlert
{
    QString key;
    QString title;
    QString body;
    bool isInvitation = false;
};

QDateTime computeAlertTriggerTime(const CalendarApiUtil::CalendarEvent& ev, int offsetMinutes, const QTimeZone& tz);
QList<int> effectiveReminderMinutes(const CalendarApiUtil::CalendarEvent& ev, bool isBirthdayCal,
                                    const CalendarPrefs& prefs);
QList<PendingAlert> collectDueAlerts(const QList<CalendarApiUtil::CalendarEvent>& events,
                                     const QSet<QString>& birthdayCalendarIds,
                                     const QSet<QString>& hiddenCalendarIds,
                                     const CalendarPrefs& prefs,
                                     const QDateTime& now,
                                     const QSet<QString>& alreadyNotified);

} // namespace CalendarAlertsUtil

class CalendarAlertDispatcher
{
  public:
    int checkAndNotify(const QList<CalendarApiUtil::CalendarEvent>& events,
                       const QList<CalendarApiUtil::CalendarInfo>& calendars,
                       const QSet<QString>& hiddenCalendarIds,
                       const CalendarPrefs& prefs,
                       const QDateTime& now = QDateTime::currentDateTime());

  private:
    QSet<QString> m_notifiedKeys;
};
