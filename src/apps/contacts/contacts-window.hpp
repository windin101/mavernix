// macOS Contacts-style three-pane era-themed Qt 6 window backed by Google People API v1.

#pragma once

#include <QByteArray>
#include <QList>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>

#include "contacts-api.hpp"
#include "contacts-store.hpp"
#include "finder-theme.hpp"

class QAction;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QDialog;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QToolButton;
class QVBoxLayout;
class QWidget;
class ContactsListWidget;
class ContactsSidebarListWidget;

class ContactsWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit ContactsWindow(QWidget* parent = nullptr);
    ~ContactsWindow() override;

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

  private:
    enum class SidebarFilter
    {
        AllContacts,
        Starred,
        AccountLocal,
        AccountGoogle,
        AccountMicrosoft,
        Group,
        LastImport,
        BirthdaysThisMonth,
        SmartList
    };

    void setupMenuBar();
    void setupUi();
    void applyTheme(const FinderThemeSpec& spec);
    void applyRefreshInterval();
    void syncMenuChecks();
    void saveUiState();

    void selectSidebarFilter(SidebarFilter filter, const QString& id = QString());
    void toggleListsSidebar();
    void setAltHighlightActive(bool active);
    void refreshSidebarMembershipHighlight();

    void rebuildSidebarLists();
    void rebuildContactList();
    void updateActionStates();
    void showContactDetail(const ContactsApiUtil::ContactDetail& contact);
    void populateCardIntoLayout(const ContactsApiUtil::ContactDetail& contact, QVBoxLayout* targetLayout,
                                QWidget* parentWidget, bool liveAsyncAvatar);
    void showEmptyState(const QString& title, const QString& subtitle, bool showAccountsButton);
    void resetDetailContainer();
    void copyToClipboard(const QString& text, const QString& label);
    void openInSeparateWindow(const ContactsApiUtil::ContactDetail& contact);
    void refreshPopoutWindows();

    const ContactsApiUtil::ContactDetail* findContact(const QString& resourceId) const;
    QList<ContactsApiUtil::ContactDetail> contactsForCurrentFilter() const;
    bool contactBelongsToSidebarRow(const ContactsApiUtil::ContactDetail& contact, const QString& kind,
                                    const QString& id) const;
    QString activeListDisplayName() const;

    void enterEditMode(const ContactsApiUtil::ContactDetail& contact, bool isNew);
    void cancelEditMode();
    void collectEditorDraft();
    void rebuildInlineEditor();
    void addEditorField(const QString& fieldKey);
    void commitInlineEdit();
    void promptChoosePhoto();
    void removeContactPhoto();
    void promptNewGroup();
    void promptRenameGroup(const ContactsApiUtil::ContactGroup& group);
    void deleteGroup(const ContactsApiUtil::ContactGroup& group);
    void promptNewOrEditSmartList(const QString& smartId = QString());
    void deleteSmartList(const QString& smartId);
    void promptPreferences();
    void importVCardFile();
    void exportSingleVCard(const ContactsApiUtil::ContactDetail& contact);
    void exportActiveListVCard();
    void promptFindDuplicates();
    void promptMergeWithContact(const ContactsApiUtil::ContactDetail& primary);
    void executeMergePair(const ContactsApiUtil::ContactDetail& primary,
                          const ContactsApiUtil::ContactDetail& duplicate);
    void makeMyCard(const QString& resourceId);
    void goToMyCard();
    void deleteContactWithConfirm(const ContactsApiUtil::ContactDetail& contact);

    void showContactContextMenu(const ContactsApiUtil::ContactDetail& contact, const QPoint& globalPos);
    void showGroupContextMenu(const ContactsApiUtil::ContactGroup& group, const QPoint& globalPos);
    void showSmartListContextMenu(const ContactSmartList& rule, const QPoint& globalPos);
    void showFieldContextMenu(const QString& label, const QString& value, const QString& kind,
                              const QPoint& globalPos);

    static QPixmap renderCircularAvatar(const QPixmap& photo, const QString& initials, const QString& colorHex,
                                        int size);

    ContactsClient m_client;
    ContactsStoreData m_store;
    FinderThemeEngine m_themeEngine;
    FinderThemeSpec m_theme;
    QString m_accentHex;

    SidebarFilter m_filter = SidebarFilter::AllContacts;
    QString m_selectedGroupId;
    QString m_selectedSmartId;
    QString m_activeResourceId;
    QString m_pendingSelectContactId;
    QString m_pendingSelectGroupId;
    bool m_altPressed = false;
    bool m_isApplyingUi = false;
    bool m_editMode = false;
    bool m_editIsNew = false;
    ContactsApiUtil::ContactDetail m_editDraft;
    QSet<QString> m_visibleOptionalFields;
    QByteArray m_pendingPhotoBytes;
    bool m_pendingPhotoDelete = false;
    bool m_edHasBirthday = false;
    QTimer m_refreshTimer;

    QSplitter* m_splitter = nullptr;
    QWidget* m_sidebar = nullptr;
    QWidget* m_listPane = nullptr;
    QWidget* m_detailPane = nullptr;
    QFrame* m_listHeader = nullptr;
    QFrame* m_cardToolbar = nullptr;
    QFrame* m_readOnlyBanner = nullptr;

    ContactsSidebarListWidget* m_sidebarList = nullptr;
    QPushButton* m_addListBtn = nullptr;

    QToolButton* m_sidebarToggleBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_newContactBtn = nullptr;
    ContactsListWidget* m_contactsList = nullptr;

    QPushButton* m_starBtn = nullptr;
    QPushButton* m_editBtn = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_popoutBtn = nullptr;
    QPushButton* m_cancelEditBtn = nullptr;
    QPushButton* m_addFieldBtn = nullptr;
    QPushButton* m_doneEditBtn = nullptr;
    QMenu* m_addFieldMenu = nullptr;
    QScrollArea* m_scrollArea = nullptr;
    QWidget* m_detailContainer = nullptr;
    QVBoxLayout* m_detailLayout = nullptr;
    QLabel* m_statusLabel = nullptr;

    struct LabeledRow
    {
        QComboBox* label = nullptr;
        QLineEdit* value = nullptr;
    };
    struct ImRow
    {
        QComboBox* label = nullptr;
        QLineEdit* username = nullptr;
        QComboBox* protocol = nullptr;
    };
    struct AddrRow
    {
        QComboBox* label = nullptr;
        QLineEdit* street = nullptr;
        QLineEdit* city = nullptr;
        QLineEdit* region = nullptr;
        QLineEdit* postal = nullptr;
        QLineEdit* country = nullptr;
    };

    QComboBox* m_edAccountCombo = nullptr;
    QLineEdit* m_edPrefix = nullptr;
    QLineEdit* m_edFirst = nullptr;
    QLineEdit* m_edMiddle = nullptr;
    QLineEdit* m_edLast = nullptr;
    QLineEdit* m_edSuffix = nullptr;
    QLineEdit* m_edPhoneticFirst = nullptr;
    QLineEdit* m_edPhoneticLast = nullptr;
    QLineEdit* m_edNickname = nullptr;
    QLineEdit* m_edCompany = nullptr;
    QLineEdit* m_edJobTitle = nullptr;
    QLineEdit* m_edDepartment = nullptr;
    QCheckBox* m_edIsCompany = nullptr;
    QDateEdit* m_edBirthdayDate = nullptr;
    QCheckBox* m_edBirthdayHasYear = nullptr;
    QPlainTextEdit* m_edNotes = nullptr;
    QVector<LabeledRow> m_edPhoneRows;
    QVector<LabeledRow> m_edEmailRows;
    QVector<LabeledRow> m_edUrlRows;
    QVector<LabeledRow> m_edRelationRows;
    QVector<ImRow> m_edImRows;
    QVector<AddrRow> m_edAddrRows;

    QAction* m_actPrefs = nullptr;
    QAction* m_actNewContact = nullptr;
    QAction* m_actEditCard = nullptr;
    QAction* m_actDeleteCard = nullptr;
    QAction* m_actShowLists = nullptr;
    QAction* m_actSortFirst = nullptr;
    QAction* m_actSortLast = nullptr;
    QAction* m_actDisplayFirstBefore = nullptr;
    QAction* m_actDisplayFirstAfter = nullptr;
    QAction* m_actOpenSeparate = nullptr;
    QAction* m_actToggleStar = nullptr;
    QAction* m_actMakeMyCard = nullptr;
    QAction* m_actGoToMyCard = nullptr;
    QAction* m_actImportVCard = nullptr;
    QAction* m_actExportOne = nullptr;
    QAction* m_actExportList = nullptr;
    QAction* m_actFindDuplicates = nullptr;
    QAction* m_actMergeWith = nullptr;

    struct PopoutEntry
    {
        QPointer<QDialog> dialog;
        QString resourceId;
        QVBoxLayout* layout = nullptr;
        QWidget* container = nullptr;
    };
    QList<PopoutEntry> m_popoutWindows;
};
