// Multi-provider Reminders API client (Google Tasks + Microsoft To Do)
// and pure JSON/payload helpers for mavernix-reminders.

#pragma once

#include <QByteArray>
#include <QDate>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

#include "google-token.hpp"
#include "microsoft-token.hpp"

namespace RemindersApiUtil
{

enum class TaskProvider
{
    Local,
    Google,
    Microsoft,
};

inline constexpr const char* kLocalListPrefix = "local:";
inline constexpr const char* kMicrosoftListPrefix = "ms:";
inline constexpr const char* kMicrosoftChecklistPrefix = "mschk:";

bool isLocalListId(const QString& listId);
QString makeLocalListId(const QString& rawId);
QString stripLocalListPrefix(const QString& listId);
bool isMicrosoftListId(const QString& listId);
QString makeMicrosoftListId(const QString& rawId);
QString stripMicrosoftListPrefix(const QString& listId);
bool isMicrosoftChecklistId(const QString& taskId);
QString makeMicrosoftChecklistId(const QString& parentTaskId, const QString& itemId);
bool splitMicrosoftChecklistId(const QString& taskId, QString& parentTaskIdOut, QString& itemIdOut);

struct TaskList
{
    QString id;
    QString title;
    TaskProvider provider = TaskProvider::Google;
    bool isWellknown = false;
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
    QString parentId;
    QString position;
    QString completedAt;
    QStringList inlineTags;
};

QList<TaskList> parseTaskListsJson(const QByteArray& raw);
QList<Task> parseTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                           const QDate& today, bool includeCompleted = true);
QByteArray buildTaskPayload(const QString& title, const QString& notes, const QString& dueDateIso,
                            const QString& status = QString());
QList<TaskList> parseMicrosoftTaskListsJson(const QByteArray& raw);
QList<Task> parseMicrosoftTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                                    const QDate& today, bool includeCompleted = true);
QByteArray buildMicrosoftTaskPayload(const QString& title, const QString& notes, const QString& dueDateIso,
                                     const QString& status = QString());
int countDueTodayOrOverdue(const QList<Task>& tasks);
QStringList extractInlineTags(const QString& text);
QString setInlineTagsInNotes(const QString& notes, const QStringList& tags);

} // namespace RemindersApiUtil

class RemindersClient : public QObject
{
    Q_OBJECT

  public:
    explicit RemindersClient(QObject* parent = nullptr);

    bool isGoogleEnabled() const { return m_tokenStore.tasksEnabled(); }
    bool isMicrosoftEnabled() const { return m_msTokenStore.tasksEnabled(); }
    bool hasCloudAccount() const { return m_tokenStore.tasksEnabled() || m_msTokenStore.tasksEnabled(); }
    bool isEnabled() const { return true; }
    bool isConnected() const { return m_tokenStore.hasToken() || m_msTokenStore.hasToken(); }

    void setLocalStorePath(const QString& path);
    QString localStorePath() const { return m_localStorePath; }
    void loadLocalStore();
    bool saveLocalStore() const;
    QString googleEmail() const { return m_tokenStore.accountEmail(); }
    QString microsoftEmail() const { return m_msTokenStore.accountEmail(); }
    QString accountEmail() const;
    const QList<RemindersApiUtil::TaskList>& lists() const { return m_lists; }
    const QList<RemindersApiUtil::Task>& tasks() const { return m_tasks; }

    void refreshAll();
    void createTask(const QString& listId, const QString& title, const QString& notes, const QString& dueDateIso,
                    const QString& parentId = QString(), const QString& previousId = QString(),
                    std::function<void(const QString& newTaskId)> onCreated = {},
                    bool refreshAfter = true);
    void updateTask(const QString& listId, const QString& taskId, const QString& title, const QString& notes,
                    const QString& dueDateIso);
    void setTaskCompleted(const QString& listId, const QString& taskId, bool completed);
    void deleteTask(const QString& listId, const QString& taskId);
    void moveTask(const QString& listId, const QString& taskId, const QString& parentId = QString(),
                  const QString& previousId = QString());
    void moveTaskToList(const QString& sourceListId, const QString& taskId, const QString& targetListId);
    void createList(const QString& title);
    void createList(const QString& title, RemindersApiUtil::TaskProvider provider);
    void renameList(const QString& listId, const QString& newTitle);
    void deleteList(const QString& listId);
    void clearCompleted(const QString& listId);
    void publishDockBadge() const;

  signals:
    void dataChanged();
    void statusChanged(const QString& message);
    void errorOccurred(const QString& message);
    void loadingChanged(bool loading);
    void listCreated(const QString& listId);
    void taskMovedAcrossLists(const QString& oldListId, const QString& oldTaskId,
                              const QString& newListId, const QString& newTaskId);

  private:
    void fetchGoogleLists(int batchId);
    void fetchMicrosoftLists(int batchId);
    void fetchTasksForList(int batchId, const RemindersApiUtil::TaskList& list, const QString& accessToken);
    void fetchMicrosoftTasksForList(int batchId, const RemindersApiUtil::TaskList& list, const QString& accessToken);
    void maybeFinalizeBatch(int batchId);
    void finalizeBatch();
    void mergeLocalIntoCurrent();

    GoogleTokenStore m_tokenStore;
    MicrosoftTokenStore m_msTokenStore;
    QNetworkAccessManager m_network;
    QString m_localStorePath;
    QList<RemindersApiUtil::TaskList> m_localLists;
    QList<RemindersApiUtil::Task> m_localTasks;
    QList<RemindersApiUtil::TaskList> m_lists;
    QList<RemindersApiUtil::Task> m_tasks;

    int m_batchId = 0;
    int m_pendingProviders = 0;
    int m_pendingLists = 0;
    int m_succeededLists = 0;
    QList<RemindersApiUtil::TaskList> m_batchLists;
    QList<RemindersApiUtil::Task> m_batchTasks;
    QStringList m_batchErrors;
};
