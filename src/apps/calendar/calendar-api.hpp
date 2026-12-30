// Google Calendar API v3 client and pure JSON/date/payload helpers for mavernix-calendar.

#pragma once

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTime>
#include <QTimeZone>

#include "google-token.hpp"

namespace CalendarApiUtil
{

struct CalendarInfo
{
    QString id;
    QString title;
    QString color;
    bool primary = false;
    bool selected = true;
    bool writable = false;
};

struct CalendarEvent
{
    QString id;
    QString calendarId;
    QString calendarTitle;
    QString title;
    QString description;
    QString location;
    QString htmlLink;
    QString color;
    QDate startDate;
    QDate endDate;
    QDateTime startDateTime;
    QDateTime endDateTime;
    bool allDay = false;
    bool writable = false;
    QString timeLabel;
};

QList<CalendarInfo> parseCalendarListJson(const QByteArray& raw);
QList<CalendarEvent> parseEventsJson(const QByteArray& raw, const CalendarInfo& cal);
bool eventSpansDate(const CalendarEvent& ev, const QDate& date);
QList<CalendarEvent> eventsForDate(const QList<CalendarEvent>& events, const QDate& date,
                                   const QSet<QString>& hiddenCalendarIds, const QString& query = QString());
QByteArray buildEventPayload(const QString& title, const QString& location, const QString& description,
                             bool allDay, const QDate& startDate, const QDate& endDate,
                             const QTime& startTime, const QTime& endTime, const QTimeZone& tz);

} // namespace CalendarApiUtil

class CalendarClient : public QObject
{
    Q_OBJECT

  public:
    explicit CalendarClient(QObject* parent = nullptr);

    bool isEnabled() const { return m_tokenStore.calendarEnabled(); }
    bool isConnected() const { return m_tokenStore.hasToken(); }
    const QList<CalendarApiUtil::CalendarInfo>& calendars() const { return m_calendars; }
    const QList<CalendarApiUtil::CalendarEvent>& events() const { return m_events; }
    QDate rangeStart() const { return m_rangeStart; }
    QDate rangeEnd() const { return m_rangeEnd; }

    void refreshRange(const QDate& startDate, const QDate& endDate, bool force = false);
    void createEvent(const QString& calendarId, const QByteArray& payload);
    void updateEvent(const QString& calendarId, const QString& eventId, const QByteArray& payload);
    void deleteEvent(const QString& calendarId, const QString& eventId);

  signals:
    void dataChanged();
    void statusChanged(const QString& message);
    void errorOccurred(const QString& message);
    void loadingChanged(bool loading);

  private:
    void fetchEventsForCalendar(int batchId, const CalendarApiUtil::CalendarInfo& cal, const QString& timeMin,
                                const QString& timeMax);
    void finalizeBatch();

    GoogleTokenStore m_tokenStore;
    QNetworkAccessManager m_network;
    QList<CalendarApiUtil::CalendarInfo> m_calendars;
    QList<CalendarApiUtil::CalendarEvent> m_events;
    QDate m_rangeStart;
    QDate m_rangeEnd;

    int m_batchId = 0;
    int m_pendingCalendars = 0;
    int m_succeededCalendars = 0;
    QList<CalendarApiUtil::CalendarEvent> m_batchEvents;
};
