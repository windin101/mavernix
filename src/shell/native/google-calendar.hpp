// Multi-provider Calendar provider (Google Calendar API v3 + Microsoft Graph)
// for the Calendar desktop widget and menu bar ClockPopover.

#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "microsoft-token.hpp"

namespace GoogleCalendarUtil
{

struct CalendarEvent
{
    QString id;
    QString calendarId;
    QString title;
    QString location;
    QString htmlLink;
    QString color;
    qint64 startEpoch = 0;
    qint64 endEpoch = 0;
    bool allDay = false;
    QString startDateKey;
    QString endDateKey;
    QString timeLabel;
};

QList<CalendarEvent> parseEventsJson(const QByteArray& raw, const QString& calendarId, const QString& calendarColor);
QList<CalendarEvent> parseMicrosoftEventsJson(const QByteArray& raw, const QString& calendarId,
                                                const QString& calendarColor);
QStringList eventDateKeys(const CalendarEvent& ev);
QByteArray buildQuickAddPayload(const QString& title, const QString& dateIso, const QString& startTimeHHMM,
                                int durationMinutes, const QTimeZone& tz);
QByteArray buildMicrosoftQuickAddPayload(const QString& title, const QString& dateIso, const QString& startTimeHHMM,
                                         int durationMinutes, const QTimeZone& tz);
QVariantMap buildDayDotsMap(const QList<CalendarEvent>& events);

} // namespace GoogleCalendarUtil

class GoogleCalendar : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString accountEmail READ accountEmail NOTIFY accountEmailChanged)
    Q_PROPERTY(QVariantList events READ events NOTIFY eventsChanged)
    Q_PROPERTY(QVariantList upcomingEvents READ upcomingEvents NOTIFY eventsChanged)
    Q_PROPERTY(QVariantMap dayDots READ dayDots NOTIFY eventsChanged)

  public:
    explicit GoogleCalendar(QObject* parent = nullptr);

    bool enabled() const { return m_enabled; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    QString accountEmail() const { return m_accountEmail; }
    QVariantList events() const { return m_events; }
    QVariantList upcomingEvents() const { return m_upcomingEvents; }
    QVariantMap dayDots() const { return m_dayDots; }

    Q_INVOKABLE QVariantList eventsForDate(const QString& dateKey) const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void createQuickEvent(const QString& title, const QString& dateIso,
                                      const QString& startTimeHHMM = QString(), int durationMinutes = 60);

  signals:
    void enabledChanged();
    void loadingChanged();
    void errorChanged();
    void accountEmailChanged();
    void eventsChanged();
    void quickEventCreated(bool ok, const QString& message);

  private:
    struct CalendarRef
    {
        QString id;
        QString color;
    };

    QString oauthFilePath() const;
    QString msOAuthFilePath() const;
    bool loadOAuthState();
    bool saveUpdatedToken(const QString& accessToken, const QString& refreshToken, qint64 expiryEpoch);
    void ensureValidToken(std::function<void(bool ok)> done);
    void fetchCalendarList(int batchId);
    void fetchMicrosoftCalendarList(int batchId);
    void fetchEventsForCalendar(int batchId, const CalendarRef& cal, const QString& timeMin, const QString& timeMax);
    void fetchMicrosoftEventsForCalendar(int batchId, const CalendarRef& cal, const QString& timeMin,
                                         const QString& timeMax, const QString& accessToken);
    void maybeFinalizeBatch(int batchId);
    void finalizeBatch();
    void rebuildViews();
    void checkReminders();
    void sendNotification(const QString& title, const QString& body);
    void setEnabled(bool value);
    void setLoading(bool value);
    void setError(const QString& value);
    void setAccountEmail(const QString& value);
    QVariantMap eventToVariantMap(const GoogleCalendarUtil::CalendarEvent& ev) const;

    QJsonObject m_oauthJson;
    QString m_clientId;
    QString m_clientSecret;
    QString m_tokenUri;
    QString m_accessToken;
    QString m_refreshToken;
    qint64 m_expiryEpoch = 0;

    MicrosoftTokenStore m_msTokenStore;
    bool m_googleEnabled = false;
    bool m_msEnabled = false;
    bool m_enabled = false;
    bool m_loading = false;
    QString m_error;
    QString m_accountEmail;

    QList<GoogleCalendarUtil::CalendarEvent> m_parsedEvents;
    QVariantList m_events;
    QVariantList m_upcomingEvents;
    QVariantMap m_dayDots;

    QNetworkAccessManager m_network;
    QFileSystemWatcher m_watcher;
    QTimer m_watchDebounce;
    QTimer m_pollTimer;
    QTimer m_reminderTimer;

    int m_batchId = 0;
    int m_pendingProviders = 0;
    int m_pendingCalendars = 0;
    int m_succeededCalendars = 0;
    QList<GoogleCalendarUtil::CalendarEvent> m_batchEvents;
    QStringList m_batchErrors;
    QSet<QString> m_notifiedKeys;
};
