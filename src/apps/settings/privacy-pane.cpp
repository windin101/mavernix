#include "privacy-pane.hpp"

#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{
bool hasCryptDevice(const QJsonArray& arr)
{
    for (const QJsonValue& val : arr)
    {
        const QJsonObject obj = val.toObject();
        const QString type = obj.value(QStringLiteral("type")).toString();
        const QString fstype = obj.value(QStringLiteral("fstype")).toString();
        if (type == QLatin1String("crypt") || fstype == QLatin1String("crypto_LUKS"))
        {
            return true;
        }
        if (obj.contains(QStringLiteral("children")) && hasCryptDevice(obj.value(QStringLiteral("children")).toArray()))
        {
            return true;
        }
    }
    return false;
}
} // namespace

PrivacyPane::PrivacyPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x00, 0x7a, 0xff), QStringLiteral("security-high"),
        word("privacy_title", "Privacy & Security"),
        word("privacy_intro", "Inspect disk encryption, firewall status, and sandboxed Flatpak permissions."),
        nullptr, this));

    // --- System Security ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Security")));
    auto* sec_card = new SettingsUI::SettingsCard(this);
    encryption_label = new QLabel(QStringLiteral("Checking…"));
    firewall_label = new QLabel(QStringLiteral("Checking…"));
    sec_card->addRow(QStringLiteral("Disk encryption (LUKS / FileVault)"), encryption_label);
    sec_card->addRow(QStringLiteral("System firewall"), firewall_label);

    auto* lock_btn = new QPushButton(QStringLiteral("Lock Screen…"));
    connect(lock_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("lock_screen")); });
    sec_card->addRow(QStringLiteral("Password lock"), lock_btn);

    auto* users_btn = new QPushButton(QStringLiteral("Users & Groups…"));
    connect(users_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("users")); });
    sec_card->addRow(QStringLiteral("Accounts"), users_btn);
    root->addWidget(sec_card);

    // Async LUKS check via lsblk
    auto* lsblk_proc = new QProcess(this);
    connect(lsblk_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, lsblk_proc](int code, QProcess::ExitStatus) {
        if (code == 0)
        {
            const QJsonObject obj = QJsonDocument::fromJson(lsblk_proc->readAllStandardOutput()).object();
            const bool encrypted = hasCryptDevice(obj.value(QStringLiteral("blockdevices")).toArray());
            encryption_label->setText(encrypted ? QStringLiteral("Encrypted (LUKS detected)")
                                                : QStringLiteral("Not detected"));
        }
        else
        {
            encryption_label->setText(QStringLiteral("Unavailable"));
        }
        lsblk_proc->deleteLater();
    });
    lsblk_proc->start(QStringLiteral("lsblk"), {QStringLiteral("-J"), QStringLiteral("-o"), QStringLiteral("NAME,TYPE,FSTYPE,MOUNTPOINT")});

    // Async firewall check
    auto* fw_proc = new QProcess(this);
    connect(fw_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, fw_proc](int, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(fw_proc->readAllStandardOutput());
        const QStringList names = {QStringLiteral("ufw"), QStringLiteral("firewalld"), QStringLiteral("nftables"), QStringLiteral("iptables")};
        const QStringList states = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QStringList active;
        for (int i = 0; i < qMin(names.size(), states.size()); ++i)
        {
            if (states[i].trimmed() == QLatin1String("active"))
            {
                active << names[i];
            }
        }
        firewall_label->setText(active.isEmpty() ? QStringLiteral("Off (no active firewall)")
                                                 : QStringLiteral("On (%1)").arg(active.join(QStringLiteral(", "))));
        fw_proc->deleteLater();
    });
    fw_proc->start(QStringLiteral("systemctl"),
        {QStringLiteral("is-active"), QStringLiteral("ufw"), QStringLiteral("firewalld"),
         QStringLiteral("nftables"), QStringLiteral("iptables")});

    // --- Flatpak App Permissions ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("App Permissions (Flatpak)")));
    auto* fp_card = new SettingsUI::SettingsCard(this);
    auto* fp_host = new QWidget;
    auto* fp_row = new QHBoxLayout(fp_host);
    fp_row->setContentsMargins(0, 0, 0, 0);
    fp_row->setSpacing(12);

    flatpak_list = new QListWidget;
    flatpak_list->setFixedSize(210, 160);
    perms_label = new QLabel(QStringLiteral("Select an application to view sandbox permissions."));
    perms_label->setWordWrap(true);
    perms_label->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    fp_row->addWidget(flatpak_list);
    fp_row->addWidget(perms_label, 1);
    fp_card->addCustomWidget(fp_host, 12, 12);
    root->addWidget(fp_card);

    connect(flatpak_list, &QListWidget::currentItemChanged, this,
        [this](QListWidgetItem* current) {
        if (current)
        {
            inspectFlatpakApp(current->data(Qt::UserRole).toString());
        }
    });

    auto* fp_proc = new QProcess(this);
    connect(fp_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, fp_proc](int code, QProcess::ExitStatus) {
        if (code == 0)
        {
            const QStringList lines = QString::fromUtf8(fp_proc->readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            for (const QString& line : lines)
            {
                const QString id = line.section(QLatin1Char('\t'), 0, 0).trimmed();
                const QString name = line.section(QLatin1Char('\t'), 1).trimmed();
                if (!id.isEmpty())
                {
                    auto* item = new QListWidgetItem(name.isEmpty() ? id : name, flatpak_list);
                    item->setData(Qt::UserRole, id);
                }
            }
            if (flatpak_list->count() == 0)
            {
                perms_label->setText(QStringLiteral("No Flatpak applications installed."));
            }
        }
        else
        {
            perms_label->setText(QStringLiteral("Flatpak is unavailable."));
        }
        fp_proc->deleteLater();
    });
    fp_proc->start(QStringLiteral("flatpak"),
        {QStringLiteral("list"), QStringLiteral("--app"), QStringLiteral("--columns=application,name")});

    root->addStretch(1);
}

void PrivacyPane::inspectFlatpakApp(const QString& appId)
{
    if (appId.isEmpty()) return;
    perms_label->setText(QStringLiteral("Loading permissions for %1…").arg(appId));

    auto* p = new QProcess(this);
    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, p, appId](int code, QProcess::ExitStatus) {
        if (code != 0)
        {
            perms_label->setText(QStringLiteral("Could not inspect %1.").arg(appId));
            p->deleteLater();
            return;
        }
        const QString raw = QString::fromUtf8(p->readAllStandardOutput());
        const bool hasNet = raw.contains(QLatin1String("network"));
        const bool hasAudio = raw.contains(QLatin1String("pulseaudio")) || raw.contains(QLatin1String("pipewire"));
        const bool hasCam = raw.contains(QLatin1String("devices=all")) || raw.contains(QLatin1String("video"));
        const bool hasHome = raw.contains(QLatin1String("home")) || raw.contains(QLatin1String("host"));
        perms_label->setText(QStringLiteral(
            "%1\n\n• Network: %2\n• Audio / Mic: %3\n• Camera / Devices: %4\n• Home / Host Files: %5")
            .arg(appId,
                 hasNet ? QStringLiteral("Allowed") : QStringLiteral("Restricted"),
                 hasAudio ? QStringLiteral("Allowed") : QStringLiteral("Restricted"),
                 hasCam ? QStringLiteral("Allowed") : QStringLiteral("Restricted"),
                 hasHome ? QStringLiteral("Allowed") : QStringLiteral("Sandboxed")));
        p->deleteLater();
    });
    p->start(QStringLiteral("flatpak"), {QStringLiteral("info"), QStringLiteral("--show-permissions"), appId});
}
