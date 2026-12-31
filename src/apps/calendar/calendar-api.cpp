#include "calendar-api.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace
{

const char* const kCalendarBaseUrl = "https://www.googleapis.com/calendar/v3";
const char* const kDefaultColor = "#0a84ff";
constexpr int kMaxCalendars = 12;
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
