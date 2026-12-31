// macOS Reminders-style Qt 6 window backed by Google Tasks API v1 and local metadata sidecar.

#pragma once

#include <QMainWindow>
#include <QSet>
#include <QString>
#include <QTimer>

#include "finder-theme.hpp"
#include "reminders-alerts.hpp"
#include "reminders-api.hpp"
#include "reminders-store.hpp"

class QAction;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QStackedWidget;
class QTimeEdit;
class QToolButton;
class QVBoxLayout;
class KanbanColumnWidget;
class RemindersSidebarListWidget;
class RemindersTaskListWidget;
class SmartTileButton;

class RemindersWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit RemindersWindow(QWidget* parent = nullptr);

  protected:
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

  private:
    enum class SmartFilter
    {
        Today,
        Scheduled,
        All,
        Flagged,
        Completed,
        CustomList,
        CustomSmartList,
        TagFilter,
        AllTags
    };

    void setupMenuBar();
    void setupUi();
    void setupInspectorPanel();
    void applyTheme(const FinderThemeSpec& spec);
    void applyRefreshInterval();
    void saveUiState();
    void syncMenuChecks();

    void selectSmartFilter(SmartFilter filter);
    void selectCustomList(const QString& listId);
    void selectCustomSmartList(const QString& smartId);
    void selectTagFilter(const QString& tag);
    void toggleSidebar();
    void setActiveLayout(ReminderViewLayout layout);
    void setActiveSortMode(ReminderSortMode sort);
    ReminderViewLayout activeLayout() const;
    void toggleShowCompleted();
    void clearCompletedInView();

    void updateSmartTiles();
    void rebuildSidebarLists();
    void rebuildTagsSection();
    void rebuildTasks();
    void rebuildListView(const QList<RemindersApiUtil::Task>& filtered);
    void rebuildBoardView(const QList<RemindersApiUtil::Task>& filtered);
    QWidget* createTaskWidget(const RemindersApiUtil::Task& task,
                              const QHash<QString, int>& subtaskCounts,
                              bool showListTag,
                              bool compactCard,
                              QWidget* parent);
    void updateActionStates();

    QString activeTargetListId() const;
    ListMeta listMetaFor(const QString& listId) const;
    ListMeta& mutableListMeta(const QString& listId);
    TaskMeta taskMetaFor(const QString& listId, const QString& taskId) const;
    TaskMeta& mutableTaskMeta(const QString& listId, const QString& taskId);
    const RemindersApiUtil::Task* findTask(const QString& listId, const QString& taskId) const;
    bool activeShowCompleted() const;

    void submitQuickAdd();
    void quickAddToSection(const QString& listId, const QString& sectionId, const QString& title);
    void handleTaskCompletionToggle(const QString& listId, const QString& taskId, bool completed);
    void openEditDialog(const RemindersApiUtil::Task& task);
    void openInspector(const RemindersApiUtil::Task& task);
    void closeInspector();
    void saveInspectorChanges();
    void populateInspectorSections(const QString& listId, const QString& currentSectionId);
    void promptPreferences();
    void toggleFlag(const QString& listId, const QString& taskId);
    void setPriority(const QString& listId, const QString& taskId, ReminderPriority priority);
    void promptNewList();
    void promptEditListInfo(const QString& listId);
    void promptSaveListAsTemplate(const QString& listId);
    void promptNewListFromTemplate();
    void promptNewGroup();
    void promptRenameGroup(const QString& groupId);
    void deleteGroup(const QString& groupId);
    void promptNewSection(const QString& listId);
    void promptRenameSection(const QString& listId, const QString& sectionId);
    void moveSection(const QString& listId, const QString& sectionId, int delta);
    void deleteSection(const QString& listId, const QString& sectionId);
    void toggleSectionCollapsed(const QString& listId, const QString& sectionId, bool isGroceryCategory);
    void promptAddSubtask(const RemindersApiUtil::Task& parentTask);
    void promoteSubtask(const RemindersApiUtil::Task& task);
    void assignTaskSection(const QString& listId, const QString& taskId, const QString& sectionId);
    void reorderTaskRelative(const QString& srcListId, const QString& srcTaskId,
                             const QString& targetListId, const QString& targetTaskId, bool after);
    void nestTaskUnder(const QString& srcListId, const QString& srcTaskId,
                       const QString& targetListId, const QString& targetTaskId);
    void handleDropListOnList(const QString& draggedListId, const QString& targetListId);
    void handleDropListOnGroup(const QString& draggedListId, const QString& groupId);
    void handleUngroupList(const QString& draggedListId);
    void promptNewOrEditSmartList(const QString& smartId = QString());
    void deleteCustomSmartList(const QString& smartId);

    void showTaskContextMenu(const RemindersApiUtil::Task& task, const QPoint& globalPos);
    void showSectionContextMenu(const QString& listId, const QString& sectionId, const QPoint& globalPos);
    void showListContextMenu(const RemindersApiUtil::TaskList& list, const QPoint& globalPos);
    void showGroupContextMenu(const ListGroup& group, const QPoint& globalPos);
    void showSmartListContextMenu(const CustomSmartList& sl, const QPoint& globalPos);

    RemindersClient m_client;
    RemindersStoreData m_store;
    FinderThemeEngine m_themeEngine;
    FinderThemeSpec m_theme;
    QString m_accentHex;

    SmartFilter m_filter = SmartFilter::Today;
    QString m_selectedListId;
    QString m_selectedSmartId;
    QString m_selectedTag;
    QString m_pendingSelectListId;
    QString m_selectedTaskListId;
    QString m_selectedTaskId;
    bool m_globalShowCompleted = false;
    ReminderViewLayout m_globalLayout = ReminderViewLayout::List;
    QSet<QString> m_collapsedParents;
    bool m_hasPendingTemplate = false;
    ListTemplate m_pendingTemplate;
    bool m_isApplyingUi = false;
    QTimer m_refreshTimer;
    RemindersAlertDispatcher m_alertDispatcher;
    QTimer m_alertTimer;
    QString m_inspectorListId;
    QString m_inspectorTaskId;

    QSplitter* m_splitter = nullptr;
    QWidget* m_sidebar = nullptr;
    QScrollArea* m_sidebarScroll = nullptr;
    QFrame* m_toolbar = nullptr;
    QFrame* m_headerFrame = nullptr;

    QToolButton* m_sidebarToggleBtn = nullptr;
    QPushButton* m_newReminderBtn = nullptr;
    QPushButton* m_newSectionBtn = nullptr;
    QFrame* m_viewSegFrame = nullptr;
    QPushButton* m_listViewBtn = nullptr;
    QPushButton* m_colViewBtn = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_accountsBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;

    SmartTileButton* m_todayTile = nullptr;
    SmartTileButton* m_scheduledTile = nullptr;
    SmartTileButton* m_allTile = nullptr;
    SmartTileButton* m_flaggedTile = nullptr;
    SmartTileButton* m_completedTile = nullptr;
    QGridLayout* m_smartGrid = nullptr;

    QLabel* m_pinnedHeading = nullptr;
    RemindersSidebarListWidget* m_pinnedListsWidget = nullptr;
    QLabel* m_listsHeading = nullptr;
    RemindersSidebarListWidget* m_listsWidget = nullptr;
    QLabel* m_tagsHeading = nullptr;
    QWidget* m_tagsContainer = nullptr;
    QGridLayout* m_tagsGrid = nullptr;
    QPushButton* m_addListBtn = nullptr;

    QLabel* m_headerTitle = nullptr;
    QLabel* m_headerCount = nullptr;
    QLabel* m_completedMetaLabel = nullptr;
    QPushButton* m_clearCompletedBtn = nullptr;
    QPushButton* m_toggleCompletedBtn = nullptr;
    QLineEdit* m_quickAddEdit = nullptr;
    QComboBox* m_quickDueCombo = nullptr;
    QPushButton* m_quickAddBtn = nullptr;
    QStackedWidget* m_viewStack = nullptr;
    RemindersTaskListWidget* m_tasksWidget = nullptr;
    QScrollArea* m_boardScroll = nullptr;
    QWidget* m_boardContainer = nullptr;
    QHBoxLayout* m_boardLayout = nullptr;
    QLabel* m_statusLabel = nullptr;

    QFrame* m_inspectorPanel = nullptr;
    QLabel* m_inspHeaderLabel = nullptr;
    QLineEdit* m_inspTitleEdit = nullptr;
    QPlainTextEdit* m_inspNotesEdit = nullptr;
    QLineEdit* m_inspUrlEdit = nullptr;
    QPushButton* m_inspOpenUrlBtn = nullptr;
    QCheckBox* m_inspHasDateCheck = nullptr;
    QDateEdit* m_inspDateEdit = nullptr;
    QCheckBox* m_inspHasTimeCheck = nullptr;
    QTimeEdit* m_inspTimeEdit = nullptr;
    QComboBox* m_inspRepeatCombo = nullptr;
    QComboBox* m_inspEarlyCombo = nullptr;
    QLineEdit* m_inspTagsEdit = nullptr;
    QComboBox* m_inspListCombo = nullptr;
    QComboBox* m_inspSectionCombo = nullptr;
    QCheckBox* m_inspFlagCheck = nullptr;
    QComboBox* m_inspPriorityCombo = nullptr;
    QPushButton* m_inspDeleteBtn = nullptr;
    QPushButton* m_inspSaveBtn = nullptr;

    QAction* m_actPrefs = nullptr;
    QAction* m_actNewSection = nullptr;
    QAction* m_actSaveTemplate = nullptr;
    QAction* m_actShowSidebar = nullptr;
    QAction* m_actViewList = nullptr;
    QAction* m_actViewColumns = nullptr;
    QAction* m_actShowCompleted = nullptr;
    QAction* m_actShowTodayTile = nullptr;
    QAction* m_actShowScheduledTile = nullptr;
    QAction* m_actShowAllTile = nullptr;
    QAction* m_actShowFlaggedTile = nullptr;
    QAction* m_actShowCompletedTile = nullptr;
    QAction* m_actEditTask = nullptr;
    QAction* m_actFlagTask = nullptr;
    QAction* m_actCompleteTask = nullptr;
    QAction* m_actDeleteTask = nullptr;
};
