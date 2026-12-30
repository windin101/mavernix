#include "icons-pane.hpp"

#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#include "choices.hpp"
#include "icon-chooser.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"
#include "source-list-delegate.hpp"

// The list's rows are drawn at 32 (source-list-delegate.cpp).
static const int detail_icon_size_px = 84;
static const int list_icon_size_px = 32;

// Anything not beginning with "/" is a theme icon name, as the shell reads
// it (src/shell/IconSource.qml).
static bool is_file_choice(const QString& choice)
{
    return choice.startsWith(QLatin1Char('/'));
}

static QString label_of_choice(const QString& choice)
{
    return is_file_choice(choice) ? QFileInfo(choice).fileName() : choice;
}

static QIcon icon_of_choice(const QString& choice)
{
    return is_file_choice(choice) ? QIcon(choice) : QIcon::fromTheme(choice);
}

IconsPane::IconsPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    applications = installed_applications();
    setFixedWidth(intro_width_px);

    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(14);

    rows->addWidget(SettingsUI::makeHeroBanner(QColor(0xff, 0x95, 0x00), QStringLiteral("applications-other"),
        word("icons_title", "App Icons & Names"),
        word("icons_intro",
            "Give an application another icon or name across the dock, menu bar, app grid, switcher, and search.")));

    if (applications.isEmpty())
    {
        auto* empty_card = new SettingsUI::SettingsCard;
        auto* none = new QLabel(word("icons_none", "No applications are installed."));
        none->setStyleSheet(
            QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
        none->setAlignment(Qt::AlignCenter);
        none->setMinimumHeight(180);
        empty_card->addCustomWidget(none, 16, 16);
        rows->addWidget(empty_card);
        rows->addStretch(1);
        return;
    }

    auto* split_card = new SettingsUI::SettingsCard;
    auto* split = new QWidget;
    auto* side_by_side = new QHBoxLayout(split);
    side_by_side->setContentsMargins(0, 0, 0, 0);
    side_by_side->setSpacing(0);
    side_by_side->addWidget(buildList());
    auto* vline = new QFrame;
    vline->setFixedWidth(1);
    vline->setStyleSheet(
        QStringLiteral("background: %1;").arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
    side_by_side->addWidget(vline);
    side_by_side->addWidget(buildDetail(), 1);
    split_card->addCustomWidget(split, 0, 0);
    rows->addWidget(split_card);
    rows->addStretch(1);
    fillList(QString());
}

QString IconsPane::word(const char* key, const char* fallback) const
{
    return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
}

QWidget* IconsPane::buildList()
{
    auto* column = new QWidget;
    column->setFixedWidth(228);
    auto* rows = new QVBoxLayout(column);
    rows->setContentsMargins(10, 10, 10, 10);
    rows->setSpacing(8);

    search = new QLineEdit;
    search->setPlaceholderText(word("icons_search", "Search"));
    search->setClearButtonEnabled(true);
    rows->addWidget(search);

    list = new QListWidget;
    list->setMinimumHeight(340);
    list->setFrameShape(QFrame::NoFrame);
    list->setStyleSheet(QStringLiteral("QListWidget { background: transparent; border: none; outline: none; }"));
    list->setItemDelegate(new SourceListDelegate(list));
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setIconSize(QSize(list_icon_size_px, list_icon_size_px));
    rows->addWidget(list, 1);

    connect(list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        // A heading cannot be chosen; the arrow keys step over it.
        if (item && item->data(SourceListDelegate::kind_role).toInt() == SourceListDelegate::ItemRow)
        {
            showApplication(item->data(Qt::UserRole).toString());
        }
    });
    connect(search, &QLineEdit::textChanged, this, [this]() { fillList(shown_id); });
    return column;
}

QWidget* IconsPane::buildDetail()
{
    auto* box = new QWidget;
    detail = box;
    auto* rows = new QVBoxLayout(box);
    rows->setContentsMargins(18, 18, 18, 18);
    rows->setSpacing(12);

    detail_icon = new QLabel;
    detail_icon->setFixedSize(detail_icon_size_px, detail_icon_size_px);
    rows->addWidget(detail_icon, 0, Qt::AlignHCenter);

    detail_name = new QLabel;
    QFont name_font = SettingsUI::adjustedFont(detail_name->font(), 2);
    name_font.setBold(true);
    detail_name->setFont(name_font);
    detail_name->setAlignment(Qt::AlignHCenter);
    rows->addWidget(detail_name);

    // The ID names the application in the user's file.
    detail_id = new QLabel;
    detail_id->setFont(SettingsUI::adjustedFont(detail_id->font(), -1));
    detail_id->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    detail_id->setAlignment(Qt::AlignHCenter);
    rows->addWidget(detail_id);

    auto make_divider = [this]() {
        auto* div = new QFrame;
        div->setFixedHeight(1);
        div->setStyleSheet(
            QStringLiteral("background: %1;").arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
        return div;
    };

    rows->addWidget(make_divider());

    detail_state = new QLabel;
    detail_state->setWordWrap(true);
    detail_state->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    detail_state->setAlignment(Qt::AlignHCenter);
    rows->addWidget(detail_state);

    choose_button = new QPushButton(word("icons_choose", "Choose Icon…"));
    connect(choose_button, &QPushButton::clicked, this, [this]() { askForIcon(); });
    // Short, so the theme's button pictures fit beside Choose Icon… in the box.
    default_button = new QPushButton(word("icons_use_default", "Use Original"));
    connect(default_button, &QPushButton::clicked, this, [this]() { changeIcon(shown_id, QString()); });
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch();
    buttons->addWidget(choose_button);
    buttons->addWidget(default_button);
    buttons->addStretch();
    rows->addLayout(buttons);

    rows->addWidget(make_divider());

    // An empty field, showing the application's own name, keeps that name.
    name_field = new QLineEdit;
    connect(name_field, &QLineEdit::editingFinished, this, [this]() { changeName(name_field->text()); });
    original_name_button = new QPushButton(word("icons_name_use_original", "Use Original"));
    connect(original_name_button, &QPushButton::clicked, this, [this]() { changeName(QString()); });
    auto* name_row = new QHBoxLayout;
    name_row->setSpacing(8);
    QString name_label = word("icons_name_label", "Name:");
    if (name_label.endsWith(QLatin1Char(':')))
    {
        name_label.chop(1);
    }
    name_row->addWidget(new QLabel(name_label));
    name_row->addWidget(name_field, 1);
    name_row->addWidget(original_name_button);
    rows->addLayout(name_row);

    rows->addWidget(make_divider());

    auto* grid_row = new QHBoxLayout;
    grid_row->setSpacing(12);
    grid_row->addWidget(new QLabel(word("icons_in_app_grid", "Show in the app grid")), 1);
    in_grid = new SettingsUI::ToggleSwitch;
    connect(in_grid, &SettingsUI::ToggleSwitch::toggled, this, [this](bool on) { showInGrid(shown_id, on); });
    grid_row->addWidget(in_grid, 0, Qt::AlignVCenter);
    rows->addLayout(grid_row);

    rows->addStretch(1);
    return box;
}

const InstalledApplication* IconsPane::applicationWithId(const QString& id) const
{
    for (const InstalledApplication& application : applications)
    {
        if (application.id == id)
        {
            return &application;
        }
    }
    return nullptr;
}

QString IconsPane::ownChoiceOf(const QString& id) const
{
    const QString choice = choices.value(QStringLiteral("app_icons"), id).toString();
    if (choice.isEmpty())
    {
        return QString();
    }
    const bool exists = is_file_choice(choice) ? QFileInfo::exists(choice) : QIcon::hasThemeIcon(choice);
    return exists ? choice : QString();
}

QIcon IconsPane::ownIconOf(const InstalledApplication& application) const
{
    // An icon theme without the application's icon gives the plain program
    // icon, as the shell does.
    const QIcon plain_program = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    if (application.icon.startsWith(QLatin1Char('/')))
    {
        return QIcon(application.icon);
    }
    return QIcon::fromTheme(application.icon, plain_program);
}

QString IconsPane::chosenNameOf(const QString& id) const
{
    return choices.value(QStringLiteral("app_names"), id).toString().trimmed();
}

QString IconsPane::shownNameOf(const InstalledApplication& application) const
{
    const QString chosen = chosenNameOf(application.id);
    return chosen.isEmpty() ? application.name : chosen;
}

bool IconsPane::hiddenInGrid(const QString& id) const
{
    return choices.value(QStringLiteral("app_grid"), QStringLiteral("hidden")).toStringList().contains(id);
}

void IconsPane::showInGrid(const QString& id, bool shown)
{
    QStringList hidden = choices.value(QStringLiteral("app_grid"), QStringLiteral("hidden")).toStringList();
    hidden.removeAll(id);
    if (!shown)
    {
        hidden.append(id);
    }
    choices.set(QStringLiteral("app_grid"), QStringLiteral("hidden"), hidden);
    fillList(id);
}

QIcon IconsPane::iconOf(const InstalledApplication& application) const
{
    const QString choice = ownChoiceOf(application.id);
    return choice.isEmpty() ? ownIconOf(application) : icon_of_choice(choice);
}

void IconsPane::fillList(const QString& chosen_id)
{
    const QString wanted = search->text().trimmed();
    QList<const InstalledApplication*> changed;
    QList<const InstalledApplication*> others;
    for (const InstalledApplication& application : applications)
    {
        if (!wanted.isEmpty() && !application.name.contains(wanted, Qt::CaseInsensitive) &&
            !chosenNameOf(application.id).contains(wanted, Qt::CaseInsensitive) &&
            !application.id.contains(wanted, Qt::CaseInsensitive))
        {
            continue;
        }
        const bool own = !ownChoiceOf(application.id).isEmpty() || !chosenNameOf(application.id).isEmpty() ||
                         hiddenInGrid(application.id);
        (own ? changed : others).append(&application);
    }

    // No current-row signals while refilling.
    const QSignalBlocker quiet(list);
    list->clear();
    QListWidgetItem* to_choose = nullptr;
    auto add_group = [&](const QString& heading, const QList<const InstalledApplication*>& group) {
        if (group.isEmpty())
        {
            return;
        }
        auto* heading_item = new QListWidgetItem(heading, list);
        heading_item->setFlags(Qt::NoItemFlags);
        heading_item->setData(SourceListDelegate::kind_role, SourceListDelegate::GroupHeadingRow);
        for (const InstalledApplication* application : group)
        {
            auto* item = new QListWidgetItem(iconOf(*application), shownNameOf(*application), list);
            item->setData(Qt::UserRole, application->id);
            item->setData(SourceListDelegate::kind_role, SourceListDelegate::ItemRow);
            // Under a given name, the application's own; then the icon's file or name.
            QStringList details;
            if (!chosenNameOf(application->id).isEmpty())
            {
                details << application->name;
            }
            if (!ownChoiceOf(application->id).isEmpty())
            {
                details << label_of_choice(ownChoiceOf(application->id));
            }
            if (hiddenInGrid(application->id))
            {
                details << word("icons_hidden_in_app_grid", "Not in the app grid");
            }
            item->setData(SourceListDelegate::detail_role, details.join(QStringLiteral(" · ")));
            if (!to_choose || application->id == chosen_id)
            {
                to_choose = item;
            }
        }
    };
    add_group(word("icons_group_own", "Changed by You"), changed);
    add_group(word("icons_group_all", "Applications"), others);

    if (to_choose == nullptr)
    {
        showApplication(QString());
        return;
    }
    list->setCurrentItem(to_choose);
    list->scrollToItem(to_choose);
    showApplication(to_choose->data(Qt::UserRole).toString());
}

void IconsPane::showApplication(const QString& id)
{
    shown_id = id;
    const InstalledApplication* application = applicationWithId(id);
    detail->setEnabled(application != nullptr);
    if (application == nullptr)
    {
        detail_icon->clear();
        detail_name->clear();
        detail_id->clear();
        detail_state->clear();
        name_field->clear();
        name_field->setPlaceholderText(QString());
        return;
    }

    detail_icon->setPixmap(
        iconOf(*application).pixmap(QSize(detail_icon_size_px, detail_icon_size_px), devicePixelRatioF()));
    detail_name->setText(shownNameOf(*application));
    detail_id->setText(application->id);
    const QSignalBlocker quiet(in_grid);
    in_grid->setChecked(!hiddenInGrid(id));

    const QString choice = ownChoiceOf(id);
    QString state;
    if (choice.isEmpty())
    {
        state = word("icons_state_default", "The icon is the application's own.");
    }
    else if (is_file_choice(choice))
    {
        state = word("icons_state_own", "The icon is the picture %1.").arg(label_of_choice(choice));
    }
    else
    {
        state = word("icons_state_theme", "The icon is %1 from the icon theme.").arg(choice);
    }
    detail_state->setText(state);
    default_button->setEnabled(!choice.isEmpty());

    const QString chosen_name = chosenNameOf(id);
    name_field->setPlaceholderText(application->name);
    name_field->setText(chosen_name);
    original_name_button->setEnabled(!chosen_name.isEmpty());
}

void IconsPane::askForIcon()
{
    const InstalledApplication* application = applicationWithId(shown_id);
    if (application == nullptr)
    {
        return;
    }

    // Preselect the icon shown now: the chosen one, else the entry's.
    const QString earlier = ownChoiceOf(shown_id);
    QString current_name = earlier.isEmpty() ? application->icon : earlier;
    if (is_file_choice(current_name))
    {
        current_name.clear();
    }
    const QString heading = word("icons_choose_heading", "Choose an icon for %1").arg(shownNameOf(*application));
    QString chosen_name;
    switch (IconChooser::ask(this, words, heading, current_name, chosen_name))
    {
    case IconChooser::IconChosen:
        changeIcon(shown_id, chosen_name);
        break;
    case IconChooser::FileWanted:
        askForFile();
        break;
    case IconChooser::Cancelled:
        break;
    }
}

void IconsPane::askForFile()
{
    const InstalledApplication* application = applicationWithId(shown_id);
    if (application == nullptr)
    {
        return;
    }

    QStringList patterns;
    for (const QByteArray& format : QImageReader::supportedImageFormats())
    {
        patterns << QStringLiteral("*.") + QString::fromLatin1(format);
    }
    const QString heading = word("icons_choose_heading", "Choose an icon for %1").arg(shownNameOf(*application));

    // Start where the last picture was, else in the user's pictures.
    const QString earlier = ownChoiceOf(shown_id);
    const QString start_folder = !is_file_choice(earlier)
                                     ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
                                     : QFileInfo(earlier).absolutePath();
    const QString file = QFileDialog::getOpenFileName(this, heading, start_folder,
        word("icons_file_kind", "Pictures") + QStringLiteral(" (") + patterns.join(QLatin1Char(' ')) +
            QLatin1Char(')'));
    if (file.isEmpty())
    {
        return;
    }

    // A file the shell cannot show would silently leave the application's
    // own icon, and the user would not know why.
    if (!QImageReader(file).canRead())
    {
        QMessageBox::warning(
            this, heading, word("icons_unreadable", "This file is not a picture that can be shown as an icon."));
        return;
    }
    changeIcon(shown_id, file);
}

void IconsPane::changeIcon(const QString& id, const QString& choice)
{
    // An empty value stays in the user's file; the shell treats it as absent.
    const QString failure = choices.set(QStringLiteral("app_icons"), id, choice);
    if (!failure.isEmpty())
    {
        QMessageBox::warning(this, word("icons_title", "App Icons & Names"), failure);
        return;
    }
    fillList(id);
}

void IconsPane::changeName(const QString& name)
{
    const InstalledApplication* application = applicationWithId(shown_id);
    if (application == nullptr)
    {
        return;
    }
    // Its own name is not one of its own: the application's, if it changes,
    // is followed.
    QString chosen = name.trimmed();
    if (chosen == application->name)
    {
        chosen.clear();
    }
    if (chosen == chosenNameOf(shown_id))
    {
        return;
    }
    // An empty value stays in the user's file; the shell treats it as absent.
    const QString failure = choices.set(QStringLiteral("app_names"), shown_id, chosen);
    if (!failure.isEmpty())
    {
        QMessageBox::warning(this, word("icons_title", "App Icons & Names"), failure);
        return;
    }
    // Leaving the field by pressing another application in the list ends the
    // editing before the press reaches the list; refilled after it, the
    // list moves to that application, not to whichever row the refill would
    // put under the pointer.
    QTimer::singleShot(0, this, [this]() { fillList(shown_id); });
}
