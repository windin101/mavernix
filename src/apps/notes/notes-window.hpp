// macOS Notes-style 3-pane Qt 6 Markdown editor synced via Google Drive.

#pragma once

#include <QMainWindow>
#include <QString>
#include <QTimer>

#include "notes-store.hpp"

class QCloseEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTextBrowser;

class NotesWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit NotesWindow(QWidget* parent = nullptr);

  protected:
    void closeEvent(QCloseEvent* event) override;

  private:
    void setupUi();
    void rebuildFolders();
    void rebuildNotesList();
    void loadNoteIntoEditor(const QString& relPath);
    void flushPendingSave();
    void updateToolbarState();
    void applyLinePrefix(const QString& prefix);
    void wrapSelection(const QString& marker);
    void createNewNote();
    void promptNewFolder();
    void deleteCurrentNote();
    void restoreCurrentNote();
    void deleteCurrentNotePermanently();
    void togglePinCurrent();
    void togglePreview(bool enabled);
    const NotesStoreUtil::NoteEntry* findNote(const QString& relPath) const;
    QString formatModified(qint64 epoch) const;

    NotesStore m_store;
    QString m_accentHex;
    QString m_selectedFolder = QStringLiteral("__ALL__");
    QString m_currentRelPath;
    bool m_dirty = false;
    bool m_loadingEditor = false;
    QTimer m_saveTimer;

    QListWidget* m_foldersList = nullptr;
    QLabel* m_notesCountLabel = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_notesList = nullptr;

    QList<QPushButton*> m_formatButtons;
    QPushButton* m_previewBtn = nullptr;
    QPushButton* m_pinBtn = nullptr;
    QPushButton* m_deleteBtn = nullptr;
    QPushButton* m_restoreBtn = nullptr;
    QPushButton* m_permDeleteBtn = nullptr;
    QLabel* m_metaLabel = nullptr;
    QStackedWidget* m_editorStack = nullptr;
    QPlainTextEdit* m_editor = nullptr;
    QTextBrowser* m_preview = nullptr;
    QLabel* m_statusLabel = nullptr;
};
