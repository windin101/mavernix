// macOS Calendar-style Qt 6 window backed by Google Calendar API v3.

#pragma once

#include <QDate>
#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTime>
#include <QTimer>

#include "calendar-alerts.hpp"
#include "calendar-api.hpp"
#include "calendar-prefs-dialog.hpp"
#include "calendar-prefs.hpp"
#include "finder-theme.hpp"

class QAction;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QSplitter;
class QStackedWidget;
class QToolButton;
class HourlyTimelineGrid;
class MiniMonthWidget;

class CalendarWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit CalendarWindow(QWidget* parent = nullptr);

  protected:
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

  private:
    void setupMenuBar();
    void setupUi();
    void applyTheme(const FinderThemeSpec& spec);
    void applyRefreshTimer();
    void saveUiState();
    void syncViewMenuChecks();
    void populateTimeZoneCombo();

    void setViewMode(CalendarViewMode mode);
    void navigatePeriod(int delta);
    void goToday();
    void selectDate(const QDate& date, bool fetchIfNeeded = true);
    void showGoToDateDialog();
    void showPreferences();
    void applyPreferences(const CalendarPrefs& updated);
    void toggleSidebar();

    void requestVisibleRange(bool force = false);
    QPair<QDate, QDate> visibleFetchRange() const;
    QSet<QString> effectiveHiddenCalendars() const;
    QVector<CalendarApiUtil::CalendarInfo> visibleAccountCalendars() const;
    QList<CalendarApiUtil::CalendarEvent> eventsForDay(const QDate& date) const;
    const CalendarApiUtil::CalendarEvent* findEvent(const QString& calendarId, const QString& eventId) const;
    void selectEvent(const QString& calendarId, const QString& eventId);

    void rebuildCalendarsList();
    void updateEventPopover();
    void showAddLocalCalendarDialog();
    void rebuildMiniCalendar();
    void rebuildAllViews();
    void rebuildSidebarAgenda();
    void rebuildDayView();
    void rebuildWeekView();
    void rebuildMonthView();
    void rebuildYearView();
    void updateHeaderTitle();
    void updateViewButtons();

    void openCreateDialog(const QDate& date, const QTime& defaultStart = QTime(9, 0),
                          const QString& preferredCalId = QString());
    void openEventDialog(const CalendarApiUtil::CalendarEvent& ev);
    void openDialogInternal(const CalendarApiUtil::CalendarEvent* existing, const QDate& defaultDate,
                            const QTime& defaultStart, const QString& preferredCalId);
    void duplicateEvent(const CalendarApiUtil::CalendarEvent& ev);
    void deleteEventWithConfirm(const CalendarApiUtil::CalendarEvent& ev);
    void openEventInBrowser(const CalendarApiUtil::CalendarEvent& ev) const;
    void rescheduleEventToDate(const QString& calendarId, const QString& eventId, const QDate& targetDate);
    void importIcsFile();
    void exportVisibleEventsToIcs();
    void exportSingleEventToIcs(const CalendarApiUtil::CalendarEvent& ev);
    void checkAlerts();

    void showEventContextMenu(const CalendarApiUtil::CalendarEvent& ev, const QPoint& globalPos);
    void showDayContextMenu(const QDate& date, const QTime& defaultTime, bool includeTime, const QPoint& globalPos);
    void showCalendarContextMenu(const CalendarApiUtil::CalendarInfo& cal, const QPoint& globalPos);

    CalendarClient m_client;
    CalendarPrefs m_prefs;
    CalendarAlertDispatcher m_alertDispatcher;
    FinderThemeEngine m_themeEngine;
    FinderThemeSpec m_theme;
    QString m_accentHex;
    QHash<QString, QPointer<QDialog>> m_openEventDialogs;
    QPointer<CalendarPrefsDialog> m_prefsDialog;

    CalendarViewMode m_mode = CalendarViewMode::Month;
    QDate m_displayMonth;
    QDate m_miniMonth;
    QDate m_selectedDate;
    QSet<QString> m_hiddenCalendars;
    QString m_selectedEventCalId;
    QString m_selectedEventId;
    bool m_localGroupExpanded = true;
    bool m_googleGroupExpanded = true;
    bool m_msGroupExpanded = true;
    bool m_pendingScrollToWorkday = true;
    bool m_isApplyingUi = false;

    QTimer m_refreshTimer;
    QTimer m_clockTimer;

    QSplitter* m_splitter = nullptr;
    QWidget* m_sidebar = nullptr;
    QFrame* m_toolbar = nullptr;
    QFrame* m_subHeader = nullptr;
    QToolButton* m_sidebarToggleBtn = nullptr;
    QToolButton* m_localGroupBtn = nullptr;
    QListWidget* m_localCalendarsList = nullptr;
    QToolButton* m_googleGroupBtn = nullptr;
    QListWidget* m_calendarsList = nullptr;
    QToolButton* m_msGroupBtn = nullptr;
    QListWidget* m_msCalendarsList = nullptr;
    QFrame* m_eventPopover = nullptr;
    QLabel* m_popoverDot = nullptr;
    QLabel* m_popoverTitle = nullptr;
    QLabel* m_popoverTime = nullptr;
    QLabel* m_popoverLocation = nullptr;
    QLabel* m_popoverNotes = nullptr;
    QPushButton* m_popoverEditBtn = nullptr;
    QPushButton* m_popoverDeleteBtn = nullptr;
    MiniMonthWidget* m_miniCalendar = nullptr;
    QLabel* m_sidebarDayHeading = nullptr;
    QListWidget* m_sidebarAgendaList = nullptr;

    QLabel* m_headerTitle = nullptr;
    QFrame* m_segmentedFrame = nullptr;
    QPushButton* m_dayBtn = nullptr;
    QPushButton* m_weekBtn = nullptr;
    QPushButton* m_monthBtn = nullptr;
    QPushButton* m_yearBtn = nullptr;
    QComboBox* m_tzCombo = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_accountsBtn = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_newEventBtn = nullptr;

    QStackedWidget* m_stack = nullptr;
    HourlyTimelineGrid* m_dayTimeline = nullptr;
    HourlyTimelineGrid* m_weekTimeline = nullptr;
    QScrollArea* m_monthScroll = nullptr;
    QScrollArea* m_yearScroll = nullptr;
    QLabel* m_statusLabel = nullptr;

    QAction* m_actViewDay = nullptr;
    QAction* m_actViewWeek = nullptr;
    QAction* m_actViewMonth = nullptr;
    QAction* m_actViewYear = nullptr;
    QAction* m_actShowSidebar = nullptr;
    QAction* m_actShowWeekNumbers = nullptr;
    QAction* m_actShowBirthdays = nullptr;
    QAction* m_actShowHolidays = nullptr;
    QAction* m_actEditSelected = nullptr;
    QAction* m_actDuplicateSelected = nullptr;
    QAction* m_actDeleteSelected = nullptr;
};
