#include "reminders-alerts.hpp"

#include <QDBusInterface>
#include <QDBusPendingCall>
#include <QStringList>
#include <QTime>
#include <QVariantMap>

namespace
{

constexpr int kMaxNotifiedKeys = 2000;

QString formatAlertBody(const RemindersApiUtil::Task& task, const TaskMeta& meta, int offsetMinutes)
{
    QString whenText;
    if (offsetMinutes == 0)
    {
        whenText = QStringLiteral("Due now");
    }
    else if (offsetMinutes < 60)
    {
        whenText = QStringLiteral("In %1 min").arg(offsetMinutes);
    }
    else if (offsetMinutes % 1440 == 0)
    {
        const int days = offsetMinutes / 1440;
        whenText = (days == 1) ? QStringLiteral("Tomorrow") : QStringLiteral("In %1 days").arg(days);
    }
    else if (offsetMinutes % 60 == 0)
    {
        const int hours = offsetMinutes / 60;
        whenText = (hours == 1) ? QStringLiteral("In 1 hour") : QStringLiteral("In %1 hours").arg(hours);
    }
    else
    {
        whenText = QStringLiteral("In %1 min").arg(offsetMinutes);
    }

    if (!meta.dueTime.trimmed().isEmpty())
    {
        whenText += QStringLiteral(" (%1)").arg(meta.dueTime.trimmed());
    }
    if (!task.listTitle.isEmpty())
    {
        whenText += QStringLiteral(" \u00B7 %1").arg(task.listTitle);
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
    iface.asyncCall(QStringLiteral("Notify"), QStringLiteral("Reminders"), static_cast<uint>(0),
                    QStringLiteral("task-due"), title, body.toHtmlEscaped(), QStringList(), QVariantMap(), 8000);
}

} // namespace

namespace RemindersAlertsUtil
{

QDateTime computeDueDateTime(const RemindersApiUtil::Task& task, const TaskMeta& meta, int defaultTodayAlertHour)
{
    if (task.completed || task.dueDate.size() < 10)
    {
        return {};
    }
    const QDate dueDate = QDate::fromString(task.dueDate.left(10), QStringLiteral("yyyy-MM-dd"));
    if (!dueDate.isValid())
    {
        return {};
    }
    QTime time = QTime::fromString(meta.dueTime.trimmed(), QStringLiteral("HH:mm"));
    if (!time.isValid())
    {
        time = QTime(qBound(0, defaultTodayAlertHour, 23), 0);
    }
    return QDateTime(dueDate, time);
}

QList<PendingAlert> collectDueAlerts(const QList<RemindersApiUtil::Task>& tasks,
                                     const RemindersStoreData& store,
                                     const QDateTime& now,
                                     const QSet<QString>& alreadyNotified)
{
    QList<PendingAlert> out;
    if (!now.isValid())
    {
        return out;
    }
    const QDateTime windowStart = now.addSecs(-120);
    const QDateTime windowEnd = now.addSecs(60);

    for (const auto& task : tasks)
    {
        if (task.completed)
        {
            continue;
        }
        const TaskMeta meta = store.tasks.value(RemindersStoreUtil::taskKey(task.listId, task.id));
        const QDateTime dueDt = computeDueDateTime(task, meta, store.defaultTodayAlertHour);
        if (!dueDt.isValid())
        {
            continue;
        }

        QList<int> offsets = {0};
        if (meta.earlyReminderMinutes > 0)
        {
            offsets.append(meta.earlyReminderMinutes);
        }

        for (int offset : offsets)
        {
            const QDateTime trigger = dueDt.addSecs(-qint64(offset) * 60);
            if (trigger < windowStart || trigger > windowEnd)
            {
                continue;
            }
            const QString key = QStringLiteral("rem|%1|%2|%3|%4")
                                    .arg(task.listId, task.id)
                                    .arg(dueDt.toSecsSinceEpoch())
                                    .arg(offset);
            if (alreadyNotified.contains(key))
            {
                continue;
            }
            out.append({key, task.title, formatAlertBody(task, meta, offset)});
        }
    }
    return out;
}

} // namespace RemindersAlertsUtil

int RemindersAlertDispatcher::checkAndNotify(const QList<RemindersApiUtil::Task>& tasks,
                                             const RemindersStoreData& store,
                                             const QDateTime& now)
{
    const auto due = RemindersAlertsUtil::collectDueAlerts(tasks, store, now, m_notifiedKeys);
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
