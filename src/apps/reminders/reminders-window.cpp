#include "reminders-window.hpp"
#include "google-token.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

namespace
{

QString formatSmartButtonStyle(const QString& accentHex, bool active)
{
    if (active)
    {
        return QStringLiteral(
                   "QPushButton { background-color: %1; color: white; border: none; border-radius: 10px; "
                   "padding: 8px 10px; text-align: left; font-weight: 600; }"
                   "QPushButton:hover { opacity: 0.92; }")
            .arg(accentHex);
    }
    return QStringLiteral(
               "QPushButton { background-color: palette(base); border: 1px solid palette(midlight); "
               "border-radius: 10px; padding: 8px 10px; text-align: left; font-weight: 600; }"
               "QPushButton:hover { border-color: %1; }")
        .arg(accentHex);
}

QString softTintRgba(const QString& colorHex, double alpha)
{
    const QColor c(colorHex);
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(alpha, 0, 'f', 2);
}

QString dueBadgeStyle(const RemindersApiUtil::Task& task, const QString& accentHex)
{
    if (task.completed)
    {
        return QStringLiteral(
            "color: palette(mid); background-color: transparent; font-size: 11px; padding: 1px 6px;");
    }
    if (task.overdue)
    {
        return QStringLiteral(
            "color: #ff3b30; background-color: rgba(255, 59, 48, 0.14); border-radius: 6px; "
            "font-size: 11px; font-weight: 600; padding: 1px 6px;");
    }
    if (task.dueLabel == QLatin1String("Today"))
    {
        return QStringLiteral(
                   "color: %1; background-color: %2; border-radius: 6px; "
                   "font-size: 11px; font-weight: 600; padding: 1px 6px;")
            .arg(accentHex, softTintRgba(accentHex, 0.14));
    }
    return QStringLiteral(
        "color: palette(text); background-color: rgba(128, 128, 128, 0.14); border-radius: 6px; "
        "font-size: 11px; padding: 1px 6px;");
}

QString presetToIso(int index)
{
    const QDate today = QDate::currentDate();
    switch (index)
    {
    case 1:
        return today.toString(QStringLiteral("yyyy-MM-dd"));
    case 2:
        return today.addDays(1).toString(QStringLiteral("yyyy-MM-dd"));
    case 3:
        return today.addDays(7).toString(QStringLiteral("yyyy-MM-dd"));
    default:
        return QString();
    }
}

} // namespace

RemindersWindow::RemindersWindow(QWidget* parent)
    : QMainWindow(parent), m_client(this), m_accentHex(resolveMavernixAccentHex())
{
    setWindowTitle(QStringLiteral("Reminders"));
    resize(900, 600);
    setMinimumSize(720, 480);

    setupUi();

    connect(&m_client, &RemindersClient::dataChanged, this, [this]() {
        if (!m_pendingSelectListId.isEmpty())
        {
            for (const auto& list : m_client.lists())
            {
                if (list.id == m_pendingSelectListId)
                {
                    m_selectedListId = m_pendingSelectListId;
                    m_filter = SmartFilter::CustomList;
                    m_pendingSelectListId.clear();
                    break;
                }
            }
        }
        rebuildLists();
        updateSmartButtons();
        rebuildTasks();
        m_accountsBtn->setVisible(!m_client.isEnabled());
    });
    connect(&m_client, &RemindersClient::listCreated, this, [this](const QString& listId) {
        m_pendingSelectListId = listId;
    });
    connect(&m_client, &RemindersClient::statusChanged, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
        m_statusLabel->setText(msg);
    });
    connect(&m_client, &RemindersClient::errorOccurred, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_statusLabel->setText(msg);
        m_accountsBtn->setVisible(!m_client.isEnabled());
    });
    connect(&m_client, &RemindersClient::loadingChanged, this, [this](bool loading) {
        m_refreshBtn->setEnabled(!loading);
        m_refreshBtn->setText(loading ? QStringLiteral("Syncing…") : QStringLiteral("Refresh"));
    });

    m_client.refreshAll();
}

void RemindersWindow::setupUi()
{
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // --- Left sidebar ---
    auto* sidebar = new QWidget(splitter);
    sidebar->setMinimumWidth(220);
    sidebar->setMaximumWidth(300);
    auto* sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(12, 12, 12, 12);
    sideLayout->setSpacing(10);

    m_searchEdit = new QLineEdit(sidebar);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search"));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &RemindersWindow::rebuildTasks);
    sideLayout->addWidget(m_searchEdit);

    auto* smartGrid = new QGridLayout();
    smartGrid->setSpacing(8);
    m_todayBtn = new QPushButton(sidebar);
    m_scheduledBtn = new QPushButton(sidebar);
    m_allBtn = new QPushButton(sidebar);
    m_completedBtn = new QPushButton(sidebar);
    for (QPushButton* btn : {m_todayBtn, m_scheduledBtn, m_allBtn, m_completedBtn})
    {
        btn->setMinimumHeight(52);
        btn->setCursor(Qt::PointingHandCursor);
    }
    smartGrid->addWidget(m_todayBtn, 0, 0);
    smartGrid->addWidget(m_scheduledBtn, 0, 1);
    smartGrid->addWidget(m_allBtn, 1, 0);
    smartGrid->addWidget(m_completedBtn, 1, 1);
    sideLayout->addLayout(smartGrid);

    connect(m_todayBtn, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::Today); });
    connect(m_scheduledBtn, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::Scheduled); });
    connect(m_allBtn, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::All); });
    connect(m_completedBtn, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::Completed); });

    auto* listsHeading = new QLabel(QStringLiteral("MY LISTS"), sidebar);
    listsHeading->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; color: palette(mid); margin-top: 6px;"));
    sideLayout->addWidget(listsHeading);

    m_listsWidget = new QListWidget(sidebar);
    m_listsWidget->setFrameShape(QFrame::NoFrame);
    m_listsWidget->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background: transparent; }"
                       "QListWidget::item { padding: 6px 10px; border-radius: 6px; color: palette(text); }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128, 128, 128, 0.12); }"
                       "QListWidget::item:selected { background-color: %1; color: white; }")
            .arg(m_accentHex));
    connect(m_listsWidget, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item)
        {
            return;
        }
        m_selectedListId = item->data(Qt::UserRole).toString();
        m_filter = SmartFilter::CustomList;
        updateSmartButtons();
        rebuildTasks();
    });
    sideLayout->addWidget(m_listsWidget, 1);

    auto* addListBtn = new QPushButton(QStringLiteral("+ Add List"), sidebar);
    addListBtn->setFlat(true);
    addListBtn->setStyleSheet(QStringLiteral("QPushButton { text-align: left; padding: 4px 6px; font-weight: 500; }"));
    connect(addListBtn, &QPushButton::clicked, this, &RemindersWindow::promptNewList);
    sideLayout->addWidget(addListBtn);

    // --- Right content pane ---
    auto* mainPane = new QWidget(splitter);
    auto* mainLayout = new QVBoxLayout(mainPane);
    mainLayout->setContentsMargins(18, 16, 18, 12);
    mainLayout->setSpacing(10);

    auto* headerRow = new QHBoxLayout();
    m_headerTitle = new QLabel(QStringLiteral("Today"), mainPane);
    m_headerTitle->setStyleSheet(QStringLiteral("font-size: 24px; font-weight: 700;"));
    headerRow->addWidget(m_headerTitle);

    m_headerCount = new QLabel(QStringLiteral("0"), mainPane);
    m_headerCount->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 500; color: palette(mid); margin-left: 6px;"));
    headerRow->addWidget(m_headerCount);
    headerRow->addStretch();

    m_accountsBtn = new QPushButton(QStringLiteral("Open Internet Accounts…"), mainPane);
    m_accountsBtn->setVisible(false);
    connect(m_accountsBtn, &QPushButton::clicked, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });
    headerRow->addWidget(m_accountsBtn);

    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), mainPane);
    connect(m_refreshBtn, &QPushButton::clicked, &m_client, &RemindersClient::refreshAll);
    headerRow->addWidget(m_refreshBtn);

    auto* newBtn = new QPushButton(QStringLiteral("+ New Reminder"), mainPane);
    connect(newBtn, &QPushButton::clicked, this, [this]() { m_quickAddEdit->setFocus(); });
    headerRow->addWidget(newBtn);
    mainLayout->addLayout(headerRow);

    auto* addBar = new QHBoxLayout();
    addBar->setSpacing(8);
    m_quickAddEdit = new QLineEdit(mainPane);
    m_quickAddEdit->setPlaceholderText(QStringLiteral("Add a reminder…"));
    connect(m_quickAddEdit, &QLineEdit::returnPressed, this, &RemindersWindow::submitQuickAdd);
    addBar->addWidget(m_quickAddEdit, 1);

    m_quickDueCombo = new QComboBox(mainPane);
    m_quickDueCombo->addItems({QStringLiteral("No Date"), QStringLiteral("Today"), QStringLiteral("Tomorrow"),
                               QStringLiteral("Next Week")});
    m_quickDueCombo->setCurrentIndex(1);
    addBar->addWidget(m_quickDueCombo);

    m_quickAddBtn = new QPushButton(QStringLiteral("Add"), mainPane);
    connect(m_quickAddBtn, &QPushButton::clicked, this, &RemindersWindow::submitQuickAdd);
    addBar->addWidget(m_quickAddBtn);
    mainLayout->addLayout(addBar);

    m_tasksWidget = new QListWidget(mainPane);
    m_tasksWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tasksWidget->setFrameShape(QFrame::NoFrame);
    m_tasksWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tasksWidget->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background: transparent; }"
                       "QListWidget::item { border-bottom: 1px solid rgba(128, 128, 128, 0.16); padding: 2px; }"
                       "QListWidget::item:selected { background-color: %1; color: palette(text); }")
            .arg(softTintRgba(m_accentHex, 0.12)));
    connect(m_tasksWidget, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item)
        {
            return;
        }
        const QString listId = item->data(Qt::UserRole).toString();
        const QString taskId = item->data(Qt::UserRole + 1).toString();
        for (const auto& task : m_client.tasks())
        {
            if (task.listId == listId && task.id == taskId)
            {
                openEditDialog(task);
                break;
            }
        }
    });
    connect(m_tasksWidget, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_tasksWidget->itemAt(pos);
        if (!item)
        {
            return;
        }
        const QString listId = item->data(Qt::UserRole).toString();
        const QString taskId = item->data(Qt::UserRole + 1).toString();
        const RemindersApiUtil::Task* matched = nullptr;
        for (const auto& task : m_client.tasks())
        {
            if (task.listId == listId && task.id == taskId)
            {
                matched = &task;
                break;
            }
        }
        if (!matched)
        {
            return;
        }
        const RemindersApiUtil::Task copy = *matched;
        QMenu menu(this);
        QAction* editAction = menu.addAction(QStringLiteral("Edit…"));
        QAction* toggleAction = menu.addAction(copy.completed ? QStringLiteral("Mark Incomplete")
                                                              : QStringLiteral("Mark Completed"));
        menu.addSeparator();
        QAction* deleteAction = menu.addAction(QStringLiteral("Delete"));
        QAction* chosen = menu.exec(m_tasksWidget->viewport()->mapToGlobal(pos));
        if (chosen == editAction)
        {
            openEditDialog(copy);
        }
        else if (chosen == toggleAction)
        {
            m_client.setTaskCompleted(copy.listId, copy.id, !copy.completed);
        }
        else if (chosen == deleteAction)
        {
            if (QMessageBox::question(this, QStringLiteral("Delete Reminder"),
                                      QStringLiteral("Delete \"%1\"?").arg(copy.title)) == QMessageBox::Yes)
            {
                m_client.deleteTask(copy.listId, copy.id);
            }
        }
    });
    mainLayout->addWidget(m_tasksWidget, 1);

    m_statusLabel = new QLabel(QStringLiteral("Loading…"), mainPane);
    m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
    mainLayout->addWidget(m_statusLabel);

    splitter->addWidget(sidebar);
    splitter->addWidget(mainPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({235, 665});

    setCentralWidget(splitter);
    updateSmartButtons();
}

void RemindersWindow::selectSmartFilter(SmartFilter filter)
{
    m_filter = filter;
    {
        const QSignalBlocker blocker(m_listsWidget);
        m_listsWidget->clearSelection();
    }
    if (filter == SmartFilter::Today)
    {
        m_quickDueCombo->setCurrentIndex(1);
    }
    else if (filter == SmartFilter::Scheduled)
    {
        m_quickDueCombo->setCurrentIndex(2);
    }
    updateSmartButtons();
    rebuildTasks();
}

void RemindersWindow::updateSmartButtons()
{
    int todayCount = 0;
    int scheduledCount = 0;
    int allCount = 0;
    int completedCount = 0;
    for (const auto& task : m_client.tasks())
    {
        if (task.completed)
        {
            completedCount += 1;
        }
        else
        {
            allCount += 1;
            if (!task.dueDate.isEmpty())
            {
                scheduledCount += 1;
            }
            if (task.overdue || task.dueLabel == QLatin1String("Today"))
            {
                todayCount += 1;
            }
        }
    }

    m_todayBtn->setText(QStringLiteral("Today\n%1").arg(todayCount));
    m_scheduledBtn->setText(QStringLiteral("Scheduled\n%1").arg(scheduledCount));
    m_allBtn->setText(QStringLiteral("All\n%1").arg(allCount));
    m_completedBtn->setText(QStringLiteral("Completed\n%1").arg(completedCount));

    m_todayBtn->setStyleSheet(formatSmartButtonStyle(m_accentHex, m_filter == SmartFilter::Today));
    m_scheduledBtn->setStyleSheet(
        formatSmartButtonStyle(QStringLiteral("#ff453a"), m_filter == SmartFilter::Scheduled));
    m_allBtn->setStyleSheet(formatSmartButtonStyle(QStringLiteral("#636366"), m_filter == SmartFilter::All));
    m_completedBtn->setStyleSheet(
        formatSmartButtonStyle(QStringLiteral("#30d158"), m_filter == SmartFilter::Completed));
}

void RemindersWindow::rebuildLists()
{
    const QSignalBlocker blocker(m_listsWidget);
    m_listsWidget->clear();
    for (const auto& list : m_client.lists())
    {
        int incomplete = 0;
        for (const auto& task : m_client.tasks())
        {
            if (task.listId == list.id && !task.completed)
            {
                incomplete += 1;
            }
        }
        auto* item = new QListWidgetItem(QStringLiteral("%1   (%2)").arg(list.title).arg(incomplete), m_listsWidget);
        item->setData(Qt::UserRole, list.id);
        if (m_filter == SmartFilter::CustomList && list.id == m_selectedListId)
        {
            item->setSelected(true);
            m_listsWidget->setCurrentItem(item);
        }
    }
}

void RemindersWindow::rebuildTasks()
{
    const QString query = m_searchEdit->text().trimmed().toLower();
    QString title = QStringLiteral("Today");
    QString titleColor = m_accentHex;

    switch (m_filter)
    {
    case SmartFilter::Today:
        title = QStringLiteral("Today");
        titleColor = m_accentHex;
        break;
    case SmartFilter::Scheduled:
        title = QStringLiteral("Scheduled");
        titleColor = QStringLiteral("#ff453a");
        break;
    case SmartFilter::All:
        title = QStringLiteral("All");
        titleColor = QStringLiteral("palette(text)");
        break;
    case SmartFilter::Completed:
        title = QStringLiteral("Completed");
        titleColor = QStringLiteral("#30d158");
        break;
    case SmartFilter::CustomList:
        titleColor = m_accentHex;
        for (const auto& list : m_client.lists())
        {
            if (list.id == m_selectedListId)
            {
                title = list.title;
                break;
            }
        }
        break;
    }

    QList<RemindersApiUtil::Task> filtered;
    for (const auto& task : m_client.tasks())
    {
        bool match = false;
        switch (m_filter)
        {
        case SmartFilter::Today:
            match = !task.completed && (task.overdue || task.dueLabel == QLatin1String("Today"));
            break;
        case SmartFilter::Scheduled:
            match = !task.completed && !task.dueDate.isEmpty();
            break;
        case SmartFilter::All:
            match = !task.completed;
            break;
        case SmartFilter::Completed:
            match = task.completed;
            break;
        case SmartFilter::CustomList:
            match = (task.listId == m_selectedListId);
            break;
        }
        if (!match)
        {
            continue;
        }
        if (!query.isEmpty())
        {
            const bool textMatch = task.title.toLower().contains(query) || task.notes.toLower().contains(query) ||
                                   task.listTitle.toLower().contains(query);
            if (!textMatch)
            {
                continue;
            }
        }
        filtered.append(task);
    }

    m_headerTitle->setText(title);
    m_headerTitle->setStyleSheet(QStringLiteral("font-size: 24px; font-weight: 700; color: %1;").arg(titleColor));
    m_headerCount->setText(QString::number(filtered.size()));

    m_tasksWidget->clear();
    const bool showListTag = (m_filter != SmartFilter::CustomList);

    for (const auto& task : filtered)
    {
        auto* item = new QListWidgetItem(m_tasksWidget);
        item->setData(Qt::UserRole, task.listId);
        item->setData(Qt::UserRole + 1, task.id);

        auto* row = new QWidget(m_tasksWidget);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 7, 8, 7);
        rowLayout->setSpacing(10);

        auto* check = new QCheckBox(row);
        check->setChecked(task.completed);
        const QString listId = task.listId;
        const QString taskId = task.id;
        connect(check, &QCheckBox::toggled, this,
                [this, listId, taskId](bool checked) { m_client.setTaskCompleted(listId, taskId, checked); });
        rowLayout->addWidget(check, 0, Qt::AlignTop);

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        auto* titleLabel = new QLabel(task.title, row);
        titleLabel->setWordWrap(true);
        QFont tf = titleLabel->font();
        tf.setStrikeOut(task.completed);
        titleLabel->setFont(tf);
        if (task.completed)
        {
            titleLabel->setStyleSheet(QStringLiteral("color: palette(mid);"));
        }
        textCol->addWidget(titleLabel);

        if (!task.notes.isEmpty())
        {
            const QString preview = task.notes.simplified().left(120);
            auto* notesLabel = new QLabel(preview, row);
            notesLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
            textCol->addWidget(notesLabel);
        }

        if (!task.dueLabel.isEmpty() || showListTag)
        {
            auto* metaRow = new QHBoxLayout();
            metaRow->setContentsMargins(0, 2, 0, 0);
            metaRow->setSpacing(6);
            if (!task.dueLabel.isEmpty())
            {
                auto* dueBadge = new QLabel(task.dueLabel, row);
                dueBadge->setStyleSheet(dueBadgeStyle(task, m_accentHex));
                metaRow->addWidget(dueBadge);
            }
            if (showListTag)
            {
                auto* listBadge = new QLabel(task.listTitle, row);
                listBadge->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 11px;"));
                metaRow->addWidget(listBadge);
            }
            metaRow->addStretch();
            textCol->addLayout(metaRow);
        }

        rowLayout->addLayout(textCol, 1);

        auto* editBtn = new QPushButton(QStringLiteral("⋯"), row);
        editBtn->setFixedSize(26, 26);
        editBtn->setFlat(true);
        editBtn->setToolTip(QStringLiteral("Edit reminder"));
        const RemindersApiUtil::Task taskCopy = task;
        connect(editBtn, &QPushButton::clicked, this, [this, taskCopy]() { openEditDialog(taskCopy); });
        rowLayout->addWidget(editBtn, 0, Qt::AlignVCenter);

        item->setSizeHint(row->sizeHint());
        m_tasksWidget->setItemWidget(item, row);
    }
}

QString RemindersWindow::activeTargetListId() const
{
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        return m_selectedListId;
    }
    if (!m_client.lists().isEmpty())
    {
        return m_client.lists().first().id;
    }
    return QString();
}

void RemindersWindow::submitQuickAdd()
{
    const QString title = m_quickAddEdit->text().trimmed();
    const QString listId = activeTargetListId();
    if (title.isEmpty() || listId.isEmpty())
    {
        return;
    }
    const QString dueIso = presetToIso(m_quickDueCombo->currentIndex());
    m_quickAddEdit->clear();
    m_client.createTask(listId, title, QString(), dueIso);
}

void RemindersWindow::openEditDialog(const RemindersApiUtil::Task& task)
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Edit Reminder"));
    dialog.resize(420, 280);

    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout();

    auto* titleEdit = new QLineEdit(task.title, &dialog);
    form->addRow(QStringLiteral("Title:"), titleEdit);

    auto* notesEdit = new QPlainTextEdit(task.notes, &dialog);
    notesEdit->setMaximumHeight(96);
    form->addRow(QStringLiteral("Notes:"), notesEdit);

    auto* dueRow = new QHBoxLayout();
    auto* hasDueCheck = new QCheckBox(QStringLiteral("Set due date"), &dialog);
    auto* dueEdit = new QDateEdit(&dialog);
    dueEdit->setCalendarPopup(true);
    const QDate parsedDue = QDate::fromString(task.dueDate.left(10), QStringLiteral("yyyy-MM-dd"));
    hasDueCheck->setChecked(parsedDue.isValid());
    dueEdit->setDate(parsedDue.isValid() ? parsedDue : QDate::currentDate());
    dueEdit->setEnabled(hasDueCheck->isChecked());
    connect(hasDueCheck, &QCheckBox::toggled, dueEdit, &QDateEdit::setEnabled);
    dueRow->addWidget(hasDueCheck);
    dueRow->addWidget(dueEdit);
    dueRow->addStretch();
    form->addRow(QStringLiteral("Due:"), dueRow);

    layout->addLayout(form);

    auto* btnRow = new QHBoxLayout();
    auto* deleteBtn = new QPushButton(QStringLiteral("Delete"), &dialog);
    deleteBtn->setStyleSheet(QStringLiteral("color: #ff3b30;"));
    btnRow->addWidget(deleteBtn);
    btnRow->addStretch();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    btnRow->addWidget(buttons);
    layout->addLayout(btnRow);

    bool deleted = false;
    connect(deleteBtn, &QPushButton::clicked, &dialog, [&dialog, this, &task, &deleted]() {
        if (QMessageBox::question(&dialog, QStringLiteral("Delete Reminder"),
                                  QStringLiteral("Delete \"%1\"?").arg(task.title)) == QMessageBox::Yes)
        {
            deleted = true;
            m_client.deleteTask(task.listId, task.id);
            dialog.reject();
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted && !deleted)
    {
        const QString newTitle = titleEdit->text().trimmed();
        if (newTitle.isEmpty())
        {
            return;
        }
        const QString dueIso = hasDueCheck->isChecked() ? dueEdit->date().toString(QStringLiteral("yyyy-MM-dd"))
                                                        : QStringLiteral("-");
        m_client.updateTask(task.listId, task.id, newTitle, notesEdit->toPlainText().trimmed(), dueIso);
    }
}

void RemindersWindow::promptNewList()
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("New List"), QStringLiteral("List name:"), QLineEdit::Normal,
                              QString(), &ok)
            .trimmed();
    if (ok && !name.isEmpty())
    {
        m_client.createList(name);
    }
}
