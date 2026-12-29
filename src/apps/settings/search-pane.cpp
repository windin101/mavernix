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
#include <QTabWidget>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"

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

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* tabs = new QTabWidget;
    outer->addWidget(tabs);

    // --- Tab 1: Search Results ----------------------------------------------
    auto* results_tab = new QWidget;
    auto* form = new QFormLayout(results_tab);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    form->setVerticalSpacing(12);
    form->setContentsMargins(20, 20, 20, 20);

    const auto addCategory = [&](const char* key, const char* labelKey, const char* fallback) {
        auto* box = new QCheckBox(word(labelKey, fallback));
        box->setChecked(boolDefaultTrue(choices, table, QLatin1String(key)));
        connect(box, &QCheckBox::toggled, this,
            [this, table, k = QLatin1String(key)](bool on) { this->choices.set(table, k, on); });
        return box;
    };

    auto* categories = new QWidget;
    auto* cat_rows = new QVBoxLayout(categories);
    cat_rows->setContentsMargins(0, 0, 0, 0);
    cat_rows->setSpacing(4);
    cat_rows->addWidget(addCategory("show_calculator", "search_cat_calc", "Calculator"));
    cat_rows->addWidget(addCategory("show_applications", "search_cat_apps", "Applications"));
    cat_rows->addWidget(addCategory("show_settings", "search_cat_settings", "System Preferences"));
    cat_rows->addWidget(addCategory("show_files", "search_cat_files", "Files"));
    cat_rows->addWidget(addCategory("show_folders", "search_cat_folders", "Folders"));
    cat_rows->addWidget(addCategory("show_web", "search_cat_web", "Web Searches"));
    form->addRow(word("search_categories", "Show results for:"), categories);

    auto* limit_spin = new QSpinBox;
    limit_spin->setRange(1, 20);
    const QVariant limit_val = choices.value(table, QStringLiteral("most_of_a_kind"));
    limit_spin->setValue(limit_val.isValid() ? limit_val.toInt() : 5);
    connect(limit_spin, &QSpinBox::valueChanged, this,
        [this, table](int value) { this->choices.set(table, QStringLiteral("most_of_a_kind"), value); });
    form->addRow(word("search_limit", "Results per category:"), limit_spin);

    auto* depth_spin = new QSpinBox;
    depth_spin->setRange(1, 8);
    const QVariant depth_val = choices.value(table, QStringLiteral("depth"));
    depth_spin->setValue(depth_val.isValid() ? depth_val.toInt() : 4);
    connect(depth_spin, &QSpinBox::valueChanged, this,
        [this, table](int value) { this->choices.set(table, QStringLiteral("depth"), value); });
    form->addRow(word("search_depth", "Folder search depth:"), depth_spin);

    auto* folders_list = new QListWidget;
    folders_list->setFixedSize(300, 100);
    const QVariant folders_val = choices.value(table, QStringLiteral("folders"));
    QStringList folders = folders_val.isValid() ? folders_val.toStringList() : QStringList{QStringLiteral("~")};
    if (folders.isEmpty())
    {
        folders.append(QStringLiteral("~"));
    }
    folders_list->addItems(folders);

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
    folder_buttons->addWidget(add_folder);
    folder_buttons->addWidget(remove_folder);
    folder_buttons->addStretch();

    auto* folder_box = new QWidget;
    auto* folder_col = new QVBoxLayout(folder_box);
    folder_col->setContentsMargins(0, 0, 0, 0);
    folder_col->setSpacing(6);
    folder_col->addWidget(folders_list);
    folder_col->addLayout(folder_buttons);
    form->addRow(word("search_folders", "Search folders:"), folder_box);

    tabs->addTab(results_tab, word("search_tab_results", "Search Results"));

    // --- Tab 2: Privacy -----------------------------------------------------
    auto* privacy_tab = new QWidget;
    auto* privacy_col = new QVBoxLayout(privacy_tab);
    privacy_col->setContentsMargins(20, 20, 20, 20);
    privacy_col->setSpacing(10);

    auto* privacy_note = new QLabel;
    privacy_note->setText(in_lines_of(
        word("search_privacy_note", "Prevent Search from looking inside these folders:"),
        privacy_note->fontMetrics(), 420));
    privacy_col->addWidget(privacy_note);

    auto* excluded_list = new QListWidget;
    excluded_list->setFixedHeight(180);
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
    excluded_buttons->addWidget(add_excluded);
    excluded_buttons->addWidget(remove_excluded);
    excluded_buttons->addStretch();
    privacy_col->addLayout(excluded_buttons);

    tabs->addTab(privacy_tab, word("search_tab_privacy", "Privacy"));
}
