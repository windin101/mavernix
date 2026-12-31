#pragma once

#include <QListWidget>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include "finder-model.hpp"
#include "finder-theme.hpp"

QString finderConfigJsonPath();
QStringList loadPinnedFavorites(const QString& jsonPath);
bool savePinnedFavorites(const QString& jsonPath, const QStringList& paths);

class FinderSidebar : public QWidget
{
    Q_OBJECT

  public:
    explicit FinderSidebar(QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    void setCurrentPath(const QString& path);
    void refreshMounts();

  signals:
    void locationActivated(const QString& path);
    void openInNewTabRequested(const QString& path);
    void filesDropped(const QStringList& sourcePaths, const QString& targetDir, bool isMove);
    void filesDroppedToTrash(const QStringList& sourcePaths);

  protected:
    void paintEvent(QPaintEvent* event) override;

  private:
    void rebuildItems();
    void updateSelectionForPath();
    void showItemContextMenu(const QPoint& pos);
    void ejectDevice(const QString& device, const QString& mountName);
    void pinFavorites(const QStringList& folderPaths, int insertIndex);
    void removePinnedFavorite(const QString& path);
    static QVector<MountLocation> readSystemMounts();

    FinderThemeSpec m_theme;
    QString m_currentPath;
    QVector<MountLocation> m_mounts;
    QStringList m_pinnedFavorites;
    QListWidget* m_list = nullptr;
    QTimer m_mountTimer;
};
