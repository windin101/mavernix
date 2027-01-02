// Apple-style 6-step First-Login Setup Assistant for Mavernix.

#pragma once

#include <QMainWindow>
#include <QString>
#include <QStringList>

#include "app-theme.hpp"
#include "mailcraft-installer.hpp"
#include "setup-state.hpp"

class GoogleAccountManager;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QStackedWidget;

class SetupWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit SetupWindow(QWidget* parent = nullptr);

  private:
    void setupUi();
    QWidget* buildWelcomePage();
    QWidget* buildAppearancePage();
    QWidget* buildAppsPage();
    QWidget* buildGooglePage();
    QWidget* buildDockWidgetsPage();
    QWidget* buildSummaryPage();

    void goToPage(int index);
    void updateStepIndicators();
    void applyAccentThemeStyles();
    void rebuildThemeButtons();
    QString selectedDesktopTheme() const;
    void refreshGoogleCard();
    void refreshSummary();
    SetupStateUtil::SetupChoices collectChoices() const;
    void beginApply();
    void finishApplyAndExit();

    GoogleAccountManager* m_google = nullptr;
    MailcraftInstaller* m_mailInstaller = nullptr;
    AppThemeEngine* m_themeEngine = nullptr;

    QStringList m_availableThemes;
    QString m_selectedThemeBase;
    bool m_darkMode = false;
    QString m_accentName;
    QString m_accentHex;
    bool m_hasExistingWidgets = false;
    bool m_applying = false;

    QList<QLabel*> m_stepLabels;
    QStackedWidget* m_stack = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_skipBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;

    // Appearance page
    QPushButton* m_lightBtn = nullptr;
    QPushButton* m_darkBtn = nullptr;
    QList<QPushButton*> m_themeButtons;
    QList<QPushButton*> m_accentButtons;

    // Apps page
    QCheckBox* m_calCheck = nullptr;
    QCheckBox* m_remCheck = nullptr;
    QCheckBox* m_conCheck = nullptr;
    QCheckBox* m_notesCheck = nullptr;
    QCheckBox* m_mailCheck = nullptr;
    QLabel* m_mailBadge = nullptr;
    QComboBox* m_browserCombo = nullptr;
    QString m_initialBrowserId;

    // Google / Accounts page
    QLabel* m_googleTitle = nullptr;
    QLabel* m_googleSub = nullptr;
    QLabel* m_googleStatus = nullptr;
    QWidget* m_googleAdvancedBox = nullptr;
    QPushButton* m_googleAdvancedToggle = nullptr;
    QPushButton* m_googleImportBtn = nullptr;
    QPushButton* m_googleAuthBtn = nullptr;

    // Dock & Widgets page
    QCheckBox* m_magCheck = nullptr;
    QCheckBox* m_badgeCheck = nullptr;
    QButtonGroup* m_widgetGroup = nullptr;
    QRadioButton* m_widgetKeep = nullptr;
    QRadioButton* m_widgetNone = nullptr;
    QRadioButton* m_widgetEssentials = nullptr;
    QRadioButton* m_widgetProductivity = nullptr;

    // Summary page
    QLabel* m_summaryLabel = nullptr;
    QProgressBar* m_applyProgress = nullptr;
    QLabel* m_applyStatus = nullptr;
};
