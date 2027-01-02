#include "activity-window.hpp"

#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"

#include <QAction>
#include <QDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTabBar>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <algorithm>
#include <csignal>

namespace
{

class NumericItem : public QTableWidgetItem
{
  public:
    NumericItem(const QString& text, double sortValue) : QTableWidgetItem(text), m_sort(sortValue) {}
    bool operator<(const QTableWidgetItem& other) const override
    {
        if (const auto* o = dynamic_cast<const NumericItem*>(&other))
        {
            return m_sort < o->m_sort;
        }
        return QTableWidgetItem::operator<(other);
    }

  private:
    double m_sort = 0.0;
};

void pushSample(QList<double>& hist, double value)
{
    hist.append(value);
    while (hist.size() > 60)
    {
        hist.removeFirst();
    }
}

} // namespace

class SparklineWidget : public QWidget
{
  public:
    explicit SparklineWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setMinimumSize(180, 52);
    }

    void setData(const QList<double>& samples, double maxValue, const QColor& stroke, const QColor& bg, const QColor& grid)
    {
        m_samples = samples;
        m_max = qMax(1.0, maxValue);
        m_stroke = stroke;
        m_bg = bg;
        m_grid = grid;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = rect().adjusted(1, 1, -1, -1);
        p.setPen(QPen(m_grid, 1));
        p.setBrush(m_bg);
        p.drawRoundedRect(r, 6, 6);

        p.setPen(QPen(m_grid, 0.5, Qt::DotLine));
        p.drawLine(QPointF(r.left() + 4, r.center().y()), QPointF(r.right() - 4, r.center().y()));

        if (m_samples.size() < 2)
        {
            return;
        }
        QPainterPath line;
        QPainterPath fill;
        const int n = m_samples.size();
        for (int i = 0; i < n; ++i)
        {
            const qreal x = r.left() + 2 + (r.width() - 4) * static_cast<qreal>(i) / qMax(1, n - 1);
            const qreal norm = qBound(0.0, m_samples[i] / m_max, 1.0);
            const qreal y = r.bottom() - 2 - (r.height() - 4) * norm;
            if (i == 0)
            {
                line.moveTo(x, y);
                fill.moveTo(x, r.bottom() - 2);
                fill.lineTo(x, y);
            }
            else
            {
                line.lineTo(x, y);
                fill.lineTo(x, y);
            }
            if (i == n - 1)
            {
                fill.lineTo(x, r.bottom() - 2);
                fill.closeSubpath();
            }
        }
        QColor fillCol = m_stroke;
        fillCol.setAlpha(45);
        p.setPen(Qt::NoPen);
        p.setBrush(fillCol);
        p.drawPath(fill);

        p.setPen(QPen(m_stroke, 1.8));
        p.setBrush(Qt::NoBrush);
        p.drawPath(line);
    }

  private:
    QList<double> m_samples;
    double m_max = 100.0;
    QColor m_stroke = QColor(0x00, 0x7a, 0xff);
    QColor m_bg = QColor(0x1e, 0x1e, 0x20);
    QColor m_grid = QColor(0x40, 0x40, 0x44);
};

ActivityWindow::ActivityWindow(AppThemeEngine* themeEngine, QWidget* parent)
    : QMainWindow(parent), m_themeEngine(themeEngine)
{
    m_spec = themeEngine ? themeEngine->spec() : AppThemeSpec{};
    setWindowTitle(QStringLiteral("Activity Monitor"));
    resize(820, 560);
    buildMenus();
    buildUi();
    applyTheme(m_spec);
    if (m_themeEngine)
    {
        connect(m_themeEngine, &AppThemeEngine::themeChanged, this, &ActivityWindow::applyTheme);
    }

    sampleTick();
    m_timer.setInterval(2000);
    connect(&m_timer, &QTimer::timeout, this, &ActivityWindow::sampleTick);
    m_timer.start();
}

void ActivityWindow::buildMenus()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(QStringLiteral("Close"), QKeySequence::Close, this, &QWidget::close);

    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    viewMenu->addAction(QStringLiteral("CPU"), QKeySequence(QStringLiteral("Ctrl+1")), this, [this]() { m_tabs->setCurrentIndex(0); });
    viewMenu->addAction(QStringLiteral("Memory"), QKeySequence(QStringLiteral("Ctrl+2")), this, [this]() { m_tabs->setCurrentIndex(1); });
    viewMenu->addAction(QStringLiteral("Disk"), QKeySequence(QStringLiteral("Ctrl+3")), this, [this]() { m_tabs->setCurrentIndex(2); });
    viewMenu->addAction(QStringLiteral("Network"), QKeySequence(QStringLiteral("Ctrl+4")), this, [this]() { m_tabs->setCurrentIndex(3); });
    viewMenu->addSeparator();
    viewMenu->addAction(QStringLiteral("Refresh Now"), QKeySequence::Refresh, this, &ActivityWindow::sampleTick);

    auto* procMenu = bar->addMenu(QStringLiteral("&Process"));
    procMenu->addAction(QStringLiteral("Inspect Process"), QKeySequence(QStringLiteral("Ctrl+I")), this, &ActivityWindow::inspectSelected);
    procMenu->addSeparator();
    procMenu->addAction(QStringLiteral("Quit Process"), this, [this]() { quitSelected(false); });
    procMenu->addAction(QStringLiteral("Force Quit…"), this, [this]() { quitSelected(true); });
}

void ActivityWindow::buildUi()
{
    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(10, 8, 10, 10);
    root->setSpacing(8);

    auto* topBar = new QHBoxLayout;
    topBar->setSpacing(8);

    auto* inspectBtn = new QPushButton(QStringLiteral("Inspect"), central);
    connect(inspectBtn, &QPushButton::clicked, this, &ActivityWindow::inspectSelected);
    topBar->addWidget(inspectBtn);

    auto* quitBtn = new QPushButton(QStringLiteral("Force Quit"), central);
    connect(quitBtn, &QPushButton::clicked, this, [this]() { quitSelected(true); });
    topBar->addWidget(quitBtn);

    topBar->addStretch(1);

    m_tabs = new QTabBar(central);
    m_tabs->setExpanding(false);
    m_tabs->addTab(QStringLiteral("CPU"));
    m_tabs->addTab(QStringLiteral("Memory"));
    m_tabs->addTab(QStringLiteral("Disk"));
    m_tabs->addTab(QStringLiteral("Network"));
    connect(m_tabs, &QTabBar::currentChanged, this, [this]() {
        updateTelemetryBar();
        refreshTable();
    });
    topBar->addWidget(m_tabs);

    topBar->addStretch(1);

    m_search = new QLineEdit(central);
    m_search->setPlaceholderText(QStringLiteral("Search"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(180);
    connect(m_search, &QLineEdit::textChanged, this, &ActivityWindow::refreshTable);
    topBar->addWidget(m_search);
    root->addLayout(topBar);

    m_table = new QTableWidget(0, 6, central);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Process Name"),
        QStringLiteral("% CPU"),
        QStringLiteral("Memory"),
        QStringLiteral("Threads"),
        QStringLiteral("PID"),
        QStringLiteral("User"),
    });
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(1, Qt::DescendingOrder);
    m_table->verticalHeader()->setVisible(false);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this]() { inspectSelected(); });
    root->addWidget(m_table, 1);

    auto* bottom = new QHBoxLayout;
    bottom->setSpacing(16);
    m_statLeft = new QLabel(central);
    m_statMid = new QLabel(central);
    m_statRight = new QLabel(central);
    m_spark = new SparklineWidget(central);
    bottom->addWidget(m_statLeft, 1);
    bottom->addWidget(m_spark, 2);
    bottom->addWidget(m_statMid, 1);
    bottom->addWidget(m_statRight, 1);
    root->addLayout(bottom);

    setCentralWidget(central);
}

void ActivityWindow::applyTheme(const AppThemeSpec& spec)
{
    m_spec = spec;
    setStyleSheet(QStringLiteral(
                      "QMainWindow { background: %1; }"
                      "QTableWidget { background: %2; alternate-background-color: %3; color: %4; border: 1px solid %5; gridline-color: %5; }"
                      "QHeaderView::section { background: %6; color: %4; border: none; border-bottom: 1px solid %5; padding: 4px 8px; }"
                      "QLineEdit { background: %7; color: %4; border: 1px solid %8; border-radius: %9px; padding: 3px 8px; }"
                      "QPushButton { background: %10; color: %4; border: 1px solid %8; border-radius: %9px; padding: 4px 10px; }"
                      "QPushButton:hover { background: %11; }"
                      "QTabBar::tab { background: %10; color: %4; border: 1px solid %8; padding: 4px 14px; }"
                      "QTabBar::tab:selected { background: %12; color: %13; border-color: %12; }"
                      "QLabel { color: %4; }")
                      .arg(finderCssColor(spec.windowBg),
                           finderCssColor(spec.contentBg),
                           finderCssColor(spec.altRowBg),
                           finderCssColor(spec.textColor),
                           finderCssColor(spec.divider),
                           finderCssColor(spec.toolbarBottom),
                           finderCssColor(spec.searchBg),
                           finderCssColor(spec.buttonBorder),
                           QString::number(spec.controlRadius),
                           finderCssColor(spec.buttonBg),
                           finderCssColor(spec.buttonHover),
                           finderCssColor(spec.accent),
                           finderCssColor(spec.highlightText)) +
                  finderScrollBarStylesheet(spec));
    menuBar()->setStyleSheet(finderMenuStylesheet(spec));
    updateTelemetryBar();
}

void ActivityWindow::sampleTick()
{
    const CpuTicks cpu = ProcessSampler::readCpuTicks();
    const MemSnapshot mem = ProcessSampler::readMemSnapshot();
    const NetSnapshot net = ProcessSampler::readNetSnapshot();
    const DiskSnapshot disk = ProcessSampler::readDiskSnapshot();

    uint64_t totalDelta = 0;
    if (m_hasPrev)
    {
        totalDelta = cpu.total() >= m_prevCpu.total() ? (cpu.total() - m_prevCpu.total()) : 0;
        const uint64_t busyDelta = cpu.busy() >= m_prevCpu.busy() ? (cpu.busy() - m_prevCpu.busy()) : 0;
        m_lastCpuPct = totalDelta > 0 ? (100.0 * static_cast<double>(busyDelta) / static_cast<double>(totalDelta)) : 0.0;
        m_lastDiskReadRate = (disk.readBytes >= m_prevDisk.readBytes ? (disk.readBytes - m_prevDisk.readBytes) : 0) / 2.0;
        m_lastDiskWriteRate = (disk.writeBytes >= m_prevDisk.writeBytes ? (disk.writeBytes - m_prevDisk.writeBytes) : 0) / 2.0;
        m_lastNetRxRate = (net.rxBytes >= m_prevNet.rxBytes ? (net.rxBytes - m_prevNet.rxBytes) : 0) / 2.0;
        m_lastNetTxRate = (net.txBytes >= m_prevNet.txBytes ? (net.txBytes - m_prevNet.txBytes) : 0) / 2.0;
    }

    m_rows = ProcessSampler::scanProcesses(m_prevProcTicks, totalDelta);
    m_prevProcTicks.clear();
    for (const auto& r : m_rows)
    {
        m_prevProcTicks.insert(r.pid, r.cpuTicks);
    }

    m_prevCpu = cpu;
    m_prevNet = net;
    m_prevDisk = disk;
    m_lastMem = mem;
    m_hasPrev = true;

    pushSample(m_cpuHist, m_lastCpuPct);
    pushSample(m_memHist, m_lastMem.usedPercent());
    pushSample(m_diskHist, m_lastDiskReadRate + m_lastDiskWriteRate);
    pushSample(m_netHist, m_lastNetRxRate + m_lastNetTxRate);

    refreshTable();
    updateTelemetryBar();
}

void ActivityWindow::refreshTable()
{
    const int keepPid = selectedPid();
    const int sortCol = m_table->horizontalHeader()->sortIndicatorSection();
    const Qt::SortOrder sortOrder = m_table->horizontalHeader()->sortIndicatorOrder();
    const QString filter = m_search->text().trimmed().toLower();

    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);

    int rowIdx = 0;
    int restoreRow = -1;
    for (const ProcessRow& r : m_rows)
    {
        if (!filter.isEmpty() &&
            !r.name.toLower().contains(filter) &&
            !r.user.toLower().contains(filter) &&
            !QString::number(r.pid).contains(filter))
        {
            continue;
        }
        m_table->insertRow(rowIdx);
        auto* nameItem = new QTableWidgetItem(r.name);
        nameItem->setData(Qt::UserRole, r.pid);
        m_table->setItem(rowIdx, 0, nameItem);
        m_table->setItem(rowIdx, 1, new NumericItem(QString::number(r.cpuPercent, 'f', 1), r.cpuPercent));
        m_table->setItem(rowIdx, 2, new NumericItem(ProcessSampler::formatKb(r.memRssKb), static_cast<double>(r.memRssKb)));
        m_table->setItem(rowIdx, 3, new NumericItem(QString::number(r.threads), r.threads));
        m_table->setItem(rowIdx, 4, new NumericItem(QString::number(r.pid), r.pid));
        m_table->setItem(rowIdx, 5, new QTableWidgetItem(r.user));
        if (r.pid == keepPid)
        {
            restoreRow = rowIdx;
        }
        ++rowIdx;
    }

    m_table->sortItems(sortCol, sortOrder);
    m_table->setSortingEnabled(true);
    if (restoreRow >= 0)
    {
        for (int i = 0; i < m_table->rowCount(); ++i)
        {
            if (m_table->item(i, 0)->data(Qt::UserRole).toInt() == keepPid)
            {
                m_table->selectRow(i);
                break;
            }
        }
    }
}

void ActivityWindow::updateTelemetryBar()
{
    const int tab = m_tabs ? m_tabs->currentIndex() : 0;
    if (tab == 0)
    {
        m_statLeft->setText(QStringLiteral("<b>CPU Usage:</b> %1%<br>Processes: %2")
                                .arg(m_lastCpuPct, 0, 'f', 1)
                                .arg(m_rows.size()));
        m_statMid->setText(QStringLiteral("<b>Memory Used:</b> %1")
                               .arg(ProcessSampler::formatKb(m_lastMem.usedKb())));
        m_statRight->setText(QStringLiteral("<b>Physical:</b> %1")
                                 .arg(ProcessSampler::formatKb(m_lastMem.totalKb)));
        m_spark->setData(m_cpuHist, 100.0, m_spec.accent, m_spec.contentBg, m_spec.divider);
    }
    else if (tab == 1)
    {
        m_statLeft->setText(QStringLiteral("<b>Physical Memory:</b> %1<br><b>Used:</b> %2")
                                .arg(ProcessSampler::formatKb(m_lastMem.totalKb),
                                     ProcessSampler::formatKb(m_lastMem.usedKb())));
        m_statMid->setText(QStringLiteral("<b>Cached:</b> %1<br><b>Available:</b> %2")
                               .arg(ProcessSampler::formatKb(m_lastMem.cachedKb),
                                    ProcessSampler::formatKb(m_lastMem.availableKb)));
        const uint64_t swapUsed = m_lastMem.swapTotalKb > m_lastMem.swapFreeKb
                                      ? (m_lastMem.swapTotalKb - m_lastMem.swapFreeKb)
                                      : 0;
        m_statRight->setText(QStringLiteral("<b>Swap Used:</b> %1<br><b>Swap Total:</b> %2")
                                 .arg(ProcessSampler::formatKb(swapUsed),
                                      ProcessSampler::formatKb(m_lastMem.swapTotalKb)));
        m_spark->setData(m_memHist, 100.0, QColor(0x34, 0xc7, 0x59), m_spec.contentBg, m_spec.divider);
    }
    else if (tab == 2)
    {
        double peak = 1024.0;
        for (double v : m_diskHist) peak = qMax(peak, v);
        m_statLeft->setText(QStringLiteral("<b>Reads/s:</b> %1/s").arg(ProcessSampler::formatBytes(static_cast<uint64_t>(m_lastDiskReadRate))));
        m_statMid->setText(QStringLiteral("<b>Writes/s:</b> %1/s").arg(ProcessSampler::formatBytes(static_cast<uint64_t>(m_lastDiskWriteRate))));
        m_statRight->setText(QStringLiteral("<b>Total Read:</b> %1").arg(ProcessSampler::formatBytes(m_prevDisk.readBytes)));
        m_spark->setData(m_diskHist, peak, QColor(0xff, 0x9f, 0x0a), m_spec.contentBg, m_spec.divider);
    }
    else
    {
        double peak = 1024.0;
        for (double v : m_netHist) peak = qMax(peak, v);
        m_statLeft->setText(QStringLiteral("<b>Received/s:</b> %1/s").arg(ProcessSampler::formatBytes(static_cast<uint64_t>(m_lastNetRxRate))));
        m_statMid->setText(QStringLiteral("<b>Sent/s:</b> %1/s").arg(ProcessSampler::formatBytes(static_cast<uint64_t>(m_lastNetTxRate))));
        m_statRight->setText(QStringLiteral("<b>Total Rx:</b> %1").arg(ProcessSampler::formatBytes(m_prevNet.rxBytes)));
        m_spark->setData(m_netHist, peak, QColor(0x58, 0x56, 0xd6), m_spec.contentBg, m_spec.divider);
    }
}

int ActivityWindow::selectedPid() const
{
    const int row = m_table->currentRow();
    if (row < 0 || !m_table->item(row, 0))
    {
        return -1;
    }
    return m_table->item(row, 0)->data(Qt::UserRole).toInt();
}

void ActivityWindow::inspectSelected()
{
    const int pid = selectedPid();
    if (pid <= 0) return;
    auto it = std::find_if(m_rows.cbegin(), m_rows.cend(), [pid](const ProcessRow& r) { return r.pid == pid; });
    if (it == m_rows.cend()) return;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("%1 (%2)").arg(it->name).arg(it->pid));
    dlg.resize(440, 260);
    auto* lay = new QVBoxLayout(&dlg);
    auto* summary = new QLabel(
        QStringLiteral("<b>Process:</b> %1<br>"
                       "<b>PID:</b> %2 &nbsp; <b>User:</b> %3 &nbsp; <b>State:</b> %4<br>"
                       "<b>CPU:</b> %5% &nbsp; <b>Memory:</b> %6 &nbsp; <b>Threads:</b> %7")
            .arg(it->name.toHtmlEscaped())
            .arg(it->pid)
            .arg(it->user.toHtmlEscaped(), it->state.toHtmlEscaped())
            .arg(it->cpuPercent, 0, 'f', 1)
            .arg(ProcessSampler::formatKb(it->memRssKb))
            .arg(it->threads),
        &dlg);
    lay->addWidget(summary);
    auto* cmd = new QTextEdit(&dlg);
    cmd->setReadOnly(true);
    cmd->setPlainText(it->cmdline);
    lay->addWidget(cmd, 1);
    auto* closeBtn = new QPushButton(QStringLiteral("Close"), &dlg);
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignRight);
    dlg.exec();
}

void ActivityWindow::quitSelected(bool force)
{
    const int pid = selectedPid();
    if (pid <= 0) return;
    auto it = std::find_if(m_rows.cbegin(), m_rows.cend(), [pid](const ProcessRow& r) { return r.pid == pid; });
    const QString name = (it != m_rows.cend()) ? it->name : QString::number(pid);

    const QString verb = force ? QStringLiteral("Force Quit") : QStringLiteral("Quit");
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("%1 “%2”?").arg(verb, name),
        QStringLiteral("Send %1 to PID %2 (%3)?").arg(force ? QStringLiteral("SIGKILL") : QStringLiteral("SIGTERM")).arg(pid).arg(name),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (ans != QMessageBox::Yes) return;

    if (::kill(pid, force ? SIGKILL : SIGTERM) != 0)
    {
        QMessageBox::warning(this, verb, QStringLiteral("Could not signal PID %1 (permission denied or exited).").arg(pid));
    }
    sampleTick();
}
