// Era-themed Qt6 Widgets App Store window for Mavernix.
// Front-end for Arch/Manjaro repositories (AppStream + pamac/pacman),
// Flathub Flatpaks, opt-in AUR search/build, Software Updates, and
// Mavernix GitHub apps/extensions (backend/app_store.py).

#pragma once

#include "finder-theme.hpp"
#include "pkg-backend.hpp"
#include "pkg-catalog.hpp"

#include <QHash>
#include <QMainWindow>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QVector>

class QAction;
class QCheckBox;
class QComboBox;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTimer;
class QVBoxLayout;
class Store;

class AppStoreWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit AppStoreWindow(Store* mavernixStore, const QString& initialPage = QString(),
        const QString& initialQuery = QString(), QWidget* parent = nullptr);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

  private:
    enum class PageKind
    {
        Discover,
        Category,
        Search,
        Installed,
        Updates,
        Artcraft,
        Extensions,
        Detail,
    };

    enum class SourceFilter
    {
        All,
        Repo,
        Flatpak,
    };

    struct NavState
    {
        PageKind kind = PageKind::Discover;
        QString key; // category key, search query, or app id
        bool operator==(const NavState& other) const { return kind == other.kind && key == other.key; }
    };

    void buildUi();
    void buildMenuBar();
    void wireBackendSignals();
    void applyTheme(const FinderThemeSpec& spec);
    void refreshSidebarIcons();

    void navigateTo(const NavState& state, bool recordHistory = true);
    void stepHistory(int delta);
    void updateHistoryButtons();
    void refreshCurrentPage();

    void rebuildDiscoverPage();
    void rebuildBrowsePage(const QString& title, const QString& subtitle, const QVector<PkgBackend::CatalogApp>& items,
        bool appendMore = false);
    void rebuildDetailPage(const PkgBackend::CatalogApp& app);
    void rebuildUpdatesPage();
    void rebuildArtcraftPage();
    void rebuildExtensionsPage();

    QVector<PkgBackend::CatalogApp> filteredAppsForCurrentState() const;
    const PkgBackend::CatalogApp* findCatalogApp(const QString& key) const;
    PkgBackend::CatalogApp* findCatalogAppMutable(const QString& key);
    void updateSidebarBadges();
    void updateSourceFilterButtons();

    QWidget* makeAppCard(const PkgBackend::CatalogApp& app, QWidget* parent);
    QPixmap appIconPixmap(const PkgBackend::CatalogApp& app, int sizePx);
    QPixmap monogramPixmap(const QString& title, int sizePx) const;
    QWidget* makeSourcePill(const QString& text, const QColor& bg, const QColor& fg, QWidget* parent) const;

    void showErrorBanner(const QString& title, const QVector<PkgBackend::PkgErrorInfo>& errors);
    void hideErrorBanner();
    void copyErrorsToClipboard();
    void retryLastFailedAction();

    void startOperationBanner(const QString& title);
    void appendOperationLog(const QString& line, bool isError);
    void hideOperationBanner();

    void handlePrimaryInstallOrOpen(const PkgBackend::CatalogApp& app, PkgBackend::PkgSource source);
    void applyInstalledState(const QSet<QString>& repoPkgs,
        const QVector<PkgBackend::InstalledFlatpakInfo>& flatpaks);
    QString osSummary() const;

    Store* m_mavernixStore = nullptr;
    FinderThemeEngine m_themeEngine;
    FinderThemeSpec m_theme;

    PkgBackend::PkgCatalogManager m_catalogMgr;
    PkgBackend::PkgUpdateManager m_updateMgr;
    PkgBackend::UpdatePrefs m_updatePrefs;
    PkgBackend::UpdateCheckResult m_lastUpdateResult;

    QVector<PkgBackend::CatalogApp> m_catalogApps;
    QVector<PkgBackend::CatalogApp> m_artcraftApps;
    QVector<PkgBackend::CatalogApp> m_aurResults;
    QVector<PkgBackend::CatalogApp> m_currentBrowseList;
    int m_browseShownCount = 0;
    QHash<QString, int> m_catalogIndexById;
    QHash<QString, QPixmap> m_iconCache;

    bool m_catalogLoadedOnce = false;
    bool m_artcraftLoading = false;
    bool m_artcraftLoadedOnce = false;
    bool m_aurSearching = false;
    bool m_checkingUpdates = false;
    bool m_updatesDetailsExpanded = false;
    bool m_opLogExpanded = false;
    bool m_lastErrorWasCatalog = false;
    bool m_lastErrorWasArtcraft = false;
    bool m_lastErrorWasUpdates = false;
    bool m_preserveUpdateErrorOnCheck = false;
    SourceFilter m_sourceFilter = SourceFilter::All;
    QString m_activeSearchQuery;
    PkgBackend::CatalogApp m_detailApp;
    bool m_hasDetailApp = false;

    QVector<NavState> m_history;
    int m_historyIndex = -1;
    QVector<PkgBackend::PkgErrorInfo> m_activeErrors;

    // Shell layout widgets
    QFrame* m_sidebarCard = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QAction* m_searchIconAction = nullptr;
    QCheckBox* m_aurCheck = nullptr;
    QListWidget* m_sidebarList = nullptr;
    QLabel* m_sidebarStatus = nullptr;

    QWidget* m_toolbar = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QLabel* m_toolbarTitle = nullptr;
    QPushButton* m_filterAllBtn = nullptr;
    QPushButton* m_filterRepoBtn = nullptr;
    QPushButton* m_filterFlatpakBtn = nullptr;
    QPushButton* m_refreshBtn = nullptr;

    QFrame* m_indexingBar = nullptr;
    QProgressBar* m_indexingProgress = nullptr;
    QLabel* m_indexingLabel = nullptr;

    QFrame* m_opBanner = nullptr;
    QLabel* m_opPhase = nullptr;
    QProgressBar* m_opProgress = nullptr;
    QPushButton* m_opLogToggleBtn = nullptr;
    QPushButton* m_opCancelBtn = nullptr;
    QPlainTextEdit* m_opLogEdit = nullptr;

    QFrame* m_errorCard = nullptr;
    QLabel* m_errorTitle = nullptr;
    QLabel* m_errorCmd = nullptr;
    QPlainTextEdit* m_errorOutput = nullptr;
    QPointer<QPushButton> m_copyErrorBtn;

    QStackedWidget* m_stack = nullptr;
    QScrollArea* m_discoverScroll = nullptr;
    QVBoxLayout* m_discoverLayout = nullptr;
    QScrollArea* m_browseScroll = nullptr;
    QVBoxLayout* m_browseLayout = nullptr;
    QScrollArea* m_detailScroll = nullptr;
    QVBoxLayout* m_detailLayout = nullptr;
    QScrollArea* m_updatesScroll = nullptr;
    QVBoxLayout* m_updatesLayout = nullptr;
    QScrollArea* m_artcraftScroll = nullptr;
    QVBoxLayout* m_artcraftLayout = nullptr;
    QScrollArea* m_extScroll = nullptr;
    QVBoxLayout* m_extLayout = nullptr;

    QTimer* m_searchDebounce = nullptr;
};
