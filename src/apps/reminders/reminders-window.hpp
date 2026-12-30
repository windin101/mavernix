// macOS Reminders-style two-pane Qt 6 window backed by Google Tasks.

#pragma once

#include <QMainWindow>
#include <QString>

#include "reminders-api.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class RemindersWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit RemindersWindow(QWidget* parent = nullptr);

  private:
    enum class SmartFilter
    {
        Today,
        Scheduled,
        All,
        Completed,
        CustomList
    };

    void setupUi();
    void updateSmartButtons();
    void rebuildLists();
    void rebuildTasks();
    void selectSmartFilter(SmartFilter filter);
    void submitQuickAdd();
    void openEditDialog(const RemindersApiUtil::Task& task);
    void promptNewList();
    QString activeTargetListId() const;

    RemindersClient m_client;
    QString m_accentHex;
    SmartFilter m_filter = SmartFilter::Today;
    QString m_selectedListId;
    QString m_pendingSelectListId;

    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_todayBtn = nullptr;
    QPushButton* m_scheduledBtn = nullptr;
    QPushButton* m_allBtn = nullptr;
    QPushButton* m_completedBtn = nullptr;
    QListWidget* m_listsWidget = nullptr;

    QLabel* m_headerTitle = nullptr;
    QLabel* m_headerCount = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_accountsBtn = nullptr;
    QLineEdit* m_quickAddEdit = nullptr;
    QComboBox* m_quickDueCombo = nullptr;
    QPushButton* m_quickAddBtn = nullptr;
    QListWidget* m_tasksWidget = nullptr;
    QLabel* m_statusLabel = nullptr;
};
