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

// The field for the desktop's name is as wide as a short name needs.
static const int name_field_width_px = 200;

DesktopPane::DesktopPane(Choices& choices, QWidget* parent) : QWidget(parent)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);
    setMaximumWidth(intro_width_px);

    auto* chooser = new PictureChooser(choices);
    root->addWidget(chooser);

    auto* sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setFrameShadow(QFrame::Sunken);
    root->addWidget(sep);

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->setVerticalSpacing(12);
    form->setHorizontalSpacing(12);

    auto* translucent = new QCheckBox(
        words.value(QStringLiteral("translucent_menu_bar"), QStringLiteral("Translucent menu bar")).toString());
    translucent->setObjectName(QStringLiteral("translucent_menu_bar"));
    const QVariant translucency = choices.value(QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"));
    translucent->setChecked(translucency.toBool());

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
    auto* transparency_row = with_end_words(transparency,
        words.value(QStringLiteral("menu_bar_transparency_low"), QStringLiteral("Opaque")).toString(),
        words.value(QStringLiteral("menu_bar_transparency_high"), QStringLiteral("Clear")).toString());
    transparency_row->setEnabled(translucent->isChecked());

    connect(translucent, &QCheckBox::toggled, this, [&choices, chooser, transparency_row](bool on) {
        choices.set(QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"), on);
        transparency_row->setEnabled(on);
        const QVariant cur = choices.value(QStringLiteral("blur"), QStringLiteral("panel_opacity"));
        const double opacity =
            cur.isValid() ? cur.toDouble()
                          : choices.themeTable(QStringLiteral("blur")).value(QStringLiteral("panel_opacity"), 1.0).toDouble();
        chooser->setMenuBarPreview(on, opacity);
    });

    form->addRow(QString(), translucent);
    form->addRow(words.value(QStringLiteral("menu_bar_transparency"), QStringLiteral("Transparency:")).toString(),
        transparency_row);

    // The files of the Desktop folder as icons; the shell follows at once.
    auto* files = new QCheckBox(
        words.value(QStringLiteral("desktop_show_files"), QStringLiteral("Show the files of the Desktop folder"))
            .toString());
    files->setChecked(choices.value(QStringLiteral("desktop_files"), QStringLiteral("show")).toBool());
    connect(files, &QCheckBox::toggled, this,
        [&choices](bool on) { choices.set(QStringLiteral("desktop_files"), QStringLiteral("show"), on); });
    form->addRow(QString(), files);

    // Desktop widgets (Sonoma-style native shell widgets).
    auto* widgets_enabled = new QCheckBox(
        words.value(QStringLiteral("desktop_show_widgets"), QStringLiteral("Show desktop widgets")).toString());
    const QVariant widgets_on = choices.value(QStringLiteral("desktop_widgets"), QStringLiteral("enabled"));
    widgets_enabled->setChecked(widgets_on.isValid() ? widgets_on.toBool() : true);
    connect(widgets_enabled, &QCheckBox::toggled, this,
        [&choices](bool on) { choices.set(QStringLiteral("desktop_widgets"), QStringLiteral("enabled"), on); });
    form->addRow(QString(), widgets_enabled);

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

    auto* widget_row = new QHBoxLayout;
    widget_row->setContentsMargins(0, 0, 0, 0);
    widget_row->setSpacing(8);
    widget_row->addWidget(widget_style);
    widget_row->addWidget(edit_widgets_btn);
    widget_row->addStretch();
    form->addRow(words.value(QStringLiteral("desktop_widgets_style"), QStringLiteral("Widgets:")).toString(), widget_row);

    // The name the menu bar shows while no window is active, over the
    // desktop's own first menu ([desktop_menus] name). A desktop without
    // those menus has no name to change.
    const QVariant name = choices.value(QStringLiteral("desktop_menus"), QStringLiteral("name"));
    if (name.isValid())
    {
        auto* name_field = new QLineEdit(name.toString());
        name_field->setFixedWidth(name_field_width_px);
        form->addRow(words.value(QStringLiteral("desktop_name"), QStringLiteral("Name in the menu bar:")).toString(),
            with_note_under(name_field,
                words
                    .value(QStringLiteral("desktop_name_note"),
                        QStringLiteral("Shown at the top left while no window is active."))
                    .toString(),
                0));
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

    root->addLayout(form);
}
