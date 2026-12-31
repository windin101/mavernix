#include "reminders-api.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>
#include <QVariantMap>

#include <algorithm>

namespace
{

const char* const kTasksBaseUrl = "https://tasks.googleapis.com/tasks/v1";

QString formatDueLabel(const QDate& due, const QDate& today, bool completed, bool& overdue)
{
    overdue = false;
    if (!due.isValid())
    {
        return QString();
    }
    if (!completed && due < today)
    {
        overdue = true;
        return QStringLiteral("Overdue");
    }
    if (due == today)
    {
        return QStringLiteral("Today");
    }
    if (due == today.addDays(1))
    {
        return QStringLiteral("Tomorrow");
    }
    return due.toString(QStringLiteral("MMM d"));
}

void updateTaskDueMeta(RemindersApiUtil::Task& task, const QDate& today)
{
    if (task.dueDate.isEmpty())
    {
        task.overdue = false;
        task.dueLabel.clear();
        return;
    }
    const QDate due = QDate::fromString(task.dueDate.left(10), QStringLiteral("yyyy-MM-dd"));
    task.dueLabel = formatDueLabel(due, today, task.completed, task.overdue);
}

QNetworkRequest authorizedJsonRequest(const QUrl& url, const QString& accessToken)
{
    QNetworkRequest req{url};
    req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(15000);
    return req;
}

} // namespace

namespace RemindersApiUtil
{

QList<TaskList> parseTaskListsJson(const QByteArray& raw)
{
    QList<TaskList> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }
    const QJsonArray items = doc.object().value(QStringLiteral("items")).toArray();
    for (const QJsonValue& val : items)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString id = obj.value(QStringLiteral("id")).toString().trimmed();
        if (id.isEmpty())
        {
            continue;
        }
        QString title = obj.value(QStringLiteral("title")).toString().trimmed();
        if (title.isEmpty())
        {
            title = QStringLiteral("Tasks");
        }
        out.append({id, title});
    }
    return out;
}

QList<Task> parseTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                           const QDate& today, bool includeCompleted)
{
    QList<Task> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }
    const QJsonArray items = doc.object().value(QStringLiteral("items")).toArray();
    for (const QJsonValue& val : items)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        if (obj.value(QStringLiteral("deleted")).toBool(false))
        {
            continue;
        }
        const bool completed = (obj.value(QStringLiteral("status")).toString() == QLatin1String("completed"));
        if (!includeCompleted && completed)
        {
            continue;
        }
        const QString title = obj.value(QStringLiteral("title")).toString().trimmed();
        if (title.isEmpty())
        {
            continue;
        }

        Task task;
        task.id = obj.value(QStringLiteral("id")).toString();
        task.listId = listId;
        task.listTitle = listTitle;
        task.title = title;
        task.notes = obj.value(QStringLiteral("notes")).toString().trimmed();
        task.completed = completed;
        task.webViewLink = obj.value(QStringLiteral("webViewLink")).toString().trimmed();
        task.parentId = obj.value(QStringLiteral("parent")).toString().trimmed();
        task.position = obj.value(QStringLiteral("position")).toString().trimmed();
        task.completedAt = obj.value(QStringLiteral("completed")).toString().trimmed();
        task.inlineTags = extractInlineTags(task.notes);

        const QString dueRaw = obj.value(QStringLiteral("due")).toString().left(10);
        if (!dueRaw.isEmpty())
        {
            const QDate due = QDate::fromString(dueRaw, QStringLiteral("yyyy-MM-dd"));
            if (due.isValid())
            {
                task.dueDate = dueRaw;
                task.dueLabel = formatDueLabel(due, today, task.completed, task.overdue);
            }
        }
        out.append(task);
    }
    return out;
}

QByteArray buildTaskPayload(const QString& title, const QString& notes, const QString& dueDateIso,
                            const QString& status)
{
    QJsonObject obj;
    const QString trimmedTitle = title.trimmed();
    if (!trimmedTitle.isEmpty())
    {
        obj.insert(QStringLiteral("title"), trimmedTitle);
    }
    if (!notes.isNull())
    {
        obj.insert(QStringLiteral("notes"), notes.trimmed());
    }
    if (dueDateIso == QLatin1String("-"))
    {
        obj.insert(QStringLiteral("due"), QJsonValue::Null);
    }
    else if (!dueDateIso.isEmpty())
    {
        const QDate due = QDate::fromString(dueDateIso.left(10), QStringLiteral("yyyy-MM-dd"));
        if (due.isValid())
        {
            obj.insert(QStringLiteral("due"), due.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00.000Z"));
        }
    }
    if (!status.isEmpty())
    {
        obj.insert(QStringLiteral("status"), status);
    }
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

int countDueTodayOrOverdue(const QList<Task>& tasks)
{
    int count = 0;
    for (const Task& task : tasks)
    {
        if (!task.completed && (task.overdue || task.dueLabel == QLatin1String("Today")))
        {
            count += 1;
        }
    }
    return count;
}

QStringList extractInlineTags(const QString& text)
{
    static const QRegularExpression kTagRe(QStringLiteral("(?:^|[\\s,(])#([A-Za-z0-9_-]{1,40})"));
    QSet<QString> seen;
    QStringList out;
    auto it = kTagRe.globalMatch(text);
    while (it.hasNext())
    {
        const QString tag = it.next().captured(1).toLower();
        if (!tag.isEmpty() && !seen.contains(tag))
        {
            seen.insert(tag);
            out.append(tag);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

QString setInlineTagsInNotes(const QString& notes, const QStringList& tags)
{
    static const QRegularExpression kTagLineRe(QStringLiteral("^\\s*(#[A-Za-z0-9_-]{1,40}(\\s+#[A-Za-z0-9_-]{1,40})*)\\s*$"));
    QStringList proseLines;
    for (const QString& line : notes.split(QLatin1Char('\n')))
    {
        if (!kTagLineRe.match(line).hasMatch())
        {
            proseLines.append(line);
        }
    }
    while (!proseLines.isEmpty() && proseLines.last().trimmed().isEmpty())
    {
        proseLines.removeLast();
    }

    QStringList cleanTags;
    QSet<QString> seen;
    for (const QString& raw : tags)
    {
        QString t = raw.trimmed().toLower();
        if (t.startsWith(QLatin1Char('#')))
        {
            t = t.mid(1);
        }
        static const QRegularExpression kValidTag(QStringLiteral("^[A-Za-z0-9_-]{1,40}$"));
        if (kValidTag.match(t).hasMatch() && !seen.contains(t))
        {
            seen.insert(t);
            cleanTags.append(QLatin1Char('#') + t);
        }
    }
    std::sort(cleanTags.begin(), cleanTags.end());

    if (cleanTags.isEmpty())
    {
        return proseLines.join(QLatin1Char('\n')).trimmed();
    }
    if (proseLines.isEmpty())
    {
        return cleanTags.join(QLatin1Char(' '));
    }
    return proseLines.join(QLatin1Char('\n')) + QStringLiteral("\n") + cleanTags.join(QLatin1Char(' '));
}

} // namespace RemindersApiUtil

RemindersClient::RemindersClient(QObject* parent) : QObject(parent), m_tokenStore(this)
{
}

void RemindersClient::publishDockBadge() const
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
    {
        return;
    }
    const int dueCount = RemindersApiUtil::countDueTodayOrOverdue(m_tasks);
    QVariantMap props;
    props.insert(QStringLiteral("count"), static_cast<qint64>(dueCount));
    props.insert(QStringLiteral("count-visible"), dueCount > 0);

    QDBusMessage msg = QDBusMessage::createSignal(
        QStringLiteral("/com/mavernix/Reminders"),
        QStringLiteral("com.canonical.Unity.LauncherEntry"),
        QStringLiteral("Update"));
    msg << QStringLiteral("application://mavernix-reminders.desktop") << props;
    bus.send(msg);
}

void RemindersClient::refreshAll()
{
    m_tokenStore.reload();
    if (!m_tokenStore.tasksEnabled())
    {
        m_lists.clear();
        m_tasks.clear();
        emit dataChanged();
        publishDockBadge();
        emit errorOccurred(m_tokenStore.hasToken()
                               ? QStringLiteral("Google Tasks is turned off in Internet Accounts.")
                               : QStringLiteral("Google account is not connected."));
        return;
    }

    emit loadingChanged(true);
    emit statusChanged(QStringLiteral("Syncing reminders…"));

    m_tokenStore.ensureValidToken(m_network, [this](bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit loadingChanged(false);
            emit errorOccurred(error);
            return;
        }

        const QUrl url(QStringLiteral("%1/users/@me/lists?maxResults=100").arg(QLatin1String(kTasksBaseUrl)));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, accessToken]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
            {
                emit loadingChanged(false);
                emit errorOccurred(QStringLiteral("Failed to load task lists: %1").arg(reply->errorString()));
                return;
            }
            m_lists = RemindersApiUtil::parseTaskListsJson(reply->readAll());
            m_batchId += 1;
            const int batchId = m_batchId;
            m_batchTasks.clear();
            m_pendingLists = m_lists.size();
            m_succeededLists = 0;

            if (m_lists.isEmpty())
            {
                m_tasks.clear();
                emit loadingChanged(false);
                emit dataChanged();
                publishDockBadge();
                emit statusChanged(QStringLiteral("No task lists found."));
                return;
            }

            for (const RemindersApiUtil::TaskList& list : m_lists)
            {
                fetchTasksForList(batchId, list, accessToken);
            }
        });
    });
}

void RemindersClient::fetchTasksForList(int batchId, const RemindersApiUtil::TaskList& list,
                                        const QString& accessToken)
{
    const QString encodedId = QString::fromUtf8(QUrl::toPercentEncoding(list.id));
    const QUrl url(QStringLiteral("%1/lists/%2/tasks?showCompleted=true&showHidden=false&maxResults=100")
                       .arg(QLatin1String(kTasksBaseUrl), encodedId));
    QNetworkRequest req = authorizedJsonRequest(url, accessToken);
    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, list]() {
        reply->deleteLater();
        if (batchId != m_batchId)
        {
            return;
        }
        if (reply->error() == QNetworkReply::NoError)
        {
            m_succeededLists += 1;
            m_batchTasks.append(
                RemindersApiUtil::parseTasksJson(reply->readAll(), list.id, list.title, QDate::currentDate(), true));
        }
        m_pendingLists -= 1;
        if (m_pendingLists <= 0)
        {
            finalizeBatch();
        }
    });
}

void RemindersClient::finalizeBatch()
{
    emit loadingChanged(false);
    if (m_succeededLists == 0 && !m_lists.isEmpty())
    {
        emit errorOccurred(QStringLiteral("Could not load tasks from Google."));
        return;
    }
    m_tasks = m_batchTasks;
    emit dataChanged();
    publishDockBadge();
    emit statusChanged(QStringLiteral("Synced %1 reminders across %2 lists.")
                           .arg(m_tasks.size())
                           .arg(m_lists.size()));
}

void RemindersClient::createTask(const QString& listId, const QString& title, const QString& notes,
                                 const QString& dueDateIso, const QString& parentId, const QString& previousId,
                                 std::function<void(const QString& newTaskId)> onCreated, bool refreshAfter)
{
    if (listId.isEmpty() || title.trimmed().isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(
        m_network, [this, listId, title, notes, dueDateIso, parentId, previousId,
                    onCreated = std::move(onCreated), refreshAfter](
                       bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
            QUrl url(QStringLiteral("%1/lists/%2/tasks").arg(QLatin1String(kTasksBaseUrl), encodedList));
            QUrlQuery query;
            if (!parentId.isEmpty())
            {
                query.addQueryItem(QStringLiteral("parent"), parentId);
            }
            if (!previousId.isEmpty())
            {
                query.addQueryItem(QStringLiteral("previous"), previousId);
            }
            if (!query.isEmpty())
            {
                url.setQuery(query);
            }
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            const QByteArray payload = RemindersApiUtil::buildTaskPayload(
                title, notes.trimmed().isEmpty() ? QString() : notes.trimmed(), dueDateIso);
            QNetworkReply* reply = m_network.post(req, payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply, onCreated, refreshAfter]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not create reminder: %1").arg(reply->errorString()));
                    return;
                }
                const QString newId =
                    QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("id")).toString();
                if (onCreated && !newId.isEmpty())
                {
                    onCreated(newId);
                }
                emit statusChanged(QStringLiteral("Reminder added."));
                if (refreshAfter)
                {
                    refreshAll();
                }
            });
        });
}

void RemindersClient::updateTask(const QString& listId, const QString& taskId, const QString& title,
                                 const QString& notes, const QString& dueDateIso)
{
    if (listId.isEmpty() || taskId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(m_network, [this, listId, taskId, title, notes, dueDateIso](
                                                 bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit errorOccurred(error);
            return;
        }
        const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
        const QString encodedTask = QString::fromUtf8(QUrl::toPercentEncoding(taskId));
        const QUrl url(
            QStringLiteral("%1/lists/%2/tasks/%3").arg(QLatin1String(kTasksBaseUrl), encodedList, encodedTask));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        const QByteArray payload = RemindersApiUtil::buildTaskPayload(title, notes, dueDateIso);
        QNetworkReply* reply = m_network.sendCustomRequest(req, "PATCH", payload);
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
            {
                emit errorOccurred(QStringLiteral("Could not update reminder: %1").arg(reply->errorString()));
                return;
            }
            emit statusChanged(QStringLiteral("Reminder updated."));
            refreshAll();
        });
    });
}

void RemindersClient::setTaskCompleted(const QString& listId, const QString& taskId, bool completed)
{
    if (listId.isEmpty() || taskId.isEmpty())
    {
        return;
    }

    // Optimistic local update for snappy checkbox toggle and badge refresh.
    for (RemindersApiUtil::Task& task : m_tasks)
    {
        if (task.listId == listId && task.id == taskId)
        {
            task.completed = completed;
            updateTaskDueMeta(task, QDate::currentDate());
            break;
        }
    }
    emit dataChanged();
    publishDockBadge();

    m_tokenStore.ensureValidToken(m_network, [this, listId, taskId, completed](
                                                 bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit errorOccurred(error);
            refreshAll();
            return;
        }
        const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
        const QString encodedTask = QString::fromUtf8(QUrl::toPercentEncoding(taskId));
        const QUrl url(
            QStringLiteral("%1/lists/%2/tasks/%3").arg(QLatin1String(kTasksBaseUrl), encodedList, encodedTask));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QJsonObject body;
        body.insert(QStringLiteral("status"),
                    completed ? QStringLiteral("completed") : QStringLiteral("needsAction"));
        QNetworkReply* reply =
            m_network.sendCustomRequest(req, "PATCH", QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this, [this, reply, completed]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
            {
                emit errorOccurred(QStringLiteral("Could not update completion: %1").arg(reply->errorString()));
                refreshAll();
                return;
            }
            emit statusChanged(completed ? QStringLiteral("Marked completed.")
                                         : QStringLiteral("Marked incomplete."));
        });
    });
}

void RemindersClient::deleteTask(const QString& listId, const QString& taskId)
{
    if (listId.isEmpty() || taskId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(m_network, [this, listId, taskId](
                                                 bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit errorOccurred(error);
            return;
        }
        const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
        const QString encodedTask = QString::fromUtf8(QUrl::toPercentEncoding(taskId));
        const QUrl url(
            QStringLiteral("%1/lists/%2/tasks/%3").arg(QLatin1String(kTasksBaseUrl), encodedList, encodedTask));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.deleteResource(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
            {
                emit errorOccurred(QStringLiteral("Could not delete reminder: %1").arg(reply->errorString()));
                return;
            }
            emit statusChanged(QStringLiteral("Reminder deleted."));
            refreshAll();
        });
    });
}

void RemindersClient::createList(const QString& title)
{
    const QString trimmed = title.trimmed();
    if (trimmed.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(m_network, [this, trimmed](
                                                 bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit errorOccurred(error);
            return;
        }
        const QUrl url(QStringLiteral("%1/users/@me/lists").arg(QLatin1String(kTasksBaseUrl)));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QJsonObject body;
        body.insert(QStringLiteral("title"), trimmed);
        QNetworkReply* reply = m_network.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
            {
                emit errorOccurred(QStringLiteral("Could not create list: %1").arg(reply->errorString()));
                return;
            }
            const QString newId = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("id")).toString();
            emit statusChanged(QStringLiteral("List created."));
            if (!newId.isEmpty())
            {
                emit listCreated(newId);
            }
            refreshAll();
        });
    });
}

void RemindersClient::moveTask(const QString& listId, const QString& taskId, const QString& parentId,
                               const QString& previousId)
{
    if (listId.isEmpty() || taskId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(
        m_network, [this, listId, taskId, parentId, previousId](
                       bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
            const QString encodedTask = QString::fromUtf8(QUrl::toPercentEncoding(taskId));
            QUrl url(QStringLiteral("%1/lists/%2/tasks/%3/move")
                         .arg(QLatin1String(kTasksBaseUrl), encodedList, encodedTask));
            QUrlQuery query;
            if (!parentId.isEmpty())
            {
                query.addQueryItem(QStringLiteral("parent"), parentId);
            }
            if (!previousId.isEmpty())
            {
                query.addQueryItem(QStringLiteral("previous"), previousId);
            }
            if (!query.isEmpty())
            {
                url.setQuery(query);
            }
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.post(req, QByteArray());
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not move reminder: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Reminder moved."));
                refreshAll();
            });
        });
}

void RemindersClient::moveTaskToList(const QString& sourceListId, const QString& taskId, const QString& targetListId)
{
    if (sourceListId.isEmpty() || taskId.isEmpty() || targetListId.isEmpty() || sourceListId == targetListId)
    {
        return;
    }
    RemindersApiUtil::Task copy;
    bool found = false;
    for (const auto& t : m_tasks)
    {
        if (t.listId == sourceListId && t.id == taskId)
        {
            copy = t;
            found = true;
            break;
        }
    }
    if (!found)
    {
        return;
    }

    m_tokenStore.ensureValidToken(
        m_network, [this, copy, targetListId](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QString encodedTarget = QString::fromUtf8(QUrl::toPercentEncoding(targetListId));
            const QUrl createUrl(
                QStringLiteral("%1/lists/%2/tasks").arg(QLatin1String(kTasksBaseUrl), encodedTarget));
            const QByteArray payload = RemindersApiUtil::buildTaskPayload(
                copy.title, copy.notes, copy.dueDate,
                copy.completed ? QStringLiteral("completed") : QStringLiteral("needsAction"));
            QNetworkRequest req = authorizedJsonRequest(createUrl, accessToken);
            QNetworkReply* reply = m_network.post(req, payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply, copy, targetListId, accessToken]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not move reminder: %1").arg(reply->errorString()));
                    return;
                }
                const QString newTaskId =
                    QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("id")).toString();
                if (!newTaskId.isEmpty())
                {
                    emit taskMovedAcrossLists(copy.listId, copy.id, targetListId, newTaskId);
                }
                const QString encodedSrc = QString::fromUtf8(QUrl::toPercentEncoding(copy.listId));
                const QString encodedTask = QString::fromUtf8(QUrl::toPercentEncoding(copy.id));
                const QUrl delUrl(QStringLiteral("%1/lists/%2/tasks/%3")
                                      .arg(QLatin1String(kTasksBaseUrl), encodedSrc, encodedTask));
                QNetworkRequest delReq = authorizedJsonRequest(delUrl, accessToken);
                QNetworkReply* delReply = m_network.deleteResource(delReq);
                connect(delReply, &QNetworkReply::finished, this, [this, delReply]() {
                    delReply->deleteLater();
                    emit statusChanged(QStringLiteral("Reminder moved to list."));
                    refreshAll();
                });
            });
        });
}

void RemindersClient::renameList(const QString& listId, const QString& newTitle)
{
    const QString trimmed = newTitle.trimmed();
    if (listId.isEmpty() || trimmed.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(
        m_network, [this, listId, trimmed](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
            const QUrl url(QStringLiteral("%1/users/@me/lists/%2").arg(QLatin1String(kTasksBaseUrl), encodedList));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QJsonObject body;
            body.insert(QStringLiteral("title"), trimmed);
            QNetworkReply* reply =
                m_network.sendCustomRequest(req, "PATCH", QJsonDocument(body).toJson(QJsonDocument::Compact));
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not rename list: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("List renamed."));
                refreshAll();
            });
        });
}

void RemindersClient::deleteList(const QString& listId)
{
    if (listId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(m_network, [this, listId](bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit errorOccurred(error);
            return;
        }
        const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
        const QUrl url(QStringLiteral("%1/users/@me/lists/%2").arg(QLatin1String(kTasksBaseUrl), encodedList));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.deleteResource(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
            {
                emit errorOccurred(QStringLiteral("Could not delete list: %1").arg(reply->errorString()));
                return;
            }
            emit statusChanged(QStringLiteral("List deleted."));
            refreshAll();
        });
    });
}

void RemindersClient::clearCompleted(const QString& listId)
{
    if (listId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(m_network, [this, listId](bool ok, const QString& accessToken, const QString& error) {
        if (!ok)
        {
            emit errorOccurred(error);
            return;
        }
        const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(listId));
        const QUrl url(QStringLiteral("%1/lists/%2/clear").arg(QLatin1String(kTasksBaseUrl), encodedList));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.post(req, QByteArray());
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
            {
                emit errorOccurred(QStringLiteral("Could not clear completed reminders: %1").arg(reply->errorString()));
                return;
            }
            emit statusChanged(QStringLiteral("Cleared completed reminders."));
            refreshAll();
        });
    });
}
