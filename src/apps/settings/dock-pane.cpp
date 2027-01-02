#include "dock-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

DockPane::DockPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    const QVariantMap dock_looks = choices.themeTable(QStringLiteral("dock"));
    const int smallest = dock_looks.value(QStringLiteral("smallest_icon_size"), 16).toInt();
    const int largest = dock_looks.value(QStringLiteral("largest_icon_size"), 128).toInt();

    // --- Section: Dock (side-by-side Size & Magnification card) -------------
    root->addWidget(SettingsUI::makeSectionHeading(word("dock_section", "Dock")));
    auto* sliders_card = new SettingsUI::SettingsCard(this);
    auto* sliders_host = new QWidget;
    auto* sliders_row = new QHBoxLayout(sliders_host);
    sliders_row->setContentsMargins(0, 0, 0, 0);
    sliders_row->setSpacing(24);

    // Left: Size.
    auto* size_col = new QVBoxLayout;
    size_col->setSpacing(6);
    auto* size_title = new QLabel(word("dock_size", "Size"));
    QFont stf = size_title->font();
    stf.setBold(true);
    size_title->setFont(stf);
    size_col->addWidget(size_title);
    size = new QSlider(Qt::Horizontal);
    size->setRange(smallest, largest);
    size->setValue(currentIconSize());
    size->setMinimumWidth(200);
    connect(size, &QSlider::valueChanged, this,
        [this](int value) { this->choices.set(QStringLiteral("dock"), QStringLiteral("icon_size"), value); });
    size_col->addWidget(with_end_words(size, word("dock_size_small", "Small"), word("dock_size_large", "Large")));
    size_col->addStretch();
    sliders_row->addLayout(size_col, 1);

    // Right: Magnification.
    auto* mag_col = new QVBoxLayout;
    mag_col->setSpacing(6);
    auto* mag_header = new QHBoxLayout;
    auto* mag_title = new QLabel(word("dock_magnification", "Magnification"));
    QFont mtf = mag_title->font();
    mtf.setBold(true);
    mag_title->setFont(mtf);
    mag_header->addWidget(mag_title);
    mag_header->addStretch();
    magnification = new SettingsUI::ToggleSwitch(
        choices.value(QStringLiteral("dock"), QStringLiteral("magnification")).toBool());
    mag_header->addWidget(magnification);
    mag_col->addLayout(mag_header);

    magnified_size = new QSlider(Qt::Horizontal);
    magnified_size->setRange(smallest, largest);
    const QVariant chosen_largest = choices.value(QStringLiteral("dock"), QStringLiteral("largest_icon_size"));
    magnified_size->setValue(chosen_largest.isValid() ? chosen_largest.toInt() : largest);
    magnified_size->setMinimumWidth(200);
    magnified_size->setEnabled(magnification->isChecked());
    connect(magnified_size, &QSlider::valueChanged, this,
        [this](int value) { this->choices.set(QStringLiteral("dock"), QStringLiteral("largest_icon_size"), value); });
    connect(magnification, &QAbstractButton::toggled, this, [this](bool on) {
        magnified_size->setEnabled(on);
        this->choices.set(QStringLiteral("dock"), QStringLiteral("magnification"), on);
    });
    mag_col->addWidget(
        with_end_words(magnified_size, word("dock_magnification_min", "Min"), word("dock_magnification_max", "Max")));
    mag_col->addStretch();
    sliders_row->addLayout(mag_col, 1);

    sliders_card->addCustomWidget(sliders_host, 16, 14);
    root->addWidget(sliders_card);

    // --- Card 2: Dock Behavior ----------------------------------------------
    auto* behavior_card = new SettingsUI::SettingsCard(this);
    hides = behavior_card->addToggleRow(
        word("dock_autohide", "Automatically hide and show the Dock"),
        choices.value(QStringLiteral("dock"), QStringLiteral("autohide")).toBool());
    connect(hides, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("autohide"), on); });

    minimize_into_icon = behavior_card->addToggleRow(
        word("dock_minimize_into_app_icon", "Minimize windows into application icon"), false);
    connect(minimize_into_icon, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("minimize_into_app_icon"), on); });

    click_minimizes = behavior_card->addToggleRow(
        word("dock_click_minimizes", "Click the front program's icon to minimize its window"), false);
    connect(click_minimizes, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("click_minimizes"), on); });

    show_badges = behavior_card->addToggleRow(
        word("dock_show_badges", "Show notification badges on Dock icons"), true);
    connect(show_badges, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("show_badges"), on); });

    auto* open_indicators = behavior_card->addToggleRow(
        word("dock_show_running_indicators", "Show indicators for open applications"),
        !choices.value(QStringLiteral("dock"), QStringLiteral("show_running_indicators")).isValid() ||
            choices.value(QStringLiteral("dock"), QStringLiteral("show_running_indicators")).toBool());
    connect(open_indicators, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("dock"), QStringLiteral("show_running_indicators"), on);
    });

    auto* animate_open = behavior_card->addToggleRow(
        word("dock_animate_opening", "Animate opening applications"),
        !choices.value(QStringLiteral("dock"), QStringLiteral("animate_opening")).isValid() ||
            choices.value(QStringLiteral("dock"), QStringLiteral("animate_opening")).toBool());
    connect(animate_open, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("dock"), QStringLiteral("animate_opening"), on);
    });

    auto* min_effect = new QComboBox;
    min_effect->setMaximumWidth(210);
    min_effect->addItem(QStringLiteral("Theme Default"), QStringLiteral("auto"));
    min_effect->addItem(QStringLiteral("Genie Effect"), QStringLiteral("genie"));
    min_effect->addItem(QStringLiteral("Scale Effect"), QStringLiteral("scale"));
    min_effect->addItem(QStringLiteral("None"), QStringLiteral("none"));
    const QString curMin = choices.value(QStringLiteral("window"), QStringLiteral("minimize_effect")).toString();
    min_effect->setCurrentIndex(qMax(0, min_effect->findData(curMin.isEmpty() ? QStringLiteral("auto") : curMin)));
    connect(min_effect, &QComboBox::activated, this, [this, min_effect]() {
        const QString val = min_effect->currentData().toString();
        if (val == QLatin1String("auto"))
        {
            const QList<Choices::Key> keys = {{QStringLiteral("window"), QStringLiteral("minimize_effect")}};
            this->choices.remove(keys);
        }
        else
        {
            this->choices.set(QStringLiteral("window"), QStringLiteral("minimize_effect"), val);
        }
        QProcess::startDetached(QStringLiteral("mavernix-reconfigure"), {});
    });
    behavior_card->addRow(QStringLiteral("Minimize windows using"), min_effect);

    auto* pos_combo = new QComboBox;
    pos_combo->setMaximumWidth(210);
    pos_combo->addItem(QStringLiteral("Bottom"), QStringLiteral("bottom"));
    pos_combo->addItem(QStringLiteral("Left"), QStringLiteral("left"));
    pos_combo->addItem(QStringLiteral("Right"), QStringLiteral("right"));
    const QString curPos = choices.value(QStringLiteral("dock"), QStringLiteral("position")).toString().toLower();
    pos_combo->setCurrentIndex(qMax(0, pos_combo->findData(curPos.isEmpty() ? QStringLiteral("bottom") : curPos)));
    connect(pos_combo, &QComboBox::activated, this, [this, pos_combo](int idx) {
        this->choices.set(QStringLiteral("dock"), QStringLiteral("position"), pos_combo->itemData(idx).toString());
    });
    behavior_card->addRow(QStringLiteral("Position on screen"), pos_combo);

    auto* show_recents = behavior_card->addToggleRow(
        QStringLiteral("Show suggested and recent apps in Dock"),
        !choices.value(QStringLiteral("dock"), QStringLiteral("show_recents")).isValid() ||
            choices.value(QStringLiteral("dock"), QStringLiteral("show_recents")).toBool());
    connect(show_recents, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("dock"), QStringLiteral("show_recents"), on);
    });
    root->addWidget(behavior_card);

    // --- Card 3: Glass & Blur -----------------------------------------------
    auto* glass_card = new SettingsUI::SettingsCard(this);
    auto* reflections = glass_card->addToggleRow(
        word("dock_window_reflections", "Reflect windows in the Dock's glass"),
        choices.value(QStringLiteral("dock"), QStringLiteral("window_reflections")).toBool());
    connect(reflections, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("window_reflections"), on); });

    const QVariant chosen_reflection =
        choices.value(QStringLiteral("dock"), QStringLiteral("window_reflection_opacity"));
    auto* reflection_strength = stops_slider({0.15, 0.25, 0.35, 0.45, 0.55, 0.65, 0.75},
        chosen_reflection.isValid() ? chosen_reflection.toDouble() : 0.35, [this](double value) {
        this->choices.set(QStringLiteral("dock"), QStringLiteral("window_reflection_opacity"), value);
    });
    auto* reflection_ctrl = with_end_words(
        reflection_strength, word("dock_reflection_faint", "Faint"), word("dock_reflection_strong", "Strong"));
    auto* reflection_row = glass_card->addRow(word("dock_reflection_strength", "Reflection strength"), reflection_ctrl);
    reflection_row->setEnabled(reflections->isChecked());
    connect(reflections, &QAbstractButton::toggled, reflection_row, &QWidget::setEnabled);

    const bool panel_can_blur = choices.value(QStringLiteral("blur"), QStringLiteral("panel")).toBool();
    const bool dock_can_blur = choices.value(QStringLiteral("blur"), QStringLiteral("dock")).toBool();

    auto* dock_blur = glass_card->addToggleRow(
        word("dock_blur", "Blur behind the Dock"),
        choices.value(QStringLiteral("blur"), QStringLiteral("dock_shelf")).toBool());
    connect(dock_blur, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("blur"), QStringLiteral("dock_shelf"), on); });
    glass_card->setRowVisible(static_cast<QWidget*>(dock_blur->parentWidget()), dock_can_blur);

    auto* menu_bar_blur = glass_card->addToggleRow(
        word("menu_bar_blur", "Blur menu bar"),
        choices.value(QStringLiteral("blur"), QStringLiteral("menu_bar")).toBool());
    connect(menu_bar_blur, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("blur"), QStringLiteral("menu_bar"), on); });
    glass_card->setRowVisible(static_cast<QWidget*>(menu_bar_blur->parentWidget()), panel_can_blur);

    const QVariant chosen_blur = choices.value(QStringLiteral("blur"), QStringLiteral("offset"));
    const double blur_reach =
        chosen_blur.isValid()
            ? chosen_blur.toDouble()
            : choices.themeTable(QStringLiteral("blur")).value(QStringLiteral("offset"), 1.7).toDouble();
    auto* blur_amount = stops_slider({0.5, 1.0, 1.7, 2.5, 3.5, 5.0, 7.0}, blur_reach,
        [this](double value) { this->choices.set(QStringLiteral("blur"), QStringLiteral("offset"), value); });
    auto* blur_ctrl = with_end_words(blur_amount, word("blur_light", "Light"), word("blur_strong", "Strong"));
    auto* blur_row = glass_card->addRow(word("blur_amount", "Blur intensity"), blur_ctrl);
    const auto show_blur_row = [blur_row, dock_blur, menu_bar_blur]() {
        blur_row->setEnabled(dock_blur->isChecked() || menu_bar_blur->isChecked());
    };
    show_blur_row();
    connect(dock_blur, &QAbstractButton::toggled, blur_row, show_blur_row);
    connect(menu_bar_blur, &QAbstractButton::toggled, blur_row, show_blur_row);
    glass_card->setRowVisible(blur_row, panel_can_blur || dock_can_blur);
    root->addWidget(glass_card);

    // --- Section: Menu Bar --------------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("menu_bar_section", "Menu Bar")));
    auto* menu_card = new SettingsUI::SettingsCard(this);
    auto* menu_host = new QWidget;
    auto* menu_bar_row = new QHBoxLayout(menu_host);
    menu_bar_row->setContentsMargins(0, 0, 0, 0);
    menu_bar_row->setSpacing(12);

    menu_bar_list = new QListWidget;
    menu_bar_list->setFixedHeight(176);
    menu_bar_list->setUniformItemSizes(true);

    menu_bar_up = new QPushButton(word("menu_bar_move_up", "Move Up"));
    menu_bar_down = new QPushButton(word("menu_bar_move_down", "Move Down"));
    connect(menu_bar_list, &QListWidget::currentRowChanged, this, [this]() { updateMenuBarMoveButtons(); });
    connect(menu_bar_list, &QListWidget::itemChanged, this, [this]() { saveMenuBarHidden(); });
    connect(menu_bar_up, &QPushButton::clicked, this, [this]() { moveMenuBarItem(-1); });
    connect(menu_bar_down, &QPushButton::clicked, this, [this]() { moveMenuBarItem(1); });

    auto* move_buttons = new QVBoxLayout;
    move_buttons->setContentsMargins(0, 0, 0, 0);
    move_buttons->setSpacing(6);
    move_buttons->addWidget(menu_bar_up);
    move_buttons->addWidget(menu_bar_down);
    move_buttons->addStretch();

    menu_bar_row->addWidget(menu_bar_list, 1);
    menu_bar_row->addLayout(move_buttons);
    populateMenuBarList();
    menu_card->addCustomWidget(menu_host, 14, 12);

    auto* panel_autohide = new QComboBox;
    panel_autohide->setMinimumWidth(190);
    panel_autohide->addItem(word("panel_autohide_never", "Never"), QStringLiteral("never"));
    panel_autohide->addItem(word("panel_autohide_fullscreen", "In Full Screen Only"), QStringLiteral("fullscreen"));
    panel_autohide->addItem(word("panel_autohide_always", "Always"), QStringLiteral("always"));
    const QString saved_ah = choices.value(QStringLiteral("panel"), QStringLiteral("auto_hide")).toString();
    panel_autohide->setCurrentIndex(qMax(0, panel_autohide->findData(saved_ah.isEmpty() ? QStringLiteral("never") : saved_ah)));
    connect(panel_autohide, &QComboBox::activated, this, [this, panel_autohide](int index) {
        this->choices.set(QStringLiteral("panel"), QStringLiteral("auto_hide"), panel_autohide->itemData(index).toString());
    });
    menu_card->addRow(word("panel_autohide_label", "Automatically hide and show the menu bar"), panel_autohide);
    root->addWidget(menu_card);

    // --- Section: Desktop & Stage Manager -----------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Desktop & Stage Manager")));
    auto* stage_card = new SettingsUI::SettingsCard(this);

    auto* use_stacks = stage_card->addToggleRow(
        QStringLiteral("Use Desktop Stacks"),
        choices.value(QStringLiteral("desktop_files"), QStringLiteral("use_stacks")).toBool());
    connect(use_stacks, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("desktop_files"), QStringLiteral("use_stacks"), on);
    });

    auto* reveal_combo = new QComboBox;
    reveal_combo->setMaximumWidth(210);
    reveal_combo->addItem(QStringLiteral("Always"), QStringLiteral("always"));
    reveal_combo->addItem(QStringLiteral("Only in Stage Manager"), QStringLiteral("stage_manager"));
    reveal_combo->addItem(QStringLiteral("Never"), QStringLiteral("never"));
    const QString curReveal =
        choices.value(QStringLiteral("desktop"), QStringLiteral("click_wallpaper_reveal")).toString().toLower();
    reveal_combo->setCurrentIndex(qMax(0, reveal_combo->findData(curReveal.isEmpty() ? QStringLiteral("stage_manager") : curReveal)));
    connect(reveal_combo, &QComboBox::activated, this, [this, reveal_combo](int idx) {
        this->choices.set(
            QStringLiteral("desktop"), QStringLiteral("click_wallpaper_reveal"), reveal_combo->itemData(idx).toString());
    });
    stage_card->addRow(QStringLiteral("Click wallpaper to reveal desktop"), reveal_combo);

    auto* stage_enabled = stage_card->addToggleRow(
        QStringLiteral("Stage Manager"),
        choices.value(QStringLiteral("stage_manager"), QStringLiteral("enabled")).toBool());
    connect(stage_enabled, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("stage_manager"), QStringLiteral("enabled"), on);
    });

    auto* stage_recent = stage_card->addToggleRow(
        QStringLiteral("Show recent apps in Stage Manager"),
        !choices.value(QStringLiteral("stage_manager"), QStringLiteral("show_recent")).isValid() ||
            choices.value(QStringLiteral("stage_manager"), QStringLiteral("show_recent")).toBool());
    connect(stage_recent, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("stage_manager"), QStringLiteral("show_recent"), on);
    });

    auto* stage_desktop_items = stage_card->addToggleRow(
        QStringLiteral("Show items on Desktop"),
        !choices.value(QStringLiteral("stage_manager"), QStringLiteral("show_desktop_items")).isValid() ||
            choices.value(QStringLiteral("stage_manager"), QStringLiteral("show_desktop_items")).toBool());
    connect(stage_desktop_items, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("stage_manager"), QStringLiteral("show_desktop_items"), on);
    });
    root->addWidget(stage_card);

    // The folder is watched too, for a choices file replaced whole or not
    // there yet (as in the Extensions pane).
    const QString choices_file = choices.userChoicesFile();
    watcher = new QFileSystemWatcher(this);
    watcher->addPath(QFileInfo(choices_file).absolutePath());
    auto follow = [this, choices_file]() {
        if (QFileInfo::exists(choices_file) && !watcher->files().contains(choices_file))
        {
            watcher->addPath(choices_file);
        }
        showCurrent();
    };
    follow();
    connect(watcher, &QFileSystemWatcher::fileChanged, this, follow);
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, follow);
}

void DockPane::showCurrent()
{
    // Shown without being written back.
    const QSignalBlocker size_blocker(size);
    const QSignalBlocker magnification_blocker(magnification);
    const QSignalBlocker magnified_size_blocker(magnified_size);
    const QSignalBlocker hides_blocker(hides);
    const QSignalBlocker click_minimizes_blocker(click_minimizes);
    const QSignalBlocker minimize_into_icon_blocker(minimize_into_icon);
    const QSignalBlocker show_badges_blocker(show_badges);

    size->setValue(currentIconSize());
    magnification->setChecked(choices.current(QStringLiteral("dock"), QStringLiteral("magnification")).toBool());
    magnified_size->setEnabled(magnification->isChecked());
    const QVariant chosen_largest = choices.current(QStringLiteral("dock"), QStringLiteral("largest_icon_size"));
    if (chosen_largest.isValid())
    {
        magnified_size->setValue(chosen_largest.toInt());
    }
    hides->setChecked(choices.current(QStringLiteral("dock"), QStringLiteral("autohide")).toBool());
    click_minimizes->setChecked(choices.current(QStringLiteral("dock"), QStringLiteral("click_minimizes")).toBool());
    const QVariant min_into_icon = choices.current(QStringLiteral("dock"), QStringLiteral("minimize_into_app_icon"));
    minimize_into_icon->setChecked(min_into_icon.isValid() && min_into_icon.toBool());

    const QVariant badges_val = choices.value(QStringLiteral("dock"), QStringLiteral("show_badges"));
    show_badges->setChecked(!badges_val.isValid() || badges_val.toBool());

    populateMenuBarList();
}

void DockPane::populateMenuBarList()
{
    if (menu_bar_list == nullptr)
    {
        return;
    }

    QString selected_key;
    if (const QListWidgetItem* cur = menu_bar_list->currentItem())
    {
        selected_key = cur->data(Qt::UserRole).toString();
    }

    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const QVariantMap item_names = words.value(QStringLiteral("menu_bar_items")).toMap();
    QStringList effective_defaults = choices.configTable(QStringLiteral("panel")).value(QStringLiteral("right")).toStringList();
    if (!effective_defaults.contains(QStringLiteral("control_center")))
    {
        const int clock_idx = effective_defaults.indexOf(QStringLiteral("clock"));
        if (clock_idx >= 0)
        {
            effective_defaults.insert(clock_idx, QStringLiteral("control_center"));
        }
        else
        {
            effective_defaults.append(QStringLiteral("control_center"));
        }
    }
    const QVariant chosen_val = choices.current(QStringLiteral("panel"), QStringLiteral("right"));
    QStringList base_items = chosen_val.isValid() ? chosen_val.toStringList() : effective_defaults;
    for (const QString& name : effective_defaults)
    {
        if (!base_items.contains(name))
        {
            base_items.append(name);
        }
    }
    const QStringList optional_items = {
        QStringLiteral("control_center"),
        QStringLiteral("bluetooth"),
        QStringLiteral("volume"),
        QStringLiteral("network"),
        QStringLiteral("battery"),
        QStringLiteral("focus"),
        QStringLiteral("now_playing"),
        QStringLiteral("input_sources"),
        QStringLiteral("search"),
        QStringLiteral("clock"),
        QStringLiteral("notifications"),
    };
    QStringList ordered = base_items;
    for (const QString& name : optional_items)
    {
        if (!ordered.contains(name))
        {
            ordered.append(name);
        }
    }
    const QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();

    const QSignalBlocker blocker(menu_bar_list);
    menu_bar_list->clear();
    int restore_row = -1;
    for (int i = 0; i < ordered.size(); i++)
    {
        const QString& key = ordered[i];
        const bool in_base = base_items.contains(key);
        const bool checked = in_base && !hidden.contains(key);
        auto* item = new QListWidgetItem(item_names.value(key, key).toString(), menu_bar_list);
        item->setData(Qt::UserRole, key);
        item->setData(Qt::UserRole + 1, in_base);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        if (key == selected_key)
        {
            restore_row = i;
        }
    }
    if (restore_row >= 0)
    {
        menu_bar_list->setCurrentRow(restore_row);
    }
    updateMenuBarMoveButtons();
}

void DockPane::updateMenuBarMoveButtons()
{
    if (menu_bar_list == nullptr || menu_bar_up == nullptr || menu_bar_down == nullptr)
    {
        return;
    }
    const int row = menu_bar_list->currentRow();
    menu_bar_up->setEnabled(row > 0);
    menu_bar_down->setEnabled(row >= 0 && row + 1 < menu_bar_list->count());
}

void DockPane::moveMenuBarItem(int delta)
{
    const int row = menu_bar_list->currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= menu_bar_list->count())
    {
        return;
    }
    {
        const QSignalBlocker blocker(menu_bar_list);
        QListWidgetItem* item = menu_bar_list->takeItem(row);
        menu_bar_list->insertItem(target, item);
        menu_bar_list->setCurrentRow(target);
    }
    updateMenuBarMoveButtons();
    saveMenuBarOrder();
}

void DockPane::saveMenuBarOrder()
{
    QStringList effective_defaults = choices.configTable(QStringLiteral("panel")).value(QStringLiteral("right")).toStringList();
    if (!effective_defaults.contains(QStringLiteral("control_center")))
    {
        const int clock_idx = effective_defaults.indexOf(QStringLiteral("clock"));
        if (clock_idx >= 0)
        {
            effective_defaults.insert(clock_idx, QStringLiteral("control_center"));
        }
        else
        {
            effective_defaults.append(QStringLiteral("control_center"));
        }
    }
    QStringList order;
    for (int i = 0; i < menu_bar_list->count(); i++)
    {
        const QListWidgetItem* item = menu_bar_list->item(i);
        const QString key = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Checked || effective_defaults.contains(key))
        {
            order.append(key);
        }
    }
    choices.set(QStringLiteral("panel"), QStringLiteral("right"), order);
}

void DockPane::saveMenuBarHidden()
{
    QStringList effective_defaults = choices.configTable(QStringLiteral("panel")).value(QStringLiteral("right")).toStringList();
    if (!effective_defaults.contains(QStringLiteral("control_center")))
    {
        const int clock_idx = effective_defaults.indexOf(QStringLiteral("clock"));
        if (clock_idx >= 0)
        {
            effective_defaults.insert(clock_idx, QStringLiteral("control_center"));
        }
        else
        {
            effective_defaults.append(QStringLiteral("control_center"));
        }
    }
    const QVariant chosen_val = choices.current(QStringLiteral("panel"), QStringLiteral("right"));
    QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
    QStringList active_order;
    for (int i = 0; i < menu_bar_list->count(); i++)
    {
        const QListWidgetItem* item = menu_bar_list->item(i);
        const QString key = item->data(Qt::UserRole).toString();
        const bool checked = item->checkState() == Qt::Checked;
        const bool in_defaults = effective_defaults.contains(key);
        if (checked)
        {
            hidden.removeAll(key);
            active_order.append(key);
        }
        else if (in_defaults)
        {
            if (!hidden.contains(key))
            {
                hidden.append(key);
            }
            active_order.append(key);
        }
        else
        {
            hidden.removeAll(key);
        }
    }
    choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), hidden);
    if (chosen_val.isValid() || active_order != effective_defaults)
    {
        choices.set(QStringLiteral("panel"), QStringLiteral("right"), active_order);
    }
}

int DockPane::currentIconSize() const
{
    const QVariant chosen = choices.current(QStringLiteral("dock"), QStringLiteral("icon_size"));
    if (chosen.isValid())
    {
        return chosen.toInt();
    }

    // The theme's size, or its smaller one on a low screen: the dock's own
    // rule (src/shell/DockLayout.js, iconSize).
    const QVariantMap looks = choices.themeTable(QStringLiteral("dock"));
    const int screen_height = QGuiApplication::primaryScreen()->size().height();
    if (looks.contains(QStringLiteral("compact_icon_size")) &&
        screen_height <= looks.value(QStringLiteral("compact_up_to_height")).toInt())
    {
        return looks.value(QStringLiteral("compact_icon_size")).toInt();
    }

    return looks.value(QStringLiteral("icon_size")).toInt();
}
