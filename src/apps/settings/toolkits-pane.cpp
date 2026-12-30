#include "toolkits-pane.hpp"

#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QProcess>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "choices.hpp"
#include "icon-theme-names.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

static QString strip_colon(QString s)
{
    if (s.endsWith(QLatin1Char(':')))
    {
        s.chop(1);
    }
    return s;
}

static const QString gtk_table = QStringLiteral("gtk");
static const QString qt_table = QStringLiteral("qt");
static const QString icons_table = QStringLiteral("icons");
// [icons]: the icon theme for programs, and the one for the Dock, the menu
// bar and the rest of the shell. Either left out: the theme's own.
static const QStringList icon_theme_keys = {QStringLiteral("programs"), QStringLiteral("dock_and_menu_bar")};

// Switching to the running desktop rewrites the icon themes for GTK, Qt and
// KDE programs, tells services about them and restarts the Dock and menu bar
// (src/session/bin/mavernix-switch).
static const QString switch_command = QStringLiteral("mavernix-switch");

// How long an icon theme box must rest before its choice is applied.
static const int icon_theme_rest_ms = 700;

bool apply_icon_theme(const Choices& choices)
{
    return QProcess::startDetached(switch_command, {choices.runningDesktop()});
}

QStringList icon_theme_choices(const Choices& choices)
{
    QStringList picked;
    for (const QString& key : icon_theme_keys)
    {
        picked.append(choices.current(icons_table, key).toString());
    }
    return picked;
}

// What the icon theme boxes say, from the config's words.
struct IconThemeWords
{
    QString own;
    QString used_by_plasma;
    QString used_by_gnome;
};

// One entry of an icon theme box: what it says, and the folder name saved
// (empty for the theme's own).
struct IconThemeItem
{
    QString text;
    QString folder;
};

// The theme's own first, then every installed icon theme. Those that Plasma
// or GNOME use say so, for people coming from there who know their theme by
// its look, not its name.
static QList<IconThemeItem> icon_theme_items(const Choices& choices, const IconThemeWords& words)
{
    const QString own = choices.themeIconTheme();
    QList<IconThemeItem> items = {{own.isEmpty() ? words.own : QStringLiteral("%1 (%2)").arg(words.own, own), {}}};
    const QString plasma = plasma_icon_theme();
    const QString gnome = gnome_icon_theme();
    for (const InstalledIconTheme& theme : installed_icon_themes())
    {
        // Plasma copies its icon theme into GNOME's settings for GTK
        // programs, so the same name in both is Plasma's.
        const QString mark = theme.folder == plasma  ? words.used_by_plasma
                             : theme.folder == gnome ? words.used_by_gnome
                                                     : QString();
        items.append({mark.isEmpty() ? theme.name : QStringLiteral("%1 — %2").arg(theme.name, mark), theme.folder});
    }
    return items;
}

// A box for one of the [icons] keys.
static QComboBox* icon_theme_box(Choices& choices, const QList<IconThemeItem>& items, const QString& key)
{
    auto* box = new QComboBox;
    for (const IconThemeItem& item : items)
    {
        box->addItem(item.text, item.folder);
    }
    // The line between the theme's own and the installed ones.
    box->insertSeparator(1);

    // A picked theme that is gone since is still shown, so the box does not
    // claim the theme's own; the session uses a stand-in for it.
    const QString picked = choices.current(icons_table, key).toString();
    if (!picked.isEmpty() && box->findData(picked) < 0)
    {
        box->addItem(picked, picked);
    }
    box->setCurrentIndex(std::max(0, box->findData(picked)));

    // Arrow keys and the mouse wheel step through a closed box, each step a
    // pick: the choice is written at once, but applied, which restarts the
    // Dock and menu bar, only once the box rests. One still waiting when the
    // window closes is applied then.
    auto* rest = new QTimer(box);
    rest->setSingleShot(true);
    rest->setInterval(icon_theme_rest_ms);
    QObject::connect(rest, &QTimer::timeout, box, [&choices]() { apply_icon_theme(choices); });
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, rest, [&choices, rest]() {
        if (rest->isActive())
        {
            rest->stop();
            apply_icon_theme(choices);
        }
    });

    QObject::connect(box, &QComboBox::activated, box, [&choices, box, key, rest](int index) {
        const QString folder = box->itemData(index).toString();
        if (folder == choices.current(icons_table, key).toString())
        {
            return;
        }
        if (folder.isEmpty())
        {
            choices.remove({{icons_table, key}});
        }
        else
        {
            choices.set(icons_table, key, folder);
        }
        rest->start();
    });
    return box;
}

ToolkitsPane::ToolkitsPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    const QList<IconThemeItem> icon_themes = icon_theme_items(
        choices, {word("toolkits_icons_own", "The theme's own"), word("toolkits_icons_plasma", "used by Plasma"),
                     word("toolkits_icons_gnome", "used by GNOME")});
    auto* program_icons = icon_theme_box(choices, icon_themes, icon_theme_keys[0]);
    program_icons->setMinimumWidth(220);
    auto* desktop_icons = icon_theme_box(choices, icon_themes, icon_theme_keys[1]);
    desktop_icons->setMinimumWidth(220);
    setFixedWidth(intro_width_px);

    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(14);

    rows->addWidget(SettingsUI::makeHeroBanner(QColor(0xaf, 0x52, 0xde), QStringLiteral("preferences-system"),
        word("toolkits_title", "App Style"),
        word("toolkits_intro", "Choose icon themes and native styling for GTK, Qt, and KDE applications.")));

    rows->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Icon Themes")));
    auto* icons_card = new SettingsUI::SettingsCard;
    icons_card->addRow(strip_colon(word("toolkits_icons", "Icons in programs:")), program_icons,
        word("toolkits_icons_note",
            "GTK, Qt and KDE programs. Programs that are open keep theirs until they start again."));
    const QString desktop_label =
        strip_colon(word("toolkits_icons_desktop", "Icons in the Dock\nand menu bar:"))
            .replace(QLatin1Char('\n'), QLatin1Char(' '));
    icons_card->addRow(desktop_label, desktop_icons,
        word("toolkits_icons_desktop_note", "Also the app grid, the program switcher and the search."));
    rows->addWidget(icons_card);

    const auto make_subtitle = [](const QString& primary, const QString& extra) {
        if (extra.isEmpty())
        {
            return primary;
        }
        return QStringLiteral("%1 — %2").arg(primary, extra);
    };

    rows->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Application Toolkits")));
    auto* toolkits_card = new SettingsUI::SettingsCard;

    auto* gtk_toggle = toolkits_card->addToggleRow(strip_colon(word("toolkits_gtk", "GTK programs:")),
        choices.value(gtk_table, QStringLiteral("use_theme")).toBool(),
        make_subtitle(word("toolkits_gtk_theme", "Drawn in the desktop's look"), word("toolkits_gtk_theme_note", "")));
    connect(gtk_toggle, &SettingsUI::ToggleSwitch::toggled, this,
        [this](bool on) { this->choices.set(gtk_table, QStringLiteral("use_theme"), on); });

    auto* qt_toggle = toolkits_card->addToggleRow(strip_colon(word("toolkits_qt", "Qt programs:")),
        choices.value(qt_table, QStringLiteral("use_theme")).toBool(),
        make_subtitle(word("toolkits_qt_theme", "Drawn in the desktop's look"), word("toolkits_qt_theme_note", "")));
    connect(qt_toggle, &SettingsUI::ToggleSwitch::toggled, this,
        [this](bool on) { this->choices.set(qt_table, QStringLiteral("use_theme"), on); });

    rows->addWidget(toolkits_card);
    rows->addStretch(1);
}
