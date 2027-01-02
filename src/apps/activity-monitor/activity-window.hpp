#pragma once

#include "app-theme.hpp"
#include "process-sampler.hpp"

#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QTimer>

class QLabel;
class QLineEdit;
class QTabBar;
class QTableWidget;
class SparklineWidget;

class ActivityWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit ActivityWindow(AppThemeEngine* themeEngine, QWidget* parent = nullptr);

  private:
    void buildMenus();
    void buildUi();
    void applyTheme(const AppThemeSpec& spec);
    void sampleTick();
    void refreshTable();
    void updateTelemetryBar();
    void inspectSelected();
    void quitSelected(bool force);
    int selectedPid() const;

    AppThemeEngine* m_themeEngine = nullptr;
    AppThemeSpec m_spec;
    QTimer m_timer;

    QTabBar* m_tabs = nullptr;
    QLineEdit* m_search = nullptr;
    QTableWidget* m_table = nullptr;
    SparklineWidget* m_spark = nullptr;
    QLabel* m_statLeft = nullptr;
    QLabel* m_statMid = nullptr;
    QLabel* m_statRight = nullptr;

    CpuTicks m_prevCpu;
    NetSnapshot m_prevNet;
    DiskSnapshot m_prevDisk;
    QMap<int, uint64_t> m_prevProcTicks;
    QList<ProcessRow> m_rows;
    bool m_hasPrev = false;

    double m_lastCpuPct = 0.0;
    MemSnapshot m_lastMem;
    double m_lastDiskReadRate = 0.0;
    double m_lastDiskWriteRate = 0.0;
    double m_lastNetRxRate = 0.0;
    double m_lastNetTxRate = 0.0;

    QList<double> m_cpuHist;
    QList<double> m_memHist;
    QList<double> m_diskHist;
    QList<double> m_netHist;
};
