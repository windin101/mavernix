#include "google-calendar.hpp"
#include "oauth-common.hpp"

#include <QDBusInterface>
#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTime>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace
{

const char* const kDefaultColor = "#0a84ff";
const char* const kDefaultMsColor = "#0078d4";
constexpr int kPollIntervalMs = 5 * 60 * 1000;
constexpr int kReminderIntervalMs = 60 * 1000;
constexpr int kMaxCalendars = 8;
constexpr int kMaxSpanDays = 60;
constexpr qint64 kMaxApiResponseBytes = 10 * 1024 * 1024;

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
        const QString rawLink = obj.value(QStringLiteral("webLink")).toString().trimmed();
        ev.htmlLink = isSafeHttpUrl(QUrl(rawLink)) ? rawLink : QString();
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

GoogleCalendar::GoogleCalendar(QObject* parent)
    : QObject(parent), m_googleTokenStore(this), m_msTokenStore(this)
{
    auto onAccountChanged = [this]() {
        loadOAuthState();
        if (m_enabled)
        {
            refresh();
        }
    };
    connect(&m_googleTokenStore, &GoogleTokenStore::accountChanged, this, onAccountChanged);
    connect(&m_msTokenStore, &MicrosoftTokenStore::accountChanged, this, onAccountChanged);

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
    m_googleTokenStore.reload();
    m_googleEnabled = m_googleTokenStore.calendarEnabled();
    const QString googleEmail = m_googleTokenStore.accountEmail();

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
        m_googleTokenStore.ensureValidToken(
            m_network, [this, currentBatch](bool ok, const QString& accessToken, const QString& error) {
                if (currentBatch != m_batchId) return;
                if (!ok)
                {
                    m_batchErrors.append(error.isEmpty() ? QStringLiteral("Google Calendar token error") : error);
                    m_pendingProviders -= 1;
                    maybeFinalizeBatch(currentBatch);
                    return;
                }
                fetchCalendarList(currentBatch, accessToken);
            });
    }
    if (m_msEnabled)
    {
        fetchMicrosoftCalendarList(currentBatch);
    }
}

void GoogleCalendar::fetchCalendarList(int batchId, const QString& accessToken)
{
    QNetworkRequest req = OAuthCommon::makeHardenedRequest(
        QUrl(QStringLiteral("https://www.googleapis.com/calendar/v3/users/me/calendarList")), accessToken, 12000);

    QNetworkReply* reply = m_network.get(req);
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, accessToken]() {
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
            fetchEventsForCalendar(batchId, cal, timeMin, timeMax, accessToken);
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

        QNetworkRequest req = OAuthCommon::makeHardenedRequest(
            QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/calendars?$top=20&$select=id,hexColor")),
            accessToken, 12000);
        QNetworkReply* reply = m_network.get(req);
        OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
                                            const QString& timeMax, const QString& accessToken)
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

    QNetworkRequest req = OAuthCommon::makeHardenedRequest(url, accessToken, 12000);

    QNetworkReply* reply = m_network.get(req);
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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

    QNetworkRequest req = OAuthCommon::makeHardenedRequest(url, accessToken, 12000);
    req.setRawHeader("Prefer", "outlook.timezone=\"UTC\"");

    QNetworkReply* reply = m_network.get(req);
    OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
            QNetworkRequest req = OAuthCommon::makeHardenedRequest(
                QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/events")), accessToken, 12000);
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            QNetworkReply* reply = m_network.post(req, payload);
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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

    m_googleTokenStore.ensureValidToken(
        m_network, [this, payload](bool ok, const QString& accessToken, const QString&) {
            if (!ok)
            {
                emit quickEventCreated(false, QStringLiteral("Could not refresh Google token."));
                return;
            }
            QNetworkRequest req = OAuthCommon::makeHardenedRequest(
                QUrl(QStringLiteral("https://www.googleapis.com/calendar/v3/calendars/primary/events")), accessToken,
                12000);
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

            QNetworkReply* reply = m_network.post(req, payload);
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
                    QStringLiteral("office-calendar"), title, body.toHtmlEscaped(), QStringList(), QVariantMap(), 8000);
}
