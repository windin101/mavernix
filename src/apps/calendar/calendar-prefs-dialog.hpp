// 4-tab macOS-style Calendar Preferences dialog (General, Accounts, Alerts, Advanced).

#pragma once

#include <QDialog>
#include <QList>
#include <QString>
#include <QVector>

#include "calendar-api.hpp"
#include "calendar-prefs.hpp"
#include "finder-theme.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QStackedWidget;
class QToolButton;

class CalendarPrefsDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit CalendarPrefsDialog(const CalendarPrefs& prefs,
                                 const QList<CalendarApiUtil::CalendarInfo>& calendars,
                                 bool googleConnected,
                                 bool googleCalendarEnabled,
                                 const QString& googleEmail,
                                 const FinderThemeSpec& theme,
                                 QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    void setAccountStatus(bool googleConnected, bool googleCalendarEnabled, const QString& googleEmail);

  signals:
    void preferencesChanged(const CalendarPrefs& updated);
    void googleCalendarEnabledToggled(bool enabled);
    void openInternetAccountsRequested();

  private:
    QWidget* buildGeneralTab();
    QWidget* buildAccountsTab();
    QWidget* buildAlertsTab();
    QWidget* buildAdvancedTab();

    void loadValues();
    void saveAndEmit();
    void rebuildTabIcons();
    void updateWindowTitleForTab(int index);
    void syncAccountDescriptionLabels();

    CalendarPrefs m_prefs;
    QList<CalendarApiUtil::CalendarInfo> m_calendars;
    bool m_googleConnected = false;
    bool m_googleCalendarEnabled = false;
    QString m_googleEmail;
    FinderThemeSpec m_theme;
    bool m_loading = false;

    QWidget* m_tabStrip = nullptr;
    QVector<QToolButton*> m_tabButtons;
    QStackedWidget* m_stack = nullptr;
    QVector<QComboBox*> m_allCombos;

    // General
    QComboBox* m_defaultAppCombo = nullptr;
    QComboBox* m_daysPerWeekCombo = nullptr;
    QComboBox* m_startWeekOnCombo = nullptr;
    QComboBox* m_scrollModeCombo = nullptr;
    QComboBox* m_dayStartCombo = nullptr;
    QComboBox* m_dayEndCombo = nullptr;
    QComboBox* m_hoursShownCombo = nullptr;
    QComboBox* m_defaultCalCombo = nullptr;
    QCheckBox* m_showBirthdaysCheck = nullptr;
    QCheckBox* m_showHolidaysCheck = nullptr;

    // Accounts
    QListWidget* m_accountsList = nullptr;
    QCheckBox* m_accountEnableCheck = nullptr;
    QLineEdit* m_accountDescEdit = nullptr;
    QLabel* m_userNameLabel = nullptr;
    QComboBox* m_refreshCombo = nullptr;

    // Alerts
    QComboBox* m_alertsAccountCombo = nullptr;
    QComboBox* m_eventAlertCombo = nullptr;
    QComboBox* m_allDayAlertCombo = nullptr;
    QComboBox* m_birthdayAlertCombo = nullptr;
    QCheckBox* m_alertsLocalOnlyCheck = nullptr;
    QCheckBox* m_notifySharedCheck = nullptr;
    QCheckBox* m_notifyInvitesCheck = nullptr;

    // Advanced
    QCheckBox* m_tzSupportCheck = nullptr;
    QCheckBox* m_yearEventsCheck = nullptr;
    QCheckBox* m_weekNumbersCheck = nullptr;
    QCheckBox* m_separateWindowsCheck = nullptr;
    QCheckBox* m_askChangesCheck = nullptr;
};
