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
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"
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
    setFixedWidth(intro_width_px);

    // --- Section: Sound Effects ---------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("sound_tab_effects", "Sound Effects")));
    auto* effects_card = new SettingsUI::SettingsCard(this);

    auto* alert_host = new QWidget;
    auto* alert_row = new QHBoxLayout(alert_host);
    alert_row->setContentsMargins(0, 0, 0, 0);
    alert_row->setSpacing(8);
    alert_combo = new QComboBox;
    alert_combo->setMinimumWidth(180);
    auto* try_it = new QPushButton(word("sound_try", "Play"));
    connect(try_it, &QPushButton::clicked, this,
        []() { QProcess::startDetached(QStringLiteral("mavernix-sound"), {QStringLiteral("bell")}); });
    alert_row->addWidget(alert_combo);
    alert_row->addWidget(try_it);
    auto* alert_row_widget = effects_card->addRow(word("sound_alert", "Alert sound"), alert_host);

    auto* alert_vol = new QSlider(Qt::Horizontal);
    alert_vol->setRange(0, 100);
    alert_vol->setFixedWidth(200);
    const QVariant raw_avol = choices.value(QStringLiteral("sounds"), QStringLiteral("alert_volume"));
    alert_vol->setValue(raw_avol.isValid() ? qBound(0, raw_avol.toInt(), 100) : 100);
    connect(alert_vol, &QSlider::valueChanged, this, [this](int val) {
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("alert_volume"), val);
    });
    effects_card->addRow(word("sound_alert_volume", "Alert volume"),
        with_end_words(alert_vol, QStringLiteral("Quiet"), QStringLiteral("Loud")));

    connect(alert_combo, &QComboBox::activated, this, [this](int index) {
        const QString picked = index > 0 ? alert_combo->itemData(index).toString() : QString();
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("alert"), picked);
        QProcess::startDetached(QStringLiteral("mavernix-sound"), {QStringLiteral("bell")});
    });

    QString current_pack = choices.value(QStringLiteral("sounds"), QStringLiteral("pack")).toString();
    if (current_pack.isEmpty())
    {
        current_pack = choices.themeTable(QStringLiteral("sounds")).value(QStringLiteral("pack")).toString();
    }
    auto* pack_combo = new QComboBox;
    pack_combo->addItems(packs());
    pack_combo->setCurrentText(current_pack);
    pack_combo->setMinimumWidth(180);
    auto* pack_row_widget = effects_card->addRow(word("sound_pack", "Sound pack"), pack_combo);

    const QVariant chosen_enabled = choices.value(QStringLiteral("sounds"), QStringLiteral("enabled"));
    auto* enabled_switch = effects_card->addToggleRow(
        word("sound_enabled", "Play user interface sound effects"),
        !chosen_enabled.isValid() || chosen_enabled.toBool());

    const QVariant chosen_feedback = choices.value(QStringLiteral("sounds"), QStringLiteral("volume_feedback"));
    auto* feedback_switch = effects_card->addToggleRow(
        word("sound_volume_feedback", "Play feedback when volume is changed"),
        !chosen_feedback.isValid() || chosen_feedback.toBool());

    const QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
    auto* show_volume_bar = effects_card->addToggleRow(
        word("sound_show_in_bar", "Show volume in menu bar"), !hidden.contains(QStringLiteral("volume")));

    const auto syncEffectsEnabled = [alert_row_widget, pack_row_widget, feedback_switch](bool on) {
        alert_row_widget->setEnabled(on);
        pack_row_widget->setEnabled(on);
        feedback_switch->setEnabled(on);
    };
    syncEffectsEnabled(enabled_switch->isChecked());

    connect(enabled_switch, &QAbstractButton::toggled, this, [this, syncEffectsEnabled](bool on) {
        syncEffectsEnabled(on);
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("enabled"), on);
    });
    connect(feedback_switch, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("volume_feedback"), on);
    });
    connect(pack_combo, &QComboBox::currentTextChanged, this, [this](const QString& name) {
        this->choices.set(QStringLiteral("sounds"), QStringLiteral("pack"), name);
        refreshAlerts(name);
    });
    connect(show_volume_bar, &QAbstractButton::toggled, this, [this](bool on) {
        QStringList curHidden = this->choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
        curHidden.removeAll(QStringLiteral("volume"));
        if (!on)
        {
            curHidden.append(QStringLiteral("volume"));
        }
        this->choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), curHidden);
    });

    refreshAlerts(current_pack);
    root->addWidget(effects_card);

    // --- Section: Output & Input --------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("sound_devices_heading", "Output & Input")));
    auto* devices_card = new SettingsUI::SettingsCard(this);

    auto* seg = new SettingsUI::SegmentedControl;
    seg->addSegment(word("sound_tab_output", "Output"));
    seg->addSegment(word("sound_tab_input", "Input"));
    devices_card->addCustomWidget(seg, 14, 12);

    auto* stack = new QStackedWidget;
    connect(seg, &SettingsUI::SegmentedControl::currentChanged, stack, &QStackedWidget::setCurrentIndex);

    // Output page.
    auto* output_page = new QWidget;
    auto* output_layout = new QVBoxLayout(output_page);
    output_layout->setContentsMargins(0, 0, 0, 0);
    output_layout->setSpacing(10);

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

    auto* out_div = new QFrame;
    out_div->setFixedHeight(1);
    out_div->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                               .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
    output_layout->addWidget(out_div);

    auto* output_vol_row = new QHBoxLayout;
    output_vol_row->setContentsMargins(4, 2, 4, 0);
    output_vol_row->setSpacing(10);
    output_vol_row->addWidget(new QLabel(word("sound_output_volume", "Output volume")));
    output_slider = new QSlider(Qt::Horizontal);
    output_slider->setRange(0, 100);
    output_percent = new QLabel;
    output_percent->setFixedWidth(36);
    output_percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    output_vol_row->addWidget(output_slider, 1);
    output_vol_row->addWidget(output_percent);
    output_vol_row->addWidget(new QLabel(word("sound_mute", "Mute")));
    output_mute = new SettingsUI::ToggleSwitch(false);
    output_vol_row->addWidget(output_mute);
    output_layout->addLayout(output_vol_row);

    follow_slider(output_slider, volume_step_ms, [this](int percent) {
        output_percent->setText(QStringLiteral("%1%").arg(percent));
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"),
                QString::number(percent / 100.0, 'f', 2)});
    });
    connect(output_mute, &QAbstractButton::toggled, this, [](bool muted) {
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"),
                muted ? QStringLiteral("1") : QStringLiteral("0")});
    });
    stack->addWidget(output_page);

    // Input page.
    auto* input_page = new QWidget;
    auto* input_layout = new QVBoxLayout(input_page);
    input_layout->setContentsMargins(0, 0, 0, 0);
    input_layout->setSpacing(10);

    auto* input_list = new QListWidget;
    input_list->setFixedHeight(190);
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

    auto* in_div = new QFrame;
    in_div->setFixedHeight(1);
    in_div->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                              .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
    input_layout->addWidget(in_div);

    auto* input_vol_row = new QHBoxLayout;
    input_vol_row->setContentsMargins(4, 2, 4, 0);
    input_vol_row->setSpacing(10);
    input_vol_row->addWidget(new QLabel(word("sound_input_volume", "Input volume")));
    input_slider = new QSlider(Qt::Horizontal);
    input_slider->setRange(0, 100);
    input_percent = new QLabel;
    input_percent->setFixedWidth(36);
    input_percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    input_vol_row->addWidget(input_slider, 1);
    input_vol_row->addWidget(input_percent);
    input_vol_row->addWidget(new QLabel(word("sound_mute", "Mute")));
    input_mute = new SettingsUI::ToggleSwitch(false);
    input_vol_row->addWidget(input_mute);
    input_layout->addLayout(input_vol_row);

    follow_slider(input_slider, volume_step_ms, [this](int percent) {
        input_percent->setText(QStringLiteral("%1%").arg(percent));
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SOURCE@"),
                QString::number(percent / 100.0, 'f', 2)});
    });
    connect(input_mute, &QAbstractButton::toggled, this, [](bool muted) {
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SOURCE@"),
                muted ? QStringLiteral("1") : QStringLiteral("0")});
    });
    stack->addWidget(input_page);

    devices_card->addCustomWidget(stack, 14, 12);
    root->addWidget(devices_card);

    refreshVolumeControl(QStringLiteral("@DEFAULT_AUDIO_SINK@"), output_slider, output_percent, output_mute);
    refreshVolumeControl(QStringLiteral("@DEFAULT_AUDIO_SOURCE@"), input_slider, input_percent, input_mute);
}

void SoundPane::refreshAlerts(const QString& packName)
{
    const QSignalBlocker blocker(alert_combo);
    alert_combo->clear();
    alert_combo->addItem(default_alert_label, QString());
    for (const QString& alert : alertsOf(packName))
    {
        alert_combo->addItem(alert, alert);
    }

    const QString chosen = choices.value(QStringLiteral("sounds"), QStringLiteral("alert")).toString();
    const int idx = chosen.isEmpty() ? 0 : alert_combo->findData(chosen);
    alert_combo->setCurrentIndex(idx >= 0 ? idx : 0);
}

void SoundPane::refreshVolumeControl(
    const QString& target, QSlider* slider, QLabel* percentLabel, SettingsUI::ToggleSwitch* muteSwitch)
{
    int percent = 0;
    bool muted = false;
    const bool ok = readWpctl(target, percent, muted);

    const QSignalBlocker sBlock(slider);
    const QSignalBlocker mBlock(muteSwitch);
    slider->setEnabled(ok);
    muteSwitch->setEnabled(ok);
    if (ok)
    {
        slider->setValue(percent);
        percentLabel->setText(QStringLiteral("%1%").arg(percent));
        muteSwitch->setChecked(muted);
    }
    else
    {
        percentLabel->setText(QStringLiteral("—"));
        muteSwitch->setChecked(false);
    }
}
