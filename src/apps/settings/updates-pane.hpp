// macOS-style Software Update pane for mavernix-settings.
// Reuses PkgBackend for Arch/Manjaro (pamac / pacman), Flatpak, optional AUR,
// and firmware (fwupdmgr) updates with full fault-finding error diagnostics.

#pragma once

#include <QPointer>
#include <QWidget>

#include "pkg-backend.hpp"

class Choices;
class QFrame;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

class UpdatesPane : public QWidget
{
    Q_OBJECT

  public:
    explicit UpdatesPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void updateCountChanged(int count);

  private:
    void populate();
    void startCheck();
    void startUpdateAll();
    void startSingleFlatpak(const QString& appId, bool isUser);
    void startSingleAur(const QString& pkgName);
    void setRowUpdateButtonsEnabled(bool enabled);
    void openAutoUpdateSettings();
    void showErrorCard(const QString& title, const QVector<PkgBackend::PkgErrorInfo>& errors);
    void hideErrorCard();
    void appendLogLine(const QString& line, bool isError);
    void copyErrorsToClipboard();
    QString buildOsSummary() const;
    void refreshHeroSummary();
    void rebuildDetailsList();

    Choices& choices;
    PkgBackend::PkgUpdateManager m_manager;
    PkgBackend::UpdatePrefs m_prefs;
    PkgBackend::UpdateCheckResult m_lastResult;
    QVector<PkgBackend::PkgErrorInfo> m_activeErrors;

    bool m_checking = false;
    bool m_updating = false;
    bool m_moreInfoExpanded = false;
    bool m_logExpanded = false;
    bool m_rebootRequired = false;
    bool m_preserveErrorOnNextCheck = false;

    // Hero card widgets
    QLabel* m_heroTitle = nullptr;
    QLabel* m_heroSub = nullptr;
    QLabel* m_heroDesc = nullptr;
    QPushButton* m_updateNowBtn = nullptr;
    QPushButton* m_checkNowBtn = nullptr;
    QPushButton* m_moreInfoBtn = nullptr;
    QFrame* m_detailsCard = nullptr;
    QWidget* m_detailsHost = nullptr;
    QVBoxLayout* m_detailsLayout = nullptr;
    QVector<QPointer<QPushButton>> m_rowUpdateBtns;

    // Progress card widgets
    QFrame* m_progressCard = nullptr;
    QLabel* m_progressPhase = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_toggleLogBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPlainTextEdit* m_liveLogEdit = nullptr;

    // Error / fault-finding card widgets
    QFrame* m_errorCard = nullptr;
    QLabel* m_errorTitle = nullptr;
    QLabel* m_errorCmd = nullptr;
    QPlainTextEdit* m_errorOutput = nullptr;
    QPointer<QPushButton> m_copyErrorBtn;

    // Restart banner
    QFrame* m_restartCard = nullptr;

    // Footer status rows
    QLabel* m_installedVal = nullptr;
    QLabel* m_autoVal = nullptr;
};
