#include "sound-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "sound-devices.hpp"

static const int volume_step_ms = 100;

static bool readWpctl(const QString& target, int& percentOut, bool& mutedOut)
{
    QProcess reading;
    reading.start(QStringLiteral("wpctl"), {QStringLiteral("get-volume"), target});
    if (!reading.waitForFinished(1000) || reading.exitCode() != 0)
    {
        return false;
    }
    const QString raw = QString::fromUtf8(reading.readAllStandardOutput()).trimmed();
    const QStringList parts = raw.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() < 2)
    {
        return false;
    }
    bool ok = false;
    const double vol = parts[1].toDouble(&ok);
    if (!ok)
    {
        return false;
    }
    percentOut = qBound(0, qRound(vol * 100.0), 100);
    mutedOut = raw.contains(QLatin1String("[MUTED]"));
    return true;
}

QStringList SoundPane::packs()
{
    QStringList names;
    const QStringList data_folders = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString& data_folder : data_folders)
    {
        const QDir sounds(data_folder + QStringLiteral("/sounds"));
        const QStringList folders = sounds.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString& folder : folders)
        {
            if (sounds.exists(folder + QStringLiteral("/stereo")) && !names.contains(folder))
            {
                names << folder;
            }
        }
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

QStringList SoundPane::alertsOf(const QString& pack)
{
    QStringList names;
    const QStringList data_folders = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString& data_folder : data_folders)
    {
        const QDir sounds(data_folder + QStringLiteral("/sounds/") + pack + QStringLiteral("/stereo"));
        if (!sounds.exists())
        {
            continue;
        }
        const QFileInfoList files = sounds.entryInfoList({QStringLiteral("alert-*")}, QDir::Files, QDir::Name);
        for (const QFileInfo& file : files)
        {
            names << file.completeBaseName().mid(QStringLiteral("alert-").size());
        }
        break;
    }
    return names;
}

SoundPane::SoundPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    default_alert_label = word("sound_alert_default", "The pack's own");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);
    setMaximumWidth(intro_width_px);

    auto* tabs = new QTabWidget;
    root->addWidget(tabs);

    // --- Tab 1: Sound Effects -----------------------------------------------
    auto* effects_tab = new QWidget;
    auto* effects_layout = new QVBoxLayout(effects_tab);
    effects_layout->setContentsMargins(16, 14, 16, 14);
    effects_layout->setSpacing(10);

    effects_layout->addWidget(new QLabel(word("sound_alert", "Select an alert sound:")));

    alert_list = new QListWidget;
    alert_list->setFixedHeight(148);
    alert_list->setUniformItemSizes(true);
    effects_layout->addWidget(alert_list);

    connect(alert_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item == nullptr)
        {
            return;
        }
        const int row = alert_list->row(item);
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("alert"), row > 0 ? item->text() : QString());
        QProcess::startDetached(QStringLiteral("mavernix-sound"), {QStringLiteral("bell")});
    });

    auto* pack_row = new QHBoxLayout;
    pack_row->setSpacing(8);
    pack_row->addWidget(new QLabel(word("sound_pack", "Sound pack:")));
    QString current_pack = choices.value(QStringLiteral("sounds"), QStringLiteral("pack")).toString();
    if (current_pack.isEmpty())
    {
        current_pack = choices.themeTable(QStringLiteral("sounds")).value(QStringLiteral("pack")).toString();
    }
    auto* pack_combo = new QComboBox;
    pack_combo->addItems(packs());
    pack_combo->setCurrentText(current_pack);
    pack_row->addWidget(pack_combo);
    pack_row->addStretch();

    auto* try_it = new QPushButton(word("sound_try", "Play Sound"));
    connect(try_it, &QPushButton::clicked, this,
        []() { QProcess::startDetached(QStringLiteral("mavernix-sound"), {QStringLiteral("bell")}); });
    pack_row->addWidget(try_it);
    effects_layout->addLayout(pack_row);

    auto* enabled_box = new QCheckBox(word("sound_enabled", "Play user interface sound effects"));
    const QVariant chosen_enabled = choices.value(QStringLiteral("sounds"), QStringLiteral("enabled"));
    enabled_box->setChecked(!chosen_enabled.isValid() || chosen_enabled.toBool());

    auto* feedback_box = new QCheckBox(word("sound_volume_feedback", "Play feedback when volume is changed"));
    const QVariant chosen_feedback = choices.value(QStringLiteral("sounds"), QStringLiteral("volume_feedback"));
    feedback_box->setChecked(!chosen_feedback.isValid() || chosen_feedback.toBool());

    effects_layout->addWidget(enabled_box);
    effects_layout->addWidget(feedback_box);

    const auto syncEffectsEnabled = [this, pack_combo, try_it, feedback_box](bool on) {
        alert_list->setEnabled(on);
        pack_combo->setEnabled(on);
        try_it->setEnabled(on);
        feedback_box->setEnabled(on);
    };
    syncEffectsEnabled(enabled_box->isChecked());

    connect(enabled_box, &QCheckBox::toggled, this, [this, syncEffectsEnabled](bool on) {
        syncEffectsEnabled(on);
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("enabled"), on);
    });
    connect(feedback_box, &QCheckBox::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("volume_feedback"), on);
    });
    connect(pack_combo, &QComboBox::currentTextChanged, this, [this](const QString& name) {
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("pack"), name);
        refreshAlerts(name);
    });

    refreshAlerts(current_pack);
    tabs->addTab(effects_tab, word("sound_tab_effects", "Sound Effects"));

    // --- Tab 2: Output ------------------------------------------------------
    auto* output_tab = new QWidget;
    auto* output_layout = new QVBoxLayout(output_tab);
    output_layout->setContentsMargins(16, 14, 16, 14);
    output_layout->setSpacing(10);

    output_layout->addWidget(new QLabel(word("sound_output_heading", "Select a device for sound output:")));
    auto* output_list = new QListWidget;
    output_list->setFixedHeight(190);
    output_list->setIconSize(QSize(20, 20));
    output_list->setUniformItemSizes(true);

    const QIcon out_icon = QIcon::fromTheme(QStringLiteral("audio-speakers"),
        QIcon::fromTheme(QStringLiteral("audio-card")));
    const QList<SoundDevices::Device> out_devices = SoundDevices::all(SoundDevices::Kind::Output);
    if (out_devices.isEmpty())
    {
        auto* empty = new QListWidgetItem(QStringLiteral("No output devices found"), output_list);
        empty->setFlags(Qt::NoItemFlags);
    }
    else
    {
        for (const SoundDevices::Device& dev : out_devices)
        {
            auto* item = new QListWidgetItem(out_icon, dev.description, output_list);
            item->setData(Qt::UserRole, dev.name);
            if (dev.in_use)
            {
                output_list->setCurrentItem(item);
            }
        }
    }
    connect(output_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const QString name = item != nullptr ? item->data(Qt::UserRole).toString() : QString();
        if (name.isEmpty())
        {
            return;
        }
        SoundDevices::choose(SoundDevices::Kind::Output, name);
        QTimer::singleShot(150, this, [this]() {
            refreshVolumeControl(QStringLiteral("@DEFAULT_AUDIO_SINK@"), output_slider, output_percent, output_mute);
        });
    });
    output_layout->addWidget(output_list);
    output_layout->addStretch();
    tabs->addTab(output_tab, word("sound_tab_output", "Output"));

    // --- Tab 3: Input -------------------------------------------------------
    auto* input_tab = new QWidget;
    auto* input_layout = new QVBoxLayout(input_tab);
    input_layout->setContentsMargins(16, 14, 16, 14);
    input_layout->setSpacing(10);

    input_layout->addWidget(new QLabel(word("sound_input_heading", "Select a device for sound input:")));
    auto* input_list = new QListWidget;
    input_list->setFixedHeight(150);
    input_list->setIconSize(QSize(20, 20));
    input_list->setUniformItemSizes(true);

    const QIcon in_icon = QIcon::fromTheme(QStringLiteral("audio-input-microphone"),
        QIcon::fromTheme(QStringLiteral("audio-card")));
    const QList<SoundDevices::Device> in_devices = SoundDevices::all(SoundDevices::Kind::Input);
    if (in_devices.isEmpty())
    {
        auto* empty = new QListWidgetItem(QStringLiteral("No input devices found"), input_list);
        empty->setFlags(Qt::NoItemFlags);
    }
    else
    {
        for (const SoundDevices::Device& dev : in_devices)
        {
            auto* item = new QListWidgetItem(in_icon, dev.description, input_list);
            item->setData(Qt::UserRole, dev.name);
            if (dev.in_use)
            {
                input_list->setCurrentItem(item);
            }
        }
    }
    connect(input_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const QString name = item != nullptr ? item->data(Qt::UserRole).toString() : QString();
        if (name.isEmpty())
        {
            return;
        }
        SoundDevices::choose(SoundDevices::Kind::Input, name);
        QTimer::singleShot(150, this, [this]() {
            refreshVolumeControl(QStringLiteral("@DEFAULT_AUDIO_SOURCE@"), input_slider, input_percent, input_mute);
        });
    });
    input_layout->addWidget(input_list);

    auto* input_vol_row = new QHBoxLayout;
    input_vol_row->setSpacing(8);
    input_vol_row->addWidget(new QLabel(word("sound_input_volume", "Input volume:")));
    input_slider = new QSlider(Qt::Horizontal);
    input_slider->setRange(0, 100);
    input_slider->setMinimumWidth(180);
    input_percent = new QLabel;
    input_percent->setFixedWidth(36);
    input_percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    input_mute = new QCheckBox(word("sound_mute", "Mute"));
    input_vol_row->addWidget(input_slider, 1);
    input_vol_row->addWidget(input_percent);
    input_vol_row->addWidget(input_mute);
    input_layout->addLayout(input_vol_row);

    follow_slider(input_slider, volume_step_ms, [this](int percent) {
        input_percent->setText(QStringLiteral("%1%").arg(percent));
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SOURCE@"),
                QString::number(percent / 100.0, 'f', 2)});
    });
    connect(input_mute, &QCheckBox::toggled, this, [](bool muted) {
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SOURCE@"),
                muted ? QStringLiteral("1") : QStringLiteral("0")});
    });
    tabs->addTab(input_tab, word("sound_tab_input", "Input"));

    // --- Persistent Output Volume & Mute footer -----------------------------
    auto* sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setFrameShadow(QFrame::Sunken);
    root->addWidget(sep);

    auto* output_vol_row = new QHBoxLayout;
    output_vol_row->setSpacing(8);
    output_vol_row->addWidget(new QLabel(word("sound_output_volume", "Output volume:")));

    output_slider = new QSlider(Qt::Horizontal);
    output_slider->setRange(0, 100);
    output_slider->setMinimumWidth(220);
    output_percent = new QLabel;
    output_percent->setFixedWidth(36);
    output_percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    output_mute = new QCheckBox(word("sound_mute", "Mute"));

    output_vol_row->addWidget(output_slider, 1);
    output_vol_row->addWidget(output_percent);
    output_vol_row->addWidget(output_mute);
    root->addLayout(output_vol_row);

    follow_slider(output_slider, volume_step_ms, [this](int percent) {
        output_percent->setText(QStringLiteral("%1%").arg(percent));
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"),
                QString::number(percent / 100.0, 'f', 2)});
    });
    connect(output_mute, &QCheckBox::toggled, this, [](bool muted) {
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"),
                muted ? QStringLiteral("1") : QStringLiteral("0")});
    });

    auto* show_volume_bar = new QCheckBox(word("sound_show_in_bar", "Show volume in menu bar"));
    const QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
    show_volume_bar->setChecked(!hidden.contains(QStringLiteral("volume")));
    connect(show_volume_bar, &QCheckBox::toggled, this, [this](bool on) {
        QStringList curHidden = this->choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
        curHidden.removeAll(QStringLiteral("volume"));
        if (!on)
        {
            curHidden.append(QStringLiteral("volume"));
        }
        this->choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), curHidden);
    });
    root->addWidget(show_volume_bar);

    refreshVolumeControl(QStringLiteral("@DEFAULT_AUDIO_SINK@"), output_slider, output_percent, output_mute);
    refreshVolumeControl(QStringLiteral("@DEFAULT_AUDIO_SOURCE@"), input_slider, input_percent, input_mute);
}

void SoundPane::refreshAlerts(const QString& packName)
{
    const QSignalBlocker blocker(alert_list);
    alert_list->clear();
    alert_list->addItem(default_alert_label);
    alert_list->addItems(alertsOf(packName));

    const QString chosen = choices.value(QStringLiteral("sounds"), QStringLiteral("alert")).toString();
    int matchRow = 0;
    if (!chosen.isEmpty())
    {
        for (int i = 1; i < alert_list->count(); i++)
        {
            if (alert_list->item(i)->text() == chosen)
            {
                matchRow = i;
                break;
            }
        }
    }
    alert_list->setCurrentRow(matchRow);
}

void SoundPane::refreshVolumeControl(
    const QString& target, QSlider* slider, QLabel* percentLabel, QCheckBox* muteBox)
{
    int percent = 0;
    bool muted = false;
    const bool ok = readWpctl(target, percent, muted);

    const QSignalBlocker sBlock(slider);
    const QSignalBlocker mBlock(muteBox);
    slider->setEnabled(ok);
    muteBox->setEnabled(ok);
    if (ok)
    {
        slider->setValue(percent);
        percentLabel->setText(QStringLiteral("%1%").arg(percent));
        muteBox->setChecked(muted);
    }
    else
    {
        percentLabel->setText(QStringLiteral("—"));
        muteBox->setChecked(false);
    }
}
