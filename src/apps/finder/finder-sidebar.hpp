#pragma once

#include <QListWidget>
#include <QMap>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include "finder-model.hpp"
#include "finder-theme.hpp"

struct FinderWindowPrefs
{
    int width = 1080;
    int height = 680;
    int viewMode = 2; // ViewColumns
    int iconSize = 64;
    bool showPathBar = true;
    bool showStatusBar = true;
    bool showSidebar = true;
    bool showHidden = false;
    bool favoritesCollapsed = false;
    bool devicesCollapsed = false;
    bool tagsCollapsed = false;
    QString newWindowPath;
    bool foldersFirst = true;
    bool confirmEmptyTrash = true;
    bool confirmDeleteImmediately = true;
    bool defaultSearchRecursive = false;
    bool showThumbnails = true;
    bool showExtensions = true;
    bool warnExtensionChange = true;
    bool openFoldersInNewWindow = false;
    bool showMacintoshHd = true;
    bool showExternalDisks = true;
    bool showNetworkServers = true;
    bool showMountedDevices = true;
    bool showSidebarTags = true;
    QStringList hiddenSidebarKeys;
};

struct SidebarLocationItem
{
    QString path;
    QString displayLabel;
    bool isRoot = false;
    bool isRemovable = false;
    bool isNetwork = false;
};

QString finderConfigJsonPath();
QStringList loadPinnedFavorites(const QString& jsonPath);
bool savePinnedFavorites(const QString& jsonPath, const QStringList& paths);
QStringList loadFavoritesOrder(const QString& jsonPath);
bool saveFavoritesOrder(const QString& jsonPath, const QStringList& orderedPaths);
QStringList buildOrderedFavorites(const QStringList& defaultPaths,
                                  const QStringList& pinnedPaths,
                                  const QStringList& savedOrder);
QStringList reorderFavoritePath(const QStringList& currentOrder,
                                const QString& movingPath,
                                int targetIndex);
int locationSortTier(bool isRoot, bool isRemovable, bool isNetwork);
QStringList loadDevicesOrder(const QString& jsonPath);
bool saveDevicesOrder(const QString& jsonPath, const QStringList& orderedPaths);
QStringList buildOrderedLocations(const QVector<SidebarLocationItem>& items,
                                  const QStringList& savedOrder);
FinderWindowPrefs loadFinderWindowPrefs(const QString& jsonPath);
bool saveFinderWindowPrefs(const QString& jsonPath, const FinderWindowPrefs& prefs);
QMap<QString, QString> loadCustomLabels(const QString& jsonPath);
bool saveCustomLabel(const QString& jsonPath, const QString& path, const QString& label);
QString displayLabelForPath(const QString& path,
                            const QString& fallback,
                            const QMap<QString, QString>& labels);

class FinderSidebar : public QWidget
{
    Q_OBJECT

  public:
    explicit FinderSidebar(QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    void setCurrentPath(const QString& path);
    void setActiveTag(const QString& tagName);
    void refreshMounts();
    void reloadCustomLabels();
    void reloadFromPrefs();
    const QMap<QString, QString>& customLabels() const { return m_customLabels; }

  signals:
    void locationActivated(const QString& path);
    void openInNewTabRequested(const QString& path);
    void filesDropped(const QStringList& sourcePaths, const QString& targetDir, bool isMove);
    void filesDroppedToTrash(const QStringList& sourcePaths);
    void getInfoRequested(const QString& path);
    void customLabelChanged(const QString& path, const QString& newLabel);
    void tagActivated(const QString& tagName);

  protected:
    void paintEvent(QPaintEvent* event) override;

  private:
    void rebuildItems();
    void updateSelectionForPath();
    void showItemContextMenu(const QPoint& pos);
    void startInlineRename(QListWidgetItem* item);
    void ejectDevice(const QString& device, const QString& mountName);
    void pinFavorites(const QStringList& folderPaths, int insertIndex);
    void removePinnedFavorite(const QString& path);
    void toggleSectionCollapsed(int section);
    void reorderFavorite(const QString& path, int targetIndex);
    void reorderDevice(const QString& path, int targetIndex);
    void resetDevicesOrder();
    QStringList currentFavoritesOrder() const;
    QStringList currentDevicesOrder() const;
    static QVector<MountLocation> readSystemMounts();

    FinderThemeSpec m_theme;
    QString m_currentPath;
    QVector<MountLocation> m_mounts;
    QStringList m_pinnedFavorites;
    QStringList m_favoritesOrder;
    QStringList m_devicesOrder;
    QMap<QString, QString> m_customLabels;
    FinderWindowPrefs m_prefs;
    bool m_favoritesCollapsed = false;
    bool m_devicesCollapsed = false;
    bool m_tagsCollapsed = false;
    QString m_activeTag;
    QListWidget* m_list = nullptr;
    QWidget* m_trafficRow = nullptr;
    QWidget* m_trafficLights = nullptr;
    QTimer m_mountTimer;
};
