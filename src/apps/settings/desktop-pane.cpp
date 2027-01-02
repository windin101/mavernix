#include "desktop-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

#include "choices.hpp"
#include "dynamic-wallpaper.hpp"
#include "pane-parts.hpp"
#include "picture-chooser.hpp"
#include "settings-controls.hpp"

// The field for the desktop's name is as wide as a short name needs.
static const int name_field_width_px = 200;

DesktopPane::DesktopPane(Choices& choices, QWidget* parent) : QWidget(parent)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);
    setFixedWidth(intro_width_px);

    auto* chooser_card = new SettingsUI::SettingsCard(this);
    auto* chooser = new PictureChooser(choices);
    chooser_card->addCustomWidget(chooser, 14, 12);
    root->addWidget(chooser_card);

    // --- Section: Dynamic Wallpaper Schedule --------------------------------
    auto* dynamic_card = new SettingsUI::SettingsCard(this);
    auto* schedule_label = new QLabel;
    schedule_label->setWordWrap(true);

    const auto describe_schedule = [&choices]() -> QString {
        const QVariant manLatV = choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_latitude"));
        const QVariant manLonV = choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_longitude"));
        if (manLatV.isValid() && manLonV.isValid())
        {
            bool okLat = false;
            bool okLon = false;
            const double lat = manLatV.toDouble(&okLat);
            const double lon = manLonV.toDouble(&okLon);
            if (okLat && okLon && DynamicWallpaper::isValidLocation(lat, lon))
            {
                const QString name =
                    choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_location_name")).toString().trimmed();
                const QString coords = QStringLiteral("%1, %2").arg(lat, 0, 'f', 2).arg(lon, 0, 'f', 2);
                return name.isEmpty() ? QStringLiteral("Solar · %1").arg(coords)
                                      : QStringLiteral("Solar · %1 (%2)").arg(name, coords);
            }
        }

        const QVariantList widgets =
            choices.current(QStringLiteral("desktop_widgets"), QStringLiteral("items")).toList();
        for (const QVariant& entryV : widgets)
        {
            const QVariantMap entry = entryV.toMap();
            if (entry.value(QStringLiteral("type")).toString() != QLatin1String("weather"))
            {
                continue;
            }
            const QVariantMap cfg = entry.value(QStringLiteral("config")).toMap();
            bool okLat = false;
            bool okLon = false;
            const double lat = cfg.value(QStringLiteral("latitude")).toDouble(&okLat);
            const double lon = cfg.value(QStringLiteral("longitude")).toDouble(&okLon);
            if (cfg.contains(QStringLiteral("latitude")) && cfg.contains(QStringLiteral("longitude")) && okLat &&
                okLon && DynamicWallpaper::isValidLocation(lat, lon))
            {
                const QString wName = cfg.value(QStringLiteral("locationName")).toString().trimmed();
                return wName.isEmpty() ? QStringLiteral("Solar · Using Weather widget")
                                       : QStringLiteral("Solar · Using Weather widget (%1)").arg(wName);
            }
        }
        return QStringLiteral("Clock · Dawn 06:00 · Day 08:00 · Dusk 18:00 · Night 20:00");
    };
    schedule_label->setText(describe_schedule());

    auto* set_loc_btn = new QPushButton(
        words.value(QStringLiteral("dynamic_set_location"), QStringLiteral("Set Location…")).toString());
    auto* schedule_host = new QWidget;
    auto* schedule_row = new QHBoxLayout(schedule_host);
    schedule_row->setContentsMargins(0, 0, 0, 0);
    schedule_row->setSpacing(10);
    schedule_row->addWidget(schedule_label, 1);
    schedule_row->addWidget(set_loc_btn);
    dynamic_card->addRow(
        words.value(QStringLiteral("dynamic_schedule"), QStringLiteral("Dynamic schedule")).toString(), schedule_host);
    root->addWidget(dynamic_card);

    connect(set_loc_btn, &QPushButton::clicked, this, [this, &choices, schedule_label, describe_schedule]() {
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("Dynamic Wallpaper Location"));
        dialog.resize(360, 190);

        auto* layout = new QVBoxLayout(&dialog);
        auto* form = new QFormLayout;

        auto* name_edit = new QLineEdit(
            choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_location_name")).toString());
        name_edit->setPlaceholderText(QStringLiteral("Optional (e.g. Auckland)"));

        auto* lat_spin = new QDoubleSpinBox;
        lat_spin->setRange(-90.0, 90.0);
        lat_spin->setDecimals(4);
        lat_spin->setSingleStep(0.1);
        const QVariant curLat = choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_latitude"));
        lat_spin->setValue(curLat.isValid() ? curLat.toDouble() : 0.0);

        auto* lon_spin = new QDoubleSpinBox;
        lon_spin->setRange(-180.0, 180.0);
        lon_spin->setDecimals(4);
        lon_spin->setSingleStep(0.1);
        const QVariant curLon = choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_longitude"));
        lon_spin->setValue(curLon.isValid() ? curLon.toDouble() : 0.0);

        form->addRow(QStringLiteral("Location name:"), name_edit);
        form->addRow(QStringLiteral("Latitude:"), lat_spin);
        form->addRow(QStringLiteral("Longitude:"), lon_spin);
        layout->addLayout(form);

        auto* btn_row = new QHBoxLayout;
        auto* clear_btn = new QPushButton(QStringLiteral("Clear (Use Weather / Clock)"));
        auto* cancel_btn = new QPushButton(QStringLiteral("Cancel"));
        auto* save_btn = new QPushButton(QStringLiteral("Save"));
        save_btn->setDefault(true);
        btn_row->addWidget(clear_btn);
        btn_row->addStretch();
        btn_row->addWidget(cancel_btn);
        btn_row->addWidget(save_btn);
        layout->addLayout(btn_row);

        connect(clear_btn, &QPushButton::clicked, &dialog, [&choices, &dialog]() {
            choices.remove({
                {QStringLiteral("desktop"), QStringLiteral("dynamic_location_name")},
                {QStringLiteral("desktop"), QStringLiteral("dynamic_latitude")},
                {QStringLiteral("desktop"), QStringLiteral("dynamic_longitude")},
            });
            dialog.accept();
        });
        connect(cancel_btn, &QPushButton::clicked, &dialog, &QDialog::reject);
        connect(save_btn, &QPushButton::clicked, &dialog, [&choices, name_edit, lat_spin, lon_spin, &dialog]() {
            choices.set(QStringLiteral("desktop"), QStringLiteral("dynamic_location_name"), name_edit->text().trimmed());
            choices.set(QStringLiteral("desktop"), QStringLiteral("dynamic_latitude"), lat_spin->value());
            choices.set(QStringLiteral("desktop"), QStringLiteral("dynamic_longitude"), lon_spin->value());
            dialog.accept();
        });

        if (dialog.exec() == QDialog::Accepted)
        {
            schedule_label->setText(describe_schedule());
        }
    });

    // --- Section: Menu Bar --------------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(
        words.value(QStringLiteral("menu_bar_section"), QStringLiteral("Menu Bar")).toString()));
    auto* bar_card = new SettingsUI::SettingsCard(this);

    const QVariant translucency = choices.value(QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"));
    auto* translucent = bar_card->addToggleRow(
        words.value(QStringLiteral("translucent_menu_bar"), QStringLiteral("Translucent menu bar")).toString(),
        translucency.toBool());
    translucent->setObjectName(QStringLiteral("translucent_menu_bar"));

    // How much of the desktop shows through the translucent menu bar ([blur]
    // panel_opacity); the theme's, else opaque, until chosen.
    const QVariant chosen_opacity = choices.value(QStringLiteral("blur"), QStringLiteral("panel_opacity"));
    const double initial_opacity =
        chosen_opacity.isValid()
            ? chosen_opacity.toDouble()
            : choices.themeTable(QStringLiteral("blur")).value(QStringLiteral("panel_opacity"), 1.0).toDouble();

    chooser->setMenuBarPreview(translucent->isChecked(), initial_opacity);

    auto* transparency = stops_slider({1.0, 0.9, 0.8, 0.7, 0.6, 0.5, 0.4, 0.3}, initial_opacity,
        [&choices, chooser, translucent](double value) {
        choices.set(QStringLiteral("blur"), QStringLiteral("panel_opacity"), value);
        chooser->setMenuBarPreview(translucent->isChecked(), value);
    });
    auto* transparency_ctrl = with_end_words(transparency,
        words.value(QStringLiteral("menu_bar_transparency_low"), QStringLiteral("Opaque")).toString(),
        words.value(QStringLiteral("menu_bar_transparency_high"), QStringLiteral("Clear")).toString());
    auto* transparency_row = bar_card->addRow(
        words.value(QStringLiteral("menu_bar_transparency"), QStringLiteral("Transparency")).toString(),
        transparency_ctrl);
    transparency_row->setEnabled(translucent->isChecked());

    connect(translucent, &QAbstractButton::toggled, this, [&choices, chooser, transparency_row](bool on) {
        choices.set(QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"), on);
        transparency_row->setEnabled(on);
        const QVariant cur = choices.value(QStringLiteral("blur"), QStringLiteral("panel_opacity"));
        const double opacity =
            cur.isValid() ? cur.toDouble()
                          : choices.themeTable(QStringLiteral("blur")).value(QStringLiteral("panel_opacity"), 1.0).toDouble();
        chooser->setMenuBarPreview(on, opacity);
    });

    // The name the menu bar shows while no window is active, over the
    // desktop's own first menu ([desktop_menus] name). A desktop without
    // those menus has no name to change.
    const QVariant name = choices.value(QStringLiteral("desktop_menus"), QStringLiteral("name"));
    if (name.isValid())
    {
        auto* name_field = new QLineEdit(name.toString());
        name_field->setFixedWidth(name_field_width_px);
        bar_card->addRow(
            words.value(QStringLiteral("desktop_name"), QStringLiteral("Name in the menu bar")).toString(), name_field,
            words
                .value(QStringLiteral("desktop_name_note"),
                    QStringLiteral("Shown at the top left while no window is active."))
                .toString());
        connect(name_field, &QLineEdit::editingFinished, this, [&choices, name_field]() {
            const QString wanted = name_field->text().trimmed();
            const QString current = choices.value(QStringLiteral("desktop_menus"), QStringLiteral("name")).toString();
            if (wanted.isEmpty())
            {
                name_field->setText(current);
                return;
            }
            if (wanted != current)
            {
                choices.set(QStringLiteral("desktop_menus"), QStringLiteral("name"), wanted);
            }
        });
    }
    root->addWidget(bar_card);

    // --- Section: Desktop & Widgets -----------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(
        words.value(QStringLiteral("desktop_widgets_section"), QStringLiteral("Desktop & Widgets")).toString()));
    auto* desktop_card = new SettingsUI::SettingsCard(this);

    auto* files = desktop_card->addToggleRow(
        words.value(QStringLiteral("desktop_show_files"), QStringLiteral("Show the files of the Desktop folder"))
            .toString(),
        choices.value(QStringLiteral("desktop_files"), QStringLiteral("show")).toBool());
    connect(files, &QAbstractButton::toggled, this,
        [&choices](bool on) { choices.set(QStringLiteral("desktop_files"), QStringLiteral("show"), on); });

    const auto add_desktop_volume_toggle = [&choices, desktop_card](const QString& key, const QString& label,
                                                                     bool fallback) {
        const QVariant cur = choices.value(QStringLiteral("desktop_files"), key);
        auto* toggle = desktop_card->addToggleRow(label, cur.isValid() ? cur.toBool() : fallback);
        toggle->setObjectName(key);
        QObject::connect(toggle, &QAbstractButton::toggled, desktop_card,
                         [&choices, key](bool on) { choices.set(QStringLiteral("desktop_files"), key, on); });
    };
    add_desktop_volume_toggle(
        QStringLiteral("show_hard_disks"),
        words.value(QStringLiteral("desktop_show_hard_disks"), QStringLiteral("Show hard disks on the desktop"))
            .toString(),
        false);
    add_desktop_volume_toggle(
        QStringLiteral("show_external_disks"),
        words.value(QStringLiteral("desktop_show_external_disks"), QStringLiteral("Show external disks on the desktop"))
            .toString(),
        true);
    add_desktop_volume_toggle(
        QStringLiteral("show_optical_disks"),
        words
            .value(QStringLiteral("desktop_show_optical_disks"),
                   QStringLiteral("Show CDs, DVDs, and iPods on the desktop"))
            .toString(),
        true);
    add_desktop_volume_toggle(
        QStringLiteral("show_connected_servers"),
        words
            .value(QStringLiteral("desktop_show_connected_servers"),
                   QStringLiteral("Show connected servers on the desktop"))
            .toString(),
        false);

    const QVariant widgets_on = choices.value(QStringLiteral("desktop_widgets"), QStringLiteral("enabled"));
    auto* widgets_enabled = desktop_card->addToggleRow(
        words.value(QStringLiteral("desktop_show_widgets"), QStringLiteral("Show desktop widgets")).toString(),
        widgets_on.isValid() ? widgets_on.toBool() : true);
    connect(widgets_enabled, &QAbstractButton::toggled, this,
        [&choices](bool on) { choices.set(QStringLiteral("desktop_widgets"), QStringLiteral("enabled"), on); });

    auto* widget_style = new QComboBox;
    widget_style->addItem(QStringLiteral("Full-colour"), QStringLiteral("full-color"));
    widget_style->addItem(QStringLiteral("Automatic (Dim when focused)"), QStringLiteral("auto"));
    widget_style->addItem(QStringLiteral("Monochrome"), QStringLiteral("monochrome"));
    const QString cur_style = choices.value(QStringLiteral("desktop_widgets"), QStringLiteral("style")).toString();
    const int style_idx = widget_style->findData(cur_style.isEmpty() ? QStringLiteral("full-color") : cur_style);
    widget_style->setCurrentIndex(style_idx >= 0 ? style_idx : 0);
    connect(widget_style, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [&choices, widget_style]() {
        choices.set(QStringLiteral("desktop_widgets"), QStringLiteral("style"), widget_style->currentData().toString());
    });

    auto* edit_widgets_btn =
        new QPushButton(words.value(QStringLiteral("desktop_edit_widgets"), QStringLiteral("Edit Widgets…")).toString());
    connect(edit_widgets_btn, &QPushButton::clicked, this, []() {
        QString shell_dir = QStringLiteral(MAVERNIX_SHELL_DIR);
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/share/mavernix/shell");
        }
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/local/share/mavernix/shell");
        }
        QProcess::startDetached(
            QStringLiteral("qs"), {QStringLiteral("-p"), shell_dir, QStringLiteral("ipc"), QStringLiteral("call"),
                                      QStringLiteral("shell"), QStringLiteral("run"), QStringLiteral("edit_widgets")});
    });

    auto* widget_host = new QWidget;
    auto* widget_row = new QHBoxLayout(widget_host);
    widget_row->setContentsMargins(0, 0, 0, 0);
    widget_row->setSpacing(8);
    widget_row->addWidget(widget_style);
    widget_row->addWidget(edit_widgets_btn);
    desktop_card->addRow(
        words.value(QStringLiteral("desktop_widgets_style"), QStringLiteral("Widgets")).toString(), widget_host);
    root->addWidget(desktop_card);

    // --- Section: Desktop Icons & Grid --------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Desktop Icons & Grid")));
    auto* grid_card = new SettingsUI::SettingsCard(this);

    const QVariant curIconSz = choices.value(QStringLiteral("desktop_files"), QStringLiteral("icon_size"));
    auto* icon_slider = new QSlider(Qt::Horizontal);
    icon_slider->setRange(32, 128);
    icon_slider->setSingleStep(4);
    icon_slider->setPageStep(8);
    icon_slider->setValue(curIconSz.isValid() && curIconSz.toInt() >= 32 ? curIconSz.toInt() : 48);
    auto* icon_val = new QLabel(QStringLiteral("%1 px").arg(icon_slider->value()));
    icon_val->setFixedWidth(44);
    connect(icon_slider, &QSlider::valueChanged, this, [&choices, icon_val](int v) {
        icon_val->setText(QStringLiteral("%1 px").arg(v));
        choices.set(QStringLiteral("desktop_files"), QStringLiteral("icon_size"), v);
    });
    auto* icon_host = new QWidget;
    auto* icon_row = new QHBoxLayout(icon_host);
    icon_row->setContentsMargins(0, 0, 0, 0);
    icon_row->setSpacing(8);
    icon_row->addWidget(icon_slider, 1);
    icon_row->addWidget(icon_val);
    grid_card->addRow(QStringLiteral("Icon size"), icon_host);

    const QVariant curSpacing = choices.value(QStringLiteral("desktop_files"), QStringLiteral("grid_spacing"));
    auto* spacing_slider = new QSlider(Qt::Horizontal);
    spacing_slider->setRange(8, 80);
    spacing_slider->setSingleStep(4);
    spacing_slider->setPageStep(8);
    spacing_slider->setValue(curSpacing.isValid() && curSpacing.toInt() >= 8 ? curSpacing.toInt() : 24);
    auto* spacing_val = new QLabel(QStringLiteral("%1 px").arg(spacing_slider->value()));
    spacing_val->setFixedWidth(44);
    connect(spacing_slider, &QSlider::valueChanged, this, [&choices, spacing_val](int v) {
        spacing_val->setText(QStringLiteral("%1 px").arg(v));
        choices.set(QStringLiteral("desktop_files"), QStringLiteral("grid_spacing"), v);
    });
    auto* spacing_host = new QWidget;
    auto* spacing_row = new QHBoxLayout(spacing_host);
    spacing_row->setContentsMargins(0, 0, 0, 0);
    spacing_row->setSpacing(8);
    spacing_row->addWidget(spacing_slider, 1);
    spacing_row->addWidget(spacing_val);
    grid_card->addRow(QStringLiteral("Grid spacing"), spacing_host);

    auto* text_combo = new QComboBox;
    for (int sz = 10; sz <= 16; ++sz)
    {
        text_combo->addItem(QString::number(sz), sz);
    }
    const QVariant curTextSz = choices.value(QStringLiteral("desktop_files"), QStringLiteral("text_size"));
    text_combo->setCurrentIndex(qMax(0, text_combo->findData(curTextSz.isValid() ? curTextSz.toInt() : 12)));
    connect(text_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [&choices, text_combo]() {
        choices.set(QStringLiteral("desktop_files"), QStringLiteral("text_size"), text_combo->currentData().toInt());
    });
    grid_card->addRow(QStringLiteral("Text size"), text_combo);

    auto* label_pos_combo = new QComboBox;
    label_pos_combo->addItem(QStringLiteral("Bottom"), QStringLiteral("bottom"));
    label_pos_combo->addItem(QStringLiteral("Right"), QStringLiteral("right"));
    const QString curLabelPos = choices.value(QStringLiteral("desktop_files"), QStringLiteral("label_position")).toString().toLower();
    label_pos_combo->setCurrentIndex(qMax(0, label_pos_combo->findData(curLabelPos == QLatin1String("right") ? QStringLiteral("right") : QStringLiteral("bottom"))));
    connect(label_pos_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [&choices, label_pos_combo]() {
        choices.set(QStringLiteral("desktop_files"), QStringLiteral("label_position"), label_pos_combo->currentData().toString());
    });
    grid_card->addRow(QStringLiteral("Label position"), label_pos_combo);

    auto* item_info_toggle = grid_card->addToggleRow(
        QStringLiteral("Show item info"),
        choices.value(QStringLiteral("desktop_files"), QStringLiteral("show_item_info")).toBool());
    connect(item_info_toggle, &QAbstractButton::toggled, this, [&choices](bool on) {
        choices.set(QStringLiteral("desktop_files"), QStringLiteral("show_item_info"), on);
    });

    const QVariant curPreview = choices.value(QStringLiteral("desktop_files"), QStringLiteral("show_icon_preview"));
    auto* icon_preview_toggle = grid_card->addToggleRow(
        QStringLiteral("Show icon preview"),
        !curPreview.isValid() || curPreview.toBool());
    connect(icon_preview_toggle, &QAbstractButton::toggled, this, [&choices](bool on) {
        choices.set(QStringLiteral("desktop_files"), QStringLiteral("show_icon_preview"), on);
    });

    auto* vo_btn = new QPushButton(QStringLiteral("Show Desktop View Options…"));
    connect(vo_btn, &QPushButton::clicked, this, []() {
        QString shell_dir = QStringLiteral(MAVERNIX_SHELL_DIR);
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/share/mavernix/shell");
        }
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/local/share/mavernix/shell");
        }
        QProcess::startDetached(
            QStringLiteral("qs"), {QStringLiteral("-p"), shell_dir, QStringLiteral("ipc"), QStringLiteral("call"),
                                      QStringLiteral("shell"), QStringLiteral("run"), QStringLiteral("desktop_view_options")});
    });
    grid_card->addRow(QStringLiteral("View Options"), vo_btn);
    root->addWidget(grid_card);
}
