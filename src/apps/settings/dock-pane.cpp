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
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"

DockPane::DockPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    const QVariantMap dock_looks = choices.themeTable(QStringLiteral("dock"));
    const int smallest = dock_looks.value(QStringLiteral("smallest_icon_size"), 16).toInt();
    const int largest = dock_looks.value(QStringLiteral("largest_icon_size"), 128).toInt();
    // Wide enough to be set finely.
    const int slider_width = 200;

    size = new QSlider(Qt::Horizontal);
    size->setRange(smallest, largest);
    size->setValue(currentIconSize());
    size->setMinimumWidth(slider_width);
    connect(size, &QSlider::valueChanged, this,
        [this](int value) { this->choices.set(QStringLiteral("dock"), QStringLiteral("icon_size"), value); });

    magnification = new QCheckBox(word("dock_magnification", "Enlarge under the pointer:"));
    magnification->setChecked(choices.value(QStringLiteral("dock"), QStringLiteral("magnification")).toBool());

    magnified_size = new QSlider(Qt::Horizontal);
    magnified_size->setRange(smallest, largest);
    const QVariant chosen_largest = choices.value(QStringLiteral("dock"), QStringLiteral("largest_icon_size"));
    magnified_size->setValue(chosen_largest.isValid() ? chosen_largest.toInt() : largest);
    magnified_size->setMinimumWidth(slider_width);
    magnified_size->setEnabled(magnification->isChecked());
    connect(magnified_size, &QSlider::valueChanged, this,
        [this](int value) { this->choices.set(QStringLiteral("dock"), QStringLiteral("largest_icon_size"), value); });
    connect(magnification, &QCheckBox::toggled, this, [this](bool on) {
        magnified_size->setEnabled(on);
        this->choices.set(QStringLiteral("dock"), QStringLiteral("magnification"), on);
    });

    hides = new QCheckBox(word("dock_autohide", "Hide the dock until the pointer is at the screen's edge"));
    hides->setChecked(choices.value(QStringLiteral("dock"), QStringLiteral("autohide")).toBool());
    connect(hides, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("autohide"), on); });

    // Labels in one column, ending where the controls begin.
    auto* form = new QFormLayout(this);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    form->addRow(word("dock_size", "Size:"),
        with_end_words(size, word("dock_size_small", "Small"), word("dock_size_large", "Large")));
    form->addRow(magnification,
        with_end_words(magnified_size, word("dock_magnification_min", "Min"), word("dock_magnification_max", "Max")));
    form->addRow(QString(), hides);

    click_minimizes =
        new QCheckBox(word("dock_click_minimizes", "Click the front program's icon to minimize its window"));
    connect(click_minimizes, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("click_minimizes"), on); });
    form->addRow(QString(), click_minimizes);

    minimize_into_icon = new QCheckBox(word("dock_minimize_into_app_icon", "Minimize windows into application icon"));
    connect(minimize_into_icon, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("minimize_into_app_icon"), on); });
    form->addRow(QString(), minimize_into_icon);

    show_badges = new QCheckBox(word("dock_show_badges", "Show notification badges on Dock icons"));
    connect(show_badges, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("show_badges"), on); });
    form->addRow(QString(), show_badges);

    // Effects the original didn't have, or had otherwise; all off at first.
    // The compositor follows at once (the shell restarts for them).
    auto* reflections = new QCheckBox(word("dock_window_reflections", "Reflect windows in the Dock's glass"));
    reflections->setChecked(choices.value(QStringLiteral("dock"), QStringLiteral("window_reflections")).toBool());
    connect(reflections, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("window_reflections"), on); });
    form->addRow(QString(), reflections);

    // How strongly windows show in the glass ([dock] window_reflection_opacity); the shell follows.
    const QVariant chosen_reflection =
        choices.value(QStringLiteral("dock"), QStringLiteral("window_reflection_opacity"));
    auto* reflection_strength = stops_slider({0.15, 0.25, 0.35, 0.45, 0.55, 0.65, 0.75},
        chosen_reflection.isValid() ? chosen_reflection.toDouble() : 0.35, [this](double value) {
        this->choices.set(QStringLiteral("dock"), QStringLiteral("window_reflection_opacity"), value);
    });
    auto* reflection_row = with_end_words(
        reflection_strength, word("dock_reflection_faint", "Faint"), word("dock_reflection_strong", "Strong"));
    reflection_row->setEnabled(reflections->isChecked());
    connect(reflections, &QCheckBox::toggled, reflection_row, &QWidget::setEnabled);
    form->addRow(word("dock_reflection_strength", "Reflections:"), reflection_row);

    auto* dock_blur = new QCheckBox(word("dock_blur", "Blur behind the Dock"));
    dock_blur->setChecked(choices.value(QStringLiteral("blur"), QStringLiteral("dock_shelf")).toBool());
    connect(dock_blur, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("blur"), QStringLiteral("dock_shelf"), on); });
    form->addRow(QString(), dock_blur);

    // The menu bar: which items show at its right end and in what order.
    // The shell follows at once.
    menu_bar_list = new QListWidget;
    menu_bar_list->setFixedSize(240, 150);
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

    auto* menu_bar_row = new QHBoxLayout;
    menu_bar_row->setContentsMargins(0, 0, 0, 0);
    menu_bar_row->setSpacing(8);
    menu_bar_row->addWidget(menu_bar_list);
    menu_bar_row->addLayout(move_buttons);

    auto* menu_bar_box = new QWidget;
    menu_bar_box->setLayout(menu_bar_row);
    populateMenuBarList();
    form->addRow(word("menu_bar_show", "Show in the menu bar:"), menu_bar_box);

    // Only a translucent menu bar (the Desktop pane's checkbox) shows it.
    auto* menu_bar_blur = new QCheckBox(word("menu_bar_blur", "Blur menu bar"));
    menu_bar_blur->setChecked(choices.value(QStringLiteral("blur"), QStringLiteral("menu_bar")).toBool());
    connect(menu_bar_blur, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("blur"), QStringLiteral("menu_bar"), on); });
    form->addRow(QString(), menu_bar_blur);

    // How far both blurs reach ([blur] offset); the theme's until chosen.
    const QVariant chosen_blur = choices.value(QStringLiteral("blur"), QStringLiteral("offset"));
    const double blur_reach =
        chosen_blur.isValid()
            ? chosen_blur.toDouble()
            : choices.themeTable(QStringLiteral("blur")).value(QStringLiteral("offset"), 1.7).toDouble();
    auto* blur_amount = stops_slider({0.5, 1.0, 1.7, 2.5, 3.5, 5.0, 7.0}, blur_reach,
        [this](double value) { this->choices.set(QStringLiteral("blur"), QStringLiteral("offset"), value); });
    auto* blur_row = with_end_words(blur_amount, word("blur_light", "Light"), word("blur_strong", "Strong"));
    const auto show_blur_row = [blur_row, dock_blur, menu_bar_blur]() {
        blur_row->setEnabled(dock_blur->isChecked() || menu_bar_blur->isChecked());
    };
    show_blur_row();
    connect(dock_blur, &QCheckBox::toggled, blur_row, show_blur_row);
    connect(menu_bar_blur, &QCheckBox::toggled, blur_row, show_blur_row);
    form->addRow(word("blur_amount", "Blur:"), blur_row);
    // Only where the desktop lets that surface blur ([blur] panel and dock,
    // Sea Lion's); elsewhere the boxes would change nothing.
    const bool panel_can_blur = choices.value(QStringLiteral("blur"), QStringLiteral("panel")).toBool();
    const bool dock_can_blur = choices.value(QStringLiteral("blur"), QStringLiteral("dock")).toBool();
    form->setRowVisible(menu_bar_blur, panel_can_blur);
    form->setRowVisible(dock_blur, dock_can_blur);
    form->setRowVisible(blur_row, panel_can_blur || dock_can_blur);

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
