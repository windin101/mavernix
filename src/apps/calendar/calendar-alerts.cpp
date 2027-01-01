#include "calendar-alerts.hpp"

#include <QDBusInterface>
#include <QDBusPendingCall>
#include <QStringList>
#include <QVariantMap>

namespace
{

constexpr int kMaxNotifiedKeys = 2000;

QString formatAlertBody(const CalendarApiUtil::CalendarEvent& ev, int offsetMinutes, const QTimeZone& tz)
{
    const QString timeStr = CalendarPrefsUtil::formatEventTimeForZone(ev, tz);
    QString whenText;
    if (ev.allDay)
    {
        const int days = (offsetMinutes == 540 ? 0 : offsetMinutes) / 1440;
        if (days == 0)
        {
            whenText = QStringLiteral("Today (%1)").arg(ev.startDate.toString(QStringLiteral("MMM d")));
        }
        else if (days == 1)
        {
            whenText = QStringLiteral("Tomorrow (%1)").arg(ev.startDate.toString(QStringLiteral("MMM d")));
        }
        else
        {
            whenText = QStringLiteral("In %1 days (%2)").arg(days).arg(ev.startDate.toString(QStringLiteral("MMM d")));
        }
    }
    else if (offsetMinutes == 0)
    {
        whenText = QStringLiteral("Starting now (%1)").arg(timeStr);
    }
    else if (offsetMinutes < 60)
    {
        whenText = QStringLiteral("In %1 min (%2)").arg(offsetMinutes).arg(timeStr);
    }
    else if (offsetMinutes % 1440 == 0)
    {
        const int days = offsetMinutes / 1440;
        whenText = days == 1 ? QStringLiteral("Tomorrow at %1").arg(timeStr)
                             : QStringLiteral("In %1 days (%2)").arg(days).arg(timeStr);
    }
    else if (offsetMinutes % 60 == 0)
    {
        const int hours = offsetMinutes / 60;
        whenText = hours == 1 ? QStringLiteral("In 1 hour (%1)").arg(timeStr)
                              : QStringLiteral("In %1 hours (%2)").arg(hours).arg(timeStr);
    }
    else
    {
        whenText = QStringLiteral("In %1 min (%2)").arg(offsetMinutes).arg(timeStr);
    }

    if (!ev.location.isEmpty())
    {
        whenText += QStringLiteral(" \u00B7 %1").arg(ev.location);
    }
    return whenText;
}

void sendDesktopNotification(const QString& title, const QString& body)
{
    QDBusInterface iface(QStringLiteral("org.freedesktop.Notifications"),
                         QStringLiteral("/org/freedesktop/Notifications"),
                         QStringLiteral("org.freedesktop.Notifications"));
    if (!iface.isValid())
    {
        return;
    }
    iface.asyncCall(QStringLiteral("Notify"), QStringLiteral("Calendar"), static_cast<uint>(0),
                    QStringLiteral("office-calendar"), title, body.toHtmlEscaped(), QStringList(), QVariantMap(), 8000);
}

} // namespace

namespace CalendarAlertsUtil
{

QDateTime computeAlertTriggerTime(const CalendarApiUtil::CalendarEvent& ev, int offsetMinutes, const QTimeZone& tz)
{
    if (offsetMinutes < 0)
    {
        return {};
    }
    const QTimeZone effTz = tz.isValid() ? tz : QTimeZone::systemTimeZone();
    if (!ev.allDay)
    {
        if (!ev.startDateTime.isValid())
        {
            return {};
        }
        return ev.startDateTime.addSecs(-qint64(offsetMinutes) * 60);
    }
    if (!ev.startDate.isValid())
    {
        return {};
    }
    const int normalized = (offsetMinutes == 540) ? 0 : offsetMinutes;
    const int daysBefore = normalized / 1440;
    return QDateTime(ev.startDate.addDays(-daysBefore), QTime(9, 0), effTz);
}

QList<int> effectiveReminderMinutes(const CalendarApiUtil::CalendarEvent& ev, bool isBirthdayCal,
                                    const CalendarPrefs& prefs)
{
    if (!ev.useDefaultReminders)
    {
        return ev.reminderMinutes;
    }
    const int def = isBirthdayCal ? prefs.defaultBirthdayAlertMinutes
                                  : (ev.allDay ? prefs.defaultAllDayAlertMinutes : prefs.defaultEventAlertMinutes);
    return def >= 0 ? QList<int>{def} : QList<int>{};
}

QList<PendingAlert> collectDueAlerts(const QList<CalendarApiUtil::CalendarEvent>& events,
                                     const QSet<QString>& birthdayCalendarIds,
                                     const QSet<QString>& hiddenCalendarIds,
                                     const CalendarPrefs& prefs,
                                     const QDateTime& now,
                                     const QSet<QString>& alreadyNotified)
{
    QList<PendingAlert> out;
    if (!now.isValid())
    {
        return out;
    }
    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(prefs);
    const QDateTime windowStart = now.addSecs(-120);
    const QDateTime windowEnd = now.addSecs(60);

    for (const auto& ev : events)
    {
        if (hiddenCalendarIds.contains(ev.calendarId))
        {
            continue;
        }
        if (ev.endDateTime.isValid() && ev.endDateTime <= now)
        {
            continue;
        }

        const bool isBday = birthdayCalendarIds.contains(ev.calendarId);
        const QList<int> offsets = effectiveReminderMinutes(ev, isBday, prefs);
        for (int offset : offsets)
        {
            const QDateTime trigger = computeAlertTriggerTime(ev, offset, tz);
            if (!trigger.isValid() || trigger < windowStart || trigger > windowEnd)
            {
                continue;
            }
            const QString key = QStringLiteral("alert|%1|%2|%3|%4")
                                    .arg(ev.calendarId, ev.id)
                                    .arg(ev.startDateTime.toSecsSinceEpoch())
                                    .arg(offset);
            if (alreadyNotified.contains(key))
            {
                continue;
            }
            out.append({key, ev.title, formatAlertBody(ev, offset, tz), false});
        }

        if (prefs.notifyInvitations && ev.hasPendingInvitation)
        {
            const QString key = QStringLiteral("invite|%1|%2").arg(ev.calendarId, ev.id);
            if (!alreadyNotified.contains(key))
            {
                const QString body =
                    QStringLiteral("%1 \u00B7 %2")
                        .arg(ev.startDate.toString(QStringLiteral("ddd, MMM d")),
                             CalendarPrefsUtil::formatEventTimeForZone(ev, tz));
                out.append({key, QStringLiteral("Invitation: %1").arg(ev.title), body, true});
            }
        }
    }
    return out;
}

} // namespace CalendarAlertsUtil

int CalendarAlertDispatcher::checkAndNotify(const QList<CalendarApiUtil::CalendarEvent>& events,
                                            const QList<CalendarApiUtil::CalendarInfo>& calendars,
                                            const QSet<QString>& hiddenCalendarIds,
                                            const CalendarPrefs& prefs,
                                            const QDateTime& now)
{
    QSet<QString> birthdayIds;
    for (const auto& cal : calendars)
    {
        if (CalendarPrefsUtil::isBirthdayCalendar(cal))
        {
            birthdayIds.insert(cal.id);
        }
    }

    const auto due = CalendarAlertsUtil::collectDueAlerts(events, birthdayIds, hiddenCalendarIds, prefs, now,
                                                          m_notifiedKeys);
    for (const auto& alert : due)
    {
        if (m_notifiedKeys.size() > kMaxNotifiedKeys)
        {
            m_notifiedKeys.clear();
        }
        m_notifiedKeys.insert(alert.key);
        sendDesktopNotification(alert.title, alert.body);
    }
    return due.size();
}
