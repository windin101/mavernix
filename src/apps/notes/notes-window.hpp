// macOS Notes-style 3-pane Qt 6 Markdown editor with era theming,
// Google Drive + optional On My Mac accounts, nested folders, Smart Folders,
// tags browser, List/Gallery views, pop-out windows, Quick Notes, and Preferences.

#pragma once

#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>

#include "finder-theme.hpp"
#include "notes-editor.hpp"
#include "notes-store.hpp"

class AudioRecorderBar;
class QAction;
class QCloseEvent;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPaintEvent;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QStackedWidget;
class QStyledItemDelegate;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace UnifiedChrome
{
class TrafficLightsWidget;
class UnifiedTitleDragFilter;
} // namespace UnifiedChrome

struct NoteRef
{
    QString accountId;
    QString relPath;

    bool isEmpty() const { return accountId.isEmpty() || relPath.isEmpty(); }
    QString key() const { return isEmpty() ? QString() : (accountId + QLatin1Char(':') + relPath); }
    bool operator==(const NoteRef& other) const
    {
        return accountId == other.accountId && relPath == other.relPath;
    }
    bool operator!=(const NoteRef& other) const { return !(*this == other); }

    static NoteRef fromKey(const QString& key);
};

class NotePopoutWindow : public QMainWindow
{
    Q_OBJECT

  public:
    NotePopoutWindow(NotesStore* store, const NoteRef& ref, int fontSizePt, FinderThemeEngine* themeEngine,
                     bool quickNoteMode = false, QWidget* parent = nullptr);

    NoteRef noteRef() const { return m_ref; }
    void syncFromStore();
    void applyTheme(const FinderThemeSpec& spec);
    void setEditorFontSize(int pt);
    void setEditorOptions(bool autoSortChecked, const QString& mathNotesMode);
    void setNoteLinkCandidates(const QList<NoteLinkCandidate>& candidates);

  signals:
    void noteSaved(const NoteRef& ref);
    void openInMainRequested(const NoteRef& ref);
    void noteLinkClicked(const QString& target);

  protected:
    void closeEvent(QCloseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

  private:
    void flushSave();
    void loadContent();

    NotesStore* m_store = nullptr;
    NoteRef m_ref;
    bool m_quickNoteMode = false;
    bool m_dirty = false;
    bool m_loading = false;
    int m_fontSizePt = 14;
    QTimer m_saveTimer;
    FinderThemeEngine* m_themeEngine = nullptr;
    FinderThemeSpec m_theme;

    QWidget* m_toolbar = nullptr;
    UnifiedChrome::TrafficLightsWidget* m_trafficLights = nullptr;
    UnifiedChrome::UnifiedTitleDragFilter* m_dragFilter = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    NotesTextEdit* m_editor = nullptr;
};

class NotesWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit NotesWindow(QWidget* parent = nullptr);
    ~NotesWindow() override;

    static NotePopoutWindow* createStandaloneQuickNoteWindow(QWidget* parent = nullptr);

  protected:
    void closeEvent(QCloseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

  private:
    enum class SidebarMode
    {
        QuickNotes,
        AccountAll,
        AccountRoot,
        AccountFolder,
        AccountTrash,
        SmartFolder,
    };

    struct SidebarSelection
    {
        SidebarMode mode = SidebarMode::AccountAll;
        QString accountId;
        QString folderPath;
        QString smartFolderId;
    };

    struct ScopedEntry
    {
        QString accountId;
        NotesStoreUtil::NoteEntry entry;
    };

    void setupMenus();
    void setupUi();
    void applyEraTheme(const FinderThemeSpec& spec);
    void applyEditorFontSize();
    void syncLocalStorePresence();
    void connectStoreSignals(NotesStore* store);

    NotesStore* storeForAccount(const QString& accountId) const;
    QList<NotesStore*> activeStores() const;
    QString defaultAccountId() const;
    QString accountDisplayName(const QString& accountId) const;
    const NotesStoreUtil::NoteEntry* findNote(const NoteRef& ref) const;
    const NotesStoreUtil::SmartFolder* findSmartFolder(const QString& id) const;
    QString currentEffectiveSortKey() const;
    NotesStoreUtil::NoteSortBy currentSortBy(bool* ascendingOut = nullptr) const;
    QList<ScopedEntry> filteredEntries() const;
    QStringList allDistinctTags() const;

    void rebuildSidebar();
    void rebuildTagsBar();
    void rebuildNotesView();
    void rebuildListView(const QList<ScopedEntry>& entries, bool trashOnly);
    void rebuildGalleryView(const QList<ScopedEntry>& entries, bool trashOnly);
    void loadNoteIntoEditor(const NoteRef& ref);
    void rebuildNoteTagsBar(const NotesStoreUtil::NoteEntry* note);
    void flushPendingSave();
    void updateToolbarState();
    void updateHeaderAndBanner(int count);

    void applyLinePrefix(const QString& prefix);
    void wrapSelection(const QString& marker);
    void refreshNoteLinkCandidates();
    void navigateToNoteLink(const QString& target);
    void promptInsertCustomTable();
    void createNewNote(const QString& forcedFolder = QString(), const QString& forcedAccount = QString());
    void openQuickNoteWindow();
    void openPopoutFor(const NoteRef& ref);
    void promptNewFolder(const QString& accountId = QString(), const QString& parentFolder = QString());
    void promptRenameFolder(const QString& accountId, const QString& oldPath);
    void promptDeleteFolder(const QString& accountId, const QString& folderPath);
    void promptSmartFolderDialog(const QString& existingId = QString());
    void deleteSmartFolder(const QString& id);
    void duplicateNote(const NoteRef& ref);
    void deleteCurrentNote();
    void deleteNote(const NoteRef& ref);
    void restoreCurrentNote();
    void restoreNote(const NoteRef& ref);
    void deleteCurrentNotePermanently();
    void deleteNotePermanently(const NoteRef& ref);
    void emptyCurrentTrash();
    void togglePinCurrent();
    void togglePinNote(const NoteRef& ref);
    void moveNote(const NoteRef& ref, const QString& targetAccountId, const QString& targetFolder);
    void showNoteContextMenu(const NoteRef& ref, const QPoint& globalPos);
    void toggleRawMarkdown(bool enabled);
    void setViewMode(bool gallery);
    void updateGalleryLayoutState();
    void setSidebarVisible(bool visible);
    void openPreferencesDialog();
    void importFromGoogleKeepDialog();
    void updateDriveBannerVisibility();

    // Attachments, Audio, Markup, PDF
    void attachImageDialog();
    void attachFileDialog();
    void createNewSketch();
    void insertWebLinkDialog();
    void handleDroppedFiles(const QList<QUrl>& urls);
    void handlePastedImage(const QImage& image);
    void handleAttachmentImported(const QString& relPath, const QString& absPath, const QString& displayName,
                                  int kindInt, bool insertAsImage);
    void openAttachment(const QString& relPath);
    void openImageMarkup(const QString& relPath);
    void rebuildAttachmentsStrip(const QString& accountId, const QString& markdown);
    void toggleAudioRecording();

    // Locked Notes
    bool ensureLockPasswordSet(QString* passwordOut);
    void lockCurrentNote();
    void removeLockCurrentNote();
    void attemptUnlockCurrentNote();
    void lockAllNotes();
    void resetLockTimer();
    void clearUnlockedMemory();

    // Export & Print
    void exportAsPdf();
    void exportAsHtml();
    void exportAsMarkdown();
    void printCurrentNote();
    void savePrefs();
    void updateDateHeaderLabel(const NotesStoreUtil::NoteEntry* note);
    QString formatModified(qint64 epoch) const;
    QString resolveThumbnailPath(const QString& accountId, const QString& firstImageRelPath) const;

    FinderThemeEngine m_themeEngine;
    FinderThemeSpec m_theme;
    NotesStore m_primaryStore;
    std::unique_ptr<NotesStore> m_oneDriveStore;
    std::unique_ptr<NotesStore> m_localStore;
    NotesStoreUtil::NotesPrefs m_prefs;

    SidebarSelection m_selection;
    QStringList m_activeTags;
    NoteRef m_currentRef;
    bool m_dirty = false;
    bool m_loadingEditor = false;
    bool m_showCreatedDate = false;
    bool m_rawMdMode = false;
    bool m_galleryEditingNote = false;
    bool m_driveBannerDismissed = false;
    bool m_syncingFromPopout = false;
    QTimer m_saveTimer;
    QTimer m_lockTimer;
    QHash<QString, QString> m_unlockedPasswords;
    QHash<QString, QString> m_unlockedContents;
    QList<NotePopoutWindow*> m_popouts;

    // Layout & chrome widgets
    QSplitter* m_splitter = nullptr;
    QWidget* m_sidebarPane = nullptr;
    QWidget* m_sidebarHeader = nullptr;
    QWidget* m_listPane = nullptr;
    QWidget* m_listHeader = nullptr;
    QWidget* m_editorPane = nullptr;
    QWidget* m_editorToolbar = nullptr;
    QFrame* m_formatCapsule = nullptr;
    QFrame* m_actionCapsule = nullptr;
    QFrame* m_driveBanner = nullptr;
    QFrame* m_trashBanner = nullptr;
    QLabel* m_trashBannerLabel = nullptr;
    QPushButton* m_emptyTrashBtn = nullptr;

    // Sidebar widgets
    QTreeWidget* m_sidebarTree = nullptr;
    QPushButton* m_sideNewFolderBtn = nullptr;
    QPushButton* m_sidebarToggleBtn = nullptr;
    QLabel* m_tagsHeaderLabel = nullptr;
    QWidget* m_tagsContainer = nullptr;
    QScrollArea* m_tagsScroll = nullptr;
    QPushButton* m_newFolderBtn = nullptr;

    // List / gallery pane widgets
    QPushButton* m_listSidebarToggleBtn = nullptr;
    QLabel* m_folderTitleLabel = nullptr;
    QLabel* m_notesCountLabel = nullptr;
    QPushButton* m_listMoreBtn = nullptr;
    QPushButton* m_galleryComposeBtn = nullptr;
    QLineEdit* m_gallerySearchEdit = nullptr;
    QStackedWidget* m_listStack = nullptr;
    QListWidget* m_notesList = nullptr;
    QScrollArea* m_galleryScroll = nullptr;
    QWidget* m_galleryGridHost = nullptr;

    // Editor toolbar controls
    QPushButton* m_backToGalleryBtn = nullptr;
    QPushButton* m_newNoteBtn = nullptr;
    QPushButton* m_aaBtn = nullptr;
    QPushButton* m_chkBtn = nullptr;
    QPushButton* m_tblBtn = nullptr;
    QPushButton* m_hlBtn = nullptr;
    QList<QPushButton*> m_formatButtons;
    QPushButton* m_attachBtn = nullptr;
    QPushButton* m_recordBtn = nullptr;
    QPushButton* m_lockBtn = nullptr;
    QPushButton* m_shareBtn = nullptr;
    QPushButton* m_moreBtn = nullptr;
    QPushButton* m_restoreBtn = nullptr;
    QPushButton* m_permDeleteBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;

    // Editor pane widgets
    QPushButton* m_metaBtn = nullptr;
    QWidget* m_noteTagsRow = nullptr;
    AudioRecorderBar* m_recorderBar = nullptr;
    QFrame* m_mathSuggestBar = nullptr;
    QLabel* m_mathSuggestLabel = nullptr;
    QStackedWidget* m_editorStack = nullptr;
    NotesTextEdit* m_richEditor = nullptr;
    QPlainTextEdit* m_rawEditor = nullptr;
    QWidget* m_lockedPage = nullptr;
    QLabel* m_lockedHintLabel = nullptr;
    QLineEdit* m_unlockPwEdit = nullptr;
    QPushButton* m_unlockBtn = nullptr;
    QLabel* m_unlockErrorLabel = nullptr;
    quint64 m_unlockRequestId = 0;
    QWidget* m_attachmentsStrip = nullptr;
    QLabel* m_emptyTitleLabel = nullptr;

    // Menu actions kept in sync
    QAction* m_viewListAct = nullptr;
    QAction* m_viewGalleryAct = nullptr;
    QAction* m_toggleSidebarAct = nullptr;
    QAction* m_toggleRawMdAct = nullptr;
};
