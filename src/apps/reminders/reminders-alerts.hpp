// Alert scheduling and Notification Center D-Bus dispatch for mavernix-reminders.

#pragma once

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>

#include "reminders-api.hpp"
#include "reminders-store.hpp"

namespace RemindersAlertsUtil
{

struct PendingAlert
{
    QString key;
    QString title;
    QString body;
};

QDateTime computeDueDateTime(const RemindersApiUtil::Task& task, const TaskMeta& meta, int defaultTodayAlertHour);
QList<PendingAlert> collectDueAlerts(const QList<RemindersApiUtil::Task>& tasks,
                                     const RemindersStoreData& store,
                                     const QDateTime& now,
                                     const QSet<QString>& alreadyNotified);

} // namespace RemindersAlertsUtil

class RemindersAlertDispatcher
{
  public:
    int checkAndNotify(const QList<RemindersApiUtil::Task>& tasks,
                       const RemindersStoreData& store,
                       const QDateTime& now = QDateTime::currentDateTime());

  private:
    QSet<QString> m_notifiedKeys;
};
