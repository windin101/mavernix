#include "calendar-api.hpp"
#include "oauth-common.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <cstring>

namespace
{

const char* const kCalendarBaseUrl = "https://www.googleapis.com/calendar/v3";
const char* const kGraphCalendarBaseUrl = "https://graph.microsoft.com/v1.0/me";
const char* const kDefaultColor = "#0a84ff";
const char* const kDefaultMsColor = "#0078d4";
constexpr int kMaxCalendars = 12;
constexpr qint64 kMaxApiResponseBytes = 10 * 1024 * 1024;

QString mapMicrosoftNamedColor(const QString& name)
{
    const QString key = name.trimmed().toLower();
    if (key == QLatin1String("lightblue")) return QStringLiteral("#0a84ff");
    if (key == QLatin1String("lightgreen")) return QStringLiteral("#30d158");
    if (key == QLatin1String("lightorange")) return QStringLiteral("#ff9f0a");
    if (key == QLatin1String("lightgray")) return QStringLiteral("#8e8e93");
    if (key == QLatin1String("lightyellow")) return QStringLiteral("#ffd60a");
    if (key == QLatin1String("lightteal")) return QStringLiteral("#5ac8fa");
    if (key == QLatin1String("lightpink")) return QStringLiteral("#ff375f");
    if (key == QLatin1String("lightbrown")) return QStringLiteral("#ac8e68");
    if (key == QLatin1String("lightred")) return QStringLiteral("#ff453a");
    return QLatin1String(kDefaultMsColor);
}

QDateTime parseGraphDateTimeToLocal(const QString& raw, const QString& tzName)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
    {
        return QDateTime();
    }
    QDateTime dt = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
    if (!dt.isValid())
    {
        dt = QDateTime::fromString(trimmed, Qt::ISODate);
    }
    if (!dt.isValid())
    {
        return QDateTime();
    }
    if (dt.timeSpec() == Qt::LocalTime)
    {
        QTimeZone tz = QTimeZone::UTC;
        const QString tzClean = tzName.trimmed();
        if (!tzClean.isEmpty() && tzClean.compare(QLatin1String("UTC"), Qt::CaseInsensitive) != 0)
        {
            const QTimeZone candidate(tzClean.toUtf8());
            if (candidate.isValid())
            {
                tz = candidate;
            }
        }
        dt = QDateTime(dt.date(), dt.time(), tz);
    }
    return dt.toLocalTime();
}

QString normalizeValidRRule(const QString& rawRule);

QJsonObject rruleToGraphRecurrence(const QString& rawRule, const QDate& startDate)
{
    const QString valid = normalizeValidRRule(rawRule);
    if (valid.isEmpty() || !startDate.isValid())
    {
        return {};
    }
    const QString body = valid.mid(6); // strip "RRULE:"
    QString freq;
    int interval = 1;
    int count = 0;
    QDate untilDate;

    for (const QString& part : body.split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString k = part.left(eq).toUpper();
        const QString v = part.mid(eq + 1).toUpper();
        if (k == QLatin1String("FREQ")) freq = v;
        else if (k == QLatin1String("INTERVAL")) interval = qMax(1, v.toInt());
        else if (k == QLatin1String("COUNT")) count = qMax(0, v.toInt());
        else if (k == QLatin1String("UNTIL")) untilDate = QDate::fromString(v.left(8), QStringLiteral("yyyyMMdd"));
    }

    QJsonObject pattern;
    pattern.insert(QStringLiteral("interval"), interval);
    if (freq == QLatin1String("DAILY"))
    {
        pattern.insert(QStringLiteral("type"), QStringLiteral("daily"));
    }
    else if (freq == QLatin1String("WEEKLY"))
    {
        static const char* const kDays[] = {"monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"};
        const int dow = qBound(1, startDate.dayOfWeek(), 7);
        pattern.insert(QStringLiteral("type"), QStringLiteral("weekly"));
        pattern.insert(QStringLiteral("daysOfWeek"), QJsonArray{QLatin1String(kDays[dow - 1])});
    }
    else if (freq == QLatin1String("MONTHLY"))
    {
        pattern.insert(QStringLiteral("type"), QStringLiteral("absoluteMonthly"));
        pattern.insert(QStringLiteral("dayOfMonth"), startDate.day());
    }
    else if (freq == QLatin1String("YEARLY"))
    {
        pattern.insert(QStringLiteral("type"), QStringLiteral("absoluteYearly"));
        pattern.insert(QStringLiteral("dayOfMonth"), startDate.day());
        pattern.insert(QStringLiteral("month"), startDate.month());
    }
    else
    {
        return {};
    }

    QJsonObject range;
    range.insert(QStringLiteral("startDate"), startDate.toString(QStringLiteral("yyyy-MM-dd")));
    if (count > 0)
    {
        range.insert(QStringLiteral("type"), QStringLiteral("numbered"));
        range.insert(QStringLiteral("numberOfOccurrences"), count);
    }
    else if (untilDate.isValid())
    {
        range.insert(QStringLiteral("type"), QStringLiteral("endDate"));
        range.insert(QStringLiteral("endDate"), untilDate.toString(QStringLiteral("yyyy-MM-dd")));
    }
    else
    {
        range.insert(QStringLiteral("type"), QStringLiteral("noEnd"));
    }

    QJsonObject rec;
    rec.insert(QStringLiteral("pattern"), pattern);
    rec.insert(QStringLiteral("range"), range);
    return rec;
}
constexpr int kMaxSpanDays = 120;
constexpr int kMaxReminderMinutes = 40320;
constexpr int kMaxIcsBytes = 4 * 1024 * 1024;
constexpr int kMaxIcsEvents = 500;

QString normalizeValidRRule(const QString& rawRule)
{
    QString rule = rawRule.trimmed();
    if (rule.isEmpty())
    {
        return {};
    }
    if (rule.startsWith(QLatin1String("RRULE:"), Qt::CaseInsensitive))
    {
        rule = QStringLiteral("RRULE:") + rule.mid(6);
    }
    static const QRegularExpression kRRuleRe(QStringLiteral("^RRULE:[A-Za-z0-9;=,_-]+$"));
    return kRRuleRe.match(rule).hasMatch() ? rule : QString();
}

QString escapeIcsText(QString text)
{
    text.replace(QLatin1Char('\r'), QString());
    text.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    text.replace(QLatin1Char(';'), QStringLiteral("\\;"));
    text.replace(QLatin1Char(','), QStringLiteral("\\,"));
    text.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    return text;
}

QString unescapeIcsText(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\\') && i + 1 < text.size())
        {
            const QChar next = text.at(++i);
            if (next == QLatin1Char('n') || next == QLatin1Char('N'))
            {
                out.append(QLatin1Char('\n'));
            }
            else if (next == QLatin1Char(',') || next == QLatin1Char(';') || next == QLatin1Char('\\'))
            {
                out.append(next);
            }
            else
            {
                out.append(next);
            }
        }
        else
        {
            out.append(ch);
        }
    }
    return out;
}

bool parseIcsDateOrDateTime(const QString& params, const QString& value, bool& isAllDayOut,
                            QDate& dateOut, QDateTime& dateTimeOut, QTimeZone& tzOut)
{
    const QString v = value.trimmed();
    const bool explicitDate = params.contains(QLatin1String("VALUE=DATE"), Qt::CaseInsensitive) &&
                              !params.contains(QLatin1String("VALUE=DATE-TIME"), Qt::CaseInsensitive);
    if (explicitDate || v.size() == 8)
    {
        const QDate d = QDate::fromString(v.left(8), QStringLiteral("yyyyMMdd"));
        if (!d.isValid())
        {
            return false;
        }
        isAllDayOut = true;
        dateOut = d;
        dateTimeOut = d.startOfDay();
        tzOut = QTimeZone::systemTimeZone();
        return true;
    }

    isAllDayOut = false;
    QTimeZone tz = QTimeZone::systemTimeZone();
    QString clean = v;
    if (clean.endsWith(QLatin1Char('Z'), Qt::CaseInsensitive))
    {
        tz = QTimeZone::UTC;
        clean.chop(1);
    }
    else
    {
        static const QRegularExpression kTzRe(QStringLiteral("TZID=([^;:]+)"),
                                              QRegularExpression::CaseInsensitiveOption);
        const auto m = kTzRe.match(params);
        if (m.hasMatch())
        {
            const QTimeZone candidate(m.captured(1).trimmed().toUtf8());
            if (candidate.isValid())
            {
                tz = candidate;
            }
        }
    }

    const QDateTime naive = QDateTime::fromString(clean, QStringLiteral("yyyyMMddTHHmmss"));
    if (!naive.isValid())
    {
        return false;
    }
    QDateTime dt(naive.date(), naive.time(), tz);
    if (!dt.isValid())
    {
        return false;
    }
    dateOut = dt.date();
    dateTimeOut = dt.toLocalTime();
    tzOut = tz;
    return true;
}

int parseAlarmTriggerMinutes(const QString& value)
{
    static const QRegularExpression kTriggerRe(
        QStringLiteral("^-P(?:(\\d+)W)?(?:(\\d+)D)?(?:T(?:(\\d+)H)?(?:(\\d+)M)?)?$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = kTriggerRe.match(value.trimmed());
    if (!m.hasMatch())
    {
        return -1;
    }
    const int weeks = m.captured(1).toInt();
    const int days = m.captured(2).toInt();
    const int hours = m.captured(3).toInt();
    const int mins = m.captured(4).toInt();
    const qint64 total = qint64(weeks) * 10080 + qint64(days) * 1440 + qint64(hours) * 60 + qint64(mins);
    if (total < 0 || total > kMaxReminderMinutes)
    {
        return -1;
    }
    return static_cast<int>(total);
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

bool isLocalCalendarId(const QString& calendarId)
{
    return calendarId.startsWith(QLatin1String(kLocalCalendarPrefix));
}

QString makeLocalCalendarId(const QString& rawId)
{
    if (rawId.isEmpty()) return {};
    return isLocalCalendarId(rawId) ? rawId : (QLatin1String(kLocalCalendarPrefix) + rawId);
}

QString stripLocalCalendarPrefix(const QString& calendarId)
{
    return isLocalCalendarId(calendarId)
               ? calendarId.mid(static_cast<qsizetype>(std::strlen(kLocalCalendarPrefix)))
               : calendarId;
}

bool isMicrosoftCalendarId(const QString& calendarId)
{
    return calendarId.startsWith(QLatin1String(kMicrosoftCalendarPrefix));
}

QString makeMicrosoftCalendarId(const QString& rawId)
{
    if (rawId.isEmpty())
    {
        return {};
    }
    return isMicrosoftCalendarId(rawId) ? rawId : (QLatin1String(kMicrosoftCalendarPrefix) + rawId);
}

QString stripMicrosoftCalendarPrefix(const QString& calendarId)
{
    return isMicrosoftCalendarId(calendarId)
               ? calendarId.mid(static_cast<qsizetype>(std::strlen(kMicrosoftCalendarPrefix)))
               : calendarId;
}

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
        ev.timeZoneId = startObj.value(QStringLiteral("timeZone")).toString().trimmed();
        ev.recurringEventId = obj.value(QStringLiteral("recurringEventId")).toString().trimmed();

        const QJsonArray recArr = obj.value(QStringLiteral("recurrence")).toArray();
        for (const QJsonValue& rv : recArr)
        {
            const QString rule = rv.toString().trimmed();
            if (!rule.isEmpty())
            {
                ev.recurrence.append(rule);
            }
        }

        const QJsonObject remObj = obj.value(QStringLiteral("reminders")).toObject();
        ev.useDefaultReminders = remObj.value(QStringLiteral("useDefault")).toBool(true);
        const QJsonArray overrides = remObj.value(QStringLiteral("overrides")).toArray();
        if (!overrides.isEmpty())
        {
            QSet<int> seen;
            for (const QJsonValue& ov : overrides)
            {
                const int mins = ov.toObject().value(QStringLiteral("minutes")).toInt(-1);
                if (mins >= 0 && mins <= kMaxReminderMinutes && !seen.contains(mins))
                {
                    seen.insert(mins);
                    ev.reminderMinutes.append(mins);
                }
            }
            std::sort(ev.reminderMinutes.begin(), ev.reminderMinutes.end());
        }

        const QJsonArray attArr = obj.value(QStringLiteral("attendees")).toArray();
        for (const QJsonValue& av : attArr)
        {
            if (!av.isObject())
            {
                continue;
            }
            const QJsonObject ao = av.toObject();
            EventAttendee att;
            att.email = ao.value(QStringLiteral("email")).toString().trimmed();
            att.displayName = ao.value(QStringLiteral("displayName")).toString().trimmed();
            att.responseStatus = ao.value(QStringLiteral("responseStatus")).toString().trimmed();
            att.self = ao.value(QStringLiteral("self")).toBool(false);
            att.organizer = ao.value(QStringLiteral("organizer")).toBool(false);
            if (att.self && att.responseStatus == QLatin1String("needsAction"))
            {
                ev.hasPendingInvitation = true;
            }
            ev.attendees.append(att);
        }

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

QList<CalendarInfo> parseMicrosoftCalendarListJson(const QByteArray& raw)
{
    QList<CalendarInfo> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }
    const QJsonArray items = doc.object().value(QStringLiteral("value")).toArray();
    static const QRegularExpression kHexRe(QStringLiteral("^#[0-9a-fA-F]{6}$"));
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

        CalendarInfo info;
        info.id = makeMicrosoftCalendarId(rawId);
        info.provider = CalendarProvider::Microsoft;
        const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
        info.title = name.isEmpty() ? QStringLiteral("Calendar") : name;

        const QString hex = obj.value(QStringLiteral("hexColor")).toString().trimmed();
        info.color = kHexRe.match(hex).hasMatch()
                         ? hex
                         : mapMicrosoftNamedColor(obj.value(QStringLiteral("color")).toString());
        info.primary = obj.value(QStringLiteral("isDefaultCalendar")).toBool(false);
        info.selected = true;
        info.writable = obj.value(QStringLiteral("canEdit")).toBool(false);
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

QList<CalendarEvent> parseMicrosoftEventsJson(const QByteArray& raw, const CalendarInfo& cal)
{
    QList<CalendarEvent> out;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
    {
        return out;
    }

    const QString color = cal.color.trimmed().isEmpty() ? QLatin1String(kDefaultMsColor) : cal.color.trimmed();
    const QJsonArray items = doc.object().value(QStringLiteral("value")).toArray();

    for (const QJsonValue& val : items)
    {
        if (!val.isObject())
        {
            continue;
        }
        const QJsonObject obj = val.toObject();
        if (obj.value(QStringLiteral("isCancelled")).toBool(false))
        {
            continue;
        }

        CalendarEvent ev;
        ev.id = obj.value(QStringLiteral("id")).toString();
        ev.calendarId = cal.id;
        ev.calendarTitle = cal.title;
        ev.title = obj.value(QStringLiteral("subject")).toString().trimmed();
        if (ev.title.isEmpty())
        {
            ev.title = QStringLiteral("(No title)");
        }

        const QJsonObject bodyObj = obj.value(QStringLiteral("body")).toObject();
        const QString bodyType = bodyObj.value(QStringLiteral("contentType")).toString();
        const QString bodyContent = bodyObj.value(QStringLiteral("content")).toString().trimmed();
        if (bodyType.compare(QLatin1String("text"), Qt::CaseInsensitive) == 0 && !bodyContent.isEmpty())
        {
            ev.description = bodyContent;
        }
        else
        {
            ev.description = obj.value(QStringLiteral("bodyPreview")).toString().trimmed();
        }

        ev.location = obj.value(QStringLiteral("location")).toObject().value(QStringLiteral("displayName")).toString().trimmed();
        ev.htmlLink = obj.value(QStringLiteral("webLink")).toString().trimmed();
        ev.color = color;
        ev.writable = cal.writable;
        ev.recurringEventId = obj.value(QStringLiteral("seriesMasterId")).toString().trimmed();

        const bool isReminderOn = obj.value(QStringLiteral("isReminderOn")).toBool(false);
        const int remMins = obj.value(QStringLiteral("reminderMinutesBeforeStart")).toInt(-1);
        if (isReminderOn && remMins >= 0 && remMins <= kMaxReminderMinutes)
        {
            ev.useDefaultReminders = false;
            ev.reminderMinutes.append(remMins);
        }

        const QJsonArray attArr = obj.value(QStringLiteral("attendees")).toArray();
        for (const QJsonValue& av : attArr)
        {
            if (!av.isObject()) continue;
            const QJsonObject ao = av.toObject();
            const QJsonObject emailObj = ao.value(QStringLiteral("emailAddress")).toObject();
            EventAttendee att;
            att.email = emailObj.value(QStringLiteral("address")).toString().trimmed();
            att.displayName = emailObj.value(QStringLiteral("name")).toString().trimmed();
            const QString resp = ao.value(QStringLiteral("status")).toObject().value(QStringLiteral("response")).toString();
            if (resp == QLatin1String("accepted")) att.responseStatus = QStringLiteral("accepted");
            else if (resp == QLatin1String("declined")) att.responseStatus = QStringLiteral("declined");
            else if (resp == QLatin1String("tentativelyAccepted")) att.responseStatus = QStringLiteral("tentative");
            else att.responseStatus = QStringLiteral("needsAction");
            ev.attendees.append(att);
        }

        const QString myResp = obj.value(QStringLiteral("responseStatus")).toObject().value(QStringLiteral("response")).toString();
        if (myResp == QLatin1String("notResponded"))
        {
            ev.hasPendingInvitation = true;
        }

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
            // Microsoft Graph all-day end date is exclusive.
            ev.endDate = (parsedEnd.isValid() && parsedEnd > startDate) ? parsedEnd.addDays(-1) : startDate;
            ev.startDate = startDate;
            ev.startDateTime = startDate.startOfDay();
            ev.endDateTime = ev.endDate.addDays(1).startOfDay();
            ev.allDay = true;
            ev.timeLabel = QStringLiteral("All day");
        }
        else
        {
            const QDateTime startDt =
                parseGraphDateTimeToLocal(startStr, startObj.value(QStringLiteral("timeZone")).toString());
            if (!startDt.isValid()) continue;
            QDateTime endDt =
                parseGraphDateTimeToLocal(endStr, endObj.value(QStringLiteral("timeZone")).toString());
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

QByteArray buildEventPayload(const EventDraft& draft)
{
    QJsonObject obj;
    const QString trimmedTitle = draft.title.trimmed();
    obj.insert(QStringLiteral("summary"), trimmedTitle.isEmpty() ? QStringLiteral("(No title)") : trimmedTitle);
    obj.insert(QStringLiteral("location"), draft.location.trimmed());
    obj.insert(QStringLiteral("description"), draft.description.trimmed());

    if (draft.allDay)
    {
        const QDate safeEnd = (draft.endDate.isValid() && draft.endDate >= draft.startDate)
                                  ? draft.endDate
                                  : draft.startDate;
        QJsonObject startObj;
        startObj.insert(QStringLiteral("date"), draft.startDate.toString(QStringLiteral("yyyy-MM-dd")));
        QJsonObject endObj;
        endObj.insert(QStringLiteral("date"), safeEnd.addDays(1).toString(QStringLiteral("yyyy-MM-dd")));
        obj.insert(QStringLiteral("start"), startObj);
        obj.insert(QStringLiteral("end"), endObj);
    }
    else
    {
        const QTimeZone effectiveTz = draft.timeZone.isValid() ? draft.timeZone : QTimeZone::systemTimeZone();
        const QDateTime startDt(draft.startDate, draft.startTime.isValid() ? draft.startTime : QTime(9, 0),
                                effectiveTz);
        QDateTime endDt(draft.endDate.isValid() ? draft.endDate : draft.startDate,
                        draft.endTime.isValid() ? draft.endTime : QTime(10, 0), effectiveTz);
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

    const QString validRule = normalizeValidRRule(draft.recurrenceRule);
    if (!validRule.isEmpty())
    {
        obj.insert(QStringLiteral("recurrence"), QJsonArray{validRule});
    }

    if (draft.includeRemindersField)
    {
        QJsonObject remObj;
        if (draft.useDefaultReminders)
        {
            remObj.insert(QStringLiteral("useDefault"), true);
        }
        else
        {
            remObj.insert(QStringLiteral("useDefault"), false);
            QJsonArray overrides;
            QSet<int> seen;
            for (int rawMin : draft.reminderMinutes)
            {
                const int m = qBound(0, rawMin, kMaxReminderMinutes);
                if (seen.contains(m))
                {
                    continue;
                }
                seen.insert(m);
                QJsonObject ov;
                ov.insert(QStringLiteral("method"), QStringLiteral("popup"));
                ov.insert(QStringLiteral("minutes"), m);
                overrides.append(ov);
                if (overrides.size() >= 5)
                {
                    break;
                }
            }
            remObj.insert(QStringLiteral("overrides"), overrides);
        }
        obj.insert(QStringLiteral("reminders"), remObj);
    }

    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QByteArray buildEventPayload(const QString& title, const QString& location, const QString& description,
                             bool allDay, const QDate& startDate, const QDate& endDate,
                             const QTime& startTime, const QTime& endTime, const QTimeZone& tz)
{
    EventDraft draft;
    draft.title = title;
    draft.location = location;
    draft.description = description;
    draft.allDay = allDay;
    draft.startDate = startDate;
    draft.endDate = endDate;
    draft.startTime = startTime;
    draft.endTime = endTime;
    draft.timeZone = tz;
    draft.includeRemindersField = false;
    return buildEventPayload(draft);
}

QByteArray buildMicrosoftEventPayload(const EventDraft& draft)
{
    QJsonObject obj;
    const QString trimmedTitle = draft.title.trimmed();
    obj.insert(QStringLiteral("subject"), trimmedTitle.isEmpty() ? QStringLiteral("(No title)") : trimmedTitle);

    QJsonObject body;
    body.insert(QStringLiteral("contentType"), QStringLiteral("text"));
    body.insert(QStringLiteral("content"), draft.description.trimmed());
    obj.insert(QStringLiteral("body"), body);

    QJsonObject loc;
    loc.insert(QStringLiteral("displayName"), draft.location.trimmed());
    obj.insert(QStringLiteral("location"), loc);

    if (draft.allDay)
    {
        const QDate safeEnd = (draft.endDate.isValid() && draft.endDate >= draft.startDate)
                                  ? draft.endDate
                                  : draft.startDate;
        obj.insert(QStringLiteral("isAllDay"), true);
        obj.insert(QStringLiteral("start"), QJsonObject{
            {QStringLiteral("dateTime"), draft.startDate.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00")},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
        obj.insert(QStringLiteral("end"), QJsonObject{
            {QStringLiteral("dateTime"), safeEnd.addDays(1).toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T00:00:00")},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
    }
    else
    {
        obj.insert(QStringLiteral("isAllDay"), false);
        const QTimeZone effectiveTz = draft.timeZone.isValid() ? draft.timeZone : QTimeZone::systemTimeZone();
        const QDateTime startDt(draft.startDate, draft.startTime.isValid() ? draft.startTime : QTime(9, 0),
                                effectiveTz);
        QDateTime endDt(draft.endDate.isValid() ? draft.endDate : draft.startDate,
                        draft.endTime.isValid() ? draft.endTime : QTime(10, 0), effectiveTz);
        if (!endDt.isValid() || endDt <= startDt)
        {
            endDt = startDt.addSecs(3600);
        }
        const QDateTime startUtc = startDt.toUTC();
        const QDateTime endUtc = endDt.toUTC();
        obj.insert(QStringLiteral("start"), QJsonObject{
            {QStringLiteral("dateTime"), startUtc.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"))},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
        obj.insert(QStringLiteral("end"), QJsonObject{
            {QStringLiteral("dateTime"), endUtc.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"))},
            {QStringLiteral("timeZone"), QStringLiteral("UTC")},
        });
    }

    if (draft.includeRemindersField)
    {
        if (!draft.useDefaultReminders && draft.reminderMinutes.isEmpty())
        {
            obj.insert(QStringLiteral("isReminderOn"), false);
        }
        else if (!draft.useDefaultReminders && !draft.reminderMinutes.isEmpty())
        {
            obj.insert(QStringLiteral("isReminderOn"), true);
            obj.insert(QStringLiteral("reminderMinutesBeforeStart"),
                       qBound(0, draft.reminderMinutes.first(), kMaxReminderMinutes));
        }
    }

    const QJsonObject rec = rruleToGraphRecurrence(draft.recurrenceRule, draft.startDate);
    if (!rec.isEmpty())
    {
        obj.insert(QStringLiteral("recurrence"), rec);
    }

    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QByteArray exportEventToIcs(const CalendarEvent& ev)
{
    return exportEventsToIcs({ev}, ev.calendarTitle.isEmpty() ? QStringLiteral("Mavernix Calendar") : ev.calendarTitle);
}

QByteArray exportEventsToIcs(const QList<CalendarEvent>& events, const QString& calendarName)
{
    QStringList lines;
    lines << QStringLiteral("BEGIN:VCALENDAR")
          << QStringLiteral("VERSION:2.0")
          << QStringLiteral("PRODID:-//Mavernix//Calendar//EN")
          << QStringLiteral("CALSCALE:GREGORIAN")
          << QStringLiteral("X-WR-CALNAME:") + escapeIcsText(calendarName);

    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddTHHmmss'Z'"));
    for (const CalendarEvent& ev : events)
    {
        lines << QStringLiteral("BEGIN:VEVENT");
        const QString uid = ev.id.isEmpty()
                                ? QStringLiteral("%1@mavernix").arg(stamp)
                                : QStringLiteral("%1@mavernix").arg(escapeIcsText(ev.id));
        lines << QStringLiteral("UID:") + uid;
        lines << QStringLiteral("DTSTAMP:") + stamp;

        if (ev.allDay)
        {
            const QDate s = ev.startDate;
            const QDate e = (ev.endDate.isValid() && ev.endDate >= s) ? ev.endDate.addDays(1) : s.addDays(1);
            lines << QStringLiteral("DTSTART;VALUE=DATE:") + s.toString(QStringLiteral("yyyyMMdd"));
            lines << QStringLiteral("DTEND;VALUE=DATE:") + e.toString(QStringLiteral("yyyyMMdd"));
        }
        else
        {
            const QDateTime sUtc = ev.startDateTime.toUTC();
            const QDateTime eUtc = ev.endDateTime.isValid() ? ev.endDateTime.toUTC() : sUtc.addSecs(3600);
            lines << QStringLiteral("DTSTART:") + sUtc.toString(QStringLiteral("yyyyMMddTHHmmss'Z'"));
            lines << QStringLiteral("DTEND:") + eUtc.toString(QStringLiteral("yyyyMMddTHHmmss'Z'"));
        }

        lines << QStringLiteral("SUMMARY:") + escapeIcsText(ev.title);
        if (!ev.location.isEmpty())
        {
            lines << QStringLiteral("LOCATION:") + escapeIcsText(ev.location);
        }
        if (!ev.description.isEmpty())
        {
            lines << QStringLiteral("DESCRIPTION:") + escapeIcsText(ev.description);
        }
        for (const QString& rawRule : ev.recurrence)
        {
            const QString valid = normalizeValidRRule(rawRule);
            if (!valid.isEmpty())
            {
                lines << valid;
            }
        }
        if (!ev.useDefaultReminders)
        {
            for (int mins : ev.reminderMinutes)
            {
                if (mins >= 0 && mins <= kMaxReminderMinutes)
                {
                    lines << QStringLiteral("BEGIN:VALARM")
                          << QStringLiteral("ACTION:DISPLAY")
                          << QStringLiteral("DESCRIPTION:Reminder")
                          << QStringLiteral("TRIGGER:-PT%1M").arg(mins)
                          << QStringLiteral("END:VALARM");
                }
            }
        }
        lines << QStringLiteral("END:VEVENT");
    }

    lines << QStringLiteral("END:VCALENDAR");
    return (lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8();
}

QList<EventDraft> parseIcsEvents(const QByteArray& raw)
{
    QList<EventDraft> out;
    if (raw.isEmpty() || raw.size() > kMaxIcsBytes)
    {
        return out;
    }

    QString text = QString::fromUtf8(raw);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    // Unfold RFC 5545 folded lines.
    const QStringList rawLines = text.split(QLatin1Char('\n'));
    QStringList lines;
    lines.reserve(rawLines.size());
    for (const QString& line : rawLines)
    {
        if (!lines.isEmpty() && (line.startsWith(QLatin1Char(' ')) || line.startsWith(QLatin1Char('\t'))))
        {
            lines.last().append(line.mid(1));
        }
        else if (!line.isEmpty())
        {
            lines.append(line);
        }
    }

    bool inEvent = false;
    bool inAlarm = false;
    bool hasStart = false;
    bool hasEnd = false;
    EventDraft current;

    for (const QString& line : lines)
    {
        const QString upper = line.toUpper();
        if (upper == QLatin1String("BEGIN:VEVENT"))
        {
            inEvent = true;
            inAlarm = false;
            hasStart = false;
            hasEnd = false;
            current = EventDraft();
            continue;
        }
        if (upper == QLatin1String("END:VEVENT"))
        {
            if (inEvent && hasStart)
            {
                if (!hasEnd)
                {
                    current.endDate = current.startDate;
                    current.endTime = current.allDay ? QTime() : current.startTime.addSecs(3600);
                }
                else if (current.allDay && current.endDate > current.startDate)
                {
                    current.endDate = current.endDate.addDays(-1);
                }
                if (current.endDate < current.startDate)
                {
                    current.endDate = current.startDate;
                }
                std::sort(current.reminderMinutes.begin(), current.reminderMinutes.end());
                out.append(current);
                if (out.size() >= kMaxIcsEvents)
                {
                    break;
                }
            }
            inEvent = false;
            inAlarm = false;
            continue;
        }
        if (!inEvent)
        {
            continue;
        }
        if (upper == QLatin1String("BEGIN:VALARM"))
        {
            inAlarm = true;
            continue;
        }
        if (upper == QLatin1String("END:VALARM"))
        {
            inAlarm = false;
            continue;
        }

        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
        {
            continue;
        }
        const QString left = line.left(colon);
        const QString value = line.mid(colon + 1);
        const int semi = left.indexOf(QLatin1Char(';'));
        const QString propName = (semi >= 0 ? left.left(semi) : left).toUpper();
        const QString params = semi >= 0 ? left.mid(semi + 1) : QString();

        if (inAlarm)
        {
            if (propName == QLatin1String("TRIGGER"))
            {
                const int mins = parseAlarmTriggerMinutes(value);
                if (mins >= 0 && !current.reminderMinutes.contains(mins))
                {
                    current.reminderMinutes.append(mins);
                    current.useDefaultReminders = false;
                    current.includeRemindersField = true;
                }
            }
            continue;
        }

        if (propName == QLatin1String("SUMMARY"))
        {
            current.title = unescapeIcsText(value).trimmed();
        }
        else if (propName == QLatin1String("LOCATION"))
        {
            current.location = unescapeIcsText(value).trimmed();
        }
        else if (propName == QLatin1String("DESCRIPTION"))
        {
            current.description = unescapeIcsText(value).trimmed();
        }
        else if (propName == QLatin1String("RRULE"))
        {
            const QString valid = normalizeValidRRule(QStringLiteral("RRULE:") + value);
            if (!valid.isEmpty())
            {
                current.recurrenceRule = valid;
            }
        }
        else if (propName == QLatin1String("DTSTART"))
        {
            bool allDay = false;
            QDate d;
            QDateTime dt;
            QTimeZone tz;
            if (parseIcsDateOrDateTime(params, value, allDay, d, dt, tz))
            {
                current.allDay = allDay;
                current.startDate = d;
                current.startTime = allDay ? QTime() : dt.time();
                current.timeZone = QTimeZone::systemTimeZone();
                hasStart = true;
            }
        }
        else if (propName == QLatin1String("DTEND"))
        {
            bool allDay = false;
            QDate d;
            QDateTime dt;
            QTimeZone tz;
            if (parseIcsDateOrDateTime(params, value, allDay, d, dt, tz))
            {
                current.endDate = d;
                current.endTime = allDay ? QTime() : dt.time();
                hasEnd = true;
            }
        }
    }
    return out;
}

} // namespace CalendarApiUtil

CalendarClient::CalendarClient(QObject* parent) : QObject(parent), m_tokenStore(this), m_msTokenStore(this)
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    m_localStorePath = QDir(dataDir).filePath(QStringLiteral("mavernix/calendar-local.json"));
    loadLocalStore();

    auto onAccountChanged = [this]() {
        if (m_rangeStart.isValid() && m_rangeEnd.isValid())
        {
            refreshRange(m_rangeStart, m_rangeEnd, true);
        }
        else
        {
            mergeLocalIntoCurrent();
            emit dataChanged();
        }
    };
    connect(&m_tokenStore, &GoogleTokenStore::accountChanged, this, onAccountChanged);
    connect(&m_msTokenStore, &MicrosoftTokenStore::accountChanged, this, onAccountChanged);
}

void CalendarClient::setLocalStorePath(const QString& path)
{
    m_localStorePath = path;
    loadLocalStore();
    mergeLocalIntoCurrent();
    emit dataChanged();
}

void CalendarClient::loadLocalStore()
{
    m_localCalendars.clear();
    m_localEvents.clear();
    QFile f(m_localStorePath);
    if (!f.exists())
    {
        CalendarApiUtil::CalendarInfo home;
        home.id = CalendarApiUtil::makeLocalCalendarId(QStringLiteral("home"));
        home.title = QStringLiteral("Home");
        home.color = QStringLiteral("#0a84ff");
        home.provider = CalendarApiUtil::CalendarProvider::Local;
        home.primary = true;
        home.selected = true;
        home.writable = true;

        CalendarApiUtil::CalendarInfo work;
        work.id = CalendarApiUtil::makeLocalCalendarId(QStringLiteral("work"));
        work.title = QStringLiteral("Work");
        work.color = QStringLiteral("#30d158");
        work.provider = CalendarApiUtil::CalendarProvider::Local;
        work.primary = false;
        work.selected = true;
        work.writable = true;

        m_localCalendars = {home, work};
        saveLocalStore();
        return;
    }
    if (!f.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue& cv : root.value(QStringLiteral("calendars")).toArray())
    {
        const QJsonObject o = cv.toObject();
        CalendarApiUtil::CalendarInfo c;
        c.id = CalendarApiUtil::makeLocalCalendarId(o.value(QStringLiteral("id")).toString());
        c.title = o.value(QStringLiteral("title")).toString();
        c.color = o.value(QStringLiteral("color")).toString(QStringLiteral("#0a84ff"));
        c.provider = CalendarApiUtil::CalendarProvider::Local;
        c.primary = o.value(QStringLiteral("primary")).toBool(false);
        c.selected = true;
        c.writable = true;
        if (!c.id.isEmpty() && !c.title.isEmpty())
        {
            m_localCalendars.append(c);
        }
    }
    for (const QJsonValue& ev : root.value(QStringLiteral("events")).toArray())
    {
        const QJsonObject o = ev.toObject();
        CalendarApiUtil::CalendarEvent e;
        e.id = o.value(QStringLiteral("id")).toString();
        e.calendarId = CalendarApiUtil::makeLocalCalendarId(o.value(QStringLiteral("calendarId")).toString());
        e.calendarTitle = o.value(QStringLiteral("calendarTitle")).toString();
        e.title = o.value(QStringLiteral("title")).toString();
        e.description = o.value(QStringLiteral("description")).toString();
        e.location = o.value(QStringLiteral("location")).toString();
        e.color = o.value(QStringLiteral("color")).toString(QStringLiteral("#0a84ff"));
        e.allDay = o.value(QStringLiteral("allDay")).toBool(false);
        e.writable = true;
        e.startDate = QDate::fromString(o.value(QStringLiteral("startDate")).toString(), Qt::ISODate);
        e.endDate = QDate::fromString(o.value(QStringLiteral("endDate")).toString(), Qt::ISODate);
        if (!e.allDay)
        {
            e.startDateTime = QDateTime::fromString(o.value(QStringLiteral("startDateTime")).toString(), Qt::ISODate);
            e.endDateTime = QDateTime::fromString(o.value(QStringLiteral("endDateTime")).toString(), Qt::ISODate);
            if (!e.startDate.isValid()) e.startDate = e.startDateTime.date();
            if (!e.endDate.isValid()) e.endDate = e.endDateTime.date();
        }
        e.timeZoneId = o.value(QStringLiteral("timeZoneId")).toString();
        e.timeLabel = e.allDay ? QStringLiteral("All day")
                               : e.startDateTime.time().toString(QStringLiteral("h:mm AP"));
        for (const QJsonValue& rv : o.value(QStringLiteral("recurrence")).toArray())
        {
            e.recurrence.append(rv.toString());
        }
        if (!e.id.isEmpty() && !e.calendarId.isEmpty())
        {
            m_localEvents.append(e);
        }
    }
}

bool CalendarClient::saveLocalStore() const
{
    if (m_localStorePath.isEmpty()) return false;
    QDir().mkpath(QFileInfo(m_localStorePath).absolutePath());
    QJsonArray cals;
    for (const auto& c : m_localCalendars)
    {
        cals.append(QJsonObject{
            {QStringLiteral("id"), c.id},
            {QStringLiteral("title"), c.title},
            {QStringLiteral("color"), c.color},
            {QStringLiteral("primary"), c.primary},
        });
    }
    QJsonArray evs;
    for (const auto& e : m_localEvents)
    {
        QJsonObject o{
            {QStringLiteral("id"), e.id},
            {QStringLiteral("calendarId"), e.calendarId},
            {QStringLiteral("calendarTitle"), e.calendarTitle},
            {QStringLiteral("title"), e.title},
            {QStringLiteral("description"), e.description},
            {QStringLiteral("location"), e.location},
            {QStringLiteral("color"), e.color},
            {QStringLiteral("allDay"), e.allDay},
            {QStringLiteral("startDate"), e.startDate.toString(Qt::ISODate)},
            {QStringLiteral("endDate"), e.endDate.toString(Qt::ISODate)},
            {QStringLiteral("startDateTime"), e.startDateTime.toString(Qt::ISODate)},
            {QStringLiteral("endDateTime"), e.endDateTime.toString(Qt::ISODate)},
            {QStringLiteral("timeZoneId"), e.timeZoneId},
        };
        if (!e.recurrence.isEmpty())
        {
            o.insert(QStringLiteral("recurrence"), QJsonArray::fromStringList(e.recurrence));
        }
        evs.append(o);
    }
    QJsonObject root{
        {QStringLiteral("calendars"), cals},
        {QStringLiteral("events"), evs},
    };
    QSaveFile f(m_localStorePath);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString CalendarClient::createLocalCalendar(const QString& title, const QString& colorHex)
{
    const QString trimmed = title.trimmed();
    if (trimmed.isEmpty()) return {};
    CalendarApiUtil::CalendarInfo c;
    c.id = CalendarApiUtil::makeLocalCalendarId(QUuid::createUuid().toString(QUuid::Id128));
    c.title = trimmed;
    c.color = colorHex.isEmpty() ? QStringLiteral("#0a84ff") : colorHex;
    c.provider = CalendarApiUtil::CalendarProvider::Local;
    c.primary = m_localCalendars.isEmpty();
    c.selected = true;
    c.writable = true;
    m_localCalendars.append(c);
    saveLocalStore();
    mergeLocalIntoCurrent();
    emit dataChanged();
    emit statusChanged(QStringLiteral("Created calendar “%1”.").arg(trimmed));
    return c.id;
}

bool CalendarClient::deleteLocalCalendar(const QString& calendarId)
{
    if (!CalendarApiUtil::isLocalCalendarId(calendarId)) return false;
    const int before = m_localCalendars.size();
    m_localCalendars.erase(std::remove_if(m_localCalendars.begin(), m_localCalendars.end(),
                                          [&calendarId](const auto& c) { return c.id == calendarId; }),
                           m_localCalendars.end());
    if (m_localCalendars.size() == before) return false;
    m_localEvents.erase(std::remove_if(m_localEvents.begin(), m_localEvents.end(),
                                       [&calendarId](const auto& e) { return e.calendarId == calendarId; }),
                        m_localEvents.end());
    saveLocalStore();
    mergeLocalIntoCurrent();
    emit dataChanged();
    emit statusChanged(QStringLiteral("Calendar deleted."));
    return true;
}

QList<CalendarApiUtil::CalendarEvent> CalendarClient::localEventsInRange(const QDate& start, const QDate& end) const
{
    QList<CalendarApiUtil::CalendarEvent> out;
    for (const auto& ev : m_localEvents)
    {
        if (!start.isValid() || !end.isValid())
        {
            out.append(ev);
            continue;
        }
        const QDate evStart = ev.startDate;
        const QDate evEnd = ev.endDate.isValid() ? ev.endDate : evStart;
        if (evEnd >= start && evStart <= end)
        {
            out.append(ev);
        }
    }
    return out;
}

void CalendarClient::mergeLocalIntoCurrent()
{
    m_calendars.erase(std::remove_if(m_calendars.begin(), m_calendars.end(),
                                     [](const auto& c) { return c.provider == CalendarApiUtil::CalendarProvider::Local; }),
                      m_calendars.end());
    m_events.erase(std::remove_if(m_events.begin(), m_events.end(),
                                  [](const auto& e) { return CalendarApiUtil::isLocalCalendarId(e.calendarId); }),
                   m_events.end());
    m_calendars = m_localCalendars + m_calendars;
    m_events.append(localEventsInRange(m_rangeStart, m_rangeEnd));
}

QString CalendarClient::accountEmail() const
{
    const QString g = m_tokenStore.accountEmail();
    const QString m = m_msTokenStore.accountEmail();
    if (!g.isEmpty() && !m.isEmpty())
    {
        return QStringLiteral("%1 \u00B7 %2").arg(g, m);
    }
    return !g.isEmpty() ? g : m;
}

QString CalendarClient::accountName() const
{
    const QString g = m_tokenStore.accountName();
    return !g.isEmpty() ? g : m_msTokenStore.accountName();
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
    m_msTokenStore.reload();
    const bool useGoogle = m_tokenStore.calendarEnabled();
    const bool useMs = m_msTokenStore.calendarEnabled();

    if (!useGoogle && !useMs)
    {
        m_rangeStart = startDate;
        m_rangeEnd = endDate;
        m_calendars = m_localCalendars;
        m_events = localEventsInRange(startDate, endDate);
        emit loadingChanged(false);
        emit dataChanged();
        emit statusChanged(QStringLiteral("%1 local events across %2 calendars.")
                               .arg(m_events.size())
                               .arg(m_calendars.size()));
        return;
    }

    m_rangeStart = startDate;
    m_rangeEnd = endDate;
    emit loadingChanged(true);
    emit statusChanged(QStringLiteral("Syncing calendars\u2026"));

    const QString timeMin =
        QDateTime(startDate, QTime(0, 0, 0), QTimeZone::UTC).toString(Qt::ISODate);
    const QString timeMax =
        QDateTime(endDate.addDays(1), QTime(0, 0, 0), QTimeZone::UTC).toString(Qt::ISODate);

    m_batchId += 1;
    const int batchId = m_batchId;
    m_batchCalendars = m_localCalendars;
    m_batchEvents = localEventsInRange(startDate, endDate);
    m_batchErrors.clear();
    m_pendingCalendars = 0;
    m_succeededCalendars = 0;
    m_pendingProviders = (useGoogle ? 1 : 0) + (useMs ? 1 : 0);

    if (useGoogle)
    {
        fetchGoogleCalendars(batchId, timeMin, timeMax);
    }
    if (useMs)
    {
        fetchMicrosoftCalendars(batchId, timeMin, timeMax);
    }
}

void CalendarClient::fetchGoogleCalendars(int batchId, const QString& timeMin, const QString& timeMax)
{
    m_tokenStore.ensureValidToken(
        m_network, [this, batchId, timeMin, timeMax](bool ok, const QString& accessToken, const QString& error) {
            if (batchId != m_batchId) return;
            if (!ok)
            {
                m_batchErrors.append(error);
                m_pendingProviders -= 1;
                maybeFinalizeBatch(batchId);
                return;
            }

            const QUrl url(
                QStringLiteral("%1/users/me/calendarList?maxResults=50").arg(QLatin1String(kCalendarBaseUrl)));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.get(req);
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
            connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, timeMin, timeMax]() {
                reply->deleteLater();
                if (batchId != m_batchId) return;
                if (reply->error() != QNetworkReply::NoError)
                {
                    m_batchErrors.append(QStringLiteral("Google Calendar: %1").arg(reply->errorString()));
                    m_pendingProviders -= 1;
                    maybeFinalizeBatch(batchId);
                    return;
                }

                QList<CalendarApiUtil::CalendarInfo> list = CalendarApiUtil::parseCalendarListJson(reply->readAll());
                if (list.size() > kMaxCalendars)
                {
                    list = list.mid(0, kMaxCalendars);
                }
                m_batchCalendars.append(list);
                m_pendingCalendars += list.size();
                m_pendingProviders -= 1;

                for (const CalendarApiUtil::CalendarInfo& cal : list)
                {
                    fetchEventsForCalendar(batchId, cal, timeMin, timeMax);
                }
                maybeFinalizeBatch(batchId);
            });
        });
}

void CalendarClient::fetchMicrosoftCalendars(int batchId, const QString& timeMin, const QString& timeMax)
{
    m_msTokenStore.ensureValidToken(
        m_network, [this, batchId, timeMin, timeMax](bool ok, const QString& accessToken, const QString& error) {
            if (batchId != m_batchId) return;
            if (!ok)
            {
                m_batchErrors.append(error);
                m_pendingProviders -= 1;
                maybeFinalizeBatch(batchId);
                return;
            }

            const QUrl url(QStringLiteral("%1/calendars?$top=50&$select=id,name,color,hexColor,isDefaultCalendar,canEdit")
                               .arg(QLatin1String(kGraphCalendarBaseUrl)));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.get(req);
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
            connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, timeMin, timeMax]() {
                reply->deleteLater();
                if (batchId != m_batchId) return;
                if (reply->error() != QNetworkReply::NoError)
                {
                    m_batchErrors.append(QStringLiteral("Microsoft Calendar: %1").arg(reply->errorString()));
                    m_pendingProviders -= 1;
                    maybeFinalizeBatch(batchId);
                    return;
                }

                QList<CalendarApiUtil::CalendarInfo> list =
                    CalendarApiUtil::parseMicrosoftCalendarListJson(reply->readAll());
                if (list.size() > kMaxCalendars)
                {
                    list = list.mid(0, kMaxCalendars);
                }
                m_batchCalendars.append(list);
                m_pendingCalendars += list.size();
                m_pendingProviders -= 1;

                for (const CalendarApiUtil::CalendarInfo& cal : list)
                {
                    fetchMicrosoftEventsForCalendar(batchId, cal, timeMin, timeMax);
                }
                maybeFinalizeBatch(batchId);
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
    query.addQueryItem(QStringLiteral("maxResults"), QStringLiteral("2500"));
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
            maybeFinalizeBatch(batchId);
            return;
        }
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        QNetworkReply* reply = m_network.get(req);
        OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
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
            maybeFinalizeBatch(batchId);
        });
    });
}

void CalendarClient::fetchMicrosoftEventsForCalendar(int batchId, const CalendarApiUtil::CalendarInfo& cal,
                                                     const QString& timeMin, const QString& timeMax)
{
    const QString rawId = CalendarApiUtil::stripMicrosoftCalendarPrefix(cal.id);
    const QString encodedId = QString::fromUtf8(QUrl::toPercentEncoding(rawId));
    QUrl url(QStringLiteral("%1/calendars/%2/calendarView").arg(QLatin1String(kGraphCalendarBaseUrl), encodedId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("startDateTime"), timeMin);
    query.addQueryItem(QStringLiteral("endDateTime"), timeMax);
    query.addQueryItem(QStringLiteral("$top"), QStringLiteral("250"));
    query.addQueryItem(QStringLiteral("$select"),
                       QStringLiteral("id,subject,bodyPreview,body,location,webLink,start,end,isAllDay,"
                                      "isCancelled,seriesMasterId,reminderMinutesBeforeStart,isReminderOn,"
                                      "attendees,responseStatus"));
    url.setQuery(query);

    m_msTokenStore.ensureValidToken(m_network, [this, batchId, cal, url](bool ok, const QString& accessToken,
                                                                         const QString&) {
        if (batchId != m_batchId) return;
        if (!ok)
        {
            m_pendingCalendars -= 1;
            maybeFinalizeBatch(batchId);
            return;
        }
        QNetworkRequest req = authorizedJsonRequest(url, accessToken);
        req.setRawHeader("Prefer", "outlook.timezone=\"UTC\"");
        QNetworkReply* reply = m_network.get(req);
        OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
        connect(reply, &QNetworkReply::finished, this, [this, reply, batchId, cal]() {
            reply->deleteLater();
            if (batchId != m_batchId) return;
            if (reply->error() == QNetworkReply::NoError)
            {
                m_succeededCalendars += 1;
                m_batchEvents.append(CalendarApiUtil::parseMicrosoftEventsJson(reply->readAll(), cal));
            }
            m_pendingCalendars -= 1;
            maybeFinalizeBatch(batchId);
        });
    });
}

void CalendarClient::maybeFinalizeBatch(int batchId)
{
    if (batchId != m_batchId)
    {
        return;
    }
    if (m_pendingProviders <= 0 && m_pendingCalendars <= 0)
    {
        finalizeBatch();
    }
}

void CalendarClient::finalizeBatch()
{
    emit loadingChanged(false);
    if (m_succeededCalendars == 0 && !m_batchCalendars.isEmpty())
    {
        emit errorOccurred(m_batchErrors.isEmpty()
                               ? QStringLiteral("Could not load events from connected calendars.")
                               : m_batchErrors.join(QStringLiteral(" \u00B7 ")));
        return;
    }
    if (m_batchCalendars.isEmpty() && !m_batchErrors.isEmpty())
    {
        emit errorOccurred(m_batchErrors.join(QStringLiteral(" \u00B7 ")));
        return;
    }

    std::sort(m_batchCalendars.begin(), m_batchCalendars.end(),
              [](const CalendarApiUtil::CalendarInfo& a, const CalendarApiUtil::CalendarInfo& b) {
                  if (a.provider != b.provider)
                  {
                      return static_cast<int>(a.provider) < static_cast<int>(b.provider);
                  }
                  if (a.primary != b.primary)
                  {
                      return a.primary;
                  }
                  return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
              });

    m_calendars = m_batchCalendars;
    m_events = m_batchEvents;
    emit dataChanged();

    QString status = QStringLiteral("Synced %1 events across %2 calendars.")
                         .arg(m_events.size())
                         .arg(m_calendars.size());
    if (!m_batchErrors.isEmpty())
    {
        status += QStringLiteral(" (%1)").arg(m_batchErrors.join(QStringLiteral("; ")));
    }
    emit statusChanged(status);
}

void CalendarClient::createEvent(const QString& calendarId, const CalendarApiUtil::EventDraft& draft,
                                 bool refreshAfter, std::function<void(bool ok)> done)
{
    if (CalendarApiUtil::isLocalCalendarId(calendarId))
    {
        CalendarApiUtil::CalendarEvent ev;
        ev.id = QStringLiteral("ev-%1").arg(QUuid::createUuid().toString(QUuid::Id128));
        ev.calendarId = calendarId;
        ev.writable = true;
        ev.color = QStringLiteral("#0a84ff");
        for (const auto& c : m_localCalendars)
        {
            if (c.id == calendarId)
            {
                ev.calendarTitle = c.title;
                ev.color = c.color;
                break;
            }
        }
        ev.title = draft.title.trimmed().isEmpty() ? QStringLiteral("New Event") : draft.title.trimmed();
        ev.location = draft.location;
        ev.description = draft.description;
        ev.allDay = draft.allDay;
        ev.startDate = draft.startDate;
        ev.endDate = draft.endDate.isValid() ? draft.endDate : draft.startDate;
        ev.timeZoneId = draft.timeZone.isValid() ? QString::fromLatin1(draft.timeZone.id()) : QString();
        if (!ev.allDay)
        {
            ev.startDateTime = QDateTime(draft.startDate, draft.startTime, draft.timeZone.isValid() ? draft.timeZone : QTimeZone::systemTimeZone());
            ev.endDateTime = QDateTime(ev.endDate, draft.endTime, draft.timeZone.isValid() ? draft.timeZone : QTimeZone::systemTimeZone());
            ev.timeLabel = draft.startTime.toString(QStringLiteral("h:mm AP"));
        }
        else
        {
            ev.timeLabel = QStringLiteral("All day");
        }
        if (!draft.recurrenceRule.isEmpty()) ev.recurrence.append(draft.recurrenceRule);
        m_localEvents.append(ev);
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Event created."));
        emit dataChanged();
        if (done) done(true);
        Q_UNUSED(refreshAfter);
        return;
    }
    const QByteArray payload = CalendarApiUtil::isMicrosoftCalendarId(calendarId)
                                   ? CalendarApiUtil::buildMicrosoftEventPayload(draft)
                                   : CalendarApiUtil::buildEventPayload(draft);
    createEvent(calendarId, payload, refreshAfter, std::move(done));
}

void CalendarClient::createEvent(const QString& calendarId, const QByteArray& payload,
                                 bool refreshAfter, std::function<void(bool ok)> done)
{
    if (calendarId.isEmpty())
    {
        if (done) done(false);
        return;
    }
    if (CalendarApiUtil::isMicrosoftCalendarId(calendarId))
    {
        const QString rawCalId = CalendarApiUtil::stripMicrosoftCalendarPrefix(calendarId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawCalId, payload, refreshAfter, done = std::move(done)](
                           bool ok, const QString& accessToken, const QString& error) mutable {
                if (!ok)
                {
                    emit errorOccurred(error);
                    if (done) done(false);
                    return;
                }
                const QString encodedCal = QString::fromUtf8(QUrl::toPercentEncoding(rawCalId));
                const QUrl url(
                    QStringLiteral("%1/calendars/%2/events").arg(QLatin1String(kGraphCalendarBaseUrl), encodedCal));
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QNetworkReply* reply = m_network.post(req, payload);
                OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
                connect(reply, &QNetworkReply::finished, this, [this, reply, refreshAfter, done = std::move(done)]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        const QString msg = QJsonDocument::fromJson(body).object()
                                                .value(QStringLiteral("error")).toObject()
                                                .value(QStringLiteral("message")).toString();
                        emit errorOccurred(QStringLiteral("Could not create Microsoft event: %1")
                                               .arg(msg.isEmpty() ? reply->errorString() : msg));
                        if (done) done(false);
                        return;
                    }
                    emit statusChanged(QStringLiteral("Event created."));
                    if (done) done(true);
                    if (refreshAfter) refreshRange(m_rangeStart, m_rangeEnd, true);
                });
            });
        return;
    }

    m_tokenStore.ensureValidToken(
        m_network, [this, calendarId, payload, refreshAfter, done = std::move(done)](
                       bool ok, const QString& accessToken, const QString& error) mutable {
            if (!ok)
            {
                emit errorOccurred(error);
                if (done) done(false);
                return;
            }
            const QString encodedCal = QString::fromUtf8(QUrl::toPercentEncoding(calendarId));
            const QUrl url(
                QStringLiteral("%1/calendars/%2/events").arg(QLatin1String(kCalendarBaseUrl), encodedCal));
            QNetworkRequest req = authorizedJsonRequest(url, accessToken);
            QNetworkReply* reply = m_network.post(req, payload);
            OAuthCommon::attachResponseSizeLimit(reply, kMaxApiResponseBytes);
            connect(reply, &QNetworkReply::finished, this, [this, reply, refreshAfter, done = std::move(done)]() {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    emit errorOccurred(QStringLiteral("Could not create event: %1").arg(reply->errorString()));
                    if (done) done(false);
                    return;
                }
                emit statusChanged(QStringLiteral("Event created."));
                if (done) done(true);
                if (refreshAfter) refreshRange(m_rangeStart, m_rangeEnd, true);
            });
        });
}

void CalendarClient::updateEvent(const QString& calendarId, const QString& eventId,
                                 const CalendarApiUtil::EventDraft& draft)
{
    if (CalendarApiUtil::isLocalCalendarId(calendarId))
    {
        for (auto& ev : m_localEvents)
        {
            if (ev.id == eventId && ev.calendarId == calendarId)
            {
                ev.title = draft.title.trimmed().isEmpty() ? ev.title : draft.title.trimmed();
                ev.location = draft.location;
                ev.description = draft.description;
                ev.allDay = draft.allDay;
                ev.startDate = draft.startDate;
                ev.endDate = draft.endDate.isValid() ? draft.endDate : draft.startDate;
                ev.timeZoneId = draft.timeZone.isValid() ? QString::fromLatin1(draft.timeZone.id()) : QString();
                if (!ev.allDay)
                {
                    ev.startDateTime = QDateTime(draft.startDate, draft.startTime, draft.timeZone.isValid() ? draft.timeZone : QTimeZone::systemTimeZone());
                    ev.endDateTime = QDateTime(ev.endDate, draft.endTime, draft.timeZone.isValid() ? draft.timeZone : QTimeZone::systemTimeZone());
                    ev.timeLabel = draft.startTime.toString(QStringLiteral("h:mm AP"));
                }
                else
                {
                    ev.startDateTime = QDateTime();
                    ev.endDateTime = QDateTime();
                    ev.timeLabel = QStringLiteral("All day");
                }
                ev.recurrence.clear();
                if (!draft.recurrenceRule.isEmpty()) ev.recurrence.append(draft.recurrenceRule);
                saveLocalStore();
                mergeLocalIntoCurrent();
                emit statusChanged(QStringLiteral("Event updated."));
                emit dataChanged();
                return;
            }
        }
        return;
    }
    const QByteArray payload = CalendarApiUtil::isMicrosoftCalendarId(calendarId)
                                   ? CalendarApiUtil::buildMicrosoftEventPayload(draft)
                                   : CalendarApiUtil::buildEventPayload(draft);
    updateEvent(calendarId, eventId, payload);
}

void CalendarClient::updateEvent(const QString& calendarId, const QString& eventId, const QByteArray& payload)
{
    if (calendarId.isEmpty() || eventId.isEmpty())
    {
        return;
    }
    if (CalendarApiUtil::isMicrosoftCalendarId(calendarId))
    {
        const QString rawCalId = CalendarApiUtil::stripMicrosoftCalendarPrefix(calendarId);
        m_msTokenStore.ensureValidToken(
            m_network,
            [this, rawCalId, eventId, payload](bool ok, const QString& accessToken, const QString& error) {
                if (!ok)
                {
                    emit errorOccurred(error);
                    return;
                }
                const QString encodedCal = QString::fromUtf8(QUrl::toPercentEncoding(rawCalId));
                const QString encodedEv = QString::fromUtf8(QUrl::toPercentEncoding(eventId));
                const QUrl url(QStringLiteral("%1/calendars/%2/events/%3")
                                   .arg(QLatin1String(kGraphCalendarBaseUrl), encodedCal, encodedEv));
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QNetworkReply* reply = m_network.sendCustomRequest(req, "PATCH", payload);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        const QString msg = QJsonDocument::fromJson(body).object()
                                                .value(QStringLiteral("error")).toObject()
                                                .value(QStringLiteral("message")).toString();
                        emit errorOccurred(QStringLiteral("Could not update Microsoft event: %1")
                                               .arg(msg.isEmpty() ? reply->errorString() : msg));
                        return;
                    }
                    emit statusChanged(QStringLiteral("Event updated."));
                    refreshRange(m_rangeStart, m_rangeEnd, true);
                });
            });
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
    if (CalendarApiUtil::isLocalCalendarId(calendarId))
    {
        m_localEvents.erase(std::remove_if(m_localEvents.begin(), m_localEvents.end(),
                                           [&calendarId, &eventId](const auto& e) {
                                               return e.calendarId == calendarId && e.id == eventId;
                                           }),
                            m_localEvents.end());
        saveLocalStore();
        mergeLocalIntoCurrent();
        emit statusChanged(QStringLiteral("Event deleted."));
        emit dataChanged();
        return;
    }
    if (CalendarApiUtil::isMicrosoftCalendarId(calendarId))
    {
        const QString rawCalId = CalendarApiUtil::stripMicrosoftCalendarPrefix(calendarId);
        m_msTokenStore.ensureValidToken(
            m_network, [this, rawCalId, eventId](bool ok, const QString& accessToken, const QString& error) {
                if (!ok)
                {
                    emit errorOccurred(error);
                    return;
                }
                const QString encodedCal = QString::fromUtf8(QUrl::toPercentEncoding(rawCalId));
                const QString encodedEv = QString::fromUtf8(QUrl::toPercentEncoding(eventId));
                const QUrl url(QStringLiteral("%1/calendars/%2/events/%3")
                                   .arg(QLatin1String(kGraphCalendarBaseUrl), encodedCal, encodedEv));
                QNetworkRequest req = authorizedJsonRequest(url, accessToken);
                QNetworkReply* reply = m_network.deleteResource(req);
                connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        const QString msg = QJsonDocument::fromJson(body).object()
                                                .value(QStringLiteral("error")).toObject()
                                                .value(QStringLiteral("message")).toString();
                        emit errorOccurred(QStringLiteral("Could not delete Microsoft event: %1")
                                               .arg(msg.isEmpty() ? reply->errorString() : msg));
                        return;
                    }
                    emit statusChanged(QStringLiteral("Event deleted."));
                    refreshRange(m_rangeStart, m_rangeEnd, true);
                });
            });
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
