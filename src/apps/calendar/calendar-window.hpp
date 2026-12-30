// macOS Calendar-style Qt 6 window backed by Google Calendar API v3.

#pragma once

#include <QDate>
#include <QMainWindow>
#include <QSet>
#include <QString>

#include "calendar-api.hpp"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QStackedWidget;

class CalendarWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit CalendarWindow(QWidget* parent = nullptr);

  private:
    enum class ViewMode
    {
        Month,
        Week,
        Agenda
    };

    void setupUi();
    void setViewMode(ViewMode mode);
    void navigatePeriod(int delta);
    void goToday();
    void selectDate(const QDate& date, bool fetchIfNeeded = true);
    void requestVisibleRange(bool force = false);
    QPair<QDate, QDate> visibleFetchRange() const;
    void rebuildCalendarsList();
    void rebuildAllViews();
    void rebuildSidebarAgenda();
    void rebuildMonthView();
    void rebuildWeekView();
    void rebuildAgendaView();
    void updateHeaderTitle();
    void updateViewButtons();
    void openCreateDialog(const QDate& date);
    void openEventDialog(const CalendarApiUtil::CalendarEvent& ev);
    void openDialogInternal(const CalendarApiUtil::CalendarEvent* existing, const QDate& defaultDate);

    CalendarClient m_client;
    QString m_accentHex;
    ViewMode m_mode = ViewMode::Month;
    QDate m_displayMonth;
    QDate m_selectedDate;
    QSet<QString> m_hiddenCalendars;

    QListWidget* m_calendarsList = nullptr;
    QLabel* m_sidebarDayHeading = nullptr;
    QListWidget* m_sidebarAgendaList = nullptr;

    QLabel* m_headerTitle = nullptr;
    QPushButton* m_monthBtn = nullptr;
    QPushButton* m_weekBtn = nullptr;
    QPushButton* m_agendaBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_accountsBtn = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QStackedWidget* m_stack = nullptr;
    QScrollArea* m_monthScroll = nullptr;
    QScrollArea* m_weekScroll = nullptr;
    QListWidget* m_agendaList = nullptr;
    QLabel* m_statusLabel = nullptr;
};
