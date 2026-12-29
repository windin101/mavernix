// Google Tasks API client and pure JSON/payload helpers for mavernix-reminders.

#pragma once

#include <QByteArray>
#include <QDate>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

#include "google-token.hpp"

namespace RemindersApiUtil
{

struct TaskList
{
    QString id;
    QString title;
};

struct Task
{
    QString id;
    QString listId;
    QString listTitle;
    QString title;
    QString notes;
    QString dueDate;
    QString dueLabel;
    bool overdue = false;
    bool completed = false;
    QString webViewLink;
};

QList<TaskList> parseTaskListsJson(const QByteArray& raw);
QList<Task> parseTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                           const QDate& today, bool includeCompleted = true);
QByteArray buildTaskPayload(const QString& title, const QString& notes, const QString& dueDateIso,
                            const QString& status = QString());
int countDueTodayOrOverdue(const QList<Task>& tasks);

} // namespace RemindersApiUtil

class RemindersClient : public QObject
{
    Q_OBJECT

  public:
    explicit RemindersClient(QObject* parent = nullptr);

    bool isEnabled() const { return m_tokenStore.tasksEnabled(); }
    bool isConnected() const { return m_tokenStore.hasToken(); }
    const QList<RemindersApiUtil::TaskList>& lists() const { return m_lists; }
    const QList<RemindersApiUtil::Task>& tasks() const { return m_tasks; }

    void refreshAll();
    void createTask(const QString& listId, const QString& title, const QString& notes, const QString& dueDateIso);
    void updateTask(const QString& listId, const QString& taskId, const QString& title, const QString& notes,
                    const QString& dueDateIso);
    void setTaskCompleted(const QString& listId, const QString& taskId, bool completed);
    void deleteTask(const QString& listId, const QString& taskId);
    void createList(const QString& title);
    void publishDockBadge() const;

  signals:
    void dataChanged();
    void statusChanged(const QString& message);
    void errorOccurred(const QString& message);
    void loadingChanged(bool loading);
    void listCreated(const QString& listId);

  private:
    void fetchTasksForList(int batchId, const RemindersApiUtil::TaskList& list, const QString& accessToken);
    void finalizeBatch();

    GoogleTokenStore m_tokenStore;
    QNetworkAccessManager m_network;
    QList<RemindersApiUtil::TaskList> m_lists;
    QList<RemindersApiUtil::Task> m_tasks;

    int m_batchId = 0;
    int m_pendingLists = 0;
    int m_succeededLists = 0;
    QList<RemindersApiUtil::Task> m_batchTasks;
};
