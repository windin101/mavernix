#include "calendar-api.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace
{

const char* const kCalendarBaseUrl = "https://www.googleapis.com/calendar/v3";
const char* const kDefaultColor = "#0a84ff";
constexpr int kMaxCalendars = 12;
constexpr int kMaxSpanDays = 120;

QNetworkRequest authorizedJsonRequest(const QUrl& url, const QString& accessToken)
{
    QNetworkRequest req{url};
    req.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(15000);
    return req;
}

bool eventMatchesQuery(const CalendarApiUtil::CalendarEvent& ev, const QString& needle)
{
    if (needle.isEmpty())
    {
        return true;
    }
    return ev.title.toLower().contains(needle) || ev.location.toLower().contains(needle) ||
           ev.description.toLower().contains(needle) || ev.calendarTitle.toLower().contains(needle);
}

} // namespace

namespace CalendarApiUtil
{

QList<CalendarInfo> parseCalendarListJson(const QByteArray& raw)
{
    QList<CalendarInfo> out;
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

        CalendarInfo info;
        info.id = id;
        const QString overrideTitle = obj.value(QStringLiteral("summaryOverride")).toString().trimmed();
        const QString summary = obj.value(QStringLiteral("summary")).toString().trimmed();
        info.title = !overrideTitle.isEmpty() ? overrideTitle : (!summary.isEmpty() ? summary : id);

        const QString color = obj.value(QStringLiteral("backgroundColor")).toString().trimmed();
        info.color = color.isEmpty() ? QLatin1String(kDefaultColor) : color;
        info.primary = obj.value(QStringLiteral("primary")).toBool(false);
        info.selected = obj.value(QStringLiteral("selected")).toBool(true);

        const QString role = obj.value(QStringLiteral("accessRole")).toString();
        info.writable = (role == QLatin1String("owner") || role == QLatin1String("writer"));
        out.append(info);
    }

    std::sort(out.begin(), out.end(), [](const CalendarInfo& a, const CalendarInfo& b) {
        if (a.primary != b.primary)
        {
            return a.primary;
        }
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QList<CalendarEvent> parseEventsJson(const QByteArray& raw, const CalendarInfo& cal)
{
    QList<CalendarEvent> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }

    const QString color = cal.color.trimmed().isEmpty() ? QLatin1String(kDefaultColor) : cal.color.trimmed();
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
        ev.calendarId = cal.id;
        ev.calendarTitle = cal.title;
        ev.title = obj.value(QStringLiteral("summary")).toString().trimmed();
        if (ev.title.isEmpty())
        {
            ev.title = QStringLiteral("(No title)");
        }
        ev.description = obj.value(QStringLiteral("description")).toString().trimmed();
        ev.location = obj.value(QStringLiteral("location")).toString().trimmed();
        ev.htmlLink = obj.value(QStringLiteral("htmlLink")).toString().trimmed();
        ev.color = color;
        ev.writable = cal.writable;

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
            const QDate parsedEnd = QDate::fromString(endDateStr, QStringLiteral("yyyy-MM-dd"));
            // Google's all-day end.date is exclusive.
            ev.endDate = (parsedEnd.isValid() && parsedEnd > startDate) ? parsedEnd.addDays(-1) : startDate;
            ev.startDate = startDate;
            ev.startDateTime = startDate.startOfDay();
            ev.endDateTime = ev.endDate.addDays(1).startOfDay();
            ev.allDay = true;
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
            ev.startDateTime = startDt;
            ev.endDateTime = endDt;
            ev.startDate = startDt.date();

            QDate endDay = endDt.date();
            if (endDay > startDt.date() && endDt.time() == QTime(0, 0, 0))
            {
                endDay = endDay.addDays(-1);
            }
            ev.endDate = endDay < ev.startDate ? ev.startDate : endDay;
            ev.timeLabel = startDt.toString(QStringLiteral("h:mm AP"));
        }
        else
        {
            continue;
        }

        out.append(ev);
    }

    return out;
}

bool eventSpansDate(const CalendarEvent& ev, const QDate& date)
{
    if (!date.isValid() || !ev.startDate.isValid() || !ev.endDate.isValid())
    {
        return false;
    }
    const QDate clampedEnd =
        ev.startDate.daysTo(ev.endDate) > kMaxSpanDays ? ev.startDate.addDays(kMaxSpanDays) : ev.endDate;
    return date >= ev.startDate && date <= clampedEnd;
}

QList<CalendarEvent> eventsForDate(const QList<CalendarEvent>& events, const QDate& date,
                                   const QSet<QString>& hiddenCalendarIds, const QString& query)
{
    const QString needle = query.trimmed().toLower();
    QList<CalendarEvent> out;
    for (const CalendarEvent& ev : events)
    {
        if (hiddenCalendarIds.contains(ev.calendarId))
        {
            continue;
        }
        if (!eventSpansDate(ev, date))
        {
            continue;
        }
        if (!eventMatchesQuery(ev, needle))
        {
            continue;
        }
        out.append(ev);
    }

    std::sort(out.begin(), out.end(), [](const CalendarEvent& a, const CalendarEvent& b) {
        if (a.allDay != b.allDay)
        {
            return a.allDay;
        }
        if (a.startDateTime != b.startDateTime)
        {
            return a.startDateTime < b.startDateTime;
        }
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QByteArray buildEventPayload(const QString& title, const QString& location, const QString& description,
                             bool allDay, const QDate& startDate, const QDate& endDate,
                             const QTime& startTime, const QTime& endTime, const QTimeZone& tz)
{
    QJsonObject obj;
    const QString trimmedTitle = title.trimmed();
    obj.insert(QStringLiteral("summary"), trimmedTitle.isEmpty() ? QStringLiteral("(No title)") : trimmedTitle);
    obj.insert(QStringLiteral("location"), location.trimmed());
    obj.insert(QStringLiteral("description"), description.trimmed());

    if (allDay)
    {
        const QDate safeEnd = (endDate.isValid() && endDate >= startDate) ? endDate : startDate;
        QJsonObject startObj;
        startObj.insert(QStringLiteral("date"), startDate.toString(QStringLiteral("yyyy-MM-dd")));
        QJsonObject endObj;
        endObj.insert(QStringLiteral("date"), safeEnd.addDays(1).toString(QStringLiteral("yyyy-MM-dd")));
        obj.insert(QStringLiteral("start"), startObj);
        obj.insert(QStringLiteral("end"), endObj);
    }
    else
    {
        const QTimeZone effectiveTz = tz.isValid() ? tz : QTimeZone::systemTimeZone();
        const QDateTime startDt(startDate, startTime.isValid() ? startTime : QTime(9, 0), effectiveTz);
        QDateTime endDt(endDate.isValid() ? endDate : startDate, endTime.isValid() ? endTime : QTime(10, 0),
                        effectiveTz);
        if (!endDt.isValid() || endDt <= startDt)
        {
            endDt = startDt.addSecs(3600);
        }
        const QString tzId = QString::fromUtf8(effectiveTz.id());
        QJsonObject startObj;
        startObj.insert(QStringLiteral("dateTime"), startDt.toString(Qt::ISODate));
        if (!tzId.isEmpty())
        {
            startObj.insert(QStringLiteral("timeZone"), tzId);
        }
        QJsonObject endObj;
        endObj.insert(QStringLiteral("dateTime"), endDt.toString(Qt::ISODate));
        if (!tzId.isEmpty())
        {
            endObj.insert(QStringLiteral("timeZone"), tzId);
        }
        obj.insert(QStringLiteral("start"), startObj);
        obj.insert(QStringLiteral("end"), endObj);
    }

    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

} // namespace CalendarApiUtil

CalendarClient::CalendarClient(QObject* parent) : QObject(parent), m_tokenStore(this)
{
}

void CalendarClient::refreshRange(const QDate& startDate, const QDate& endDate, bool force)
{
    if (!startDate.isValid() || !endDate.isValid())
    {
        return;
    }

    if (!force && !m_calendars.isEmpty() && m_rangeStart.isValid() && m_rangeEnd.isValid() &&
        startDate >= m_rangeStart && endDate <= m_rangeEnd)
    {
        return;
    }

    m_tokenStore.reload();
    if (!m_tokenStore.calendarEnabled())
    {
        m_calendars.clear();
        m_events.clear();
        m_rangeStart = QDate();
        m_rangeEnd = QDate();
        emit dataChanged();
        emit errorOccurred(m_tokenStore.hasToken()
                               ? QStringLiteral("Google Calendar is turned off in Internet Accounts.")
                               : QStringLiteral("Google account is not connected."));
        return;
    }

    m_rangeStart = startDate;
    m_rangeEnd = endDate;
    emit loadingChanged(true);
    emit statusChanged(QStringLiteral("Syncing calendars…"));

    const QString timeMin =
        QDateTime(startDate, QTime(0, 0, 0), QTimeZone::UTC).toString(Qt::ISODate);
    const QString timeMax =
        QDateTime(endDate.addDays(1), QTime(0, 0, 0), QTimeZone::UTC).toString(Qt::ISODate);

    m_tokenStore.ensureValidToken(
        m_network, [this, timeMin, timeMax](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit loadingChanged(false);
                emit errorOccurred(error);
                return;
            }

            const QUrl url(
                QStringLiteral("%1/users/me/calendarList?maxResults=50").arg(QLatin1String(kCalendarBaseUrl)));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.get(req);
            connect(reply, &QNetworkReply::finished, this, [this, reply, accessToken, timeMin, timeMax]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit loadingChanged(false);
                    emit errorOccurred(QStringLiteral("Failed to load calendars: %1").arg(reply->errorString()));
                    return;
                }

                QList<CalendarApiUtil::CalendarInfo> list = CalendarApiUtil::parseCalendarListJson(reply->readAll());
                if (list.size() > kMaxCalendars)
                {
                    list = list.mid(0, kMaxCalendars);
                }
                m_calendars = list;

                m_batchId += 1;
                const int batchId = m_batchId;
                m_batchEvents.clear();
                m_pendingCalendars = m_calendars.size();
                m_succeededCalendars = 0;

                if (m_calendars.isEmpty())
                {
                    m_events.clear();
                    emit loadingChanged(false);
                    emit dataChanged();
                    emit statusChanged(QStringLiteral("No calendars found."));
                    return;
                }

                for (const CalendarApiUtil::CalendarInfo& cal : m_calendars)
                {
                    fetchEventsForCalendar(batchId, cal, timeMin, timeMax);
                }
            });
        });
}

void CalendarClient::fetchEventsForCalendar(int batchId, const CalendarApiUtil::CalendarInfo& cal,
                                            const QString& timeMin, const QString& timeMax)
{
    const QString encodedId = QString::fromUtf8(QUrl::toPercentEncoding(cal.id));
    QUrl url(QStringLiteral("%1/calendars/%2/events").arg(QLatin1String(kCalendarBaseUrl), encodedId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("singleEvents"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("orderBy"), QStringLiteral("startTime"));
    query.addQueryItem(QStringLiteral("maxResults"), QStringLiteral("250"));
    query.addQueryItem(QStringLiteral("timeMin"), timeMin);
    query.addQueryItem(QStringLiteral("timeMax"), timeMax);
    url.setQuery(query);

    m_tokenStore.ensureValidToken(m_network, [this, batchId, cal, url](bool ok, const QString& accessToken,
                                                                       const QString&) {
        if (batchId != m_batchId)
        {
            return;
        }
        if (!ok)
        {
            m_pendingCalendars -= 1;
            if (m_pendingCalendars <= 0)
            {
                finalizeBatch();
            }
            return;
        }
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, cal]() {
            reply->deleteLater();
            if (batchId != m_batchId)
            {
                return;
            }
            if (reply->error() == QNetworkReply::NoError)
            {
                m_succeededCalendars += 1;
                m_batchEvents.append(CalendarApiUtil::parseEventsJson(reply->readAll(), cal));
            }
            m_pendingCalendars -= 1;
            if (m_pendingCalendars <= 0)
            {
                finalizeBatch();
            }
        });
    });
}

void CalendarClient::finalizeBatch()
{
    emit loadingChanged(false);
    if (m_succeededCalendars == 0 && !m_calendars.isEmpty())
    {
        emit errorOccurred(QStringLiteral("Could not load events from Google Calendar."));
        return;
    }
    m_events = m_batchEvents;
    emit dataChanged();
    emit statusChanged(QStringLiteral("Synced %1 events across %2 calendars.")
                           .arg(m_events.size())
                           .arg(m_calendars.size()));
}

void CalendarClient::createEvent(const QString& calendarId, const QByteArray& payload)
{
    if (calendarId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(
        m_network, [this, calendarId, payload](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QString encodedCal = QString::fromUtf8(QUrl::toPercentEncoding(calendarId));
            const QUrl url(
                QStringLiteral("%1/calendars/%2/events").arg(QLatin1String(kCalendarBaseUrl), encodedCal));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.post(req, payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not create event: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Event created."));
                refreshRange(m_rangeStart, m_rangeEnd, true);
            });
        });
}

void CalendarClient::updateEvent(const QString& calendarId, const QString& eventId, const QByteArray& payload)
{
    if (calendarId.isEmpty() || eventId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(
        m_network,
        [this, calendarId, eventId, payload](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QString encodedCal = QString::fromUtf8(QUrl::toPercentEncoding(calendarId));
            const QString encodedEv = QString::fromUtf8(QUrl::toPercentEncoding(eventId));
            const QUrl url(QStringLiteral("%1/calendars/%2/events/%3")
                               .arg(QLatin1String(kCalendarBaseUrl), encodedCal, encodedEv));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.sendCustomRequest(req, "PATCH", payload);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not update event: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Event updated."));
                refreshRange(m_rangeStart, m_rangeEnd, true);
            });
        });
}

void CalendarClient::deleteEvent(const QString& calendarId, const QString& eventId)
{
    if (calendarId.isEmpty() || eventId.isEmpty())
    {
        return;
    }
    m_tokenStore.ensureValidToken(
        m_network, [this, calendarId, eventId](bool ok, const QString& accessToken, const QString& error) {
            if (!ok)
            {
                emit errorOccurred(error);
                return;
            }
            const QString encodedCal = QString::fromUtf8(QUrl::toPercentEncoding(calendarId));
            const QString encodedEv = QString::fromUtf8(QUrl::toPercentEncoding(eventId));
            const QUrl url(QStringLiteral("%1/calendars/%2/events/%3")
                               .arg(QLatin1String(kCalendarBaseUrl), encodedCal, encodedEv));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.deleteResource(req);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not delete event: %1").arg(reply->errorString()));
                    return;
                }
                emit statusChanged(QStringLiteral("Event deleted."));
                refreshRange(m_rangeStart, m_rangeEnd, true);
            });
        });
}
