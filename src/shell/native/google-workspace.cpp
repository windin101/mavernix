#include "google-workspace.hpp"
#include "secret-store.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

const char* const kDefaultTokenUri = "https://oauth2.googleapis.com/token";
constexpr int kTasksPollMs = 5 * 60 * 1000;
constexpr int kContactsPollMs = 15 * 60 * 1000;
constexpr int kMaxTaskLists = 6;

bool isSafeHttpUrl(const QUrl& url)
{
    if (!url.isValid() || url.host().isEmpty())
    {
        return false;
    }
    const QString scheme = url.scheme().toLower();
    return scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

bool isSafeHttpsUrl(const QUrl& url)
{
    return url.isValid() && !url.host().isEmpty() && url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0;
}

const char* const kAvatarColors[] = {
    "#0a84ff", "#30d158", "#ff9f0a", "#bf5af2", "#ff375f", "#64d2ff", "#5e5ce6", "#ffd60a",
};

QString initialsFor(const QString& name)
{
    const QStringList parts = name.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty())
    {
        return QStringLiteral("?");
    }
    if (parts.size() == 1)
    {
        return parts[0].left(1).toUpper();
    }
    return (parts[0].left(1) + parts[1].left(1)).toUpper();
}

QString colorForKey(const QString& key)
{
    quint32 h = 0;
    for (const QChar& ch : key)
    {
        h = (h * 31u + ch.unicode());
    }
    constexpr size_t count = sizeof(kAvatarColors) / sizeof(kAvatarColors[0]);
    return QLatin1String(kAvatarColors[h % count]);
}

bool writePrivateAtomic(const QString& path, const QByteArray& data)
{
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
    {
        return false;
    }
    int fd = -1;
    QByteArray tmpNative;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 randVal = QRandomGenerator::system()->generate64();
        const QString tmpPath = QStringLiteral("%1.tmp.%2").arg(path).arg(randVal, 16, 16, QLatin1Char('0'));
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd >= 0 || errno != EEXIST)
        {
            break;
        }
    }
    if (fd < 0)
    {
        return false;
    }
    ::fchmod(fd, 0600);

    const char* ptr = data.constData();
    qint64 remaining = data.size();
    while (remaining > 0)
    {
        const ssize_t written = ::write(fd, ptr, static_cast<size_t>(remaining));
        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ::close(fd);
            ::unlink(tmpNative.constData());
            return false;
        }
        ptr += written;
        remaining -= written;
    }
    ::fsync(fd);
    if (::close(fd) != 0)
    {
        ::unlink(tmpNative.constData());
        return false;
    }
    const QByteArray finalNative = QFile::encodeName(path);
    if (::rename(tmpNative.constData(), finalNative.constData()) != 0)
    {
        ::unlink(tmpNative.constData());
        return false;
    }
    return true;
}

} // namespace

namespace GoogleWorkspaceUtil
{

QList<TaskListItem> parseTaskListsJson(const QByteArray& raw)
{
    QList<TaskListItem> out;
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

QList<TaskItem> parseTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                               const QDate& today)
{
    QList<TaskItem> out;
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
        if (obj.value(QStringLiteral("status")).toString() == QLatin1String("completed"))
        {
            continue;
        }

        const QString title = obj.value(QStringLiteral("title")).toString().trimmed();
        if (title.isEmpty())
        {
            continue;
        }

        TaskItem item;
        item.id = obj.value(QStringLiteral("id")).toString();
        item.listId = listId;
        item.listTitle = listTitle;
        item.title = title;
        item.notes = obj.value(QStringLiteral("notes")).toString().trimmed();
        const QString rawLink = obj.value(QStringLiteral("webViewLink")).toString().trimmed();
        item.webViewLink = isSafeHttpUrl(QUrl(rawLink)) ? rawLink : QString();

        const QString dueRaw = obj.value(QStringLiteral("due")).toString().left(10);
        if (!dueRaw.isEmpty())
        {
            const QDate due = QDate::fromString(dueRaw, QStringLiteral("yyyy-MM-dd"));
            if (due.isValid())
            {
                item.dueDate = dueRaw;
                if (due < today)
                {
                    item.overdue = true;
                    item.dueLabel = QStringLiteral("Overdue");
                }
                else if (due == today)
                {
                    item.dueLabel = QStringLiteral("Today");
                }
                else if (due == today.addDays(1))
                {
                    item.dueLabel = QStringLiteral("Tomorrow");
                }
                else
                {
                    item.dueLabel = due.toString(QStringLiteral("MMM d"));
                }
            }
        }

        out.append(item);
    }
    return out;
}

QByteArray buildCreateTaskPayload(const QString& title, const QString& dueDateIso)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("title"), title.trimmed());
    const QDate due = QDate::fromString(dueDateIso.trimmed(), QStringLiteral("yyyy-MM-dd"));
    if (due.isValid())
    {
        obj.insert(QStringLiteral("due"), due.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00.000Z"));
    }
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QList<ContactItem> parseContactsJson(const QByteArray& raw)
{
    QList<ContactItem> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }

    const QJsonArray conns = doc.object().value(QStringLiteral("connections")).toArray();
    for (const QJsonValue& val : conns)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString resourceName = obj.value(QStringLiteral("resourceName")).toString();
        const QString idPart =
            resourceName.startsWith(QLatin1String("people/")) ? resourceName.mid(7) : resourceName;

        QString name;
        const QJsonArray names = obj.value(QStringLiteral("names")).toArray();
        if (!names.isEmpty() && names[0].isObject())
        {
            name = names[0].toObject().value(QStringLiteral("displayName")).toString().trimmed();
        }

        QString email;
        const QJsonArray emails = obj.value(QStringLiteral("emailAddresses")).toArray();
        if (!emails.isEmpty() && emails[0].isObject())
        {
            email = emails[0].toObject().value(QStringLiteral("value")).toString().trimmed();
        }

        QString phone;
        const QJsonArray phones = obj.value(QStringLiteral("phoneNumbers")).toArray();
        if (!phones.isEmpty() && phones[0].isObject())
        {
            phone = phones[0].toObject().value(QStringLiteral("value")).toString().trimmed();
        }

        if (name.isEmpty())
        {
            name = !email.isEmpty() ? email : phone;
        }
        if (name.isEmpty())
        {
            continue;
        }

        bool starred = false;
        const QJsonArray memberships = obj.value(QStringLiteral("memberships")).toArray();
        for (const QJsonValue& mVal : memberships)
        {
            const QString groupId = mVal.toObject()
                                        .value(QStringLiteral("contactGroupMembership"))
                                        .toObject()
                                        .value(QStringLiteral("contactGroupId"))
                                        .toString();
            if (groupId == QLatin1String("starred"))
            {
                starred = true;
                break;
            }
        }

        ContactItem item;
        item.resourceId = idPart;
        item.name = name;
        item.initials = initialsFor(name);
        item.color = colorForKey(idPart.isEmpty() ? name : idPart);
        item.email = email;
        item.phone = phone;
        item.starred = starred;
        item.webUrl = idPart.isEmpty() ? QStringLiteral("https://contacts.google.com/")
                                       : QStringLiteral("https://contacts.google.com/person/") +
                                             QString::fromLatin1(QUrl::toPercentEncoding(idPart));
        out.append(item);
    }

    std::sort(out.begin(), out.end(), [](const ContactItem& a, const ContactItem& b) {
        if (a.starred != b.starred)
        {
            return a.starred;
        }
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    return out;
}

QList<TaskListItem> parseMicrosoftTaskListsJson(const QByteArray& raw)
{
    QList<TaskListItem> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) return out;
    for (const QJsonValue& val : doc.object().value(QStringLiteral("value")).toArray())
    {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        const QString rawId = obj.value(QStringLiteral("id")).toString().trimmed();
        if (rawId.isEmpty()) continue;
        QString title = obj.value(QStringLiteral("displayName")).toString().trimmed();
        if (title.isEmpty()) title = QStringLiteral("Tasks");
        out.append({QStringLiteral("ms:") + rawId, title});
    }
    return out;
}

QList<TaskItem> parseMicrosoftTasksJson(const QByteArray& raw, const QString& listId, const QString& listTitle,
                                        const QDate& today)
{
    QList<TaskItem> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) return out;
    for (const QJsonValue& val : doc.object().value(QStringLiteral("value")).toArray())
    {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        if (obj.value(QStringLiteral("status")).toString() == QLatin1String("completed")) continue;
        const QString id = obj.value(QStringLiteral("id")).toString().trimmed();
        const QString title = obj.value(QStringLiteral("title")).toString().trimmed();
        if (id.isEmpty() || title.isEmpty()) continue;

        TaskItem item;
        item.id = id;
        item.listId = listId;
        item.listTitle = listTitle;
        item.title = title;
        item.notes = obj.value(QStringLiteral("body")).toObject().value(QStringLiteral("content")).toString().trimmed();
        const QString dueRaw = obj.value(QStringLiteral("dueDateTime")).toObject()
                                   .value(QStringLiteral("dateTime")).toString().left(10);
        if (!dueRaw.isEmpty())
        {
            const QDate due = QDate::fromString(dueRaw, QStringLiteral("yyyy-MM-dd"));
            if (due.isValid())
            {
                item.dueDate = dueRaw;
                if (due < today) { item.overdue = true; item.dueLabel = QStringLiteral("Overdue"); }
                else if (due == today) item.dueLabel = QStringLiteral("Today");
                else if (due == today.addDays(1)) item.dueLabel = QStringLiteral("Tomorrow");
                else item.dueLabel = due.toString(QStringLiteral("MMM d"));
            }
        }
        out.append(item);
    }
    return out;
}

QByteArray buildMicrosoftCreateTaskPayload(const QString& title, const QString& dueDateIso)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("title"), title.trimmed());
    if (!dueDateIso.trimmed().isEmpty())
    {
        const QDate due = QDate::fromString(dueDateIso.trimmed().left(10), QStringLiteral("yyyy-MM-dd"));
        if (due.isValid())
        {
            obj.insert(QStringLiteral("dueDateTime"), QJsonObject{
                {QStringLiteral("dateTime"), due.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00")},
                {QStringLiteral("timeZone"), QStringLiteral("UTC")},
            });
        }
    }
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QList<ContactItem> parseMicrosoftContactsJson(const QByteArray& raw)
{
    QList<ContactItem> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) return out;
    for (const QJsonValue& val : doc.object().value(QStringLiteral("value")).toArray())
    {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        const QString rawId = obj.value(QStringLiteral("id")).toString().trimmed();
        if (rawId.isEmpty()) continue;

        ContactItem c;
        c.resourceId = QStringLiteral("ms:") + rawId;
        c.name = obj.value(QStringLiteral("displayName")).toString().trimmed();
        if (c.name.isEmpty())
        {
            c.name = (obj.value(QStringLiteral("givenName")).toString() + QLatin1Char(' ') +
                      obj.value(QStringLiteral("surname")).toString()).trimmed();
        }
        for (const QJsonValue& ev : obj.value(QStringLiteral("emailAddresses")).toArray())
        {
            const QString addr = ev.toObject().value(QStringLiteral("address")).toString().trimmed();
            if (!addr.isEmpty()) { c.email = addr; break; }
        }
        c.phone = obj.value(QStringLiteral("mobilePhone")).toString().trimmed();
        if (c.phone.isEmpty())
        {
            const QJsonArray bp = obj.value(QStringLiteral("businessPhones")).toArray();
            if (!bp.isEmpty()) c.phone = bp.first().toString().trimmed();
        }
        if (c.name.isEmpty()) c.name = !c.email.isEmpty() ? c.email : c.phone;
        if (c.name.isEmpty()) continue;
        for (const QJsonValue& cv : obj.value(QStringLiteral("categories")).toArray())
        {
            const QString cat = cv.toString();
            if (cat.compare(QLatin1String("Starred"), Qt::CaseInsensitive) == 0 ||
                cat.compare(QLatin1String("Favorites"), Qt::CaseInsensitive) == 0)
            {
                c.starred = true;
                break;
            }
        }
        c.initials = initialsFor(c.name);
        c.color = colorForKey(c.resourceId);
        c.webUrl = QStringLiteral("https://outlook.live.com/people/");
        out.append(c);
    }
    std::sort(out.begin(), out.end(), [](const ContactItem& a, const ContactItem& b) {
        if (a.starred != b.starred) return a.starred;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

} // namespace GoogleWorkspaceUtil

GoogleWorkspace::GoogleWorkspace(QObject* parent) : QObject(parent), m_msTokenStore(this)
{
    m_watchDebounce.setSingleShot(true);
    m_watchDebounce.setInterval(250);
    connect(&m_watchDebounce, &QTimer::timeout, this, [this]() {
        const bool hadTasks = m_tasksEnabled;
        const bool hadContacts = m_contactsEnabled;
        loadOAuthState();
        if (m_tasksEnabled && (!hadTasks || m_parsedTasks.isEmpty()))
        {
            refreshTasks();
        }
        if (m_contactsEnabled && (!hadContacts || m_contacts.isEmpty()))
        {
            refreshContacts();
        }
    });

    const QString cfgDir = QDir::homePath() + QStringLiteral("/.config/mavernix");
    QDir().mkpath(cfgDir);
    m_watcher.addPath(cfgDir);
    if (QFileInfo::exists(oauthFilePath()))
    {
        m_watcher.addPath(oauthFilePath());
    }
    if (QFileInfo::exists(msOAuthFilePath()))
    {
        m_watcher.addPath(msOAuthFilePath());
    }
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        if (QFileInfo::exists(oauthFilePath()) && !m_watcher.files().contains(oauthFilePath()))
        {
            m_watcher.addPath(oauthFilePath());
        }
        if (QFileInfo::exists(msOAuthFilePath()) && !m_watcher.files().contains(msOAuthFilePath()))
        {
            m_watcher.addPath(msOAuthFilePath());
        }
        m_watchDebounce.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() { m_watchDebounce.start(); });

    m_tasksTimer.setInterval(kTasksPollMs);
    connect(&m_tasksTimer, &QTimer::timeout, this, &GoogleWorkspace::refreshTasks);

    m_contactsTimer.setInterval(kContactsPollMs);
    connect(&m_contactsTimer, &QTimer::timeout, this, &GoogleWorkspace::refreshContacts);

    loadOAuthState();
    if (m_tasksEnabled)
    {
        refreshTasks();
    }
    if (m_contactsEnabled)
    {
        refreshContacts();
    }
}

QString GoogleWorkspace::oauthFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/google-oauth.json");
}

QString GoogleWorkspace::msOAuthFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/microsoft-oauth.json");
}

void GoogleWorkspace::setTasksLoading(bool value)
{
    if (m_tasksLoading == value)
    {
        return;
    }
    m_tasksLoading = value;
    emit tasksLoadingChanged();
}

void GoogleWorkspace::setTasksError(const QString& value)
{
    if (m_tasksError == value)
    {
        return;
    }
    m_tasksError = value;
    emit tasksErrorChanged();
}

void GoogleWorkspace::setContactsLoading(bool value)
{
    if (m_contactsLoading == value)
    {
        return;
    }
    m_contactsLoading = value;
    emit contactsLoadingChanged();
}

void GoogleWorkspace::setContactsError(const QString& value)
{
    if (m_contactsError == value)
    {
        return;
    }
    m_contactsError = value;
    emit contactsErrorChanged();
}

bool GoogleWorkspace::loadOAuthState()
{
    const bool prevTasks = m_tasksEnabled;
    const bool prevContacts = m_contactsEnabled;

    m_googleTasksEnabled = false;
    m_googleContactsEnabled = false;
    QFile file(oauthFilePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
    {
        m_oauthJson = QJsonObject();
        m_accessToken.clear();
        m_refreshToken.clear();
    }
    else
    {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (doc.isObject())
        {
            const QJsonObject diskObj = doc.object();
            QJsonObject merged = diskObj;
            QString secretRaw;
            if (SecretStore::lookupSecret(QStringLiteral("google-oauth"), QStringLiteral("default"), secretRaw))
            {
                const QJsonDocument secretDoc = QJsonDocument::fromJson(secretRaw.toUtf8());
                if (secretDoc.isObject())
                {
                    merged = SecretStoreUtil::mergeOAuthSecrets(diskObj, secretDoc.object());
                }
            }
            if (SecretStoreUtil::hasPlaintextOAuthSecrets(diskObj) && SecretStore::isAvailable())
            {
                const QString secretPayload = QString::fromUtf8(
                    QJsonDocument(SecretStoreUtil::extractOAuthSecrets(merged)).toJson(QJsonDocument::Compact));
                if (SecretStore::storeSecret(QStringLiteral("google-oauth"), QStringLiteral("default"),
                                             QStringLiteral("Mavernix Google Account"), secretPayload))
                {
                    writePrivateAtomic(
                        oauthFilePath(),
                        QJsonDocument(SecretStoreUtil::stripOAuthSecrets(merged)).toJson(QJsonDocument::Indented));
                }
            }

            m_oauthJson = merged;
            m_clientId = m_oauthJson.value(QStringLiteral("client_id")).toString();
            m_clientSecret = m_oauthJson.value(QStringLiteral("client_secret")).toString();
            m_tokenUri = m_oauthJson.value(QStringLiteral("token_uri")).toString(QLatin1String(kDefaultTokenUri));
            m_accessToken = m_oauthJson.value(QStringLiteral("access_token")).toString();
            m_refreshToken = m_oauthJson.value(QStringLiteral("refresh_token")).toString();
            m_expiryEpoch = m_oauthJson.value(QStringLiteral("expiry_epoch")).toVariant().toLongLong();

            const bool hasToken = !m_refreshToken.isEmpty() || !m_accessToken.isEmpty();
            m_googleTasksEnabled = hasToken && m_oauthJson.value(QStringLiteral("tasks_enabled")).toBool(true);
            m_googleContactsEnabled = hasToken && m_oauthJson.value(QStringLiteral("contacts_enabled")).toBool(true);
        }
    }

    m_msTokenStore.reload();
    m_msTasksEnabled = m_msTokenStore.tasksEnabled();
    m_msContactsEnabled = m_msTokenStore.contactsEnabled();

    m_tasksEnabled = m_googleTasksEnabled || m_msTasksEnabled;
    m_contactsEnabled = m_googleContactsEnabled || m_msContactsEnabled;

    if (m_tasksEnabled)
    {
        m_tasksTimer.start();
    }
    else
    {
        m_tasksTimer.stop();
        m_parsedLists.clear();
        m_parsedTasks.clear();
        rebuildTasks();
    }

    if (m_contactsEnabled)
    {
        m_contactsTimer.start();
    }
    else
    {
        m_contactsTimer.stop();
        m_contacts.clear();
        emit contactsChanged();
    }

    if (prevTasks != m_tasksEnabled || prevContacts != m_contactsEnabled)
    {
        emit enabledChanged();
    }
    return m_tasksEnabled || m_contactsEnabled;
}

bool GoogleWorkspace::saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch)
{
    m_accessToken = accessToken;
    if (!refreshToken.isEmpty())
    {
        m_refreshToken = refreshToken;
    }
    m_expiryEpoch = expiryEpoch;
    m_oauthJson.insert(QStringLiteral("access_token"), m_accessToken);
    m_oauthJson.insert(QStringLiteral("refresh_token"), m_refreshToken);
    m_oauthJson.insert(QStringLiteral("expiry_epoch"), m_expiryEpoch);
    if (SecretStore::isAvailable())
    {
        const QString secretPayload = QString::fromUtf8(
            QJsonDocument(SecretStoreUtil::extractOAuthSecrets(m_oauthJson)).toJson(QJsonDocument::Compact));
        if (SecretStore::storeSecret(QStringLiteral("google-oauth"), QStringLiteral("default"),
                                     QStringLiteral("Mavernix Google Account"), secretPayload))
        {
            return writePrivateAtomic(
                oauthFilePath(),
                QJsonDocument(SecretStoreUtil::stripOAuthSecrets(m_oauthJson)).toJson(QJsonDocument::Indented));
        }
    }
    return writePrivateAtomic(oauthFilePath(), QJsonDocument(m_oauthJson).toJson(QJsonDocument::Indented));
}

void GoogleWorkspace::ensureValidToken(std::function<void(bool ok)> done)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_accessToken.isEmpty() && now < (m_expiryEpoch - 120))
    {
        done(true);
        return;
    }
    if (m_refreshToken.isEmpty() || m_clientId.isEmpty() || m_clientSecret.isEmpty())
    {
        done(false);
        return;
    }

    const QUrl tokenUrl(m_tokenUri.isEmpty() ? QLatin1String(kDefaultTokenUri) : m_tokenUri);
    const QString tokenHost = tokenUrl.host().toLower();
    if (!isSafeHttpsUrl(tokenUrl) ||
        (tokenHost != QLatin1String("oauth2.googleapis.com") &&
         tokenHost != QLatin1String("accounts.google.com")))
    {
        done(false);
        return;
    }
    QNetworkRequest req{tokenUrl};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QUrlQuery body;
    body.addQueryItem(QStringLiteral("client_id"), m_clientId);
    body.addQueryItem(QStringLiteral("client_secret"), m_clientSecret);
    body.addQueryItem(QStringLiteral("refresh_token"), m_refreshToken);
    body.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));

    QNetworkReply* reply = m_network.post(req, body.query(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();

        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        const QString newAccess = obj.value(QStringLiteral("access_token")).toString();
        if (!ok || newAccess.isEmpty())
        {
            done(false);
            return;
        }
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        const qint64 exp = QDateTime::currentSecsSinceEpoch() + (expiresIn > 0 ? expiresIn : 3600);
        saveUpdatedToken(newAccess, newRefresh, exp);
        done(true);
    });
}

void GoogleWorkspace::refreshTasks()
{
    loadOAuthState();
    if (!m_tasksEnabled)
    {
        return;
    }
    setTasksLoading(true);
    setTasksError(QString());

    m_taskBatchId += 1;
    const int currentBatch = m_taskBatchId;
    m_pendingTaskProviders = (m_googleTasksEnabled ? 1 : 0) + (m_msTasksEnabled ? 1 : 0);
    m_pendingLists = 0;
    m_succeededLists = 0;
    m_batchLists.clear();
    m_batchTasks.clear();
    m_taskErrors.clear();

    if (m_googleTasksEnabled)
    {
        ensureValidToken([this, currentBatch](bool ok) {
            if (currentBatch != m_taskBatchId) return;
            if (!ok)
            {
                m_taskErrors.append(QStringLiteral("Google Tasks token error"));
                m_pendingTaskProviders -= 1;
                maybeFinalizeTasksBatch(currentBatch);
                return;
            }
            fetchTaskLists(currentBatch);
        });
    }
    if (m_msTasksEnabled)
    {
        fetchMicrosoftTaskLists(currentBatch);
    }
}

void GoogleWorkspace::fetchTaskLists(int batchId)
{
    QNetworkRequest req{QUrl(QStringLiteral("https://tasks.googleapis.com/tasks/v1/users/@me/lists?maxResults=10"))};
    req.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();
        if (batchId != m_taskBatchId) return;

        if (!ok)
        {
            m_taskErrors.append(status == 401 || status == 403 ? QStringLiteral("Google Tasks permission denied")
                                                               : QStringLiteral("Could not load Google task lists"));
            m_pendingTaskProviders -= 1;
            maybeFinalizeTasksBatch(batchId);
            return;
        }

        auto lists = GoogleWorkspaceUtil::parseTaskListsJson(raw);
        if (lists.isEmpty())
        {
            lists.append({QStringLiteral("@default"), QStringLiteral("My Tasks")});
        }
        if (lists.size() > kMaxTaskLists) lists = lists.mid(0, kMaxTaskLists);

        m_batchLists.append(lists);
        m_pendingLists += lists.size();
        m_pendingTaskProviders -= 1;
        for (const auto& list : lists)
        {
            fetchTasksForList(batchId, list);
        }
        maybeFinalizeTasksBatch(batchId);
    });
}

void GoogleWorkspace::fetchMicrosoftTaskLists(int batchId)
{
    m_msTokenStore.ensureValidToken(m_network, [this, batchId](bool ok, const QString& accessToken, const QString&) {
        if (batchId != m_taskBatchId) return;
        if (!ok)
        {
            m_taskErrors.append(QStringLiteral("Microsoft To Do token error"));
            m_pendingTaskProviders -= 1;
            maybeFinalizeTasksBatch(batchId);
            return;
        }

        QNetworkRequest req{QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/todo/lists?$top=20"))};
        req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
        req.setTransferTimeout(12000);
        QNetworkReply* reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, accessToken]() {
            const QByteArray raw = reply->readAll();
            const bool netOk = (reply->error() == QNetworkReply::NoError);
            reply->deleteLater();
            if (batchId != m_taskBatchId) return;
            if (!netOk)
            {
                m_taskErrors.append(QStringLiteral("Could not load Microsoft To Do lists"));
                m_pendingTaskProviders -= 1;
                maybeFinalizeTasksBatch(batchId);
                return;
            }

            auto lists = GoogleWorkspaceUtil::parseMicrosoftTaskListsJson(raw);
            if (lists.size() > kMaxTaskLists) lists = lists.mid(0, kMaxTaskLists);
            m_batchLists.append(lists);
            m_pendingLists += lists.size();
            m_pendingTaskProviders -= 1;
            for (const auto& list : lists)
            {
                fetchMicrosoftTasksForList(batchId, list, accessToken);
            }
            maybeFinalizeTasksBatch(batchId);
        });
    });
}

void GoogleWorkspace::fetchTasksForList(int batchId, const GoogleWorkspaceUtil::TaskListItem& list)
{
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(list.id));
    const QUrl url(QStringLiteral("https://tasks.googleapis.com/tasks/v1/lists/%1/tasks"
                                  "?showCompleted=false&showHidden=false&maxResults=40")
                       .arg(encoded));
    QNetworkRequest req{url};
    req.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, list]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();
        if (batchId != m_taskBatchId) return;
        if (ok)
        {
            m_succeededLists += 1;
            m_batchTasks.append(GoogleWorkspaceUtil::parseTasksJson(raw, list.id, list.title, QDate::currentDate()));
        }
        m_pendingLists -= 1;
        maybeFinalizeTasksBatch(batchId);
    });
}

void GoogleWorkspace::fetchMicrosoftTasksForList(int batchId, const GoogleWorkspaceUtil::TaskListItem& list,
                                                 const QString& accessToken)
{
    const QString rawId = list.id.mid(3); // strip "ms:"
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(rawId));
    const QUrl url(QStringLiteral("https://graph.microsoft.com/v1.0/me/todo/lists/%1/tasks"
                                  "?$filter=status ne 'completed'&$top=40")
                       .arg(encoded));
    QNetworkRequest req{url};
    req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, list]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();
        if (batchId != m_taskBatchId) return;
        if (ok)
        {
            m_succeededLists += 1;
            m_batchTasks.append(
                GoogleWorkspaceUtil::parseMicrosoftTasksJson(raw, list.id, list.title, QDate::currentDate()));
        }
        m_pendingLists -= 1;
        maybeFinalizeTasksBatch(batchId);
    });
}

void GoogleWorkspace::maybeFinalizeTasksBatch(int batchId)
{
    if (batchId != m_taskBatchId) return;
    if (m_pendingTaskProviders <= 0 && m_pendingLists <= 0)
    {
        finalizeTasksBatch();
    }
}

void GoogleWorkspace::finalizeTasksBatch()
{
    setTasksLoading(false);
    if (m_succeededLists == 0)
    {
        setTasksError(m_taskErrors.isEmpty() ? QStringLiteral("Could not load tasks")
                                             : m_taskErrors.join(QStringLiteral(" · ")));
        return;
    }

    m_parsedLists = m_batchLists;
    std::sort(m_batchTasks.begin(), m_batchTasks.end(),
              [](const GoogleWorkspaceUtil::TaskItem& a, const GoogleWorkspaceUtil::TaskItem& b) {
                  if (a.overdue != b.overdue) return a.overdue;
                  const bool aHasDue = !a.dueDate.isEmpty();
                  const bool bHasDue = !b.dueDate.isEmpty();
                  if (aHasDue != bHasDue) return aHasDue;
                  if (aHasDue && a.dueDate != b.dueDate) return a.dueDate < b.dueDate;
                  return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
              });

    m_parsedTasks = m_batchTasks;
    rebuildTasks();
}

void GoogleWorkspace::rebuildTasks()
{
    QVariantList lists;
    for (const auto& l : m_parsedLists)
    {
        lists.append(QVariantMap{
            {QStringLiteral("id"), l.id},
            {QStringLiteral("title"), l.title},
        });
    }
    QVariantList items;
    for (const auto& t : m_parsedTasks)
    {
        items.append(QVariantMap{
            {QStringLiteral("id"), t.id},
            {QStringLiteral("listId"), t.listId},
            {QStringLiteral("listTitle"), t.listTitle},
            {QStringLiteral("title"), t.title},
            {QStringLiteral("notes"), t.notes},
            {QStringLiteral("dueDate"), t.dueDate},
            {QStringLiteral("dueLabel"), t.dueLabel},
            {QStringLiteral("overdue"), t.overdue},
            {QStringLiteral("webViewLink"), t.webViewLink},
        });
    }
    m_taskLists = lists;
    m_tasks = items;
    emit tasksChanged();
}

void GoogleWorkspace::completeTask(const QString& listId, const QString& taskId)
{
    if (!m_tasksEnabled || listId.isEmpty() || taskId.isEmpty())
    {
        return;
    }

    // Optimistic removal so the UI feels instant.
    for (int i = 0; i < m_parsedTasks.size(); ++i)
    {
        if (m_parsedTasks[i].listId == listId && m_parsedTasks[i].id == taskId)
        {
            m_parsedTasks.removeAt(i);
            rebuildTasks();
            break;
        }
    }

    if (listId.startsWith(QLatin1String("ms:")))
    {
        const QString rawList = listId.mid(3);
        m_msTokenStore.ensureValidToken(m_network, [this, rawList, taskId](bool ok, const QString& accessToken, const QString&) {
            if (!ok) { refreshTasks(); return; }
            const QString encList = QString::fromLatin1(QUrl::toPercentEncoding(rawList));
            const QString encTask = QString::fromLatin1(QUrl::toPercentEncoding(taskId));
            QNetworkRequest req{QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/todo/lists/%1/tasks/%2").arg(encList, encTask))};
            req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            req.setTransferTimeout(12000);
            QNetworkReply* reply = m_network.sendCustomRequest(req, "PATCH", "{\"status\":\"completed\"}");
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                const bool netOk = (reply->error() == QNetworkReply::NoError);
                reply->deleteLater();
                if (!netOk) { setTasksError(QStringLiteral("Could not complete task")); refreshTasks(); }
            });
        });
        return;
    }

    ensureValidToken([this, listId, taskId](bool ok) {
        if (!ok)
        {
            refreshTasks();
            return;
        }
        const QString encList = QString::fromLatin1(QUrl::toPercentEncoding(listId));
        const QString encTask = QString::fromLatin1(QUrl::toPercentEncoding(taskId));
        QNetworkRequest req{
            QUrl(QStringLiteral("https://tasks.googleapis.com/tasks/v1/lists/%1/tasks/%2").arg(encList, encTask))};
        req.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setTransferTimeout(12000);

        QNetworkReply* reply = m_network.sendCustomRequest(req, "PATCH", "{\"status\":\"completed\"}");
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            const bool netOk = (reply->error() == QNetworkReply::NoError);
            reply->deleteLater();
            if (!netOk)
            {
                setTasksError(QStringLiteral("Could not complete task"));
                refreshTasks();
            }
        });
    });
}

void GoogleWorkspace::createTask(const QString& listId, const QString& title, const QString& dueDateIso)
{
    if (!m_tasksEnabled)
    {
        emit taskCreated(false, QStringLiteral("Google Tasks is not connected."));
        return;
    }
    if (title.trimmed().isEmpty())
    {
        emit taskCreated(false, QStringLiteral("Enter a reminder title."));
        return;
    }

    const QString targetList = listId.trimmed().isEmpty()
                                   ? (m_googleTasksEnabled ? QStringLiteral("@default")
                                                           : (!m_parsedLists.isEmpty() ? m_parsedLists.first().id : QString()))
                                   : listId.trimmed();
    if (targetList.startsWith(QLatin1String("ms:")))
    {
        const QString rawList = targetList.mid(3);
        const QByteArray payload = GoogleWorkspaceUtil::buildMicrosoftCreateTaskPayload(title, dueDateIso);
        m_msTokenStore.ensureValidToken(m_network, [this, rawList, payload](bool ok, const QString& accessToken, const QString&) {
            if (!ok)
            {
                emit taskCreated(false, QStringLiteral("Could not refresh Microsoft token."));
                return;
            }
            const QString encList = QString::fromLatin1(QUrl::toPercentEncoding(rawList));
            QNetworkRequest req{QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/todo/lists/%1/tasks").arg(encList))};
            req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            req.setTransferTimeout(12000);
            QNetworkReply* reply = m_network.post(req, payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                const bool netOk = (reply->error() == QNetworkReply::NoError);
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                reply->deleteLater();
                if (netOk && status >= 200 && status < 300)
                {
                    emit taskCreated(true, QStringLiteral("Reminder added."));
                    refreshTasks();
                }
                else
                {
                    emit taskCreated(false, QStringLiteral("Failed to add reminder (HTTP %1).").arg(status));
                }
            });
        });
        return;
    }
    const QByteArray payload = GoogleWorkspaceUtil::buildCreateTaskPayload(title, dueDateIso);

    ensureValidToken([this, targetList, payload](bool ok) {
        if (!ok)
        {
            emit taskCreated(false, QStringLiteral("Could not refresh Google token."));
            return;
        }
        const QString encList = QString::fromLatin1(QUrl::toPercentEncoding(targetList));
        QNetworkRequest req{
            QUrl(QStringLiteral("https://tasks.googleapis.com/tasks/v1/lists/%1/tasks").arg(encList))};
        req.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setTransferTimeout(12000);

        QNetworkReply* reply = m_network.post(req, payload);
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            const bool netOk = (reply->error() == QNetworkReply::NoError);
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            reply->deleteLater();
            if (netOk && status >= 200 && status < 300)
            {
                emit taskCreated(true, QStringLiteral("Reminder added."));
                refreshTasks();
            }
            else
            {
                emit taskCreated(false, QStringLiteral("Failed to add reminder (HTTP %1).").arg(status));
            }
        });
    });
}

void GoogleWorkspace::refreshContacts()
{
    loadOAuthState();
    if (!m_contactsEnabled)
    {
        return;
    }
    setContactsLoading(true);
    setContactsError(QString());

    m_contactBatchId += 1;
    const int currentBatch = m_contactBatchId;
    m_pendingContactProviders = (m_googleContactsEnabled ? 1 : 0) + (m_msContactsEnabled ? 1 : 0);
    m_succeededContactProviders = 0;
    m_batchContacts.clear();
    m_contactErrors.clear();

    if (m_googleContactsEnabled)
    {
        ensureValidToken([this, currentBatch](bool ok) {
            if (currentBatch != m_contactBatchId) return;
            if (!ok)
            {
                m_contactErrors.append(QStringLiteral("Google Contacts token error"));
                m_pendingContactProviders -= 1;
                maybeFinalizeContactsBatch(currentBatch);
                return;
            }
            fetchContacts(currentBatch);
        });
    }
    if (m_msContactsEnabled)
    {
        fetchMicrosoftContacts(currentBatch);
    }
}

void GoogleWorkspace::fetchContacts(int batchId)
{
    const QUrl url(
        QStringLiteral("https://people.googleapis.com/v1/people/me/connections"
                       "?personFields=names,emailAddresses,phoneNumbers,memberships"
                       "&pageSize=100&sortOrder=FIRST_NAME_ASCENDING"));
    QNetworkRequest req{url};
    req.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();
        if (batchId != m_contactBatchId) return;
        if (ok)
        {
            m_succeededContactProviders += 1;
            m_batchContacts.append(GoogleWorkspaceUtil::parseContactsJson(raw));
        }
        else
        {
            m_contactErrors.append(status == 401 || status == 403 ? QStringLiteral("Google Contacts permission denied")
                                                                  : QStringLiteral("Could not load Google contacts"));
        }
        m_pendingContactProviders -= 1;
        maybeFinalizeContactsBatch(batchId);
    });
}

void GoogleWorkspace::fetchMicrosoftContacts(int batchId)
{
    m_msTokenStore.ensureValidToken(m_network, [this, batchId](bool ok, const QString& accessToken, const QString&) {
        if (batchId != m_contactBatchId) return;
        if (!ok)
        {
            m_contactErrors.append(QStringLiteral("Microsoft Contacts token error"));
            m_pendingContactProviders -= 1;
            maybeFinalizeContactsBatch(batchId);
            return;
        }
        const QUrl url(QStringLiteral("https://graph.microsoft.com/v1.0/me/contacts?$top=100"));
        QNetworkRequest req{url};
        req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
        req.setTransferTimeout(12000);
        QNetworkReply* reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, batchId]() {
            const QByteArray raw = reply->readAll();
            const bool netOk = (reply->error() == QNetworkReply::NoError);
            reply->deleteLater();
            if (batchId != m_contactBatchId) return;
            if (netOk)
            {
                m_succeededContactProviders += 1;
                m_batchContacts.append(GoogleWorkspaceUtil::parseMicrosoftContactsJson(raw));
            }
            else
            {
                m_contactErrors.append(QStringLiteral("Could not load Microsoft contacts"));
            }
            m_pendingContactProviders -= 1;
            maybeFinalizeContactsBatch(batchId);
        });
    });
}

void GoogleWorkspace::maybeFinalizeContactsBatch(int batchId)
{
    if (batchId != m_contactBatchId || m_pendingContactProviders > 0) return;
    setContactsLoading(false);
    if (m_succeededContactProviders == 0)
    {
        setContactsError(m_contactErrors.isEmpty() ? QStringLiteral("Could not load contacts")
                                                   : m_contactErrors.join(QStringLiteral(" · ")));
        return;
    }

    std::sort(m_batchContacts.begin(), m_batchContacts.end(),
              [](const GoogleWorkspaceUtil::ContactItem& a, const GoogleWorkspaceUtil::ContactItem& b) {
                  if (a.starred != b.starred) return a.starred;
                  return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
              });

    QVariantList out;
    out.reserve(m_batchContacts.size());
    for (const auto& c : m_batchContacts)
    {
        out.append(QVariantMap{
            {QStringLiteral("resourceId"), c.resourceId},
            {QStringLiteral("name"), c.name},
            {QStringLiteral("initials"), c.initials},
            {QStringLiteral("color"), c.color},
            {QStringLiteral("email"), c.email},
            {QStringLiteral("phone"), c.phone},
            {QStringLiteral("starred"), c.starred},
            {QStringLiteral("webUrl"), c.webUrl},
        });
    }
    m_contacts = out;
    emit contactsChanged();
}

void GoogleWorkspace::copyText(const QString& text) const
{
    if (text.isEmpty())
    {
        return;
    }
    if (QClipboard* cb = QGuiApplication::clipboard())
    {
        cb->setText(text);
    }
}
