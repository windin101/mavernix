#include "general-pane.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QStorageInfo>
#include <QSysInfo>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{
class StorageBarWidget : public QWidget
{
  public:
    explicit StorageBarWidget(double usedRatio, QWidget* parent = nullptr)
        : QWidget(parent), ratio(qBound(0.0, usedRatio, 1.0))
    {
        setFixedHeight(16);
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF track(0.5, 0.5, width() - 1.0, height() - 1.0);
        p.setPen(QPen(SettingsUI::cardBorderColor(palette()), 1.0));
        p.setBrush(SettingsUI::isDarkPalette(palette()) ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 18));
        p.drawRoundedRect(track, 5.0, 5.0);

        const double fillW = qMax(ratio > 0.01 ? 8.0 : 0.0, (width() - 2.0) * ratio);
        if (fillW > 0.0)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(ratio > 0.90 ? QColor(0xff, 0x3b, 0x30) : QColor(0x00, 0x7a, 0xff));
            p.drawRoundedRect(QRectF(1.0, 1.0, fillW, height() - 2.0), 4.5, 4.5);
        }
    }

  private:
    double ratio = 0.0;
};

QWidget* makeDisclosureRow(const QString& title, const QString& subtitle, const std::function<void()>& onClick)
{
    auto* btn = new QPushButton;
    btn->setFlat(true);
    btn->setProperty("modernCustom", true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setMinimumHeight(40);
    btn->setStyleSheet(QStringLiteral(
        "QPushButton { border: none; border-radius: 6px; padding: 6px 12px; text-align: left; background: transparent; }"
        "QPushButton:hover { background: rgba(128, 128, 128, 22); }"));

    auto* row = new QHBoxLayout(btn);
    row->setContentsMargins(2, 0, 2, 0);
    row->setSpacing(10);

    auto* col = new QVBoxLayout;
    col->setSpacing(1);
    auto* t = new QLabel(title);
    QFont tf = t->font();
    tf.setBold(true);
    t->setFont(tf);
    col->addWidget(t);
    if (!subtitle.isEmpty())
    {
        auto* s = new QLabel(subtitle);
        s->setStyleSheet(QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(btn->palette()))));
        s->setFont(SettingsUI::adjustedFont(s->font(), -2));
        col->addWidget(s);
    }
    row->addLayout(col, 1);

    auto* chev = new QLabel(QStringLiteral("›"));
    QFont cf = chev->font();
    cf.setPixelSize(18);
    chev->setFont(cf);
    row->addWidget(chev);

    QObject::connect(btn, &QPushButton::clicked, btn, onClick);
    return btn;
}
} // namespace

GeneralPane::GeneralPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x8e, 0x8e, 0x93), QStringLiteral("preferences-system"),
        word("general_title", "General"),
        word("general_intro", "Manage system information, software updates, storage, language, and sharing."),
        nullptr, this));

    // --- Computer Name ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Computer Name")));
    auto* name_card = new SettingsUI::SettingsCard(this);
    auto* name_host = new QWidget;
    auto* name_row = new QHBoxLayout(name_host);
    name_row->setContentsMargins(0, 0, 0, 0);
    name_row->setSpacing(8);

    const QString hostName = QSysInfo::machineHostName();
    hostname_edit = new QLineEdit(hostName);
    hostname_edit->setMaximumWidth(210);
    auto* apply_btn = new QPushButton(QStringLiteral("Apply"));
    hostname_status = new QLabel;
    hostname_status->setFont(SettingsUI::adjustedFont(hostname_status->font(), -2));
    connect(apply_btn, &QPushButton::clicked, this, [this]() {
        const QString next = hostname_edit->text().trimmed();
        if (next.isEmpty())
        {
            return;
        }
        auto* proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, proc](int code, QProcess::ExitStatus) {
            hostname_status->setText(code == 0 ? QStringLiteral("Saved") : QStringLiteral("Failed"));
            proc->deleteLater();
        });
        proc->start(QStringLiteral("hostnamectl"), {QStringLiteral("set-hostname"), next});
    });
    name_row->addWidget(hostname_edit);
    name_row->addWidget(apply_btn);
    name_row->addWidget(hostname_status);
    name_card->addRow(QStringLiteral("Hostname"), name_host,
        QStringLiteral("Local network address: %1.local").arg(hostName));
    root->addWidget(name_card);

    // --- General Sub-Panes ---
    auto* nav_card = new SettingsUI::SettingsCard(this);
    nav_card->addCustomWidget(makeDisclosureRow(QStringLiteral("About"),
        QStringLiteral("Hardware, OS version, kernel, and system report"),
        [this]() { emit openPaneRequested(QStringLiteral("about")); }), 6, 2);
    nav_card->addCustomWidget(makeDisclosureRow(QStringLiteral("Software Update"),
        QStringLiteral("Check for system and Flatpak updates"),
        [this]() { emit openPaneRequested(QStringLiteral("updates")); }), 6, 2);
    nav_card->addCustomWidget(makeDisclosureRow(QStringLiteral("Login Items"),
        QStringLiteral("Applications started automatically when you log in"),
        [this]() { emit openPaneRequested(QStringLiteral("startup")); }), 6, 2);
    nav_card->addCustomWidget(makeDisclosureRow(QStringLiteral("Extensions"),
        QStringLiteral("Manage desktop shell extensions"),
        [this]() { emit openPaneRequested(QStringLiteral("extensions")); }), 6, 2);
    nav_card->addCustomWidget(makeDisclosureRow(QStringLiteral("Date & Time"),
        QStringLiteral("Time zone, automatic NTP sync, and menu bar clock"),
        [this]() { emit openPaneRequested(QStringLiteral("datetime")); }), 6, 2);
    root->addWidget(nav_card);

    // --- Storage ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Storage")));
    auto* storage_card = new SettingsUI::SettingsCard(this);
    const QStorageInfo rootVol = QStorageInfo::root();
    const qint64 totalBytes = rootVol.bytesTotal();
    const qint64 availBytes = rootVol.bytesAvailable();
    const qint64 usedBytes = qMax<qint64>(0, totalBytes - availBytes);
    const double ratio = totalBytes > 0 ? double(usedBytes) / double(totalBytes) : 0.0;
    const auto fmtGb = [](qint64 b) { return QStringLiteral("%1 GB").arg(b / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1); };

    auto* st_host = new QWidget;
    auto* st_col = new QVBoxLayout(st_host);
    st_col->setContentsMargins(0, 0, 0, 0);
    st_col->setSpacing(6);
    auto* st_header = new QHBoxLayout;
    st_header->addWidget(new QLabel(QStringLiteral("Root Volume (%1)").arg(rootVol.rootPath())));
    st_header->addStretch();
    auto* st_summary = new QLabel(QStringLiteral("%1 used of %2 (%3 free)")
        .arg(fmtGb(usedBytes), fmtGb(totalBytes), fmtGb(availBytes)));
    st_summary->setStyleSheet(QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    st_header->addWidget(st_summary);
    st_col->addLayout(st_header);
    st_col->addWidget(new StorageBarWidget(ratio));

    auto* open_finder = new QPushButton(QStringLiteral("Open in Finder"));
    connect(open_finder, &QPushButton::clicked, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-finder"), {QStringLiteral("/")});
    });
    auto* st_btn_row = new QHBoxLayout;
    st_btn_row->addStretch();
    st_btn_row->addWidget(open_finder);
    st_col->addLayout(st_btn_row);
    storage_card->addCustomWidget(st_host, 16, 12);
    root->addWidget(storage_card);

    // --- Language & Region ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Language & Region")));
    auto* lang_card = new SettingsUI::SettingsCard(this);
    locale_label = new QLabel(QStringLiteral("Checking…"));
    keymap_label = new QLabel(QStringLiteral("Checking…"));
    lang_card->addRow(QStringLiteral("System locale"), locale_label);
    lang_card->addRow(QStringLiteral("Keyboard layout"), keymap_label);
    root->addWidget(lang_card);

    auto* loc_proc = new QProcess(this);
    connect(loc_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, loc_proc](int code, QProcess::ExitStatus) {
        if (code == 0)
        {
            const QString out = QString::fromUtf8(loc_proc->readAllStandardOutput());
            QString lang = QStringLiteral("Unknown");
            QString map = QStringLiteral("Unknown");
            for (const QString& line : out.split(QLatin1Char('\n')))
            {
                const QString trimmed = line.trimmed();
                if (trimmed.startsWith(QLatin1String("System Locale:")))
                {
                    lang = trimmed.mid(14).trimmed();
                }
                else if (trimmed.startsWith(QLatin1String("X11 Layout:")) || trimmed.startsWith(QLatin1String("VC Keymap:")))
                {
                    if (map == QLatin1String("Unknown") || trimmed.startsWith(QLatin1String("X11 Layout:")))
                    {
                        map = trimmed.section(QLatin1Char(':'), 1).trimmed();
                    }
                }
            }
            locale_label->setText(lang);
            keymap_label->setText(map);
        }
        else
        {
            locale_label->setText(QStringLiteral("Unavailable"));
            keymap_label->setText(QStringLiteral("Unavailable"));
        }
        loc_proc->deleteLater();
    });
    loc_proc->start(QStringLiteral("localectl"), {QStringLiteral("status")});

    // --- Sharing ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Sharing")));
    auto* share_card = new SettingsUI::SettingsCard(this);
    ssh_status = new QLabel(QStringLiteral("Checking…"));
    smb_status = new QLabel(QStringLiteral("Checking…"));
    avahi_status = new QLabel(QStringLiteral("Checking…"));
    share_card->addRow(QStringLiteral("Remote Login (SSH)"), ssh_status);
    share_card->addRow(QStringLiteral("File Sharing (SMB)"), smb_status);
    share_card->addRow(QStringLiteral("Local Discovery (mDNS)"), avahi_status);
    root->addWidget(share_card);

    const auto checkUnit = [this](const QString& unit, QLabel* label) {
        auto* p = new QProcess(this);
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [p, label](int, QProcess::ExitStatus) {
            const QString state = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
            label->setText(state == QLatin1String("active") ? QStringLiteral("On") : QStringLiteral("Off"));
            p->deleteLater();
        });
        p->start(QStringLiteral("systemctl"), {QStringLiteral("is-active"), unit});
    };
    checkUnit(QStringLiteral("sshd.service"), ssh_status);
    checkUnit(QStringLiteral("smb.service"), smb_status);
    checkUnit(QStringLiteral("avahi-daemon.service"), avahi_status);

    root->addStretch(1);
}
