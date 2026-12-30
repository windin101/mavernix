#include "desktop-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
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
        QString shell_dir = QStringLiteral("/usr/share/mavernix/shell");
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
}
