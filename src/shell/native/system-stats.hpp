// Live system telemetry provider for desktop widgets: CPU%, CPU temp,
// memory usage, GPU load/temp/VRAM, and deduplicated physical storage volumes.
// Polling timers run only while `active` is true.

#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace SystemStatsUtil
{

struct CpuSample
{
    quint64 idle = 0;
    quint64 total = 0;
    bool valid = false;
};

struct MemSample
{
    double usedGb = 0.0;
    double totalGb = 0.0;
    double percent = 0.0;
    bool valid = false;
};

CpuSample parseProcStatCpuLine(const QString& line);
double computeCpuPercent(const CpuSample& prev, const CpuSample& curr);
MemSample parseProcMeminfo(const QString& content);

} // namespace SystemStatsUtil

class SystemStats : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(int intervalMs READ intervalMs WRITE setIntervalMs NOTIFY intervalMsChanged)
    Q_PROPERTY(double cpuPercent READ cpuPercent NOTIFY updated)
    Q_PROPERTY(double cpuTempC READ cpuTempC NOTIFY updated)
    Q_PROPERTY(double memoryUsedGb READ memoryUsedGb NOTIFY updated)
    Q_PROPERTY(double memoryTotalGb READ memoryTotalGb NOTIFY updated)
    Q_PROPERTY(double memoryPercent READ memoryPercent NOTIFY updated)
    Q_PROPERTY(double gpuPercent READ gpuPercent NOTIFY updated)
    Q_PROPERTY(double gpuTempC READ gpuTempC NOTIFY updated)
    Q_PROPERTY(double gpuVramUsedGb READ gpuVramUsedGb NOTIFY updated)
    Q_PROPERTY(double gpuVramTotalGb READ gpuVramTotalGb NOTIFY updated)
    Q_PROPERTY(double gpuVramPercent READ gpuVramPercent NOTIFY updated)
    Q_PROPERTY(QVariantList storageVolumes READ storageVolumes NOTIFY storageUpdated)

  public:
    explicit SystemStats(QObject* parent = nullptr);

    bool active() const { return isActive; }
    void setActive(bool enabled);

    int intervalMs() const { return pollIntervalMs; }
    void setIntervalMs(int ms);

    double cpuPercent() const { return mCpuPercent; }
    double cpuTempC() const { return mCpuTempC; }
    double memoryUsedGb() const { return mMemoryUsedGb; }
    double memoryTotalGb() const { return mMemoryTotalGb; }
    double memoryPercent() const { return mMemoryPercent; }
    double gpuPercent() const { return mGpuPercent; }
    double gpuTempC() const { return mGpuTempC; }
    double gpuVramUsedGb() const { return mGpuVramUsedGb; }
    double gpuVramTotalGb() const { return mGpuVramTotalGb; }
    double gpuVramPercent() const { return mGpuVramPercent; }
    QVariantList storageVolumes() const { return mStorageVolumes; }

    Q_INVOKABLE void refreshNow();
    Q_INVOKABLE void refreshStorage();

  signals:
    void activeChanged();
    void intervalMsChanged();
    void updated();
    void storageUpdated();

  private:
    void sampleAll();
    void discoverSensors();
    double readCpuTemp() const;
    void readGpuStats();

    bool isActive = false;
    int pollIntervalMs = 2000;
    QTimer pollTimer;
    QTimer storageTimer;

    SystemStatsUtil::CpuSample prevCpuSample;
    bool sensorsDiscovered = false;
    QString cpuTempPath;
    QString gpuDevicePath;
    QString gpuTempPath;

    double mCpuPercent = 0.0;
    double mCpuTempC = -1.0;
    double mMemoryUsedGb = 0.0;
    double mMemoryTotalGb = 0.0;
    double mMemoryPercent = 0.0;
    double mGpuPercent = -1.0;
    double mGpuTempC = -1.0;
    double mGpuVramUsedGb = 0.0;
    double mGpuVramTotalGb = 0.0;
    double mGpuVramPercent = 0.0;
    QVariantList mStorageVolumes;
};
