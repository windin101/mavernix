// Google Tasks & Google Contacts (People API) provider for the Reminders and
// Contacts desktop widgets. Reads and refreshes tokens from
// ~/.config/mavernix/google-oauth.json (mode 600).

#pragma once

#include <QByteArray>
#include <QDate>
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <functional>

#include "microsoft-token.hpp"

namespace GoogleWorkspaceUtil
{

struct TaskListItem
{
    QString id;
    QString title;
};

struct TaskItem
{
    QString id;
    QString listId;
    QString listTitle;
    QString title;
    QString notes;
    QString dueDate;
    QString dueLabel;
    bool overdue = false;
    QString webViewLink;
};

struct ContactItem
{
    QString resourceId;
    QString name;
    QString initials;
    QString color;
    QString email;
    QString phone;
    bool starred = false;
    QString webUrl;
};

QList<TaskListItem> parseTaskListsJson(const QByteArray& raw);
QList<TaskItem> parseTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                               const QDate& today);
QByteArray buildCreateTaskPayload(const QString& title, const QString& dueDateIso);
QList<ContactItem> parseContactsJson(const QByteArray& raw);
QList<TaskListItem> parseMicrosoftTaskListsJson(const QByteArray& raw);
QList<TaskItem> parseMicrosoftTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                                        const QDate& today);
QByteArray buildMicrosoftCreateTaskPayload(const QString& title, const QString& dueDateIso);
QList<ContactItem> parseMicrosoftContactsJson(const QByteArray& raw);

} // namespace GoogleWorkspaceUtil

class GoogleWorkspace : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool tasksEnabled READ tasksEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool tasksLoading READ tasksLoading NOTIFY tasksLoadingChanged)
    Q_PROPERTY(QString tasksError READ tasksError NOTIFY tasksErrorChanged)
    Q_PROPERTY(QVariantList taskLists READ taskLists NOTIFY tasksChanged)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)

    Q_PROPERTY(bool contactsEnabled READ contactsEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool contactsLoading READ contactsLoading NOTIFY contactsLoadingChanged)
    Q_PROPERTY(QString contactsError READ contactsError NOTIFY contactsErrorChanged)
    Q_PROPERTY(QVariantList contacts READ contacts NOTIFY contactsChanged)

  public:
    explicit GoogleWorkspace(QObject* parent = nullptr);

    bool tasksEnabled() const { return m_tasksEnabled; }
    bool tasksLoading() const { return m_tasksLoading; }
    QString tasksError() const { return m_tasksError; }
    QVariantList taskLists() const { return m_taskLists; }
    QVariantList tasks() const { return m_tasks; }

    bool contactsEnabled() const { return m_contactsEnabled; }
    bool contactsLoading() const { return m_contactsLoading; }
    QString contactsError() const { return m_contactsError; }
    QVariantList contacts() const { return m_contacts; }

    Q_INVOKABLE void refreshTasks();
    Q_INVOKABLE void completeTask(const QString& listId, const QString& taskId);
    Q_INVOKABLE void createTask(const QString& listId, const QString& title, const QString& dueDateIso = QString());
    Q_INVOKABLE void refreshContacts();
    Q_INVOKABLE void copyText(const QString& text) const;

  signals:
    void enabledChanged();
    void tasksLoadingChanged();
    void tasksErrorChanged();
    void tasksChanged();
    void taskCreated(bool ok, const QString& message);
    void contactsLoadingChanged();
    void contactsErrorChanged();
    void contactsChanged();

  private:
    QString oauthFilePath() const;
    QString msOAuthFilePath() const;
    bool loadOAuthState();
    bool saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch);
    void ensureValidToken(std::function<void(bool ok)> done);
    void fetchTaskLists(int batchId);
    void fetchMicrosoftTaskLists(int batchId);
    void fetchTasksForList(int batchId, const GoogleWorkspaceUtil::TaskListItem& list);
    void fetchMicrosoftTasksForList(int batchId, const GoogleWorkspaceUtil::TaskListItem& list,
                                    const QString& accessToken);
    void maybeFinalizeTasksBatch(int batchId);
    void finalizeTasksBatch();
    void rebuildTasks();
    void fetchContacts(int batchId);
    void fetchMicrosoftContacts(int batchId);
    void maybeFinalizeContactsBatch(int batchId);
    void setTasksLoading(bool value);
    void setTasksError(const QString& value);
    void setContactsLoading(bool value);
    void setContactsError(const QString& value);

    QJsonObject m_oauthJson;
    QString m_clientId;
    QString m_clientSecret;
    QString m_tokenUri;
    QString m_accessToken;
    QString m_refreshToken;
    qint64 m_expiryEpoch = 0;

    MicrosoftTokenStore m_msTokenStore;
    bool m_googleTasksEnabled = false;
    bool m_msTasksEnabled = false;
    bool m_googleContactsEnabled = false;
    bool m_msContactsEnabled = false;

    bool m_tasksEnabled = false;
    bool m_tasksLoading = false;
    QString m_tasksError;
    QList<GoogleWorkspaceUtil::TaskListItem> m_parsedLists;
    QList<GoogleWorkspaceUtil::TaskItem> m_parsedTasks;
    QVariantList m_taskLists;
    QVariantList m_tasks;

    bool m_contactsEnabled = false;
    bool m_contactsLoading = false;
    QString m_contactsError;
    QVariantList m_contacts;

    QNetworkAccessManager m_network;
    QFileSystemWatcher m_watcher;
    QTimer m_watchDebounce;
    QTimer m_tasksTimer;
    QTimer m_contactsTimer;

    int m_taskBatchId = 0;
    int m_pendingTaskProviders = 0;
    int m_pendingLists = 0;
    int m_succeededLists = 0;
    QList<GoogleWorkspaceUtil::TaskListItem> m_batchLists;
    QList<GoogleWorkspaceUtil::TaskItem> m_batchTasks;
    QStringList m_taskErrors;

    int m_contactBatchId = 0;
    int m_pendingContactProviders = 0;
    int m_succeededContactProviders = 0;
    QList<GoogleWorkspaceUtil::ContactItem> m_batchContacts;
    QStringList m_contactErrors;
};
