#include "search-pane.hpp"

#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

static QString toTildePath(const QString& path)
{
    const QString home = QDir::homePath();
    if (path == home)
    {
        return QStringLiteral("~");
    }
    if (path.startsWith(home + QLatin1Char('/')))
    {
        return QStringLiteral("~") + path.mid(home.size());
    }
    return path;
}

static bool boolDefaultTrue(const Choices& choices, const QString& table, const QString& key)
{
    const QVariant v = choices.value(table, key);
    return v.isValid() ? v.toBool() : true;
}

static QStringList itemsOf(const QListWidget* list)
{
    QStringList result;
    for (int i = 0; i < list->count(); i++)
    {
        result.append(list->item(i)->text());
    }
    return result;
}

SearchPane::SearchPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    const QString table = QStringLiteral("search");

    setFixedWidth(intro_width_px);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(12);

    outer->addWidget(SettingsUI::makeHeroBanner(QColor(0x8e, 0x8e, 0x93), QStringLiteral("system-search"),
        word("search_title", "Spotlight"),
        word("search_intro", "Quickly find applications, settings, files, folders, and perform calculations."), nullptr,
        this));

    auto* seg = new SettingsUI::SegmentedControl(this);
    seg->addSegment(word("search_tab_results", "Search Results"));
    seg->addSegment(word("search_tab_privacy", "Privacy"));
    outer->addWidget(seg);

    auto* stack = new QStackedWidget(this);
    outer->addWidget(stack);

    // --- Page 0: Search Results ---------------------------------------------
    auto* results_page = new QWidget;
    auto* results_layout = new QVBoxLayout(results_page);
    results_layout->setContentsMargins(0, 0, 0, 0);
    results_layout->setSpacing(12);

    results_layout->addWidget(SettingsUI::makeSectionHeading(word("search_categories_heading", "Categories")));
    auto* cat_card = new SettingsUI::SettingsCard(results_page);
    const auto addCategory = [&](const char* key, const char* labelKey, const char* fallback) {
        auto* sw = cat_card->addToggleRow(word(labelKey, fallback), boolDefaultTrue(choices, table, QLatin1String(key)));
        connect(sw, &QAbstractButton::toggled, this,
            [this, table, k = QLatin1String(key)](bool on) { this->choices.set(table, k, on); });
    };
    addCategory("show_calculator", "search_cat_calc", "Calculator");
    addCategory("show_applications", "search_cat_apps", "Applications");
    addCategory("show_settings", "search_cat_settings", "System Settings");
    addCategory("show_files", "search_cat_files", "Files");
    addCategory("show_folders", "search_cat_folders", "Folders");
    addCategory("show_actions", "search_cat_actions", "Quick Actions");
    addCategory("show_clipboard", "search_cat_clipboard", "Clipboard History");
    addCategory("show_preview", "search_cat_preview", "Preview Pane");
    addCategory("show_web", "search_cat_web", "Web Searches");
    results_layout->addWidget(cat_card);

    results_layout->addWidget(SettingsUI::makeSectionHeading(word("search_limits_heading", "Limits & Folders")));
    auto* limits_card = new SettingsUI::SettingsCard(results_page);

    auto* limit_spin = new QSpinBox;
    limit_spin->setRange(1, 20);
    const QVariant limit_val = choices.value(table, QStringLiteral("most_of_a_kind"));
    limit_spin->setValue(limit_val.isValid() ? limit_val.toInt() : 5);
    connect(limit_spin, &QSpinBox::valueChanged, this,
        [this, table](int value) { this->choices.set(table, QStringLiteral("most_of_a_kind"), value); });
    limits_card->addRow(word("search_limit", "Results per category"), limit_spin);

    auto* depth_spin = new QSpinBox;
    depth_spin->setRange(1, 8);
    const QVariant depth_val = choices.value(table, QStringLiteral("depth"));
    depth_spin->setValue(depth_val.isValid() ? depth_val.toInt() : 4);
    connect(depth_spin, &QSpinBox::valueChanged, this,
        [this, table](int value) { this->choices.set(table, QStringLiteral("depth"), value); });
    limits_card->addRow(word("search_depth", "Folder search depth"), depth_spin);

    auto* folder_host = new QWidget;
    auto* folder_col = new QVBoxLayout(folder_host);
    folder_col->setContentsMargins(0, 0, 0, 0);
    folder_col->setSpacing(8);

    auto* folders_lbl = new QLabel(word("search_folders", "Search folders"));
    QFont flf = folders_lbl->font();
    flf.setBold(true);
    folders_lbl->setFont(flf);
    folder_col->addWidget(folders_lbl);

    auto* folders_list = new QListWidget;
    folders_list->setFixedHeight(120);
    const QVariant folders_val = choices.value(table, QStringLiteral("folders"));
    QStringList folders = folders_val.isValid() ? folders_val.toStringList() : QStringList{QStringLiteral("~")};
    if (folders.isEmpty())
    {
        folders.append(QStringLiteral("~"));
    }
    folders_list->addItems(folders);
    folder_col->addWidget(folders_list);

    auto* add_folder = new QPushButton(word("search_add_folder", "Add Folder…"));
    auto* remove_folder = new QPushButton(word("search_remove", "Remove"));
    const auto update_remove_folder = [folders_list, remove_folder]() {
        remove_folder->setEnabled(folders_list->count() > 1 && folders_list->currentItem() != nullptr);
    };
    update_remove_folder();
    connect(folders_list, &QListWidget::currentRowChanged, this, update_remove_folder);

    connect(add_folder, &QPushButton::clicked, this, [this, table, folders_list, update_remove_folder]() {
        const QString picked =
            QFileDialog::getExistingDirectory(this, QStringLiteral("Add Search Folder"), QDir::homePath());
        if (picked.isEmpty())
        {
            return;
        }
        const QString entry = toTildePath(picked);
        if (folders_list->findItems(entry, Qt::MatchExactly).isEmpty())
        {
            folders_list->addItem(entry);
            this->choices.set(table, QStringLiteral("folders"), itemsOf(folders_list));
            update_remove_folder();
        }
    });
    connect(remove_folder, &QPushButton::clicked, this, [this, table, folders_list, update_remove_folder]() {
        if (folders_list->count() <= 1 || folders_list->currentRow() < 0)
        {
            return;
        }
        delete folders_list->takeItem(folders_list->currentRow());
        this->choices.set(table, QStringLiteral("folders"), itemsOf(folders_list));
        update_remove_folder();
    });

    auto* folder_buttons = new QHBoxLayout;
    folder_buttons->setSpacing(8);
    folder_buttons->addStretch();
    folder_buttons->addWidget(remove_folder);
    folder_buttons->addWidget(add_folder);
    folder_col->addLayout(folder_buttons);

    limits_card->addCustomWidget(folder_host, 16, 12);
    results_layout->addWidget(limits_card);
    stack->addWidget(results_page);

    // --- Page 1: Privacy ----------------------------------------------------
    auto* privacy_page = new QWidget;
    auto* privacy_layout = new QVBoxLayout(privacy_page);
    privacy_layout->setContentsMargins(0, 0, 0, 0);
    privacy_layout->setSpacing(12);

    auto* privacy_card = new SettingsUI::SettingsCard(privacy_page);
    auto* privacy_host = new QWidget;
    auto* privacy_col = new QVBoxLayout(privacy_host);
    privacy_col->setContentsMargins(0, 0, 0, 0);
    privacy_col->setSpacing(10);

    auto* privacy_note = new QLabel(word("search_privacy_note", "Prevent Search from looking inside these folders:"));
    privacy_note->setWordWrap(true);
    privacy_note->setFont(scaled_font(privacy_note->font(), small_words_scale));
    privacy_note->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    privacy_col->addWidget(privacy_note);

    auto* excluded_list = new QListWidget;
    excluded_list->setFixedHeight(190);
    const QVariant excluded_val = choices.value(table, QStringLiteral("excluded_folders"));
    if (excluded_val.isValid())
    {
        excluded_list->addItems(excluded_val.toStringList());
    }
    privacy_col->addWidget(excluded_list);

    auto* add_excluded = new QPushButton(word("search_privacy_add", "Add…"));
    auto* remove_excluded = new QPushButton(word("search_remove", "Remove"));
    const auto update_remove_excluded = [excluded_list, remove_excluded]() {
        remove_excluded->setEnabled(excluded_list->currentItem() != nullptr);
    };
    update_remove_excluded();
    connect(excluded_list, &QListWidget::currentRowChanged, this, update_remove_excluded);

    connect(add_excluded, &QPushButton::clicked, this, [this, table, excluded_list, update_remove_excluded]() {
        const QString picked =
            QFileDialog::getExistingDirectory(this, QStringLiteral("Exclude Folder from Search"), QDir::homePath());
        if (picked.isEmpty())
        {
            return;
        }
        const QString entry = toTildePath(picked);
        if (excluded_list->findItems(entry, Qt::MatchExactly).isEmpty())
        {
            excluded_list->addItem(entry);
            this->choices.set(table, QStringLiteral("excluded_folders"), itemsOf(excluded_list));
            update_remove_excluded();
        }
    });
    connect(remove_excluded, &QPushButton::clicked, this, [this, table, excluded_list, update_remove_excluded]() {
        if (excluded_list->currentRow() < 0)
        {
            return;
        }
        delete excluded_list->takeItem(excluded_list->currentRow());
        this->choices.set(table, QStringLiteral("excluded_folders"), itemsOf(excluded_list));
        update_remove_excluded();
    });

    auto* excluded_buttons = new QHBoxLayout;
    excluded_buttons->setSpacing(8);
    excluded_buttons->addStretch();
    excluded_buttons->addWidget(remove_excluded);
    excluded_buttons->addWidget(add_excluded);
    privacy_col->addLayout(excluded_buttons);

    privacy_card->addCustomWidget(privacy_host, 16, 12);
    privacy_layout->addWidget(privacy_card);
    stack->addWidget(privacy_page);

    const auto syncStackPolicy = [stack](int index) {
        stack->setCurrentIndex(index);
        for (int i = 0; i < stack->count(); ++i)
        {
            stack->widget(i)->setSizePolicy(
                QSizePolicy::Preferred, i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        }
        stack->updateGeometry();
    };
    connect(seg, &SettingsUI::SegmentedControl::currentChanged, this, syncStackPolicy);
    syncStackPolicy(0);
}
