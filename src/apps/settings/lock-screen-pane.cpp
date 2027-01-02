#include "lock-screen-pane.hpp"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{
QString toTilde(const QString& path)
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + QLatin1Char('/'))) return QStringLiteral("~") + path.mid(home.size());
    return path;
}
} // namespace

LockScreenPane::LockScreenPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x58, 0x56, 0xd6), QStringLiteral("system-lock-screen"),
        word("lock_screen_title", "Lock Screen"),
        word("lock_screen_intro", "Configure Screen Saver timing, display sleep, password lock, and layout."),
        nullptr, this));

    // --- Screen Saver & Display ---
    auto* card = new SettingsUI::SettingsCard(this);

    auto* ss_after = new QComboBox;
    ss_after->setMaximumWidth(210);
    const QList<QPair<QString, int>> ss_stops = {
        {QStringLiteral("Never"), 0},
        {QStringLiteral("For 1 minute"), 60},
        {QStringLiteral("For 2 minutes"), 120},
        {QStringLiteral("For 5 minutes"), 300},
        {QStringLiteral("For 10 minutes"), 600},
        {QStringLiteral("For 15 minutes"), 900},
        {QStringLiteral("For 20 minutes"), 1200},
        {QStringLiteral("For 30 minutes"), 1800},
    };
    for (const auto& p : ss_stops) ss_after->addItem(p.first, p.second);
    const int curSs = choices.value(QStringLiteral("idle"), QStringLiteral("screensaver_after_seconds")).toInt();
    ss_after->setCurrentIndex(qMax(0, ss_after->findData(curSs)));
    connect(ss_after, &QComboBox::activated, this, [this, ss_after]() {
        this->choices.set(QStringLiteral("idle"), QStringLiteral("screensaver_after_seconds"), ss_after->currentData());
    });
    card->addRow(QStringLiteral("Start Screen Saver when inactive"), ss_after);

    auto* style_combo = new QComboBox;
    style_combo->setMaximumWidth(190);
    style_combo->addItem(QStringLiteral("Luminous Ribbons"), QStringLiteral("ribbons"));
    style_combo->addItem(QStringLiteral("Minimal Clock"), QStringLiteral("clock"));
    style_combo->addItem(QStringLiteral("Photo Slideshow"), QStringLiteral("slideshow"));
    const QString curStyle = choices.value(QStringLiteral("idle"), QStringLiteral("screensaver_style")).toString();
    style_combo->setCurrentIndex(qMax(0, style_combo->findData(curStyle)));
    connect(style_combo, &QComboBox::activated, this, [this, style_combo]() {
        this->choices.set(QStringLiteral("idle"), QStringLiteral("screensaver_style"), style_combo->currentData());
    });
    auto* preview_btn = new QPushButton(QStringLiteral("Preview"));
    connect(preview_btn, &QPushButton::clicked, this, []() {
        QString shell_dir = QStringLiteral(MAVERNIX_SHELL_DIR);
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/share/mavernix/shell");
        }
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/local/share/mavernix/shell");
        }
        QProcess::startDetached(QStringLiteral("qs"),
            {QStringLiteral("-p"), shell_dir, QStringLiteral("ipc"), QStringLiteral("call"),
             QStringLiteral("shell"), QStringLiteral("run"), QStringLiteral("screensaver")});
    });
    auto* style_host = new QWidget;
    auto* style_row = new QHBoxLayout(style_host);
    style_row->setContentsMargins(0, 0, 0, 0);
    style_row->setSpacing(8);
    style_row->addWidget(style_combo);
    style_row->addWidget(preview_btn);
    card->addRow(QStringLiteral("Screen Saver style"), style_host);

    const QString curFolder =
        choices.value(QStringLiteral("idle"), QStringLiteral("screensaver_photos_folder")).toString();
    auto* folder_label = new QLabel(curFolder.isEmpty() ? QStringLiteral("~/Pictures") : curFolder);
    auto* folder_btn = new QPushButton(QStringLiteral("Choose Folder…"));
    connect(folder_btn, &QPushButton::clicked, this, [this, folder_label]() {
        const QString picked = QFileDialog::getExistingDirectory(this, QStringLiteral("Slideshow Photos"), QDir::homePath());
        if (!picked.isEmpty())
        {
            const QString t = toTilde(picked);
            folder_label->setText(t);
            this->choices.set(QStringLiteral("idle"), QStringLiteral("screensaver_photos_folder"), t);
        }
    });
    auto* folder_host = new QWidget;
    auto* folder_row = new QHBoxLayout(folder_host);
    folder_row->setContentsMargins(0, 0, 0, 0);
    folder_row->setSpacing(8);
    folder_row->addWidget(folder_label);
    folder_row->addWidget(folder_btn);
    card->addRow(QStringLiteral("Slideshow photos folder"), folder_host);

    auto* disp_off = new QComboBox;
    disp_off->setMaximumWidth(210);
    const QList<QPair<QString, int>> off_stops = {
        {QStringLiteral("Never"), 0},
        {QStringLiteral("For 1 minute"), 60},
        {QStringLiteral("For 3 minutes"), 180},
        {QStringLiteral("For 5 minutes"), 300},
        {QStringLiteral("For 10 minutes"), 600},
        {QStringLiteral("For 15 minutes"), 900},
        {QStringLiteral("For 30 minutes"), 1800},
        {QStringLiteral("For 1 hour"), 3600},
    };
    for (const auto& p : off_stops) disp_off->addItem(p.first, p.second);
    const int curOff = choices.value(QStringLiteral("idle"), QStringLiteral("screen_off_after_seconds")).toInt();
    disp_off->setCurrentIndex(qMax(0, disp_off->findData(curOff)));
    auto* req_pw = card->addToggleRow(QStringLiteral("Require password after screen turns off or sleeps"),
        choices.value(QStringLiteral("idle"), QStringLiteral("lock_before_sleep")).toBool() ||
        choices.value(QStringLiteral("idle"), QStringLiteral("lock_after_seconds")).toInt() > 0);
    connect(disp_off, &QComboBox::activated, this, [this, disp_off, req_pw]() {
        const int secs = disp_off->currentData().toInt();
        this->choices.set(QStringLiteral("idle"), QStringLiteral("screen_off_after_seconds"), secs);
        this->choices.set(QStringLiteral("idle"), QStringLiteral("lock_after_seconds"), req_pw->isChecked() ? secs : 0);
    });
    connect(req_pw, &QAbstractButton::toggled, this, [this, disp_off](bool on) {
        const int secs = disp_off->currentData().toInt();
        this->choices.set(QStringLiteral("idle"), QStringLiteral("lock_before_sleep"), on);
        this->choices.set(QStringLiteral("idle"), QStringLiteral("lock_after_seconds"), on ? secs : 0);
    });
    card->addRow(QStringLiteral("Turn display off when inactive"), disp_off);

    auto* layout_combo = new QComboBox;
    layout_combo->setMaximumWidth(220);
    layout_combo->addItem(QStringLiteral("Theme Default"), QString());
    layout_combo->addItem(QStringLiteral("Modern Top Clock"), QStringLiteral("top_clock"));
    layout_combo->addItem(QStringLiteral("Classic Center Card"), QStringLiteral("center_card"));
    const QVariant curLock = choices.current(QStringLiteral("lock"), QStringLiteral("layout"));
    layout_combo->setCurrentIndex(qMax(0, layout_combo->findData(curLock.isValid() ? curLock.toString() : QString())));
    connect(layout_combo, &QComboBox::activated, this, [this, layout_combo]() {
        const QString val = layout_combo->currentData().toString();
        if (val.isEmpty())
        {
            const QList<Choices::Key> keys = {{QStringLiteral("lock"), QStringLiteral("layout")}};
            this->choices.remove(keys);
        }
        else
        {
            this->choices.set(QStringLiteral("lock"), QStringLiteral("layout"), val);
        }
    });
    card->addRow(QStringLiteral("Lock Screen layout"), layout_combo);

    root->addWidget(card);
    root->addStretch(1);
}
