#include "notes-window.hpp"

#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>

#include "google-token.hpp"

namespace
{

const char* const kAllFolderKey = "__ALL__";
const char* const kTrashFolderKey = "__TRASH__";
const char* const kNotesGoldHex = "#d69800";

QString listStyle(const QString& accentHex, bool withPadding = true)
{
    return QStringLiteral("QListWidget { outline: 0; background-color: palette(base); border-radius: 8px; "
                          "padding: %1px; }"
                          "QListWidget::item { padding: 7px 10px; border-radius: 6px; color: palette(text); }"
                          "QListWidget::item:hover:!selected { background-color: rgba(128, 128, 128, 0.12); }"
                          "QListWidget::item:selected { background-color: %2; color: white; }")
        .arg(withPadding ? 4 : 0)
        .arg(accentHex);
}

QString formatButtonStyle()
{
    return QStringLiteral(
        "QPushButton { padding: 3px 8px; border-radius: 5px; font-weight: 600; min-width: 24px; }");
}

} // namespace

NotesWindow::NotesWindow(QWidget* parent)
    : QMainWindow(parent), m_store(QString(), this), m_accentHex(resolveMavernixAccentHex())
{
    setWindowTitle(QStringLiteral("Notes"));
    resize(1060, 660);
    setMinimumSize(780, 480);

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(600);
    connect(&m_saveTimer, &QTimer::timeout, this, &NotesWindow::flushPendingSave);

    setupUi();

    connect(&m_store, &NotesStore::notesChanged, this, [this]() {
        rebuildFolders();
        rebuildNotesList();
    });

    // Keyboard shortcuts.
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+N")), this), &QShortcut::activated, this,
            &NotesWindow::createNewNote);
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+S")), this), &QShortcut::activated, this,
            &NotesWindow::flushPendingSave);
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+B")), this), &QShortcut::activated, this, [this]() {
        if (!m_previewBtn->isChecked() && m_editor->isEnabled())
        {
            wrapSelection(QStringLiteral("**"));
        }
    });
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+I")), this), &QShortcut::activated, this, [this]() {
        if (!m_previewBtn->isChecked() && m_editor->isEnabled())
        {
            wrapSelection(QStringLiteral("*"));
        }
    });

    rebuildFolders();
    rebuildNotesList();
    if (m_notesList->count() > 0)
    {
        m_notesList->setCurrentRow(0);
    }
    else
    {
        loadNoteIntoEditor(QString());
    }
}

void NotesWindow::closeEvent(QCloseEvent* event)
{
    flushPendingSave();
    QMainWindow::closeEvent(event);
}

void NotesWindow::setupUi()
{
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // --- Pane 1: Folders ---
    auto* folderPane = new QWidget(splitter);
    folderPane->setMinimumWidth(165);
    folderPane->setMaximumWidth(240);
    auto* folderLayout = new QVBoxLayout(folderPane);
    folderLayout->setContentsMargins(10, 12, 8, 10);
    folderLayout->setSpacing(8);

    auto* foldersHeading = new QLabel(QStringLiteral("FOLDERS"), folderPane);
    foldersHeading->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; color: palette(mid);"));
    folderLayout->addWidget(foldersHeading);

    m_foldersList = new QListWidget(folderPane);
    m_foldersList->setFrameShape(QFrame::NoFrame);
    m_foldersList->setStyleSheet(listStyle(m_accentHex));
    connect(m_foldersList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item)
        {
            return;
        }
        flushPendingSave();
        m_selectedFolder = item->data(Qt::UserRole).toString();
        rebuildNotesList();
        if (m_notesList->count() > 0)
        {
            m_notesList->setCurrentRow(0);
        }
        else
        {
            loadNoteIntoEditor(QString());
        }
    });
    folderLayout->addWidget(m_foldersList, 1);

    auto* newFolderBtn = new QPushButton(QStringLiteral("+ New Folder"), folderPane);
    newFolderBtn->setFlat(true);
    newFolderBtn->setStyleSheet(
        QStringLiteral("QPushButton { text-align: left; padding: 4px 6px; font-weight: 500; }"));
    connect(newFolderBtn, &QPushButton::clicked, this, &NotesWindow::promptNewFolder);
    folderLayout->addWidget(newFolderBtn);

    // --- Pane 2: Notes List ---
    auto* listPane = new QWidget(splitter);
    listPane->setMinimumWidth(220);
    listPane->setMaximumWidth(340);
    auto* listLayout = new QVBoxLayout(listPane);
    listLayout->setContentsMargins(8, 12, 8, 10);
    listLayout->setSpacing(8);

    auto* listHeader = new QHBoxLayout();
    auto* newNoteBtn = new QPushButton(QStringLiteral("+ New Note"), listPane);
    connect(newNoteBtn, &QPushButton::clicked, this, &NotesWindow::createNewNote);
    listHeader->addWidget(newNoteBtn);
    listHeader->addStretch();
    m_notesCountLabel = new QLabel(QStringLiteral("0 notes"), listPane);
    m_notesCountLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: palette(mid);"));
    listHeader->addWidget(m_notesCountLabel);
    listLayout->addLayout(listHeader);

    m_searchEdit = new QLineEdit(listPane);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search notes"));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &NotesWindow::rebuildNotesList);
    listLayout->addWidget(m_searchEdit);

    m_notesList = new QListWidget(listPane);
    m_notesList->setFrameShape(QFrame::NoFrame);
    m_notesList->setWordWrap(true);
    m_notesList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_notesList->setStyleSheet(listStyle(m_accentHex));
    connect(m_notesList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* current, QListWidgetItem*) {
                if (!current)
                {
                    return;
                }
                const QString relPath = current->data(Qt::UserRole).toString();
                if (relPath != m_currentRelPath)
                {
                    flushPendingSave();
                    loadNoteIntoEditor(relPath);
                }
            });
    connect(m_notesList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_notesList->itemAt(pos);
        if (!item)
        {
            return;
        }
        const QString relPath = item->data(Qt::UserRole).toString();
        const NotesStoreUtil::NoteEntry* note = findNote(relPath);
        if (!note)
        {
            return;
        }
        flushPendingSave();
        QMenu menu(this);
        if (note->trashed)
        {
            QAction* restoreAct = menu.addAction(QStringLiteral("Restore Note"));
            QAction* deleteAct = menu.addAction(QStringLiteral("Delete Permanently"));
            QAction* chosen = menu.exec(m_notesList->viewport()->mapToGlobal(pos));
            if (chosen == restoreAct)
            {
                const QString restored = m_store.restoreFromTrash(relPath);
                if (!restored.isEmpty())
                {
                    m_currentRelPath = restored;
                }
            }
            else if (chosen == deleteAct)
            {
                if (QMessageBox::question(this, QStringLiteral("Delete Permanently"),
                                          QStringLiteral("Permanently delete \"%1\"?").arg(note->title)) ==
                    QMessageBox::Yes)
                {
                    m_store.deletePermanently(relPath);
                    if (m_currentRelPath == relPath)
                    {
                        loadNoteIntoEditor(QString());
                    }
                }
            }
        }
        else
        {
            QAction* pinAct =
                menu.addAction(note->pinned ? QStringLiteral("Unpin Note") : QStringLiteral("Pin Note"));
            QMenu* moveMenu = menu.addMenu(QStringLiteral("Move to Folder"));
            QAction* rootAct = moveMenu->addAction(QStringLiteral("Notes"));
            rootAct->setData(QString());
            for (const QString& f : m_store.folders())
            {
                QAction* fAct = moveMenu->addAction(f);
                fAct->setData(f);
            }
            menu.addSeparator();
            QAction* trashAct = menu.addAction(QStringLiteral("Delete"));

            const bool wasPinned = note->pinned;
            const QString targetCopy = relPath;
            QAction* chosen = menu.exec(m_notesList->viewport()->mapToGlobal(pos));
            if (chosen == pinAct)
            {
                m_store.setPinned(targetCopy, !wasPinned);
            }
            else if (chosen == trashAct)
            {
                m_store.moveToTrash(targetCopy);
                if (m_currentRelPath == targetCopy)
                {
                    loadNoteIntoEditor(QString());
                }
            }
            else if (chosen && chosen->parent() == moveMenu)
            {
                const QString moved = m_store.moveNoteToFolder(targetCopy, chosen->data().toString());
                if (!moved.isEmpty() && m_currentRelPath == targetCopy)
                {
                    m_currentRelPath = moved;
                }
            }
        }
    });
    listLayout->addWidget(m_notesList, 1);

    // --- Pane 3: Editor & Preview ---
    auto* editorPane = new QWidget(splitter);
    auto* editorLayout = new QVBoxLayout(editorPane);
    editorLayout->setContentsMargins(14, 12, 16, 10);
    editorLayout->setSpacing(8);

    auto* toolbar = new QHBoxLayout();
    toolbar->setSpacing(4);

    auto addFmtBtn = [this, editorPane, toolbar](const QString& text, const QString& tip,
                                                 std::function<void()> handler) {
        auto* btn = new QPushButton(text, editorPane);
        btn->setToolTip(tip);
        btn->setStyleSheet(formatButtonStyle());
        connect(btn, &QPushButton::clicked, this, std::move(handler));
        toolbar->addWidget(btn);
        m_formatButtons.append(btn);
    };

    addFmtBtn(QStringLiteral("H1"), QStringLiteral("Heading 1"), [this]() { applyLinePrefix(QStringLiteral("# ")); });
    addFmtBtn(QStringLiteral("H2"), QStringLiteral("Heading 2"), [this]() { applyLinePrefix(QStringLiteral("## ")); });
    addFmtBtn(QStringLiteral("B"), QStringLiteral("Bold (Ctrl+B)"), [this]() { wrapSelection(QStringLiteral("**")); });
    addFmtBtn(QStringLiteral("I"), QStringLiteral("Italic (Ctrl+I)"), [this]() { wrapSelection(QStringLiteral("*")); });
    addFmtBtn(QStringLiteral("List"), QStringLiteral("Bullet list"),
              [this]() { applyLinePrefix(QStringLiteral("- ")); });
    addFmtBtn(QStringLiteral("\u2611"), QStringLiteral("Checklist"),
              [this]() { applyLinePrefix(QStringLiteral("- [ ] ")); });
    addFmtBtn(QStringLiteral("Code"), QStringLiteral("Inline code"), [this]() { wrapSelection(QStringLiteral("`")); });

    toolbar->addStretch();

    m_previewBtn = new QPushButton(QStringLiteral("Preview"), editorPane);
    m_previewBtn->setCheckable(true);
    connect(m_previewBtn, &QPushButton::toggled, this, &NotesWindow::togglePreview);
    toolbar->addWidget(m_previewBtn);

    m_pinBtn = new QPushButton(QStringLiteral("Pin"), editorPane);
    m_pinBtn->setCheckable(true);
    connect(m_pinBtn, &QPushButton::clicked, this, &NotesWindow::togglePinCurrent);
    toolbar->addWidget(m_pinBtn);

    m_deleteBtn = new QPushButton(QStringLiteral("Delete"), editorPane);
    connect(m_deleteBtn, &QPushButton::clicked, this, &NotesWindow::deleteCurrentNote);
    toolbar->addWidget(m_deleteBtn);

    m_restoreBtn = new QPushButton(QStringLiteral("Restore"), editorPane);
    connect(m_restoreBtn, &QPushButton::clicked, this, &NotesWindow::restoreCurrentNote);
    m_restoreBtn->setVisible(false);
    toolbar->addWidget(m_restoreBtn);

    m_permDeleteBtn = new QPushButton(QStringLiteral("Delete Permanently"), editorPane);
    m_permDeleteBtn->setStyleSheet(QStringLiteral("color: #ff3b30;"));
    connect(m_permDeleteBtn, &QPushButton::clicked, this, &NotesWindow::deleteCurrentNotePermanently);
    m_permDeleteBtn->setVisible(false);
    toolbar->addWidget(m_permDeleteBtn);

    auto* openDirBtn = new QPushButton(QStringLiteral("Open Folder"), editorPane);
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_store.rootDir()));
    });
    toolbar->addWidget(openDirBtn);

    editorLayout->addLayout(toolbar);

    m_metaLabel = new QLabel(editorPane);
    m_metaLabel->setAlignment(Qt::AlignCenter);
    m_metaLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 11px;"));
    editorLayout->addWidget(m_metaLabel);

    m_editorStack = new QStackedWidget(editorPane);

    // Page 0: Markdown editor
    m_editor = new QPlainTextEdit(m_editorStack);
    m_editor->setFrameShape(QFrame::NoFrame);
    m_editor->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background-color: palette(base); border-radius: 10px; padding: 16px; "
        "font-size: 14px; }"));
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_loadingEditor || m_currentRelPath.isEmpty())
        {
            return;
        }
        m_dirty = true;
        m_metaLabel->setText(QStringLiteral("Saving…"));
        m_saveTimer.start();
    });
    m_editorStack->addWidget(m_editor);

    // Page 1: Markdown preview
    m_preview = new QTextBrowser(m_editorStack);
    m_preview->setFrameShape(QFrame::NoFrame);
    m_preview->setOpenLinks(false);
    connect(m_preview, &QTextBrowser::anchorClicked, this, [](const QUrl& url) {
        if (isSafeHttpUrl(url))
        {
            QDesktopServices::openUrl(url);
        }
        else if (url.scheme().compare(QLatin1String("mailto"), Qt::CaseInsensitive) == 0)
        {
            const QUrl safe = buildSafeMailtoUrl(url.path());
            if (safe.isValid())
            {
                QDesktopServices::openUrl(safe);
            }
        }
    });
    m_preview->setStyleSheet(QStringLiteral(
        "QTextBrowser { background-color: palette(base); border-radius: 10px; padding: 16px; font-size: 14px; }"));
    m_editorStack->addWidget(m_preview);

    // Page 2: Empty state
    auto* emptyPage = new QWidget(m_editorStack);
    auto* emptyLayout = new QVBoxLayout(emptyPage);
    emptyLayout->addStretch();
    auto* emptyTitle = new QLabel(QStringLiteral("No Note Selected"), emptyPage);
    emptyTitle->setAlignment(Qt::AlignCenter);
    emptyTitle->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600; color: palette(mid);"));
    emptyLayout->addWidget(emptyTitle);
    auto* createBtn = new QPushButton(QStringLiteral("Create a Note"), emptyPage);
    connect(createBtn, &QPushButton::clicked, this, &NotesWindow::createNewNote);
    emptyLayout->addWidget(createBtn, 0, Qt::AlignCenter);
    emptyLayout->addStretch();
    m_editorStack->addWidget(emptyPage);

    editorLayout->addWidget(m_editorStack, 1);

    const QString locationLabel = m_store.usingGoogleDrive()
                                      ? QStringLiteral("Synced via Google Drive \u00B7 ~/Google Drive/Notes")
                                      : QStringLiteral("Local storage \u00B7 ~/.local/share/mavernix/notes");
    m_statusLabel = new QLabel(locationLabel, editorPane);
    m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 11px;"));
    editorLayout->addWidget(m_statusLabel);

    splitter->addWidget(folderPane);
    splitter->addWidget(listPane);
    splitter->addWidget(editorPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 0);
    splitter->setStretchFactor(2, 1);
    splitter->setSizes({185, 255, 620});

    setCentralWidget(splitter);
    updateToolbarState();
}

const NotesStoreUtil::NoteEntry* NotesWindow::findNote(const QString& relPath) const
{
    if (relPath.isEmpty())
    {
        return nullptr;
    }
    for (const auto& note : m_store.notes())
    {
        if (note.relPath == relPath)
        {
            return &note;
        }
    }
    return nullptr;
}

QString NotesWindow::formatModified(qint64 epoch) const
{
    if (epoch <= 0)
    {
        return QString();
    }
    const QDateTime dt = QDateTime::fromSecsSinceEpoch(epoch);
    if (dt.date() == QDate::currentDate())
    {
        return dt.toString(QStringLiteral("h:mm AP"));
    }
    return dt.toString(QStringLiteral("MMM d"));
}

void NotesWindow::rebuildFolders()
{
    int allCount = 0;
    int rootCount = 0;
    int trashCount = 0;
    QHash<QString, int> folderCounts;

    for (const auto& note : m_store.notes())
    {
        if (note.trashed)
        {
            trashCount += 1;
        }
        else
        {
            allCount += 1;
            if (note.folder.isEmpty())
            {
                rootCount += 1;
            }
            else
            {
                folderCounts[note.folder] += 1;
            }
        }
    }

    const QSignalBlocker blocker(m_foldersList);
    m_foldersList->clear();

    auto addRow = [this](const QString& label, const QString& key) {
        auto* item = new QListWidgetItem(label, m_foldersList);
        item->setData(Qt::UserRole, key);
        if (m_selectedFolder == key)
        {
            m_foldersList->setCurrentItem(item);
        }
    };

    addRow(QStringLiteral("All Notes (%1)").arg(allCount), QLatin1String(kAllFolderKey));
    addRow(QStringLiteral("Notes (%1)").arg(rootCount), QString());
    for (const QString& folder : m_store.folders())
    {
        addRow(QStringLiteral("%1 (%2)").arg(folder).arg(folderCounts.value(folder)), folder);
    }
    addRow(QStringLiteral("Recently Deleted (%1)").arg(trashCount), QLatin1String(kTrashFolderKey));
}

void NotesWindow::rebuildNotesList()
{
    const bool trashOnly = (m_selectedFolder == QLatin1String(kTrashFolderKey));
    const auto filtered =
        NotesStoreUtil::filterAndSortNotes(m_store.notes(), m_selectedFolder, m_searchEdit->text(), trashOnly);

    const QSignalBlocker blocker(m_notesList);
    m_notesList->clear();
    int restoreRow = -1;

    for (int i = 0; i < filtered.size(); ++i)
    {
        const auto& n = filtered.at(i);
        const QString pinPrefix = n.pinned ? QStringLiteral("\u2605 ") : QString();
        const QString when = formatModified(n.modifiedEpoch);
        QString label = pinPrefix + n.title;
        if (!n.snippet.isEmpty() || !when.isEmpty())
        {
            label += QLatin1Char('\n');
            if (!when.isEmpty())
            {
                label += when;
                if (!n.snippet.isEmpty())
                {
                    label += QStringLiteral("  \u00B7  ");
                }
            }
            label += n.snippet;
        }
        auto* item = new QListWidgetItem(label, m_notesList);
        item->setData(Qt::UserRole, n.relPath);
        if (n.pinned)
        {
            item->setToolTip(QStringLiteral("Pinned note"));
        }
        if (!m_currentRelPath.isEmpty() && n.relPath == m_currentRelPath)
        {
            restoreRow = i;
        }
    }

    m_notesCountLabel->setText(filtered.size() == 1 ? QStringLiteral("1 note")
                                                    : QStringLiteral("%1 notes").arg(filtered.size()));
    if (restoreRow >= 0)
    {
        m_notesList->setCurrentRow(restoreRow);
    }
}

void NotesWindow::loadNoteIntoEditor(const QString& relPath)
{
    m_currentRelPath = relPath;
    m_dirty = false;
    m_saveTimer.stop();

    const NotesStoreUtil::NoteEntry* note = findNote(relPath);
    if (!note)
    {
        m_loadingEditor = true;
        m_editor->clear();
        m_preview->clear();
        m_loadingEditor = false;
        m_metaLabel->clear();
        m_editorStack->setCurrentIndex(2);
        updateToolbarState();
        return;
    }

    m_loadingEditor = true;
    m_editor->setPlainText(note->content);
    m_editor->setReadOnly(note->trashed);
    m_preview->setMarkdown(note->content);
    m_loadingEditor = false;

    const QDateTime dt = QDateTime::fromSecsSinceEpoch(note->modifiedEpoch);
    m_metaLabel->setText(
        note->trashed
            ? QStringLiteral("Recently Deleted \u00B7 %1").arg(dt.toString(QStringLiteral("MMM d, h:mm AP")))
            : QStringLiteral("%1 \u00B7 Saved").arg(dt.toString(QStringLiteral("MMM d, h:mm AP"))));
    m_pinBtn->setChecked(note->pinned);
    m_pinBtn->setStyleSheet(note->pinned ? QStringLiteral("color: %1; font-weight: 600;").arg(QLatin1String(kNotesGoldHex))
                                         : QString());
    m_editorStack->setCurrentIndex(m_previewBtn->isChecked() ? 1 : 0);
    updateToolbarState();
}

void NotesWindow::flushPendingSave()
{
    m_saveTimer.stop();
    if (!m_dirty || m_currentRelPath.isEmpty())
    {
        return;
    }
    const NotesStoreUtil::NoteEntry* note = findNote(m_currentRelPath);
    if (!note || note->trashed)
    {
        m_dirty = false;
        return;
    }
    const QString text = m_editor->toPlainText();
    m_dirty = false;
    if (m_store.saveNote(m_currentRelPath, text))
    {
        if (m_previewBtn->isChecked())
        {
            m_preview->setMarkdown(text);
        }
        m_metaLabel->setText(
            QStringLiteral("%1 \u00B7 Saved").arg(QDateTime::currentDateTime().toString(QStringLiteral("MMM d, h:mm AP"))));
    }
    else
    {
        m_metaLabel->setText(QStringLiteral("Save failed"));
    }
}

void NotesWindow::updateToolbarState()
{
    const NotesStoreUtil::NoteEntry* note = findNote(m_currentRelPath);
    const bool hasNote = (note != nullptr);
    const bool trashed = hasNote && note->trashed;
    const bool editing = hasNote && !trashed && !m_previewBtn->isChecked();

    for (QPushButton* btn : m_formatButtons)
    {
        btn->setEnabled(editing);
    }
    m_previewBtn->setEnabled(hasNote);
    m_pinBtn->setVisible(!trashed);
    m_pinBtn->setEnabled(hasNote && !trashed);
    m_deleteBtn->setVisible(!trashed);
    m_deleteBtn->setEnabled(hasNote && !trashed);
    m_restoreBtn->setVisible(trashed);
    m_permDeleteBtn->setVisible(trashed);
}

void NotesWindow::applyLinePrefix(const QString& prefix)
{
    if (!m_editor || m_editor->isReadOnly())
    {
        return;
    }
    QTextCursor cursor = m_editor->textCursor();
    cursor.beginEditBlock();
    cursor.movePosition(QTextCursor::StartOfLine);
    cursor.insertText(prefix);
    cursor.endEditBlock();
    m_editor->setTextCursor(cursor);
    m_editor->setFocus();
}

void NotesWindow::wrapSelection(const QString& marker)
{
    if (!m_editor || m_editor->isReadOnly())
    {
        return;
    }
    QTextCursor cursor = m_editor->textCursor();
    const QString selected = cursor.selectedText();
    cursor.insertText(marker + selected + marker);
    if (selected.isEmpty())
    {
        cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, marker.size());
        m_editor->setTextCursor(cursor);
    }
    m_editor->setFocus();
}

void NotesWindow::createNewNote()
{
    flushPendingSave();
    QString targetFolder = m_selectedFolder;
    if (targetFolder == QLatin1String(kAllFolderKey) || targetFolder == QLatin1String(kTrashFolderKey))
    {
        targetFolder.clear();
        if (m_selectedFolder == QLatin1String(kTrashFolderKey))
        {
            m_selectedFolder = QStringLiteral("__ALL__");
        }
    }
    const QString rel = m_store.createNote(targetFolder);
    if (!rel.isEmpty())
    {
        m_previewBtn->setChecked(false);
        loadNoteIntoEditor(rel);
        rebuildNotesList();
        m_editor->selectAll();
        m_editor->setFocus();
    }
}

void NotesWindow::promptNewFolder()
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("New Folder"), QStringLiteral("Folder name:"), QLineEdit::Normal,
                              QString(), &ok)
            .trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }
    if (!m_store.createFolder(name))
    {
        QMessageBox::warning(this, QStringLiteral("Invalid Folder Name"),
                             QStringLiteral("Folder names cannot be empty, start with '.', or contain slashes."));
        return;
    }
    m_selectedFolder = NotesStoreUtil::sanitizeFolderName(name);
    rebuildFolders();
    rebuildNotesList();
}

void NotesWindow::deleteCurrentNote()
{
    if (m_currentRelPath.isEmpty())
    {
        return;
    }
    flushPendingSave();
    const QString target = m_currentRelPath;
    if (m_store.moveToTrash(target))
    {
        loadNoteIntoEditor(QString());
        if (m_notesList->count() > 0)
        {
            m_notesList->setCurrentRow(0);
        }
    }
}

void NotesWindow::restoreCurrentNote()
{
    if (m_currentRelPath.isEmpty())
    {
        return;
    }
    const QString restored = m_store.restoreFromTrash(m_currentRelPath);
    if (!restored.isEmpty())
    {
        loadNoteIntoEditor(QString());
        if (m_notesList->count() > 0)
        {
            m_notesList->setCurrentRow(0);
        }
    }
}

void NotesWindow::deleteCurrentNotePermanently()
{
    const NotesStoreUtil::NoteEntry* note = findNote(m_currentRelPath);
    if (!note || !note->trashed)
    {
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Delete Permanently"),
                              QStringLiteral("Permanently delete \"%1\"? This cannot be undone.").arg(note->title)) !=
        QMessageBox::Yes)
    {
        return;
    }
    if (m_store.deletePermanently(note->relPath))
    {
        loadNoteIntoEditor(QString());
        if (m_notesList->count() > 0)
        {
            m_notesList->setCurrentRow(0);
        }
    }
}

void NotesWindow::togglePinCurrent()
{
    const NotesStoreUtil::NoteEntry* note = findNote(m_currentRelPath);
    if (!note || note->trashed)
    {
        return;
    }
    flushPendingSave();
    m_store.setPinned(note->relPath, !note->pinned);
    loadNoteIntoEditor(m_currentRelPath);
}

void NotesWindow::togglePreview(bool enabled)
{
    const NotesStoreUtil::NoteEntry* note = findNote(m_currentRelPath);
    if (!note)
    {
        updateToolbarState();
        return;
    }
    if (enabled)
    {
        flushPendingSave();
        m_preview->setMarkdown(m_editor->toPlainText());
        m_editorStack->setCurrentIndex(1);
    }
    else
    {
        m_editorStack->setCurrentIndex(0);
    }
    updateToolbarState();
}
