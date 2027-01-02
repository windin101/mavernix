// Multi-provider Calendar client (Google Calendar API v3 + Microsoft Graph)
// and pure JSON/date/payload helpers for mavernix-calendar.

#pragma once

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QTimeZone>

#include "google-token.hpp"
#include "microsoft-token.hpp"

namespace CalendarApiUtil
{

enum class CalendarProvider
{
    Local,
    Google,
    Microsoft,
};

inline constexpr const char* kLocalCalendarPrefix = "local:";
inline constexpr const char* kMicrosoftCalendarPrefix = "ms:";

bool isLocalCalendarId(const QString& calendarId);
QString makeLocalCalendarId(const QString& rawId);
QString stripLocalCalendarPrefix(const QString& calendarId);
bool isMicrosoftCalendarId(const QString& calendarId);
QString makeMicrosoftCalendarId(const QString& rawId);
QString stripMicrosoftCalendarPrefix(const QString& calendarId);

struct CalendarInfo
{
    QString id;
    QString title;
    QString color;
    CalendarProvider provider = CalendarProvider::Google;
    bool primary = false;
    bool selected = true;
    bool writable = false;
};

struct EventAttendee
{
    QString email;
    QString displayName;
    QString responseStatus;
    bool self = false;
    bool organizer = false;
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
    QString timeZoneId;
    QString recurringEventId;
    QStringList recurrence;
    bool useDefaultReminders = true;
    QList<int> reminderMinutes;
    QList<EventAttendee> attendees;
    bool hasPendingInvitation = false;
};

struct EventDraft
{
    QString title;
    QString location;
    QString description;
    bool allDay = false;
    QDate startDate;
    QDate endDate;
    QTime startTime;
    QTime endTime;
    QTimeZone timeZone;
    QString recurrenceRule;
    bool useDefaultReminders = true;
    QList<int> reminderMinutes;
    bool includeRemindersField = false;
};

QList<CalendarInfo> parseCalendarListJson(const QByteArray& raw);
QList<CalendarEvent> parseEventsJson(const QByteArray& raw, const CalendarInfo& cal);
QList<CalendarInfo> parseMicrosoftCalendarListJson(const QByteArray& raw);
QList<CalendarEvent> parseMicrosoftEventsJson(const QByteArray& raw, const CalendarInfo& cal);
bool eventSpansDate(const CalendarEvent& ev, const QDate& date);
QList<CalendarEvent> eventsForDate(const QList<CalendarEvent>& events, const QDate& date,
                                   const QSet<QString>& hiddenCalendarIds, const QString& query = QString());
QByteArray buildEventPayload(const EventDraft& draft);
QByteArray buildEventPayload(const QString& title, const QString& location, const QString& description,
                             bool allDay, const QDate& startDate, const QDate& endDate,
                             const QTime& startTime, const QTime& endTime, const QTimeZone& tz);
QByteArray buildMicrosoftEventPayload(const EventDraft& draft);

QByteArray exportEventToIcs(const CalendarEvent& ev);
QByteArray exportEventsToIcs(const QList<CalendarEvent>& events,
                             const QString& calendarName = QStringLiteral("Mavernix Calendar"));
QList<EventDraft> parseIcsEvents(const QByteArray& raw);

} // namespace CalendarApiUtil

class CalendarClient : public QObject
{
    Q_OBJECT

  public:
    explicit CalendarClient(QObject* parent = nullptr);

    bool isGoogleEnabled() const { return m_tokenStore.calendarEnabled(); }
    bool isMicrosoftEnabled() const { return m_msTokenStore.calendarEnabled(); }
    bool isGoogleConnected() const { return m_tokenStore.hasToken(); }
    bool isMicrosoftConnected() const { return m_msTokenStore.hasToken(); }
    bool hasCloudAccount() const { return m_tokenStore.calendarEnabled() || m_msTokenStore.calendarEnabled(); }
    bool isEnabled() const { return true; }
    bool setCalendarEnabled(bool enabled) { return m_tokenStore.setCalendarEnabled(enabled); }
    bool isConnected() const { return m_tokenStore.hasToken() || m_msTokenStore.hasToken(); }

    void setLocalStorePath(const QString& path);
    QString localStorePath() const { return m_localStorePath; }
    QString createLocalCalendar(const QString& title, const QString& colorHex = QStringLiteral("#0a84ff"));
    bool deleteLocalCalendar(const QString& calendarId);
    void loadLocalStore();
    bool saveLocalStore() const;
    QString googleEmail() const { return m_tokenStore.accountEmail(); }
    QString microsoftEmail() const { return m_msTokenStore.accountEmail(); }
    QString accountEmail() const;
    QString accountName() const;
    const QList<CalendarApiUtil::CalendarInfo>& calendars() const { return m_calendars; }
    const QList<CalendarApiUtil::CalendarEvent>& events() const { return m_events; }
    QDate rangeStart() const { return m_rangeStart; }
    QDate rangeEnd() const { return m_rangeEnd; }

    void refreshRange(const QDate& startDate, const QDate& endDate, bool force = false);
    void createEvent(const QString& calendarId, const QByteArray& payload,
                     bool refreshAfter = true, std::function<void(bool ok)> done = {});
    void createEvent(const QString& calendarId, const CalendarApiUtil::EventDraft& draft,
                     bool refreshAfter = true, std::function<void(bool ok)> done = {});
    void updateEvent(const QString& calendarId, const QString& eventId, const QByteArray& payload);
    void updateEvent(const QString& calendarId, const QString& eventId, const CalendarApiUtil::EventDraft& draft);
    void deleteEvent(const QString& calendarId, const QString& eventId);

  signals:
    void dataChanged();
    void statusChanged(const QString& message);
    void errorOccurred(const QString& message);
    void loadingChanged(bool loading);

  private:
    void fetchGoogleCalendars(int batchId, const QString& timeMin, const QString& timeMax);
    void fetchMicrosoftCalendars(int batchId, const QString& timeMin, const QString& timeMax);
    void fetchEventsForCalendar(int batchId, const CalendarApiUtil::CalendarInfo& cal, const QString& timeMin,
                                const QString& timeMax);
    void fetchMicrosoftEventsForCalendar(int batchId, const CalendarApiUtil::CalendarInfo& cal,
                                         const QString& timeMin, const QString& timeMax);
    void maybeFinalizeBatch(int batchId);
    void finalizeBatch();
    void mergeLocalIntoCurrent();
    QList<CalendarApiUtil::CalendarEvent> localEventsInRange(const QDate& start, const QDate& end) const;

    GoogleTokenStore m_tokenStore;
    MicrosoftTokenStore m_msTokenStore;
    QNetworkAccessManager m_network;
    QString m_localStorePath;
    QList<CalendarApiUtil::CalendarInfo> m_localCalendars;
    QList<CalendarApiUtil::CalendarEvent> m_localEvents;
    QList<CalendarApiUtil::CalendarInfo> m_calendars;
    QList<CalendarApiUtil::CalendarEvent> m_events;
    QDate m_rangeStart;
    QDate m_rangeEnd;

    int m_batchId = 0;
    int m_pendingProviders = 0;
    int m_pendingCalendars = 0;
    int m_succeededCalendars = 0;
    QList<CalendarApiUtil::CalendarInfo> m_batchCalendars;
    QList<CalendarApiUtil::CalendarEvent> m_batchEvents;
    QStringList m_batchErrors;
};
