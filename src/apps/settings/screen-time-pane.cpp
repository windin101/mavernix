#include "screen-time-pane.hpp"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <algorithm>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{
QString storagePath()
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return (dataDir.isEmpty() ? (QDir::homePath() + QStringLiteral("/.local/share")) : dataDir)
           + QStringLiteral("/mavernix/screen-time.json");
}

QString fmtDur(int totalSeconds)
{
    if (totalSeconds <= 0) return QStringLiteral("0m");
    const int hours = totalSeconds / 3600;
    const int mins = (totalSeconds % 3600) / 60;
    if (hours > 0) return mins > 0 ? QStringLiteral("%1h %2m").arg(hours).arg(mins) : QStringLiteral("%1h").arg(hours);
    if (mins > 0) return QStringLiteral("%1m").arg(mins);
    return QStringLiteral("%1s").arg(totalSeconds);
}

QString friendlyName(const QString& appId)
{
    QString s = appId;
    if (s.contains(QLatin1Char('.'))) s = s.section(QLatin1Char('.'), -1);
    s.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!s.isEmpty()) s[0] = s[0].toUpper();
    return s;
}

class WeekChartWidget : public QWidget
{
  public:
    explicit WeekChartWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(130);
    }
    void setData(const QList<QPair<QString, int>>& days)
    {
        bars = days;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (bars.isEmpty()) return;

        int maxSec = 3600;
        for (const auto& pair : bars) maxSec = qMax(maxSec, pair.second);

        const qreal topPad = 14.0;
        const qreal bottomPad = 24.0;
        const qreal chartH = qMax(10.0, height() - topPad - bottomPad);
        const qreal colW = double(width()) / double(bars.size());
        const qreal barW = qMin(34.0, colW * 0.56);
        const QColor accent = palette().color(QPalette::Highlight).isValid()
                                  ? palette().color(QPalette::Highlight)
                                  : QColor(0x00, 0x7a, 0xff);
        const QColor grid = SettingsUI::dividerColor(palette());
        const QColor muted = SettingsUI::mutedTextColor(palette());

        p.setPen(QPen(grid, 1.0));
        p.drawLine(QPointF(0, topPad + chartH), QPointF(width(), topPad + chartH));

        QFont f = SettingsUI::adjustedFont(font(), -2);
        p.setFont(f);

        for (int i = 0; i < bars.size(); ++i)
        {
            const double frac = maxSec > 0 ? double(bars[i].second) / double(maxSec) : 0.0;
            const qreal h = bars[i].second > 0 ? qMax(4.0, chartH * frac) : 0.0;
            const qreal x = i * colW + (colW - barW) / 2.0;
            const qreal y = topPad + chartH - h;

            if (h > 0.0)
            {
                p.setPen(Qt::NoPen);
                p.setBrush(i == bars.size() - 1 ? accent : QColor(accent.red(), accent.green(), accent.blue(), 128));
                p.drawRoundedRect(QRectF(x, y, barW, h), 4.0, 4.0);
            }
            p.setPen(muted);
            p.drawText(QRectF(i * colW, topPad + chartH + 4.0, colW, 18.0), Qt::AlignCenter, bars[i].first);
        }
    }

  private:
    QList<QPair<QString, int>> bars;
};
} // namespace

ScreenTimePane::ScreenTimePane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x58, 0x56, 0xd6), QStringLiteral("preferences-system-time"),
        word("screen_time_title", "Screen Time"),
        word("screen_time_intro", "Track daily desktop usage and most-used applications."), nullptr, this));

    // --- Daily Summary & Chart ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Past 7 Days")));
    auto* chart_card = new SettingsUI::SettingsCard(this);
    auto* chart_host = new QWidget;
    auto* chart_col = new QVBoxLayout(chart_host);
    chart_col->setContentsMargins(0, 0, 0, 0);
    chart_col->setSpacing(8);

    auto* totals_row = new QHBoxLayout;
    today_label = new QLabel(QStringLiteral("Today: 0m"));
    QFont tf = today_label->font();
    tf.setBold(true);
    today_label->setFont(tf);
    avg_label = new QLabel(QStringLiteral("Daily Avg: 0m"));
    avg_label->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    totals_row->addWidget(today_label);
    totals_row->addStretch();
    totals_row->addWidget(avg_label);
    chart_col->addLayout(totals_row);

    auto* week_chart = new WeekChartWidget;
    chart_widget = week_chart;
    chart_col->addWidget(week_chart);
    chart_card->addCustomWidget(chart_host, 16, 12);
    root->addWidget(chart_card);

    // --- Most Used Apps ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Most Used Today")));
    auto* apps_card = new SettingsUI::SettingsCard(this);
    auto* apps_host = new QWidget;
    apps_layout = new QVBoxLayout(apps_host);
    apps_layout->setContentsMargins(0, 0, 0, 0);
    apps_layout->setSpacing(8);
    apps_card->addCustomWidget(apps_host, 16, 12);
    root->addWidget(apps_card);

    // --- Controls ---
    auto* ctrl_row = new QHBoxLayout;
    ctrl_row->addStretch();
    auto* refresh_btn = new QPushButton(QStringLiteral("Refresh"));
    connect(refresh_btn, &QPushButton::clicked, this, &ScreenTimePane::reloadData);
    auto* clear_btn = new QPushButton(QStringLiteral("Clear History…"));
    connect(clear_btn, &QPushButton::clicked, this, [this]() {
        if (QMessageBox::question(this, QStringLiteral("Clear Screen Time History"),
                QStringLiteral("Delete all recorded Screen Time statistics?"))
            == QMessageBox::Yes)
        {
            QFile::remove(storagePath());
            reloadData();
        }
    });
    ctrl_row->addWidget(refresh_btn);
    ctrl_row->addWidget(clear_btn);
    root->addLayout(ctrl_row);
    root->addStretch(1);

    reloadData();
}

void ScreenTimePane::reloadData()
{
    QJsonObject docObj;
    QFile file(storagePath());
    if (file.open(QIODevice::ReadOnly))
    {
        docObj = QJsonDocument::fromJson(file.readAll()).object();
    }

    const QDate today = QDate::currentDate();
    QList<QPair<QString, int>> days;
    int weekTotal = 0;
    int todayTotal = 0;
    for (int offset = 6; offset >= 0; --offset)
    {
        const QDate d = today.addDays(-offset);
        const QJsonObject appsObj = docObj.value(d.toString(Qt::ISODate)).toObject();
        int sum = 0;
        for (auto it = appsObj.begin(); it != appsObj.end(); ++it)
        {
            sum += qMax(0, it.value().toInt());
        }
        days.append({d.toString(QStringLiteral("ddd")), sum});
        weekTotal += sum;
        if (offset == 0) todayTotal = sum;
    }

    today_label->setText(QStringLiteral("Today: %1").arg(fmtDur(todayTotal)));
    avg_label->setText(QStringLiteral("Daily Avg: %1").arg(fmtDur(weekTotal / 7)));
    static_cast<WeekChartWidget*>(chart_widget)->setData(days);

    // Rebuild app list
    while (QLayoutItem* item = apps_layout->takeAt(0))
    {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    const QJsonObject todayObj = docObj.value(today.toString(Qt::ISODate)).toObject();
    QList<QPair<QString, int>> sorted;
    for (auto it = todayObj.begin(); it != todayObj.end(); ++it)
    {
        if (it.value().toInt() > 0) sorted.append({it.key(), it.value().toInt()});
    }
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first.localeAwareCompare(b.first) < 0;
    });

    if (sorted.isEmpty())
    {
        auto* empty = new QLabel(QStringLiteral("No application usage recorded today."));
        empty->setStyleSheet(
            QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
        apps_layout->addWidget(empty);
        return;
    }

    const int maxApps = qMin(8, sorted.size());
    for (int i = 0; i < maxApps; ++i)
    {
        auto* row = new QWidget;
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(new QLabel(friendlyName(sorted[i].first)));
        h->addStretch();
        auto* dur = new QLabel(fmtDur(sorted[i].second));
        dur->setStyleSheet(
            QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
        h->addWidget(dur);
        apps_layout->addWidget(row);
    }
}
