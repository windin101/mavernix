#include "reminders-api.hpp"
#include "oauth-common.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QVariantMap>

#include <algorithm>
#include <cstring>
#include <memory>

namespace
{

const char* const kTasksBaseUrl = "https://tasks.googleapis.com/tasks/v1";
const char* const kGraphTodoBaseUrl = "https://graph.microsoft.com/v1.0/me/todo";
constexpr qint64 kMaxApiResponseBytes = 10 * 1024 * 1024;

QString stripSimpleHtml(QString text)
{
    static const QRegularExpression kBrRe(QStringLiteral("<\\s*br\\s*/?\\s*>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kBlockEndRe(QStringLiteral("</\\s*(?:p|div|li|tr)\\s*>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kTagRe(QStringLiteral("<[^>]*>"));
    text.replace(kBrRe, QStringLiteral("\n"));
    text.replace(kBlockEndRe, QStringLiteral("\n"));
    text.remove(kTagRe);
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return text.trimmed();
}

QString extractGraphError(const QByteArray& body, const QString& fallback)
{
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject())
    {
        const QString msg = doc.object().value(QStringLiteral("error")).toObject()
                                .value(QStringLiteral("message")).toString().trimmed();
        if (!msg.isEmpty())
        {
            return msg;
        }
    }
    return fallback;
}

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
    if (!url.isValid() || url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0)
    {
        return QNetworkRequest();
    }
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

bool isLocalListId(const QString& listId)
{
    return listId.startsWith(QLatin1String(kLocalListPrefix));
}

QString makeLocalListId(const QString& rawId)
{
    if (rawId.isEmpty()) return {};
    return isLocalListId(rawId) ? rawId : (QLatin1String(kLocalListPrefix) + rawId);
}

QString stripLocalListPrefix(const QString& listId)
{
    return isLocalListId(listId)
               ? listId.mid(static_cast<qsizetype>(std::strlen(kLocalListPrefix)))
               : listId;
}

bool isMicrosoftListId(const QString& listId)
{
    return listId.startsWith(QLatin1String(kMicrosoftListPrefix));
}

QString makeMicrosoftListId(const QString& rawId)
{
    if (rawId.isEmpty())
    {
        return {};
    }
    return isMicrosoftListId(rawId) ? rawId : (QLatin1String(kMicrosoftListPrefix) + rawId);
}

QString stripMicrosoftListPrefix(const QString& listId)
{
    return isMicrosoftListId(listId)
               ? listId.mid(static_cast<qsizetype>(std::strlen(kMicrosoftListPrefix)))
               : listId;
}

bool isMicrosoftChecklistId(const QString& taskId)
{
    return taskId.startsWith(QLatin1String(kMicrosoftChecklistPrefix));
}

QString makeMicrosoftChecklistId(const QString& parentTaskId, const QString& itemId)
{
    if (parentTaskId.isEmpty() || itemId.isEmpty())
    {
        return {};
    }
    return QLatin1String(kMicrosoftChecklistPrefix) + parentTaskId + QLatin1Char('|') + itemId;
}

bool splitMicrosoftChecklistId(const QString& taskId, QString& parentTaskIdOut, QString& itemIdOut)
{
    parentTaskIdOut.clear();
    itemIdOut.clear();
    if (!isMicrosoftChecklistId(taskId))
    {
        return false;
    }
    const QString rest = taskId.mid(static_cast<qsizetype>(std::strlen(kMicrosoftChecklistPrefix)));
    const int bar = rest.indexOf(QLatin1Char('|'));
    if (bar <= 0 || bar + 1 >= rest.size())
    {
        return false;
    }
    parentTaskIdOut = rest.left(bar);
    itemIdOut = rest.mid(bar + 1);
    return true;
}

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
        out.append({id, title, TaskProvider::Google, false});
    }
    return out;
}

QList<TaskList> parseMicrosoftTaskListsJson(const QByteArray& raw)
{
    QList<TaskList> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }
    const QJsonArray items = doc.object().value(QStringLiteral("value")).toArray();
    for (const QJsonValue& val : items)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString rawId = obj.value(QStringLiteral("id")).toString().trimmed();
        if (rawId.isEmpty())
        {
            continue;
        }
        QString title = obj.value(QStringLiteral("displayName")).toString().trimmed();
        if (title.isEmpty())
        {
            title = QStringLiteral("Tasks");
        }
        const QString wk = obj.value(QStringLiteral("wellknownListName")).toString().trimmed();
        const bool isWellknown = !wk.isEmpty() && wk != QLatin1String("none");
        out.append({makeMicrosoftListId(rawId), title, TaskProvider::Microsoft, isWellknown});
    }
    return out;
}

QList<Task> parseMicrosoftTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                                    const QDate& today, bool includeCompleted)
{
    QList<Task> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }
    const QJsonArray items = doc.object().value(QStringLiteral("value")).toArray();
    for (const QJsonValue& val : items)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const bool completed = (obj.value(QStringLiteral("status")).toString() == QLatin1String("completed"));
        if (!includeCompleted && completed)
        {
            continue;
        }
        const QString id = obj.value(QStringLiteral("id")).toString().trimmed();
        const QString title = obj.value(QStringLiteral("title")).toString().trimmed();
        if (id.isEmpty() || title.isEmpty())
        {
            continue;
        }

        Task task;
        task.id = id;
        task.listId = listId;
        task.listTitle = listTitle;
        task.title = title;
        task.completed = completed;

        const QJsonObject bodyObj = obj.value(QStringLiteral("body")).toObject();
        const QString bodyType = bodyObj.value(QStringLiteral("contentType")).toString();
        const QString bodyContent = bodyObj.value(QStringLiteral("content")).toString();
        task.notes = bodyType.compare(QLatin1String("html"), Qt::CaseInsensitive) == 0
                         ? stripSimpleHtml(bodyContent)
                         : bodyContent.trimmed();
        task.inlineTags = extractInlineTags(task.notes);
        task.completedAt = obj.value(QStringLiteral("completedDateTime")).toObject()
                               .value(QStringLiteral("dateTime")).toString().trimmed();

        const QString dueRaw = obj.value(QStringLiteral("dueDateTime")).toObject()
                                   .value(QStringLiteral("dateTime")).toString().left(10);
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

        const QJsonArray checklist = obj.value(QStringLiteral("checklistItems")).toArray();
        for (const QJsonValue& cv : checklist)
        {
            if (!cv.isObject()) continue;
            const QJsonObject co = cv.toObject();
            const QString itemId = co.value(QStringLiteral("id")).toString().trimmed();
            const QString itemTitle = co.value(QStringLiteral("displayName")).toString().trimmed();
            const bool itemDone = co.value(QStringLiteral("isChecked")).toBool(false);
            if (itemId.isEmpty() || itemTitle.isEmpty()) continue;
            if (!includeCompleted && itemDone) continue;

            Task child;
            child.id = makeMicrosoftChecklistId(id, itemId);
            child.listId = listId;
            child.listTitle = listTitle;
            child.title = itemTitle;
            child.completed = itemDone;
            child.parentId = id;
            out.append(child);
        }
    }
    return out;
}

QByteArray buildMicrosoftTaskPayload(const QString& title, const QString& notes, const QString& dueDateIso,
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
        obj.insert(QStringLiteral("body"), QJsonObject{
            {QStringLiteral("contentType"), QStringLiteral("text")},
            {QStringLiteral("content"), notes.trimmed()},
        });
    }
    if (dueDateIso == QLatin1String("-"))
    {
        obj.insert(QStringLiteral("dueDateTime"), QJsonValue::Null);
    }
    else if (!dueDateIso.isEmpty())
    {
        const QDate due = QDate::fromString(dueDateIso.left(10), QStringLiteral("yyyy-MM-dd"));
        if (due.isValid())
        {
            obj.insert(QStringLiteral("dueDateTime"), QJsonObject{
                {QStringLiteral("dateTime"), due.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00")},
                {QStringLiteral("timeZone"), QStringLiteral("UTC")},
            });
        }
    }
    if (!status.isEmpty())
    {
        obj.insert(QStringLiteral("status"),
                   status == QLatin1String("completed") ? QStringLiteral("completed") : QStringLiteral("notStarted"));
    }
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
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

RemindersClient::RemindersClient(QObject* parent) : QObject(parent), m_tokenStore(this), m_msTokenStore(this)
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    m_localStorePath = QDir(dataDir).filePath(QStringLiteral("mavernix/reminders-local.json"));
    loadLocalStore();
    mergeLocalIntoCurrent();

    connect(&m_tokenStore, &GoogleTokenStore::accountChanged, this, &RemindersClient::refreshAll);
    connect(&m_msTokenStore, &MicrosoftTokenStore::accountChanged, this, &RemindersClient::refreshAll);
}

void RemindersClient::setLocalStorePath(const QString& path)
{
    m_localStorePath = path;
    loadLocalStore();
    mergeLocalIntoCurrent();
    emit dataChanged();
}

void RemindersClient::loadLocalStore()
{
    m_localLists.clear();
    m_localTasks.clear();
    QFile f(m_localStorePath);
    if (!f.exists())
    {
        RemindersApiUtil::TaskList defList;
        defList.id = RemindersApiUtil::makeLocalListId(QStringLiteral("default"));
        defList.title = QStringLiteral("Reminders");
        defList.provider = RemindersApiUtil::TaskProvider::Local;
        defList.isWellknown = true;
        m_localLists.append(defList);
        saveLocalStore();
        return;
    }
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue& lv : root.value(QStringLiteral("lists")).toArray())
    {
        const QJsonObject o = lv.toObject();
        RemindersApiUtil::TaskList l;
        l.id = RemindersApiUtil::makeLocalListId(o.value(QStringLiteral("id")).toString());
        l.title = o.value(QStringLiteral("title")).toString();
        l.provider = RemindersApiUtil::TaskProvider::Local;
        l.isWellknown = o.value(QStringLiteral("isWellknown")).toBool(false);
        if (!l.id.isEmpty() && !l.title.isEmpty()) m_localLists.append(l);
    }
    const QDate today = QDate::currentDate();
    for (const QJsonValue& tv : root.value(QStringLiteral("tasks")).toArray())
    {
        const QJsonObject o = tv.toObject();
        RemindersApiUtil::Task t;
        t.id = o.value(QStringLiteral("id")).toString();
        t.listId = RemindersApiUtil::makeLocalListId(o.value(QStringLiteral("listId")).toString());
        t.listTitle = o.value(QStringLiteral("listTitle")).toString();
        t.title = o.value(QStringLiteral("title")).toString();
        t.notes = o.value(QStringLiteral("notes")).toString();
        t.dueDate = o.value(QStringLiteral("dueDate")).toString();
        t.completed = o.value(QStringLiteral("completed")).toBool(false);
        t.parentId = o.value(QStringLiteral("parentId")).toString();
        t.completedAt = o.value(QStringLiteral("completedAt")).toString();
        t.inlineTags = RemindersApiUtil::extractInlineTags(t.notes);
        updateTaskDueMeta(t, today);
        if (!t.id.isEmpty() && !t.listId.isEmpty()) m_localTasks.append(t);
    }
}

bool RemindersClient::saveLocalStore() const
{
    if (m_localStorePath.isEmpty()) return false;
    QDir().mkpath(QFileInfo(m_localStorePath).absolutePath());
    QJsonArray lists;
    for (const auto& l : m_localLists)
    {
        lists.append(QJsonObject{
            {QStringLiteral("id"), l.id},
            {QStringLiteral("title"), l.title},
            {QStringLiteral("isWellknown"), l.isWellknown},
        });
    }
    QJsonArray tasks;
    for (const auto& t : m_localTasks)
    {
        tasks.append(QJsonObject{
            {QStringLiteral("id"), t.id},
            {QStringLiteral("listId"), t.listId},
            {QStringLiteral("listTitle"), t.listTitle},
            {QStringLiteral("title"), t.title},
            {QStringLiteral("notes"), t.notes},
            {QStringLiteral("dueDate"), t.dueDate},
            {QStringLiteral("completed"), t.completed},
            {QStringLiteral("parentId"), t.parentId},
            {QStringLiteral("completedAt"), t.completedAt},
        });
    }
    QSaveFile f(m_localStorePath);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("lists"), lists}, {QStringLiteral("tasks"), tasks}}).toJson(QJsonDocument::Indented));
    return f.commit();
}

void RemindersClient::mergeLocalIntoCurrent()
{
    m_lists.erase(std::remove_if(m_lists.begin(), m_lists.end(),
                                 [](const auto& l) { return l.provider == RemindersApiUtil::TaskProvider::Local; }),
                  m_lists.end());
    m_tasks.erase(std::remove_if(m_tasks.begin(), m_tasks.end(),
                                 [](const auto& t) { return RemindersApiUtil::isLocalListId(t.listId); }),
                  m_tasks.end());
    m_lists = m_localLists + m_lists;
    m_tasks = m_localTasks + m_tasks;
}

QString RemindersClient::accountEmail() const
{
    const QString g = m_tokenStore.accountEmail();
    const QString m = m_msTokenStore.accountEmail();
    if (!g.isEmpty() && !m.isEmpty())
    {
        return QStringLiteral("%1 \u00B7 %2").arg(g, m);
    }
    return !g.isEmpty() ? g : m;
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
    m_msTokenStore.reload();
    const bool useGoogle = m_tokenStore.tasksEnabled();
    const bool useMs = m_msTokenStore.tasksEnabled();

    if (!useGoogle && !useMs)
    {
        m_lists = m_localLists;
        m_tasks = m_localTasks;
        emit loadingChanged(false);
        emit dataChanged();
        publishDockBadge();
        emit statusChanged(QStringLiteral("%1 local reminders across %2 lists.")
                               .arg(m_tasks.size())
                               .arg(m_lists.size()));
        return;
    }

    emit loadingChanged(true);
    emit statusChanged(QStringLiteral("Syncing reminders\u2026"));

    m_batchId += 1;
    const int batchId = m_batchId;
    m_batchLists = m_localLists;
    m_batchTasks = m_localTasks;
    m_batchErrors.clear();
    m_pendingLists = 0;
    m_succeededLists = 0;
    m_pendingProviders = (useGoogle ? 1 : 0) + (useMs ? 1 : 0);

    if (useGoogle)
    {
        fetchGoogleLists(batchId);
    }
    if (useMs)
    {
        fetchMicrosoftLists(batchId);
    }
}

void RemindersClient::fetchGoogleLists(int batchId)
{
    m_tokenStore.ensureValidToken(m_network, [this, batchId](bool ok, const QString& accessToken, const QString& error) {
        if (batchId != m_batchId) return;
        if (!ok)
        {
            m_batchErrors.append(error);
            m_pendingProviders -= 1;
            maybeFinalizeBatch(batchId);
            return;
        }

        const QUrl url(QStringLiteral("%1/users/@me/lists?maxResults=100").arg(QLatin1String(kTasksBaseUrl)));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.get(req);
        OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
        connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, accessToken]() {
            reply->deleteLater();
            if (batchId != m_batchId) return;
            if (reply->error() != QNetworkReply::NoError)
            {
                m_batchErrors.append(QStringLiteral("Google Tasks: %1").arg(reply->errorString()));
                m_pendingProviders -= 1;
                maybeFinalizeBatch(batchId);
                return;
            }
            const auto lists = RemindersApiUtil::parseTaskListsJson(reply->readAll());
            m_batchLists.append(lists);
            m_pendingLists += lists.size();
            m_pendingProviders -= 1;

            for (const RemindersApiUtil::TaskList& list : lists)
            {
                fetchTasksForList(batchId, list, accessToken);
            }
            maybeFinalizeBatch(batchId);
        });
    });
}

void RemindersClient::fetchMicrosoftLists(int batchId)
{
    m_msTokenStore.ensureValidToken(m_network, [this, batchId](bool ok, const QString& accessToken, const QString& error) {
        if (batchId != m_batchId) return;
        if (!ok)
        {
            m_batchErrors.append(error);
            m_pendingProviders -= 1;
            maybeFinalizeBatch(batchId);
            return;
        }

        const QUrl url(QStringLiteral("%1/lists?$top=100").arg(QLatin1String(kGraphTodoBaseUrl)));
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.get(req);
        OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
        connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, accessToken]() {
            const QByteArray body = reply->readAll();
            reply->deleteLater();
            if (batchId != m_batchId) return;
            if (reply->error() != QNetworkReply::NoError)
            {
                m_batchErrors.append(
                    QStringLiteral("Microsoft To Do: %1").arg(extractGraphError(body, reply->errorString())));
                m_pendingProviders -= 1;
                maybeFinalizeBatch(batchId);
                return;
            }
            const auto lists = RemindersApiUtil::parseMicrosoftTaskListsJson(body);
            m_batchLists.append(lists);
            m_pendingLists += lists.size();
            m_pendingProviders -= 1;

            for (const RemindersApiUtil::TaskList& list : lists)
            {
                fetchMicrosoftTasksForList(batchId, list, accessToken);
            }
            maybeFinalizeBatch(batchId);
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
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
        maybeFinalizeBatch(batchId);
    });
}

void RemindersClient::fetchMicrosoftTasksForList(int batchId, const RemindersApiUtil::TaskList& list,
                                                 const QString& accessToken)
{
    const QString rawId = RemindersApiUtil::stripMicrosoftListPrefix(list.id);
    const QString encodedId = QString::fromUtf8(QUrl::toPercentEncoding(rawId));
    const QUrl url(QStringLiteral("%1/lists/%2/tasks?$top=100&$expand=checklistItems")
                       .arg(QLatin1String(kGraphTodoBaseUrl), encodedId));
    QNetworkRequest req = authorizedJsonRequest(url, accessToken);
    QNetworkReply* reply = m_network.get(req);
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, list]() {
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (batchId != m_batchId)
        {
            return;
        }
        if (reply->error() == QNetworkReply::NoError)
        {
            m_succeededLists += 1;
            m_batchTasks.append(RemindersApiUtil::parseMicrosoftTasksJson(
                body, list.id, list.title, QDate::currentDate(), true));
        }
        m_pendingLists -= 1;
        maybeFinalizeBatch(batchId);
    });
}

void RemindersClient::maybeFinalizeBatch(int batchId)
{
    if (batchId != m_batchId)
    {
        return;
    }
    if (m_pendingProviders <= 0 && m_pendingLists <= 0)
    {
        finalizeBatch();
    }
}

void RemindersClient::finalizeBatch()
{
    emit loadingChanged(false);
    if (m_succeededLists == 0 && !m_batchLists.isEmpty())
    {
        emit errorOccurred(m_batchErrors.isEmpty()
                               ? QStringLiteral("Could not load tasks from connected accounts.")
                               : m_batchErrors.join(QStringLiteral(" \u00B7 ")));
        return;
    }
    if (m_batchLists.isEmpty() && !m_batchErrors.isEmpty())
    {
        emit errorOccurred(m_batchErrors.join(QStringLiteral(" \u00B7 ")));
        return;
    }

    std::sort(m_batchLists.begin(), m_batchLists.end(),
              [](const RemindersApiUtil::TaskList& a, const RemindersApiUtil::TaskList& b) {
                  if (a.provider != b.provider)
                  {
                      return static_cast<int>(a.provider) < static_cast<int>(b.provider);
                  }
                  return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
              });

    m_lists = m_batchLists;
    m_tasks = m_batchTasks;
    emit dataChanged();
    publishDockBadge();
    QString status = QStringLiteral("Synced %1 reminders across %2 lists.")
                         .arg(m_tasks.size())
                         .arg(m_lists.size());
    if (!m_batchErrors.isEmpty())
    {
        status += QStringLiteral(" (%1)").arg(m_batchErrors.join(QStringLiteral("; ")));
    }
    emit statusChanged(status);
}

void RemindersClient::createTask(const QString& listId, const QString& title, const QString& notes,
                                 const QString& dueDateIso, const QString& parentId, const QString& previousId,
                                 std::function<void(const QString& newTaskId)> onCreated, bool refreshAfter)
{
    if (listId.isEmpty() || title.trimmed().isEmpty())
    {
        return;
    }
    if (RemindersApiUtil::isLocalListId(listId))
    {
        RemindersApiUtil::Task t;
        t.id = QStringLiteral("task-%1").arg(QUuid::createUuid().toString(QUuid::Id128));
        t.listId = listId;
        for (const auto& l : m_localLists)
        {
            if (l.id == listId) { t.listTitle = l.title; break; }
        }
        t.title = title.trimmed();
        t.notes = notes;
        t.dueDate = dueDateIso;
        t.parentId = parentId;
        t.completed = false;
        t.inlineTags = RemindersApiUtil::extractInlineTags(notes);
        updateTaskDueMeta(t, QDate::currentDate());
        m_localTasks.append(t);
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Reminder created."));
        emit dataChanged();
        publishDockBadge();
        if (onCreated) onCreated(t.id);
        Q_UNUSED(previousId);
        Q_UNUSED(refreshAfter);
        return;
    }
    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        const QString rawList = RemindersApiUtil::stripMicrosoftListPrefix(listId);
        QString effectiveParent = parentId;
        if (RemindersApiUtil::isMicrosoftChecklistId(parentId))
        {
            QString realParent, ignored;
            if (RemindersApiUtil::splitMicrosoftChecklistId(parentId, realParent, ignored))
            {
                effectiveParent = realParent;
            }
        }
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawList, title, notes, dueDateIso, effectiveParent,
                        onCreated = std::move(onCreated), refreshAfter](
                           bool ok, const QString& accessToken, const QString& error) {
                if (!ok)
                {
                    emit errorOccurred(error);
                    return;
                }
                const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(rawList));
                const bool isChecklist = !effectiveParent.isEmpty();
                const QUrl url = isChecklist
                                     ? QUrl(QStringLiteral("%1/lists/%2/tasks/%3/checklistItems")
                                                .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                                     QString::fromUtf8(QUrl::toPercentEncoding(effectiveParent))))
                                     : QUrl(QStringLiteral("%1/lists/%2/tasks")
                                                .arg(QLatin1String(kGraphTodoBaseUrl), encodedList));
                const QByteArray payload =
                    isChecklist
                        ? QJsonDocument(QJsonObject{{QStringLiteral("displayName"), title.trimmed()}})
                              .toJson(QJsonDocument::Compact)
                        : RemindersApiUtil::buildMicrosoftTaskPayload(
                              title, notes.trimmed().isEmpty() ? QString() : notes.trimmed(), dueDateIso);
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QNetworkReply* reply = m_network.post(req, payload);
                OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
                connect(reply, &QNetworkReply::finished, this,
                        [this, reply, isChecklist, effectiveParent, onCreated, refreshAfter]() {
                            const QByteArray body = reply->readAll();
                            reply->deleteLater();
                            if (reply->error() != QNetworkReply::NoError)
                            {
                                emit errorOccurred(QStringLiteral("Could not create Microsoft reminder: %1")
                                                       .arg(extractGraphError(body, reply->errorString())));
                                return;
                            }
                            const QString newId =
                                QJsonDocument::fromJson(body).object().value(QStringLiteral("id")).toString();
                            if (onCreated && !newId.isEmpty())
                            {
                                onCreated(isChecklist
                                              ? RemindersApiUtil::makeMicrosoftChecklistId(effectiveParent, newId)
                                              : newId);
                            }
                            emit statusChanged(QStringLiteral("Reminder added."));
                            if (refreshAfter)
                            {
                                refreshAll();
                            }
                        });
            });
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
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
    if (RemindersApiUtil::isLocalListId(listId))
    {
        for (auto& t : m_localTasks)
        {
            if (t.listId == listId && t.id == taskId)
            {
                t.title = title.trimmed().isEmpty() ? t.title : title.trimmed();
                t.notes = notes;
                t.dueDate = dueDateIso;
                t.inlineTags = RemindersApiUtil::extractInlineTags(notes);
                updateTaskDueMeta(t, QDate::currentDate());
                saveLocalStore();
                mergeLocalIntoCurrent();
                emit statusChanged(QStringLiteral("Reminder updated."));
                emit dataChanged();
                publishDockBadge();
                return;
            }
        }
        return;
    }
    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        const QString rawList = RemindersApiUtil::stripMicrosoftListPrefix(listId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawList, taskId, title, notes, dueDateIso](
                           bool ok, const QString& accessToken, const QString& error) {
                if (!ok)
                {
                    emit errorOccurred(error);
                    return;
                }
                const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(rawList));
                QString pId, itemId;
                const bool isChecklist = RemindersApiUtil::splitMicrosoftChecklistId(taskId, pId, itemId);
                const QUrl url =
                    isChecklist
                        ? QUrl(QStringLiteral("%1/lists/%2/tasks/%3/checklistItems/%4")
                                   .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                        QString::fromUtf8(QUrl::toPercentEncoding(pId)),
                                        QString::fromUtf8(QUrl::toPercentEncoding(itemId))))
                        : QUrl(QStringLiteral("%1/lists/%2/tasks/%3")
                                   .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                        QString::fromUtf8(QUrl::toPercentEncoding(taskId))));
                const QByteArray payload =
                    isChecklist
                        ? QJsonDocument(QJsonObject{{QStringLiteral("displayName"), title.trimmed()}})
                              .toJson(QJsonDocument::Compact)
                        : RemindersApiUtil::buildMicrosoftTaskPayload(title, notes, dueDateIso);
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QNetworkReply* reply = m_network.sendCustomRequest(req, "PATCH", payload);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not update Microsoft reminder: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("Reminder updated."));
                    refreshAll();
                });
            });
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
    if (RemindersApiUtil::isLocalListId(listId))
    {
        for (RemindersApiUtil::Task& task : m_localTasks)
        {
            if (task.listId == listId && task.id == taskId)
            {
                task.completed = completed;
                task.completedAt = completed ? QDateTime::currentDateTimeUtc().toString(Qt::ISODate) : QString();
                updateTaskDueMeta(task, QDate::currentDate());
                break;
            }
        }
        saveLocalStore();
        emit dataChanged();
        publishDockBadge();
        emit statusChanged(completed ? QStringLiteral("Reminder completed.") : QStringLiteral("Reminder restored."));
        return;
    }
    emit dataChanged();
    publishDockBadge();

    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        const QString rawList = RemindersApiUtil::stripMicrosoftListPrefix(listId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawList, taskId, completed](bool ok, const QString& accessToken, const QString& error) {
                if (!ok)
                {
                    emit errorOccurred(error);
                    refreshAll();
                    return;
                }
                const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(rawList));
                QString pId, itemId;
                const bool isChecklist = RemindersApiUtil::splitMicrosoftChecklistId(taskId, pId, itemId);
                const QUrl url =
                    isChecklist
                        ? QUrl(QStringLiteral("%1/lists/%2/tasks/%3/checklistItems/%4")
                                   .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                        QString::fromUtf8(QUrl::toPercentEncoding(pId)),
                                        QString::fromUtf8(QUrl::toPercentEncoding(itemId))))
                        : QUrl(QStringLiteral("%1/lists/%2/tasks/%3")
                                   .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                        QString::fromUtf8(QUrl::toPercentEncoding(taskId))));
                QJsonObject body;
                if (isChecklist)
                {
                    body.insert(QStringLiteral("isChecked"), completed);
                }
                else
                {
                    body.insert(QStringLiteral("status"),
                                completed ? QStringLiteral("completed") : QStringLiteral("notStarted"));
                }
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QNetworkReply* reply =
                    m_network.sendCustomRequest(req, "PATCH", QJsonDocument(body).toJson(QJsonDocument::Compact));
                connect(reply, &QNetworkReply::finished, this, [this, reply, completed]() {
                    const QByteArray resp = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not update completion: %1")
                                               .arg(extractGraphError(resp, reply->errorString())));
                        refreshAll();
                        return;
                    }
                    emit statusChanged(completed ? QStringLiteral("Marked completed.")
                                                 : QStringLiteral("Marked incomplete."));
                });
            });
        return;
    }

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
    if (RemindersApiUtil::isLocalListId(listId))
    {
        m_localTasks.erase(std::remove_if(m_localTasks.begin(), m_localTasks.end(),
                                          [&listId, &taskId](const auto& t) {
                                              return t.listId == listId && (t.id == taskId || t.parentId == taskId);
                                          }),
                           m_localTasks.end());
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Reminder deleted."));
        emit dataChanged();
        publishDockBadge();
        return;
    }
    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        const QString rawList = RemindersApiUtil::stripMicrosoftListPrefix(listId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawList, taskId](bool ok, const QString& accessToken, const QString& error) {
                if (!ok)
                {
                    emit errorOccurred(error);
                    return;
                }
                const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(rawList));
                QString pId, itemId;
                const bool isChecklist = RemindersApiUtil::splitMicrosoftChecklistId(taskId, pId, itemId);
                const QUrl url =
                    isChecklist
                        ? QUrl(QStringLiteral("%1/lists/%2/tasks/%3/checklistItems/%4")
                                   .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                        QString::fromUtf8(QUrl::toPercentEncoding(pId)),
                                        QString::fromUtf8(QUrl::toPercentEncoding(itemId))))
                        : QUrl(QStringLiteral("%1/lists/%2/tasks/%3")
                                   .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                        QString::fromUtf8(QUrl::toPercentEncoding(taskId))));
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QNetworkReply* reply = m_network.deleteResource(req);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not delete Microsoft reminder: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("Reminder deleted."));
                    refreshAll();
                });
            });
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
    const auto provider = m_tokenStore.tasksEnabled()
                              ? RemindersApiUtil::TaskProvider::Google
                              : (m_msTokenStore.tasksEnabled()
                                     ? RemindersApiUtil::TaskProvider::Microsoft
                                     : RemindersApiUtil::TaskProvider::Local);
    createList(title, provider);
}

void RemindersClient::createList(const QString& title, RemindersApiUtil::TaskProvider provider)
{
    const QString trimmed = title.trimmed();
    if (trimmed.isEmpty())
    {
        return;
    }
    if (provider == RemindersApiUtil::TaskProvider::Local)
    {
        RemindersApiUtil::TaskList l;
        l.id = RemindersApiUtil::makeLocalListId(QUuid::createUuid().toString(QUuid::Id128));
        l.title = trimmed;
        l.provider = RemindersApiUtil::TaskProvider::Local;
        m_localLists.append(l);
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit listCreated(l.id);
        emit statusChanged(QStringLiteral("List created."));
        emit dataChanged();
        return;
    }
    if (provider == RemindersApiUtil::TaskProvider::Microsoft)
    {
        m_msTokenStore.ensureValidToken(
            m_network, [this, trimmed](bool ok, const QString& accessToken, const QString& error) {
                if (!ok)
                {
                    emit errorOccurred(error);
                    return;
                }
                const QUrl url(QStringLiteral("%1/lists").arg(QLatin1String(kGraphTodoBaseUrl)));
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QJsonObject body{{QStringLiteral("displayName"), trimmed}};
                QNetworkReply* reply = m_network.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
                OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray resp = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not create Microsoft list: %1")
                                               .arg(extractGraphError(resp, reply->errorString())));
                        return;
                    }
                    const QString rawId =
                        QJsonDocument::fromJson(resp).object().value(QStringLiteral("id")).toString();
                    emit statusChanged(QStringLiteral("List created."));
                    if (!rawId.isEmpty())
                    {
                        emit listCreated(RemindersApiUtil::makeMicrosoftListId(rawId));
                    }
                    refreshAll();
                });
            });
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
        OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        emit statusChanged(QStringLiteral("Microsoft To Do does not support manual task reordering."));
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
    if (RemindersApiUtil::isMicrosoftChecklistId(taskId))
    {
        emit statusChanged(QStringLiteral("Checklist subtasks cannot be moved across lists."));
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

    const bool srcIsMs = RemindersApiUtil::isMicrosoftListId(sourceListId);
    const bool dstIsMs = RemindersApiUtil::isMicrosoftListId(targetListId);
    auto deleteSource = [this, copy, srcIsMs]() {
        if (srcIsMs)
        {
            const QString rawSrc = RemindersApiUtil::stripMicrosoftListPrefix(copy.listId);
            m_msTokenStore.ensureValidToken(m_network, [this, rawSrc, copy](bool ok, const QString& tok, const QString&) {
                if (!ok) { refreshAll(); return; }
                const QUrl delUrl(QStringLiteral("%1/lists/%2/tasks/%3")
                                      .arg(QLatin1String(kGraphTodoBaseUrl),
                                           QString::fromUtf8(QUrl::toPercentEncoding(rawSrc)),
                                           QString::fromUtf8(QUrl::toPercentEncoding(copy.id))));
                QNetworkReply* delReply = m_network.deleteResource(authorizedJsonRequest(delUrl, tok));
                connect(delReply, &QNetworkReply::finished, this, [this, delReply]() {
                    delReply->deleteLater();
                    emit statusChanged(QStringLiteral("Reminder moved to list."));
                    refreshAll();
                });
            });
        }
        else
        {
            m_tokenStore.ensureValidToken(m_network, [this, copy](bool ok, const QString& tok, const QString&) {
                if (!ok) { refreshAll(); return; }
                const QUrl delUrl(QStringLiteral("%1/lists/%2/tasks/%3")
                                      .arg(QLatin1String(kTasksBaseUrl),
                                           QString::fromUtf8(QUrl::toPercentEncoding(copy.listId)),
                                           QString::fromUtf8(QUrl::toPercentEncoding(copy.id))));
                QNetworkReply* delReply = m_network.deleteResource(authorizedJsonRequest(delUrl, tok));
                connect(delReply, &QNetworkReply::finished, this, [this, delReply]() {
                    delReply->deleteLater();
                    emit statusChanged(QStringLiteral("Reminder moved to list."));
                    refreshAll();
                });
            });
        }
    };

    if (dstIsMs)
    {
        const QString rawDst = RemindersApiUtil::stripMicrosoftListPrefix(targetListId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, copy, targetListId, rawDst, deleteSource](
                           bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl createUrl(QStringLiteral("%1/lists/%2/tasks")
                                         .arg(QLatin1String(kGraphTodoBaseUrl),
                                              QString::fromUtf8(QUrl::toPercentEncoding(rawDst))));
                const QByteArray payload = RemindersApiUtil::buildMicrosoftTaskPayload(
                    copy.title, copy.notes, copy.dueDate,
                    copy.completed ? QStringLiteral("completed") : QStringLiteral("notStarted"));
                QNetworkReply* reply = m_network.post(authorizedJsonRequest(createUrl, accessToken), payload);
                OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
                connect(reply, &QNetworkReply::finished, this, [this, reply, copy, targetListId, deleteSource]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not move reminder: %1")
                                               .arg(extractGraphError(body, reply->errorString())));
                        return;
                    }
                    const QString newTaskId =
                        QJsonDocument::fromJson(body).object().value(QStringLiteral("id")).toString();
                    if (!newTaskId.isEmpty())
                    {
                        emit taskMovedAcrossLists(copy.listId, copy.id, targetListId, newTaskId);
                    }
                    deleteSource();
                });
            });
        return;
    }

    m_tokenStore.ensureValidToken(
        m_network, [this, copy, targetListId, deleteSource](
                       bool ok, const QString& accessToken, const QString& error) {
            if (!ok) { emit errorOccurred(error); return; }
            const QString encodedTarget = QString::fromUtf8(QUrl::toPercentEncoding(targetListId));
            const QUrl createUrl(
                QStringLiteral("%1/lists/%2/tasks").arg(QLatin1String(kTasksBaseUrl), encodedTarget));
            const QByteArray payload = RemindersApiUtil::buildTaskPayload(
                copy.title, copy.notes, copy.dueDate,
                copy.completed ? QStringLiteral("completed") : QStringLiteral("needsAction"));
            QNetworkReply* reply = m_network.post(authorizedJsonRequest(createUrl, accessToken), payload);
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
            connect(reply, &QNetworkReply::finished, this, [this, reply, copy, targetListId, deleteSource]() {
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
                deleteSource();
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
    if (RemindersApiUtil::isLocalListId(listId))
    {
        for (auto& l : m_localLists)
        {
            if (l.id == listId) { l.title = trimmed; break; }
        }
        for (auto& t : m_localTasks)
        {
            if (t.listId == listId) t.listTitle = trimmed;
        }
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("List renamed."));
        emit dataChanged();
        return;
    }
    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        for (const auto& l : m_lists)
        {
            if (l.id == listId && l.isWellknown)
            {
                emit errorOccurred(QStringLiteral("Built-in Microsoft To Do lists cannot be renamed."));
                return;
            }
        }
        const QString rawList = RemindersApiUtil::stripMicrosoftListPrefix(listId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawList, trimmed](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/lists/%2")
                                   .arg(QLatin1String(kGraphTodoBaseUrl),
                                        QString::fromUtf8(QUrl::toPercentEncoding(rawList))));
                QJsonObject body{{QStringLiteral("displayName"), trimmed}};
                QNetworkReply* reply = m_network.sendCustomRequest(
                    authorizedJsonRequest(url, accessToken), "PATCH", QJsonDocument(body).toJson(QJsonDocument::Compact));
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray resp = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not rename Microsoft list: %1")
                                               .arg(extractGraphError(resp, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("List renamed."));
                    refreshAll();
                });
            });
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
    if (RemindersApiUtil::isLocalListId(listId))
    {
        m_localLists.erase(std::remove_if(m_localLists.begin(), m_localLists.end(),
                                          [&listId](const auto& l) { return l.id == listId; }),
                           m_localLists.end());
        m_localTasks.erase(std::remove_if(m_localTasks.begin(), m_localTasks.end(),
                                          [&listId](const auto& t) { return t.listId == listId; }),
                           m_localTasks.end());
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("List deleted."));
        emit dataChanged();
        publishDockBadge();
        return;
    }
    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        for (const auto& l : m_lists)
        {
            if (l.id == listId && l.isWellknown)
            {
                emit errorOccurred(QStringLiteral("Built-in Microsoft To Do lists cannot be deleted."));
                return;
            }
        }
        const QString rawList = RemindersApiUtil::stripMicrosoftListPrefix(listId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawList](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                const QUrl url(QStringLiteral("%1/lists/%2")
                                   .arg(QLatin1String(kGraphTodoBaseUrl),
                                        QString::fromUtf8(QUrl::toPercentEncoding(rawList))));
                QNetworkReply* reply = m_network.deleteResource(authorizedJsonRequest(url, accessToken));
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray resp = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        emit errorOccurred(QStringLiteral("Could not delete Microsoft list: %1")
                                               .arg(extractGraphError(resp, reply->errorString())));
                        return;
                    }
                    emit statusChanged(QStringLiteral("List deleted."));
                    refreshAll();
                });
            });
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
    if (RemindersApiUtil::isLocalListId(listId))
    {
        m_localTasks.erase(std::remove_if(m_localTasks.begin(), m_localTasks.end(),
                                          [&listId](const auto& t) { return t.listId == listId && t.completed; }),
                           m_localTasks.end());
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Cleared completed reminders."));
        emit dataChanged();
        publishDockBadge();
        return;
    }
    if (RemindersApiUtil::isMicrosoftListId(listId))
    {
        QStringList toDelete;
        for (const auto& t : m_tasks)
        {
            if (t.listId == listId && t.completed && !RemindersApiUtil::isMicrosoftChecklistId(t.id))
            {
                toDelete.append(t.id);
            }
        }
        if (toDelete.isEmpty())
        {
            emit statusChanged(QStringLiteral("No completed reminders to clear."));
            return;
        }
        const QString rawList = RemindersApiUtil::stripMicrosoftListPrefix(listId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawList, toDelete](bool ok, const QString& accessToken, const QString& error) {
                if (!ok) { emit errorOccurred(error); return; }
                auto remaining = std::make_shared<int>(toDelete.size());
                const QString encodedList = QString::fromUtf8(QUrl::toPercentEncoding(rawList));
                for (const QString& taskId : toDelete)
                {
                    const QUrl url(QStringLiteral("%1/lists/%2/tasks/%3")
                                       .arg(QLatin1String(kGraphTodoBaseUrl), encodedList,
                                            QString::fromUtf8(QUrl::toPercentEncoding(taskId))));
                    QNetworkReply* reply = m_network.deleteResource(authorizedJsonRequest(url, accessToken));
                    connect(reply, &QNetworkReply::finished, this, [this, reply, remaining]() {
                        reply->deleteLater();
                        *remaining -= 1;
                        if (*remaining <= 0)
                        {
                            emit statusChanged(QStringLiteral("Cleared completed reminders."));
                            refreshAll();
                        }
                    });
                }
            });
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
