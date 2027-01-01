#include "google-calendar.hpp"
#include "secret-store.hpp"

#include <QDBusInterface>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTime>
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
const char* const kDefaultColor = "#0a84ff";
const char* const kDefaultMsColor = "#0078d4";
constexpr int kPollIntervalMs = 5 * 60 * 1000;
constexpr int kReminderIntervalMs = 60 * 1000;
constexpr int kMaxCalendars = 8;
constexpr int kMaxSpanDays = 60;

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

namespace GoogleCalendarUtil
{

QList<CalendarEvent> parseMicrosoftEventsJson(const QByteArray& raw, const QString& calendarId,
                                                const QString& calendarColor)
{
    QList<CalendarEvent> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }

    const QString fallbackColor = calendarColor.trimmed().isEmpty() ? QLatin1String(kDefaultMsColor) : calendarColor;
    const QJsonArray items = doc.object().value(QStringLiteral("value")).toArray();

    for (const QJsonValue& val : items)
    {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        if (obj.value(QStringLiteral("isCancelled")).toBool(false)) continue;

        CalendarEvent ev;
        ev.id = obj.value(QStringLiteral("id")).toString();
        ev.calendarId = calendarId;
        ev.title = obj.value(QStringLiteral("subject")).toString().trimmed();
        if (ev.title.isEmpty()) ev.title = QStringLiteral("(No title)");
        ev.location = obj.value(QStringLiteral("location")).toObject().value(QStringLiteral("displayName")).toString().trimmed();
        ev.htmlLink = obj.value(QStringLiteral("webLink")).toString().trimmed();
        ev.color = fallbackColor;

        const QJsonObject startObj = obj.value(QStringLiteral("start")).toObject();
        const QJsonObject endObj = obj.value(QStringLiteral("end")).toObject();
        const QString startStr = startObj.value(QStringLiteral("dateTime")).toString().trimmed();
        const QString endStr = endObj.value(QStringLiteral("dateTime")).toString().trimmed();
        const bool isAllDay = obj.value(QStringLiteral("isAllDay")).toBool(false);

        if (isAllDay)
        {
            const QDate startDate = QDate::fromString(startStr.left(10), QStringLiteral("yyyy-MM-dd"));
            if (!startDate.isValid()) continue;
            const QDate parsedEnd = QDate::fromString(endStr.left(10), QStringLiteral("yyyy-MM-dd"));
            const QDate endDate = (parsedEnd.isValid() && parsedEnd > startDate) ? parsedEnd.addDays(-1) : startDate;
            ev.allDay = true;
            ev.startDateKey = startDate.toString(QStringLiteral("yyyy-MM-dd"));
            ev.endDateKey = endDate.toString(QStringLiteral("yyyy-MM-dd"));
            ev.startEpoch = startDate.startOfDay().toSecsSinceEpoch();
            ev.endEpoch = endDate.addDays(1).startOfDay().toSecsSinceEpoch();
            ev.timeLabel = QStringLiteral("All day");
        }
        else
        {
            auto parseUtc = [](const QString& s) -> QDateTime {
                QDateTime dt = QDateTime::fromString(s, Qt::ISODateWithMs);
                if (!dt.isValid()) dt = QDateTime::fromString(s, Qt::ISODate);
                if (dt.isValid() && dt.timeSpec() == Qt::LocalTime)
                {
                    dt = QDateTime(dt.date(), dt.time(), QTimeZone::UTC);
                }
                return dt.toLocalTime();
            };
            const QDateTime startDt = parseUtc(startStr);
            if (!startDt.isValid()) continue;
            QDateTime endDt = parseUtc(endStr);
            if (!endDt.isValid() || endDt <= startDt) endDt = startDt.addSecs(3600);
            ev.allDay = false;
            ev.startEpoch = startDt.toSecsSinceEpoch();
            ev.endEpoch = endDt.toSecsSinceEpoch();
            ev.startDateKey = startDt.date().toString(QStringLiteral("yyyy-MM-dd"));
            QDate endDay = endDt.date();
            if (endDay > startDt.date() && endDt.time() == QTime(0, 0, 0)) endDay = endDay.addDays(-1);
            if (endDay < startDt.date()) endDay = startDt.date();
            ev.endDateKey = endDay.toString(QStringLiteral("yyyy-MM-dd"));
            ev.timeLabel = startDt.toString(QStringLiteral("h:mm AP"));
        }
        out.append(ev);
    }
    return out;
}

QByteArray buildMicrosoftQuickAddPayload(const QString& title, const QString& dateIso, const QString& startTimeHHMM,
                                         int durationMinutes, const QTimeZone& tz)
{
    const QDate date = QDate::fromString(dateIso.trimmed(), QStringLiteral("yyyy-MM-dd"));
    QJsonObject obj;
    obj.insert(QStringLiteral("subject"), title.trimmed());
    const QString tTrim = startTimeHHMM.trimmed();
    if (tTrim.isEmpty())
    {
        obj.insert(QStringLiteral("isAllDay"), true);
        obj.insert(QStringLiteral("start"), QJsonObject{
            {QStringLiteral("dateTime"), date.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00")},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
        obj.insert(QStringLiteral("end"), QJsonObject{
            {QStringLiteral("dateTime"), date.addDays(1).toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00")},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
    }
    else
    {
        QTime startTime = QTime::fromString(tTrim, QStringLiteral("HH:mm"));
        if (!startTime.isValid()) startTime = QTime::fromString(tTrim, QStringLiteral("H:mm"));
        if (!startTime.isValid()) startTime = QTime(9, 0);
        const int mins = qBound(15, durationMinutes, 24 * 60);
        const QTimeZone effTz = tz.isValid() ? tz : QTimeZone::systemTimeZone();
        const QDateTime startDt = QDateTime(date, startTime, effTz).toUTC();
        const QDateTime endDt = startDt.addSecs(mins * 60);
        obj.insert(QStringLiteral("isAllDay"), false);
        obj.insert(QStringLiteral("start"), QJsonObject{
            {QStringLiteral("dateTime"), startDt.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"))},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
        obj.insert(QStringLiteral("end"), QJsonObject{
            {QStringLiteral("dateTime"), endDt.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"))},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
    }
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QList<CalendarEvent> parseEventsJson(const QByteArray& raw, const QString& calendarId, const QString& calendarColor)
{
    QList<CalendarEvent> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }

    const QString fallbackColor = calendarColor.trimmed().isEmpty() ? QLatin1String(kDefaultColor) : calendarColor;
    const QJsonArray items = doc.object().value(QStringLiteral("items")).toArray();

    for (const QJsonValue& val : items)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        if (obj.value(QStringLiteral("status")).toString() == QLatin1String("cancelled"))
        {
            continue;
        }

        const QJsonObject startObj = obj.value(QStringLiteral("start")).toObject();
        const QJsonObject endObj = obj.value(QStringLiteral("end")).toObject();

        CalendarEvent ev;
        ev.id = obj.value(QStringLiteral("id")).toString();
        ev.calendarId = calendarId;
        ev.title = obj.value(QStringLiteral("summary")).toString().trimmed();
        if (ev.title.isEmpty())
        {
            ev.title = QStringLiteral("(No title)");
        }
        ev.location = obj.value(QStringLiteral("location")).toString().trimmed();
        const QString rawLink = obj.value(QStringLiteral("htmlLink")).toString().trimmed();
        ev.htmlLink = isSafeHttpUrl(QUrl(rawLink)) ? rawLink : QString();
        ev.color = fallbackColor;

        const QString startDateStr = startObj.value(QStringLiteral("date")).toString();
        const QString startDateTimeStr = startObj.value(QStringLiteral("dateTime")).toString();

        if (!startDateStr.isEmpty())
        {
            const QDate startDate = QDate::fromString(startDateStr, QStringLiteral("yyyy-MM-dd"));
            if (!startDate.isValid())
            {
                continue;
            }
            const QString endDateStr = endObj.value(QStringLiteral("date")).toString();
            QDate endDate = QDate::fromString(endDateStr, QStringLiteral("yyyy-MM-dd"));
            if (endDate.isValid() && endDate > startDate)
            {
                // Google's all-day end.date is exclusive.
                endDate = endDate.addDays(-1);
            }
            else
            {
                endDate = startDate;
            }

            ev.allDay = true;
            ev.startDateKey = startDate.toString(QStringLiteral("yyyy-MM-dd"));
            ev.endDateKey = endDate.toString(QStringLiteral("yyyy-MM-dd"));
            ev.startEpoch = startDate.startOfDay().toSecsSinceEpoch();
            ev.endEpoch = endDate.addDays(1).startOfDay().toSecsSinceEpoch();
            ev.timeLabel = QStringLiteral("All day");
        }
        else if (!startDateTimeStr.isEmpty())
        {
            const QDateTime startDt = QDateTime::fromString(startDateTimeStr, Qt::ISODate).toLocalTime();
            if (!startDt.isValid())
            {
                continue;
            }
            const QString endDateTimeStr = endObj.value(QStringLiteral("dateTime")).toString();
            QDateTime endDt = QDateTime::fromString(endDateTimeStr, Qt::ISODate).toLocalTime();
            if (!endDt.isValid() || endDt <= startDt)
            {
                endDt = startDt.addSecs(3600);
            }

            ev.allDay = false;
            ev.startEpoch = startDt.toSecsSinceEpoch();
            ev.endEpoch = endDt.toSecsSinceEpoch();
            ev.startDateKey = startDt.date().toString(QStringLiteral("yyyy-MM-dd"));

            QDate endDay = endDt.date();
            if (endDay > startDt.date() && endDt.time() == QTime(0, 0, 0))
            {
                endDay = endDay.addDays(-1);
            }
            ev.endDateKey = endDay.toString(QStringLiteral("yyyy-MM-dd"));
            ev.timeLabel = startDt.time().toString(QStringLiteral("h:mm AP"));
        }
        else
        {
            continue;
        }

        out.append(ev);
    }

    return out;
}

QStringList eventDateKeys(const CalendarEvent& ev)
{
    QStringList keys;
    const QDate start = QDate::fromString(ev.startDateKey, QStringLiteral("yyyy-MM-dd"));
    if (!start.isValid())
    {
        return keys;
    }
    QDate end = QDate::fromString(ev.endDateKey, QStringLiteral("yyyy-MM-dd"));
    if (!end.isValid() || end < start)
    {
        end = start;
    }

    int count = 0;
    for (QDate d = start; d <= end && count < kMaxSpanDays; d = d.addDays(1), ++count)
    {
        keys.append(d.toString(QStringLiteral("yyyy-MM-dd")));
    }
    return keys;
}

QByteArray buildQuickAddPayload(const QString& title, const QString& dateIso, const QString& startTimeHHMM,
                                int durationMinutes, const QTimeZone& tz)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("summary"), title.trimmed());

    const QDate date = QDate::fromString(dateIso.trimmed(), QStringLiteral("yyyy-MM-dd"));
    const QString timeStr = startTimeHHMM.trimmed();
    QTime time = QTime::fromString(timeStr, QStringLiteral("HH:mm"));
    if (!time.isValid())
    {
        time = QTime::fromString(timeStr, QStringLiteral("H:mm"));
    }

    QJsonObject startObj;
    QJsonObject endObj;
    if (timeStr.isEmpty() || !time.isValid())
    {
        startObj.insert(QStringLiteral("date"), date.toString(QStringLiteral("yyyy-MM-dd")));
        endObj.insert(QStringLiteral("date"), date.addDays(1).toString(QStringLiteral("yyyy-MM-dd")));
    }
    else
    {
        const QTimeZone zone = tz.isValid() ? tz : QTimeZone::systemTimeZone();
        const QDateTime startDt(date, time, zone);
        const int mins = std::max(5, durationMinutes);
        const QDateTime endDt = startDt.addSecs(static_cast<qint64>(mins) * 60);
        const QString tzId = QString::fromUtf8(zone.id());
        startObj.insert(QStringLiteral("dateTime"), startDt.toString(Qt::ISODate));
        if (!tzId.isEmpty())
        {
            startObj.insert(QStringLiteral("timeZone"), tzId);
        }
        endObj.insert(QStringLiteral("dateTime"), endDt.toString(Qt::ISODate));
        if (!tzId.isEmpty())
        {
            endObj.insert(QStringLiteral("timeZone"), tzId);
        }
    }

    obj.insert(QStringLiteral("start"), startObj);
    obj.insert(QStringLiteral("end"), endObj);
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QVariantMap buildDayDotsMap(const QList<CalendarEvent>& events)
{
    QMap<QString, QStringList> map;
    for (const CalendarEvent& ev : events)
    {
        const QString color = ev.color.isEmpty() ? QLatin1String(kDefaultColor) : ev.color;
        const QStringList days = eventDateKeys(ev);
        for (const QString& day : days)
        {
            QStringList& colors = map[day];
            if (colors.size() < 3 && !colors.contains(color))
            {
                colors.append(color);
            }
        }
    }

    QVariantMap out;
    for (auto it = map.constBegin(); it != map.constEnd(); ++it)
    {
        out.insert(it.key(), it.value());
    }
    return out;
}

} // namespace GoogleCalendarUtil

GoogleCalendar::GoogleCalendar(QObject* parent) : QObject(parent), m_msTokenStore(this)
{
    m_watchDebounce.setSingleShot(true);
    m_watchDebounce.setInterval(250);
    connect(&m_watchDebounce, &QTimer::timeout, this, [this]() {
        const bool wasEnabled = m_enabled;
        loadOAuthState();
        if (m_enabled && (!wasEnabled || m_parsedEvents.isEmpty()))
        {
            refresh();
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

    m_pollTimer.setInterval(kPollIntervalMs);
    connect(&m_pollTimer, &QTimer::timeout, this, &GoogleCalendar::refresh);

    m_reminderTimer.setInterval(kReminderIntervalMs);
    connect(&m_reminderTimer, &QTimer::timeout, this, &GoogleCalendar::checkReminders);

    loadOAuthState();
    if (m_enabled)
    {
        refresh();
    }
}

QString GoogleCalendar::oauthFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/google-oauth.json");
}

QString GoogleCalendar::msOAuthFilePath() const
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/microsoft-oauth.json");
}

void GoogleCalendar::setEnabled(bool value)
{
    if (m_enabled == value)
    {
        return;
    }
    m_enabled = value;
    emit enabledChanged();
    if (m_enabled)
    {
        m_pollTimer.start();
        m_reminderTimer.start();
    }
    else
    {
        m_pollTimer.stop();
        m_reminderTimer.stop();
        m_parsedEvents.clear();
        rebuildViews();
    }
}

void GoogleCalendar::setLoading(bool value)
{
    if (m_loading == value)
    {
        return;
    }
    m_loading = value;
    emit loadingChanged();
}

void GoogleCalendar::setError(const QString& value)
{
    if (m_error == value)
    {
        return;
    }
    m_error = value;
    emit errorChanged();
}

void GoogleCalendar::setAccountEmail(const QString& value)
{
    if (m_accountEmail == value)
    {
        return;
    }
    m_accountEmail = value;
    emit accountEmailChanged();
}

bool GoogleCalendar::loadOAuthState()
{
    m_googleEnabled = false;
    QString googleEmail;
    QFile file(oauthFilePath());
    if (file.exists() && file.open(QIODevice::ReadOnly))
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
            googleEmail = m_oauthJson.value(QStringLiteral("email")).toString().trimmed();

            const bool calFlag = m_oauthJson.value(QStringLiteral("calendar_enabled")).toBool(true);
            const bool hasToken = !m_refreshToken.isEmpty() || !m_accessToken.isEmpty();
            m_googleEnabled = calFlag && hasToken;
        }
    }
    else
    {
        m_oauthJson = QJsonObject();
        m_accessToken.clear();
        m_refreshToken.clear();
    }

    m_msTokenStore.reload();
    m_msEnabled = m_msTokenStore.calendarEnabled();
    const QString msEmail = m_msTokenStore.accountEmail();

    if (!googleEmail.isEmpty() && !msEmail.isEmpty())
    {
        setAccountEmail(QStringLiteral("%1 \u00B7 %2").arg(googleEmail, msEmail));
    }
    else
    {
        setAccountEmail(!googleEmail.isEmpty() ? googleEmail : msEmail);
    }

    setEnabled(m_googleEnabled || m_msEnabled);
    return m_enabled;
}

bool GoogleCalendar::saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch)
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

void GoogleCalendar::ensureValidToken(std::function<void(bool ok)> done)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_accessToken.isEmpty() && now < (m_expiryEpoch - 120))
    {
        done(true);
        return;
    }
    if (m_refreshToken.isEmpty() || m_clientId.isEmpty() || m_clientSecret.isEmpty())
    {
        setError(QStringLiteral("Sign in again in Internet Accounts"));
        done(false);
        return;
    }

    const QUrl tokenUrl(m_tokenUri.isEmpty() ? QLatin1String(kDefaultTokenUri) : m_tokenUri);
    const QString tokenHost = tokenUrl.host().toLower();
    if (!isSafeHttpsUrl(tokenUrl) ||
        (tokenHost != QLatin1String("oauth2.googleapis.com") &&
         tokenHost != QLatin1String("accounts.google.com")))
    {
        setError(QStringLiteral("Invalid OAuth token URL"));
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
            setError(QStringLiteral("Token refresh failed"));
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

void GoogleCalendar::refresh()
{
    loadOAuthState();
    if (!m_enabled)
    {
        return;
    }

    setLoading(true);
    setError(QString());
    m_batchId += 1;
    const int currentBatch = m_batchId;
    m_pendingProviders = (m_googleEnabled ? 1 : 0) + (m_msEnabled ? 1 : 0);
    m_pendingCalendars = 0;
    m_succeededCalendars = 0;
    m_batchEvents.clear();
    m_batchErrors.clear();

    if (m_googleEnabled)
    {
        ensureValidToken([this, currentBatch](bool ok) {
            if (currentBatch != m_batchId) return;
            if (!ok)
            {
                m_batchErrors.append(QStringLiteral("Google Calendar token error"));
                m_pendingProviders -= 1;
                maybeFinalizeBatch(currentBatch);
                return;
            }
            fetchCalendarList(currentBatch);
        });
    }
    if (m_msEnabled)
    {
        fetchMicrosoftCalendarList(currentBatch);
    }
}

void GoogleCalendar::fetchCalendarList(int batchId)
{
    QNetworkRequest req{QUrl(QStringLiteral("https://www.googleapis.com/calendar/v3/users/me/calendarList"))};
    req.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();
        if (batchId != m_batchId) return;

        QList<CalendarRef> cals;
        if (ok)
        {
            const QJsonArray items = QJsonDocument::fromJson(raw).object().value(QStringLiteral("items")).toArray();
            for (const QJsonValue& val : items)
            {
                const QJsonObject obj = val.toObject();
                if (!obj.value(QStringLiteral("selected")).toBool(true) ||
                    obj.value(QStringLiteral("hidden")).toBool(false))
                {
                    continue;
                }
                const QString id = obj.value(QStringLiteral("id")).toString();
                if (id.isEmpty()) continue;
                QString col = obj.value(QStringLiteral("backgroundColor")).toString();
                if (col.isEmpty()) col = QLatin1String(kDefaultColor);
                cals.append({id, col});
                if (cals.size() >= kMaxCalendars) break;
            }
        }
        else if (status == 401 || status == 403)
        {
            m_batchErrors.append(QStringLiteral("Google Calendar permission denied"));
            m_pendingProviders -= 1;
            maybeFinalizeBatch(batchId);
            return;
        }

        if (cals.isEmpty())
        {
            cals.append({QStringLiteral("primary"), QLatin1String(kDefaultColor)});
        }

        m_pendingCalendars += cals.size();
        m_pendingProviders -= 1;

        const QDate today = QDate::currentDate();
        const QDate minDate = QDate(today.year(), today.month(), 1).addDays(-7);
        const QDate maxDate = QDate(today.year(), today.month(), today.daysInMonth()).addDays(45);
        const QString timeMin =
            QDateTime(minDate, QTime(0, 0, 0), QTimeZone::UTC).toString(Qt::ISODate);
        const QString timeMax =
            QDateTime(maxDate, QTime(23, 59, 59), QTimeZone::UTC).toString(Qt::ISODate);

        for (const CalendarRef& cal : cals)
        {
            fetchEventsForCalendar(batchId, cal, timeMin, timeMax);
        }
        maybeFinalizeBatch(batchId);
    });
}

void GoogleCalendar::fetchMicrosoftCalendarList(int batchId)
{
    m_msTokenStore.ensureValidToken(m_network, [this, batchId](bool ok, const QString& accessToken, const QString&) {
        if (batchId != m_batchId) return;
        if (!ok)
        {
            m_batchErrors.append(QStringLiteral("Microsoft Calendar token error"));
            m_pendingProviders -= 1;
            maybeFinalizeBatch(batchId);
            return;
        }

        QNetworkRequest req{QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/calendars?$top=20&$select=id,hexColor"))};
        req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
        req.setTransferTimeout(12000);
        QNetworkReply* reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, accessToken]() {
            const QByteArray raw = reply->readAll();
            const bool netOk = (reply->error() == QNetworkReply::NoError);
            reply->deleteLater();
            if (batchId != m_batchId) return;
            if (!netOk)
            {
                m_batchErrors.append(QStringLiteral("Could not load Microsoft calendars"));
                m_pendingProviders -= 1;
                maybeFinalizeBatch(batchId);
                return;
            }

            QList<CalendarRef> cals;
            for (const QJsonValue& val : QJsonDocument::fromJson(raw).object().value(QStringLiteral("value")).toArray())
            {
                const QJsonObject obj = val.toObject();
                const QString id = obj.value(QStringLiteral("id")).toString();
                if (id.isEmpty()) continue;
                QString col = obj.value(QStringLiteral("hexColor")).toString();
                if (col.isEmpty()) col = QLatin1String(kDefaultMsColor);
                cals.append({id, col});
                if (cals.size() >= kMaxCalendars) break;
            }

            m_pendingCalendars += cals.size();
            m_pendingProviders -= 1;

            const QDate today = QDate::currentDate();
            const QDate minDate = QDate(today.year(), today.month(), 1).addDays(-7);
            const QDate maxDate = QDate(today.year(), today.month(), today.daysInMonth()).addDays(45);
            const QString timeMin = QDateTime(minDate, QTime(0, 0, 0), QTimeZone::UTC).toString(Qt::ISODate);
            const QString timeMax = QDateTime(maxDate, QTime(23, 59, 59), QTimeZone::UTC).toString(Qt::ISODate);

            for (const CalendarRef& cal : cals)
            {
                fetchMicrosoftEventsForCalendar(batchId, cal, timeMin, timeMax, accessToken);
            }
            maybeFinalizeBatch(batchId);
        });
    });
}

void GoogleCalendar::fetchEventsForCalendar(int batchId, const CalendarRef& cal, const QString& timeMin,
                                            const QString& timeMax)
{
    const QString encodedId = QString::fromLatin1(QUrl::toPercentEncoding(cal.id));
    QUrl url(QStringLiteral("https://www.googleapis.com/calendar/v3/calendars/%1/events").arg(encodedId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("singleEvents"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("orderBy"), QStringLiteral("startTime"));
    query.addQueryItem(QStringLiteral("timeMin"), timeMin);
    query.addQueryItem(QStringLiteral("timeMax"), timeMax);
    query.addQueryItem(QStringLiteral("maxResults"), QStringLiteral("100"));
    url.setQuery(query);

    QNetworkRequest req{url};
    req.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, cal]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();
        if (batchId != m_batchId) return;
        if (ok)
        {
            m_succeededCalendars += 1;
            m_batchEvents.append(GoogleCalendarUtil::parseEventsJson(raw, cal.id, cal.color));
        }
        m_pendingCalendars -= 1;
        maybeFinalizeBatch(batchId);
    });
}

void GoogleCalendar::fetchMicrosoftEventsForCalendar(int batchId, const CalendarRef& cal, const QString& timeMin,
                                                     const QString& timeMax, const QString& accessToken)
{
    const QString encodedId = QString::fromLatin1(QUrl::toPercentEncoding(cal.id));
    QUrl url(QStringLiteral("https://graph.microsoft.com/v1.0/me/calendars/%1/calendarView").arg(encodedId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("startDateTime"), timeMin);
    query.addQueryItem(QStringLiteral("endDateTime"), timeMax);
    query.addQueryItem(QStringLiteral("$top"), QStringLiteral("100"));
    query.addQueryItem(QStringLiteral("$select"), QStringLiteral("id,subject,location,webLink,start,end,isAllDay,isCancelled"));
    url.setQuery(query);

    QNetworkRequest req{url};
    req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    req.setRawHeader("Prefer", "outlook.timezone=\"UTC\"");
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, cal]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();
        if (batchId != m_batchId) return;
        if (ok)
        {
            m_succeededCalendars += 1;
            m_batchEvents.append(
                GoogleCalendarUtil::parseMicrosoftEventsJson(raw, QStringLiteral("ms:") + cal.id, cal.color));
        }
        m_pendingCalendars -= 1;
        maybeFinalizeBatch(batchId);
    });
}

void GoogleCalendar::maybeFinalizeBatch(int batchId)
{
    if (batchId != m_batchId) return;
    if (m_pendingProviders <= 0 && m_pendingCalendars <= 0)
    {
        finalizeBatch();
    }
}

void GoogleCalendar::finalizeBatch()
{
    setLoading(false);
    if (m_succeededCalendars == 0)
    {
        setError(m_batchErrors.isEmpty() ? QStringLiteral("Could not load calendar events")
                                         : m_batchErrors.join(QStringLiteral(" · ")));
        return;
    }

    QSet<QString> seen;
    QList<GoogleCalendarUtil::CalendarEvent> unique;
    for (const auto& ev : m_batchEvents)
    {
        const QString key = QStringLiteral("%1|%2|%3").arg(ev.calendarId, ev.id).arg(ev.startEpoch);
        if (seen.contains(key))
        {
            continue;
        }
        seen.insert(key);
        unique.append(ev);
    }

    std::sort(unique.begin(), unique.end(),
              [](const GoogleCalendarUtil::CalendarEvent& a, const GoogleCalendarUtil::CalendarEvent& b) {
                  if (a.startEpoch != b.startEpoch)
                  {
                      return a.startEpoch < b.startEpoch;
                  }
                  if (a.allDay != b.allDay)
                  {
                      return a.allDay;
                  }
                  return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
              });

    m_parsedEvents = unique;
    rebuildViews();
    checkReminders();
}

QVariantMap GoogleCalendar::eventToVariantMap(const GoogleCalendarUtil::CalendarEvent& ev) const
{
    return {
        {QStringLiteral("id"), ev.id},
        {QStringLiteral("calendarId"), ev.calendarId},
        {QStringLiteral("title"), ev.title},
        {QStringLiteral("location"), ev.location},
        {QStringLiteral("htmlLink"), ev.htmlLink},
        {QStringLiteral("color"), ev.color},
        {QStringLiteral("startEpoch"), ev.startEpoch},
        {QStringLiteral("endEpoch"), ev.endEpoch},
        {QStringLiteral("allDay"), ev.allDay},
        {QStringLiteral("startDateKey"), ev.startDateKey},
        {QStringLiteral("endDateKey"), ev.endDateKey},
        {QStringLiteral("timeLabel"), ev.timeLabel},
    };
}

void GoogleCalendar::rebuildViews()
{
    QVariantList all;
    QVariantList upcoming;
    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();

    all.reserve(m_parsedEvents.size());
    for (const auto& ev : m_parsedEvents)
    {
        const QVariantMap row = eventToVariantMap(ev);
        all.append(row);
        if (ev.endEpoch > nowSecs && upcoming.size() < 12)
        {
            upcoming.append(row);
        }
    }

    m_events = all;
    m_upcomingEvents = upcoming;
    m_dayDots = GoogleCalendarUtil::buildDayDotsMap(m_parsedEvents);
    emit eventsChanged();
}

QVariantList GoogleCalendar::eventsForDate(const QString& dateKey) const
{
    QVariantList out;
    if (dateKey.isEmpty())
    {
        return out;
    }
    for (const auto& ev : m_parsedEvents)
    {
        if (dateKey >= ev.startDateKey && dateKey <= ev.endDateKey)
        {
            out.append(eventToVariantMap(ev));
        }
    }
    return out;
}

void GoogleCalendar::createQuickEvent(const QString& title, const QString& dateIso, const QString& startTimeHHMM,
                                      int durationMinutes)
{
    if (!m_enabled)
    {
        emit quickEventCreated(false, QStringLiteral("Google Calendar is not connected."));
        return;
    }
    if (title.trimmed().isEmpty())
    {
        emit quickEventCreated(false, QStringLiteral("Enter an event title."));
        return;
    }
    const QDate date = QDate::fromString(dateIso.trimmed(), QStringLiteral("yyyy-MM-dd"));
    if (!date.isValid())
    {
        emit quickEventCreated(false, QStringLiteral("Invalid date."));
        return;
    }

    if (!m_googleEnabled && m_msEnabled)
    {
        const QByteArray payload = GoogleCalendarUtil::buildMicrosoftQuickAddPayload(
            title, dateIso, startTimeHHMM, durationMinutes, QTimeZone::systemTimeZone());
        m_msTokenStore.ensureValidToken(m_network, [this, payload](bool ok, const QString& accessToken, const QString&) {
            if (!ok)
            {
                emit quickEventCreated(false, QStringLiteral("Could not refresh Microsoft token."));
                return;
            }
            QNetworkRequest req{QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/events"))};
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
                    emit quickEventCreated(true, QStringLiteral("Event added."));
                    refresh();
                }
                else
                {
                    emit quickEventCreated(false, QStringLiteral("Failed to create event (HTTP %1).").arg(status));
                }
            });
        });
        return;
    }

    const QByteArray payload = GoogleCalendarUtil::buildQuickAddPayload(
        title, dateIso, startTimeHHMM, durationMinutes, QTimeZone::systemTimeZone());

    ensureValidToken([this, payload](bool ok) {
        if (!ok)
        {
            emit quickEventCreated(false, QStringLiteral("Could not refresh Google token."));
            return;
        }
        QNetworkRequest req{QUrl(QStringLiteral("https://www.googleapis.com/calendar/v3/calendars/primary/events"))};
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
                emit quickEventCreated(true, QStringLiteral("Event added."));
                refresh();
            }
            else
            {
                emit quickEventCreated(false, QStringLiteral("Failed to create event (HTTP %1).").arg(status));
            }
        });
    });
}

void GoogleCalendar::checkReminders()
{
    if (!m_enabled)
    {
        return;
    }
    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
    for (const auto& ev : m_parsedEvents)
    {
        if (ev.allDay)
        {
            continue;
        }
        const qint64 secsUntil = ev.startEpoch - nowSecs;
        if (secsUntil >= 60 && secsUntil <= 600)
        {
            const QString key = QStringLiteral("%1|%2|%3").arg(ev.calendarId, ev.id).arg(ev.startEpoch);
            if (m_notifiedKeys.contains(key))
            {
                continue;
            }
            m_notifiedKeys.insert(key);
            const qint64 mins = std::max<qint64>(1, (secsUntil + 30) / 60);
            const QString body = ev.location.isEmpty()
                                     ? QStringLiteral("Starts in %1 min (%2)").arg(mins).arg(ev.timeLabel)
                                     : QStringLiteral("Starts in %1 min (%2) · %3").arg(mins).arg(ev.timeLabel, ev.location);
            sendNotification(ev.title, body);
        }
    }
}

void GoogleCalendar::sendNotification(const QString& title, const QString& body)
{
    QDBusInterface iface(QStringLiteral("org.freedesktop.Notifications"),
                         QStringLiteral("/org/freedesktop/Notifications"),
                         QStringLiteral("org.freedesktop.Notifications"));
    if (!iface.isValid())
    {
        return;
    }
    iface.asyncCall(QStringLiteral("Notify"), QStringLiteral("Calendar"), static_cast<uint>(0),
                    QStringLiteral("office-calendar"), title, body, QStringList(), QVariantMap(), 8000);
}
