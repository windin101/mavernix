// What this machine is made of, as short lines a person can read: its
// processor, memory, graphics, model, the disk it started from, and the
// system that runs on it.
//
// Everything is read from files any user may read (/proc, /sys, udev's
// notes, /etc/os-release); nothing here needs root or starts a program.
// A fact that cannot be found out is an empty text, and the window then
// leaves its row out.

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class Machine : public QObject
{
    Q_OBJECT

  public:
    // One fact by its name: "processor", "memory", "graphics", "computer",
    // "startup_disk", "os_name", "os_version", "kernel", "host_name",
    // "motherboard", "bios", "architecture", "cpu_topology", "uptime",
    // "display_server".
    // Empty for a name that is not known or a fact that was not found.
    Q_INVOKABLE QString fact(const QString& name) const;
    Q_INVOKABLE QVariantMap storageStats() const;
    Q_INVOKABLE QVariantMap memoryDetails() const;
    Q_INVOKABLE QVariantList displays() const;
    Q_INVOKABLE QVariantList storageVolumes() const;

    QString processor() const;
    QString memory() const;
    QString graphics() const;
    QString computer() const;
    QString startupDisk() const;
    QString osName() const;
    QString osVersion() const;
    QString kernel() const;
    QString hostName() const;

    QString motherboard() const;
    QString biosVersion() const;
    QString architecture() const;
    QString cpuTopology() const;
    QString uptime() const;
    QString displayServer() const;
    QVariantList graphicsDevices() const;
    QString formatSystemReport(
        const QString& desktopName, const QString& mavernixVersion, const QStringList& networkLines) const;

    static QString formatUptimeSeconds(qint64 seconds);
    static QString formatStorageSize(double gigabytes);
    static QString formatCpuTopology(int physicalCores, int logicalThreads);
    static QString parseCpuTopology(const QStringList& cpuinfoLines);
    static QVariantMap parseMemorySlots(const QStringList& udevLines);
    static QString formatComputerName(const QString& sysVendor, const QString& productName,
        const QString& productVersion, const QString& boardVendor, const QString& boardName);
    static QString formatGraphicsSummary(const QStringList& gpuNames);
};
