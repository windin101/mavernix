#include "battery-pane.hpp"

#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLabel>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{
class ChargeBarWidget : public QWidget
{
  public:
    explicit ChargeBarWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(16);
    }
    void setPercent(double pct)
    {
        percent = qBound(0.0, pct, 100.0);
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(SettingsUI::cardBorderColor(palette()), 1.0));
        p.setBrush(SettingsUI::isDarkPalette(palette()) ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 18));
        p.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 5.0, 5.0);

        const double fillW = (width() - 2.0) * (percent / 100.0);
        if (fillW > 2.0)
        {
            p.setPen(Qt::NoPen);
            const QColor col = percent <= 15.0 ? QColor(0xff, 0x3b, 0x30)
                             : (percent <= 30.0 ? QColor(0xff, 0x95, 0x00) : QColor(0x34, 0xc7, 0x59));
            p.setBrush(col);
            p.drawRoundedRect(QRectF(1.0, 1.0, fillW, height() - 2.0), 4.5, 4.5);
        }
    }

  private:
    double percent = 0.0;
};
} // namespace

BatteryPane::BatteryPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x34, 0xc7, 0x59), QStringLiteral("battery"),
        word("battery_title", "Battery"),
        word("battery_intro", "View battery health and choose system energy power mode."), nullptr, this));

    // --- Battery Status ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Battery Status")));
    auto* status_card = new SettingsUI::SettingsCard(this);
    auto* st_host = new QWidget;
    auto* st_col = new QVBoxLayout(st_host);
    st_col->setContentsMargins(0, 0, 0, 0);
    st_col->setSpacing(6);

    status_label = new QLabel(QStringLiteral("Checking power source…"));
    QFont sf = status_label->font();
    sf.setBold(true);
    status_label->setFont(sf);
    detail_label = new QLabel;
    detail_label->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));

    auto* charge_bar = new ChargeBarWidget;
    bar_widget = charge_bar;
    bar_widget->setVisible(false);

    st_col->addWidget(status_label);
    st_col->addWidget(charge_bar);
    st_col->addWidget(detail_label);
    status_card->addCustomWidget(st_host, 16, 12);
    root->addWidget(status_card);

    // Query UPower DisplayDevice asynchronously
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.UPower"),
        QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("GetAll"));
    call << QStringLiteral("org.freedesktop.UPower.Device");
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, charge_bar](QDBusPendingCallWatcher* w) {
        const QDBusPendingReply<QVariantMap> reply = *w;
        w->deleteLater();
        if (reply.isError())
        {
            status_label->setText(QStringLiteral("AC Power (UPower unavailable)"));
            return;
        }
        const QVariantMap props = reply.value();
        has_battery = props.value(QStringLiteral("IsPresent")).toBool();
        if (!has_battery)
        {
            status_label->setText(QStringLiteral("AC Power (No Battery Present)"));
            detail_label->setText(QStringLiteral("This computer is powered directly from mains electricity."));
            bar_widget->setVisible(false);
            return;
        }
        charge_pct = props.value(QStringLiteral("Percentage")).toDouble();
        const uint state = props.value(QStringLiteral("State")).toUInt();
        const double rate = props.value(QStringLiteral("EnergyRate")).toDouble();
        const double capacity = props.value(QStringLiteral("Capacity")).toDouble();
        const QString stateStr = state == 1 ? QStringLiteral("Charging")
                               : (state == 4 ? QStringLiteral("Fully Charged") : QStringLiteral("On Battery"));
        status_label->setText(QStringLiteral("%1% — %2").arg(qRound(charge_pct)).arg(stateStr));
        charge_bar->setPercent(charge_pct);
        bar_widget->setVisible(true);

        QStringList details;
        if (capacity > 0.0)
        {
            details << QStringLiteral("Health: %1%").arg(qRound(capacity));
        }
        if (rate > 0.05)
        {
            details << QStringLiteral("Rate: %1 W").arg(rate, 0, 'f', 1);
        }
        detail_label->setText(details.join(QStringLiteral("  •  ")));
    });

    // --- Power Mode ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Energy Mode")));
    auto* mode_card = new SettingsUI::SettingsCard(this);
    profile_combo = new QComboBox;
    profile_combo->setMaximumWidth(220);
    profile_combo->addItem(QStringLiteral("Low Power"), QStringLiteral("power-saver"));
    profile_combo->addItem(QStringLiteral("Automatic"), QStringLiteral("balanced"));
    profile_combo->addItem(QStringLiteral("High Power"), QStringLiteral("performance"));
    profile_combo->setEnabled(false);
    profile_note = new QLabel;
    profile_note->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    mode_card->addRow(QStringLiteral("Power mode"), profile_combo);
    connect(profile_combo, &QComboBox::activated, this, [this]() {
        const QString next = profile_combo->currentData().toString();
        auto* p = new QProcess(this);
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), p, &QObject::deleteLater);
        p->start(QStringLiteral("powerprofilesctl"), {QStringLiteral("set"), next});
    });

    auto* pp_proc = new QProcess(this);
    connect(pp_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, pp_proc](int code, QProcess::ExitStatus) {
        if (code == 0)
        {
            const QString cur = QString::fromUtf8(pp_proc->readAllStandardOutput()).trimmed();
            const int idx = profile_combo->findData(cur);
            if (idx >= 0)
            {
                profile_combo->setCurrentIndex(idx);
            }
            profile_combo->setEnabled(true);
        }
        pp_proc->deleteLater();
    });
    pp_proc->start(QStringLiteral("powerprofilesctl"), {QStringLiteral("get")});

    auto* timers_btn = new QPushButton(QStringLiteral("Energy & Sleep Timers…"));
    connect(timers_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("energy")); });
    mode_card->addRow(QStringLiteral("Sleep schedule"), timers_btn);

    auto* lock_btn = new QPushButton(QStringLiteral("Lock Screen…"));
    connect(lock_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("lock_screen")); });
    mode_card->addRow(QStringLiteral("Lock Screen"), lock_btn);

    root->addWidget(mode_card);
    root->addStretch(1);
}
