// Mounted volumes shown on the desktop (hard disks, external disks, optical
// discs / iPods / MTP devices, and connected network servers). Polls
// /proc/mounts and watches ~/.config/mavernix/finder.json for custom drive
// labels.

#pragma once

#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>
#include <functional>

struct DesktopVolumeEntry
{
    QString name;
    QString path;
    QString icon;
    QString genericIcon;
    QString volumeKind; // "hard_disk", "external_disk", "optical_disk", "connected_server"
    QString device;
    bool ejectable = false;
};

QString blockDeviceParentName(const QString& devicePath);
QMap<QString, QString> loadFinderCustomLabels(const QString& jsonPath);

QVector<DesktopVolumeEntry> parseDesktopVolumes(
    const QString& procMountsText,
    const QString& homeDir,
    const QMap<QString, QString>& customLabels,
    const QStringList& gvfsEntries = {},
    const QString& gvfsRoot = {},
    const std::function<bool(const QString& device)>& isRemovableDevice = {});

class DesktopVolumes : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QVariantList volumes READ volumes NOTIFY volumesChanged)

  public:
    explicit DesktopVolumes(QObject* parent = nullptr);

    bool active() const;
    void setActive(bool active);
    QVariantList volumes() const;

    Q_INVOKABLE void eject(const QString& mountPath, const QString& device);
    Q_INVOKABLE void refresh();

  signals:
    void activeChanged();
    void volumesChanged();

  private:
    void ensureConfigWatched();

    bool m_active = false;
    QVariantList m_volumes;
    QTimer m_timer;
    QFileSystemWatcher m_watcher;
    QString m_configDir;
    QString m_finderJsonPath;
};
