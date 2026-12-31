#pragma once

#include <QListWidget>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include "finder-model.hpp"
#include "finder-theme.hpp"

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

  protected:
    void paintEvent(QPaintEvent* event) override;

  private:
    void rebuildItems();
    void updateSelectionForPath();
    void showItemContextMenu(const QPoint& pos);
    void ejectDevice(const QString& device, const QString& mountName);
    static QVector<MountLocation> readSystemMounts();

    FinderThemeSpec m_theme;
    QString m_currentPath;
    QVector<MountLocation> m_mounts;
    QListWidget* m_list = nullptr;
    QTimer m_mountTimer;
};
