#pragma once

#include <QMainWindow>
#include <QPointer>
#include <QStringList>
#include <QVector>

#include "finder-model.hpp"
#include "finder-ops.hpp"
#include "finder-theme.hpp"

class FinderColumnView;
class FinderIconView;
class FinderInfoDialog;
class FinderListView;
class FinderQuickLookDialog;
class FinderSidebar;
class FinderToolbar;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QSlider;
class QStackedWidget;
class QTabBar;
class QTimer;
class QToolButton;
class QVBoxLayout;
class QWidget;

class FinderWindow : public QMainWindow
{
    Q_OBJECT

  public:
    enum ViewMode
    {
        ViewIcons = 0,
        ViewList = 1,
        ViewColumns = 2,
    };

    explicit FinderWindow(FinderThemeEngine* themeEngine,
                          const QString& initialPath = QString(),
                          QWidget* parent = nullptr);

    void openLocation(const QString& path, bool recordHistory = true);
    void openNewTab(const QString& path);

  private:
    struct TabState
    {
        QString path;
        QStringList history;
        int historyIndex = -1;
        ViewMode viewMode = ViewColumns;
        QString filterText;
    };

    void buildMenuBar();
    void buildUi();
    void rebuildEraLayout(bool fullHeightSidebar);
    void applyTheme(const FinderThemeSpec& spec);
    void switchToTab(int index);
    void closeTab(int index);
    void goBack();
    void goForward();
    void goUp();
    void goToFolderDialog();
    void setViewMode(ViewMode mode);
    void setShowHidden(bool show);
    void setSort(int column, Qt::SortOrder order, bool foldersFirst);
    void updateToolbarState();
    void updatePathBar(const QString& path);
    void updateStatusBar(int itemCount, qint64 freeBytes, const QString& errorMessage);
    void showContextMenu(const QPoint& globalPos, const QVector<FinderEntry>& entries);
    void handleEntryActivated(const FinderEntry& entry);
    void openInTerminal(const QString& dirPath);
    void openInDolphin(const QString& path);
    void refreshCurrent();
    void copySelectedPaths();
    void copySelectedFiles();
    void pasteFiles(bool move);
    void createNewFolder();
    void renameSelected();
    void duplicateSelected();
    void moveSelectedToTrash();
    void putBackSelected();
    void deleteImmediatelySelected();
    void emptyTrash();
    void compressSelected();
    void extractSelected();
    void handleFilesDropped(const QStringList& sourcePaths, const QString& targetDir, bool isMove);
    void handleMoveToTrash(const QStringList& sourcePaths);
    void runFileOp(FinderOpKind kind, const QStringList& sources, const QString& destDir);
    void toggleQuickLook();
    void showGetInfo();
    void setSearchRecursive(bool recursive);
    void runActiveSearch();
    bool isInTrash() const;
    QStringList selectedPaths() const;
    QVector<FinderEntry> currentSelection() const;
    TabState* currentTab();
    const TabState* currentTab() const;

    FinderThemeEngine* m_themeEngine = nullptr;
    FinderThemeSpec m_theme;

    QWidget* m_frameWidget = nullptr;
    QVBoxLayout* m_rootLayout = nullptr;
    QWidget* m_body = nullptr;
    QHBoxLayout* m_bodyLayout = nullptr;
    QWidget* m_rightCol = nullptr;
    QVBoxLayout* m_rightLayout = nullptr;
    FinderToolbar* m_toolbar = nullptr;
    QTabBar* m_tabBar = nullptr;
    QWidget* m_tabRow = nullptr;
    QToolButton* m_newTabBtn = nullptr;
    FinderSidebar* m_sidebar = nullptr;
    QWidget* m_contentFrame = nullptr;
    bool m_usingFullHeightLayout = false;
    bool m_layoutInitialized = false;
    QStackedWidget* m_viewStack = nullptr;
    FinderDirModel* m_model = nullptr;
    FinderIconView* m_iconView = nullptr;
    FinderListView* m_listView = nullptr;
    FinderColumnView* m_columnView = nullptr;
    QWidget* m_pathBar = nullptr;
    QHBoxLayout* m_pathLayout = nullptr;
    QWidget* m_statusBar = nullptr;
    QLabel* m_statusLabel = nullptr;
    QSlider* m_iconSizeSlider = nullptr;
    QLabel* m_errorBanner = nullptr;
    QWidget* m_trashBanner = nullptr;
    QWidget* m_searchScopeBar = nullptr;
    QToolButton* m_scopeHereBtn = nullptr;
    QToolButton* m_scopeSubBtn = nullptr;
    QLabel* m_scopeStatusLabel = nullptr;
    QTimer* m_searchDebounce = nullptr;
    bool m_searchRecursive = false;
    FinderQuickLookDialog* m_quickLook = nullptr;
    QVector<QPointer<FinderInfoDialog>> m_infoDialogs;

    QAction* m_actShowHidden = nullptr;
    QAction* m_actPathBar = nullptr;
    QAction* m_actStatusBar = nullptr;
    QAction* m_actSidebar = nullptr;
    QAction* m_actViewIcons = nullptr;
    QAction* m_actViewList = nullptr;
    QAction* m_actViewColumns = nullptr;

    QVector<TabState> m_tabs;
    int m_currentTabIndex = -1;
    bool m_showHidden = false;
    bool m_showPathBar = true;
    bool m_showStatusBar = true;
    bool m_showSidebar = true;
    int m_sortColumn = FinderDirModel::ColName;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
    bool m_foldersFirst = true;
    int m_lastItemCount = 0;
    qint64 m_lastFreeBytes = -1;
};
