#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "contacts-window.hpp"
#include "contacts-vcard.hpp"
#include "google-token.hpp"
#include "window-state.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <memory>

namespace
{

QMessageBox::StandardButton askPlainQuestion(QWidget* parent, const QString& title, const QString& text)
{
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Question);
    box.setTextFormat(Qt::PlainText);
    box.setWindowTitle(title);
    box.setText(text);
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    box.setDefaultButton(QMessageBox::No);
    return static_cast<QMessageBox::StandardButton>(box.exec());
}

void showPlainWarning(QWidget* parent, const QString& title, const QString& text)
{
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setTextFormat(Qt::PlainText);
    box.setWindowTitle(title);
    box.setText(text);
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

QColor alphaColor(const QColor& base, double alpha)
{
    return finderScaledAlpha(base, alpha);
}

QString sanitizePhoneForTel(const QString& phone)
{
    QString out;
    out.reserve(phone.size());
    for (const QChar& ch : phone)
    {
        if (ch.isDigit() || ch == QLatin1Char('+') || ch == QLatin1Char('*') || ch == QLatin1Char('#'))
        {
            out.append(ch);
        }
    }
    return out;
}

void drawSmallCircleIcon(QListWidgetItem* item, const QColor& bg, const QString& glyph)
{
    if (!item) return;
    QPixmap pm(18, 18);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawEllipse(QRectF(1, 1, 16, 16));
    QFont f = p.font();
    f.setPixelSize(10);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRectF(0, 0, 18, 18), Qt::AlignCenter, glyph);
    p.end();
    item->setIcon(QIcon(pm));
}

QString smartRuleFieldLabel(ContactSmartRuleField field)
{
    switch (field)
    {
    case ContactSmartRuleField::AnyText:
        return QStringLiteral("Any field");
    case ContactSmartRuleField::Name:
        return QStringLiteral("Name");
    case ContactSmartRuleField::Company:
        return QStringLiteral("Company / Job");
    case ContactSmartRuleField::Email:
        return QStringLiteral("Email");
    case ContactSmartRuleField::Phone:
        return QStringLiteral("Phone");
    case ContactSmartRuleField::Address:
        return QStringLiteral("Address");
    case ContactSmartRuleField::Notes:
        return QStringLiteral("Notes");
    case ContactSmartRuleField::BirthdayMonth:
        return QStringLiteral("Birthday this month");
    case ContactSmartRuleField::MissingEmail:
        return QStringLiteral("Missing email");
    case ContactSmartRuleField::MissingPhone:
        return QStringLiteral("Missing phone");
    }
    return QStringLiteral("Any field");
}

QFrame* makeCardFrame(const FinderThemeSpec& spec, QWidget* parent)
{
    auto* frame = new QFrame(parent);
    frame->setFrameShape(QFrame::NoFrame);
    const bool isGlass = (spec.era == FinderEra::LiquidGlass);
    const QColor cardBg = spec.dark ? QColor(42, 42, 46) : QColor(255, 255, 255);
    frame->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border: 1px solid %2; border-radius: %3px; }")
            .arg(finderCssColor(cardBg), finderCssColor(finderScaledAlpha(spec.divider, 0.8)))
            .arg(isGlass ? 12 : 10));
    return frame;
}

constexpr const char* kMimeContact = "application/x-mavernix-contact";

QByteArray encodeContactMime(const QString& resourceId)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("resourceId"), resourceId}}).toJson(QJsonDocument::Compact);
}

bool decodeContactMime(const QMimeData* mime, QString& resourceId)
{
    if (!mime || !mime->hasFormat(QLatin1String(kMimeContact)))
    {
        return false;
    }
    resourceId = QJsonDocument::fromJson(mime->data(QLatin1String(kMimeContact)))
                     .object()
                     .value(QStringLiteral("resourceId"))
                     .toString();
    return !resourceId.isEmpty();
}

} // namespace

class ContactsListWidget : public QListWidget
{
  public:
    explicit ContactsListWidget(QWidget* parent = nullptr) : QListWidget(parent) {}

  protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            m_dragStart = event->pos();
            m_dragCandidate = itemAt(event->pos());
        }
        QListWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_dragCandidate && (event->buttons() & Qt::LeftButton) &&
            (event->pos() - m_dragStart).manhattanLength() >= QApplication::startDragDistance())
        {
            QListWidgetItem* dragged = m_dragCandidate;
            m_dragCandidate = nullptr;
            if (dragged->data(Qt::UserRole).toString() == QLatin1String("contact"))
            {
                const QString resId = dragged->data(Qt::UserRole + 1).toString();
                if (!resId.isEmpty())
                {
                    QObject* dragParent = window() ? static_cast<QObject*>(window()) : static_cast<QObject*>(this);
                    auto* drag = new QDrag(dragParent);
                    auto* mime = new QMimeData();
                    mime->setData(QLatin1String(kMimeContact), encodeContactMime(resId));
                    drag->setMimeData(mime);
                    drag->exec(Qt::CopyAction | Qt::MoveAction);
                    return;
                }
            }
        }
        QListWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        m_dragCandidate = nullptr;
        QListWidget::mouseReleaseEvent(event);
    }

  private:
    QPoint m_dragStart;
    QListWidgetItem* m_dragCandidate = nullptr;
};

class ContactsSidebarListWidget : public QListWidget
{
  public:
    explicit ContactsSidebarListWidget(QWidget* parent = nullptr) : QListWidget(parent)
    {
        setDragDropMode(QAbstractItemView::NoDragDrop);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
    }

    void setAccentColor(const QColor& c) { m_accent = c.isValid() ? c : QColor(0x00, 0x7a, 0xff); }

    std::function<void(const QString& resourceId, const QString& groupId)> onDropContactOnGroup;
    std::function<void(const QString& resourceId)> onDropContactOnStarred;

  protected:
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kMimeContact)))
        {
            event->acceptProposedAction();
        }
        else
        {
            event->ignore();
        }
    }

    void dragMoveEvent(QDragMoveEvent* event) override
    {
        if (!event->mimeData()->hasFormat(QLatin1String(kMimeContact)))
        {
            setHoverRow(-1);
            event->ignore();
            return;
        }
        QListWidgetItem* it = itemAt(event->position().toPoint());
        if (it)
        {
            const QString kind = it->data(Qt::UserRole).toString();
            if (kind == QLatin1String("group") || kind == QLatin1String("starred"))
            {
                setHoverRow(row(it));
                event->acceptProposedAction();
                return;
            }
        }
        setHoverRow(-1);
        event->ignore();
    }

    void dragLeaveEvent(QDragLeaveEvent* event) override
    {
        setHoverRow(-1);
        QListWidget::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent* event) override
    {
        QListWidgetItem* it = itemAt(event->position().toPoint());
        setHoverRow(-1);
        QString resourceId;
        if (!it || !decodeContactMime(event->mimeData(), resourceId))
        {
            event->ignore();
            return;
        }
        const QString kind = it->data(Qt::UserRole).toString();
        const QString dstId = it->data(Qt::UserRole + 1).toString();
        if (kind == QLatin1String("group"))
        {
            if (onDropContactOnGroup) onDropContactOnGroup(resourceId, dstId);
            event->acceptProposedAction();
            return;
        }
        if (kind == QLatin1String("starred"))
        {
            if (onDropContactOnStarred) onDropContactOnStarred(resourceId);
            event->acceptProposedAction();
            return;
        }
        event->ignore();
    }

    void paintEvent(QPaintEvent* event) override
    {
        QListWidget::paintEvent(event);
        if (m_hoverRow < 0) return;
        QListWidgetItem* it = item(m_hoverRow);
        if (!it) return;
        const QRect r = visualItemRect(it);
        if (!r.isValid()) return;
        QPainter p(viewport());
        p.setRenderHint(QPainter::Antialiasing, true);
        QColor fill = m_accent;
        fill.setAlphaF(0.16);
        p.setBrush(fill);
        p.setPen(QPen(m_accent, 1.5));
        p.drawRoundedRect(QRectF(r).adjusted(2, 1, -2, -1), 6.0, 6.0);
    }

  private:
    void setHoverRow(int r)
    {
        if (r != m_hoverRow)
        {
            m_hoverRow = r;
            viewport()->update();
        }
    }

    QColor m_accent{0x00, 0x7a, 0xff};
    int m_hoverRow = -1;
};

ContactsWindow::ContactsWindow(QWidget* parent)
    : QMainWindow(parent), m_client(this), m_store(ContactsStoreUtil::loadStore()),
      m_themeEngine(this), m_theme(m_themeEngine.spec()),
      m_accentHex(m_theme.accent.isValid() ? m_theme.accent.name(QColor::HexRgb) : resolveMavernixAccentHex())
{
    setWindowTitle(QStringLiteral("Contacts"));
    setMinimumSize(760, 500);
    MavernixWindowState::restoreAndAttachWindowState(this, QStringLiteral("mavernix-contacts"),
                                                     QSize(m_store.windowWidth, m_store.windowHeight));
    m_store.windowWidth = width();
    m_store.windowHeight = height();

    setupMenuBar();
    setupUi();
    applyTheme(m_theme);
    syncMenuChecks();

    qApp->installEventFilter(this);

    connect(&m_themeEngine, &FinderThemeEngine::themeChanged, this, &ContactsWindow::applyTheme);

    connect(&m_client, &ContactsClient::dataChanged, this, [this]() {
        if (!m_pendingSelectGroupId.isEmpty())
        {
            for (const auto& g : m_client.groups())
            {
                if (g.groupId == m_pendingSelectGroupId)
                {
                    m_filter = SidebarFilter::Group;
                    m_selectedGroupId = m_pendingSelectGroupId;
                    m_pendingSelectGroupId.clear();
                    break;
                }
            }
        }
        if (!m_pendingSelectContactId.isEmpty())
        {
            if (findContact(m_pendingSelectContactId))
            {
                m_activeResourceId = m_pendingSelectContactId;
                m_pendingSelectContactId.clear();
            }
        }
        m_readOnlyBanner->setVisible(m_client.isGoogleEnabled() && !m_client.hasGoogleWriteScope() &&
                                     !m_activeResourceId.isEmpty() && !ContactsApiUtil::isLocalId(m_activeResourceId) &&
                                     !ContactsApiUtil::isMicrosoftId(m_activeResourceId));
        if (m_refreshBtn) m_refreshBtn->setVisible(!m_editMode && m_client.hasCloudAccount());
        rebuildSidebarLists();
        rebuildContactList();
        refreshPopoutWindows();
        updateActionStates();
        if (!m_client.isEnabled() && m_client.contacts().isEmpty())
        {
            showEmptyState(QStringLiteral("Contacts Not Connected"),
                           QStringLiteral("Sign in with Google or Microsoft in Internet Accounts to view your contacts."), true);
        }
    });
    connect(&m_client, &ContactsClient::contactCreated, this, [this](const QString& resId) {
        m_pendingSelectContactId = resId;
    });
    connect(&m_client, &ContactsClient::groupCreated, this, [this](const QString& groupId) {
        m_pendingSelectGroupId = groupId;
    });
    connect(&m_client, &ContactsClient::statusChanged, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexRgb)));
        m_statusLabel->setText(msg);
    });
    connect(&m_client, &ContactsClient::errorOccurred, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_statusLabel->setText(msg);
        if (!m_client.isEnabled())
        {
            showEmptyState(QStringLiteral("Google Contacts Unavailable"), msg, true);
        }
    });
    connect(&m_client, &ContactsClient::loadingChanged, this, [this](bool loading) {
        m_refreshBtn->setEnabled(!loading);
        m_refreshBtn->setText(loading ? QStringLiteral("Syncing\u2026") : QStringLiteral("Refresh"));
    });

    connect(&m_refreshTimer, &QTimer::timeout, &m_client, &ContactsClient::refresh);
    applyRefreshInterval();

    m_client.refresh();
}

ContactsWindow::~ContactsWindow()
{
    qApp->removeEventFilter(this);
}

bool ContactsWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)
    {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Alt && !ke->isAutoRepeat())
        {
            setAltHighlightActive(event->type() == QEvent::KeyPress);
        }
    }
    else if (event->type() == QEvent::ApplicationDeactivate || event->type() == QEvent::WindowDeactivate)
    {
        if (m_altPressed) setAltHighlightActive(false);
    }
    return QMainWindow::eventFilter(watched, event);
}

void ContactsWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (!m_isApplyingUi && !isMaximized() && !isFullScreen())
    {
        m_store.windowWidth = width();
        m_store.windowHeight = height();
    }
}

void ContactsWindow::closeEvent(QCloseEvent* event)
{
    saveUiState();
    QMainWindow::closeEvent(event);
}

void ContactsWindow::paintEvent(QPaintEvent* event)
{
    if (!m_theme.windowTexture.isNull())
    {
        QPainter p(this);
        p.drawTiledPixmap(rect(), m_theme.windowTexture);
    }
    QMainWindow::paintEvent(event);
}

void ContactsWindow::applyRefreshInterval()
{
    m_refreshTimer.stop();
    if (m_store.refreshIntervalMinutes > 0)
    {
        m_refreshTimer.setInterval(m_store.refreshIntervalMinutes * 60 * 1000);
        m_refreshTimer.start();
    }
}

void ContactsWindow::saveUiState()
{
    if (!isMaximized() && !isFullScreen())
    {
        m_store.windowWidth = width();
        m_store.windowHeight = height();
    }
    if (m_splitter)
    {
        const auto sizes = m_splitter->sizes();
        if (sizes.size() >= 2)
        {
            if (m_store.showListsSidebar && sizes[0] >= 170) m_store.sidebarWidth = sizes[0];
            if (sizes[1] >= 210) m_store.listWidth = sizes[1];
        }
    }
    ContactsStoreUtil::saveStore(m_store);
}

void ContactsWindow::setupMenuBar()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    AppMenuBuilder::addAppMenu(bar, this, {
        QStringLiteral("Contacts"),
        QStringLiteral("Contacts — Manage Google and Microsoft contacts on Mavernix."),
        m_theme.era,
        [this]() { promptPreferences(); },
        {},
        QString(),
    });

    auto* fileMenu = bar->addMenu(QStringLiteral("File"));
    m_actNewContact = fileMenu->addAction(QStringLiteral("New Contact\u2026"));
    m_actNewContact->setShortcut(QKeySequence::New);
    connect(m_actNewContact, &QAction::triggered, this, [this]() {
        ContactsApiUtil::ContactDetail draft;
        if (m_filter == SidebarFilter::Group && !m_selectedGroupId.isEmpty())
        {
            draft.groupIds.append(m_selectedGroupId);
        }
        enterEditMode(draft, true);
    });

    auto* newListAct = fileMenu->addAction(QStringLiteral("New List\u2026"));
    newListAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    connect(newListAct, &QAction::triggered, this, &ContactsWindow::promptNewGroup);

    auto* newSmartAct = fileMenu->addAction(QStringLiteral("New Smart List\u2026"));
    connect(newSmartAct, &QAction::triggered, this, [this]() { promptNewOrEditSmartList(); });

    fileMenu->addSeparator();
    m_actImportVCard = fileMenu->addAction(QStringLiteral("Import vCard\u2026"));
    m_actImportVCard->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+I")));
    connect(m_actImportVCard, &QAction::triggered, this, &ContactsWindow::importVCardFile);

    m_actExportOne = fileMenu->addAction(QStringLiteral("Export Contact as vCard\u2026"));
    connect(m_actExportOne, &QAction::triggered, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId)) exportSingleVCard(*c);
    });

    m_actExportList = fileMenu->addAction(QStringLiteral("Export Current List as vCard\u2026"));
    connect(m_actExportList, &QAction::triggered, this, &ContactsWindow::exportActiveListVCard);

    fileMenu->addSeparator();
    auto* refreshAct = fileMenu->addAction(QStringLiteral("Refresh"));
    refreshAct->setShortcut(QKeySequence::Refresh);
    connect(refreshAct, &QAction::triggered, &m_client, &ContactsClient::refresh);

    fileMenu->addSeparator();
    auto* closeAct = fileMenu->addAction(QStringLiteral("Close Window"));
    closeAct->setShortcut(QKeySequence::Close);
    connect(closeAct, &QAction::triggered, this, &QWidget::close);

    auto* editMenu = bar->addMenu(QStringLiteral("Edit"));
    m_actEditCard = editMenu->addAction(QStringLiteral("Edit Card\u2026"));
    m_actEditCard->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    connect(m_actEditCard, &QAction::triggered, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId)) enterEditMode(*c, false);
    });

    m_actDeleteCard = editMenu->addAction(QStringLiteral("Delete Contact"));
    m_actDeleteCard->setShortcut(QKeySequence::Delete);
    connect(m_actDeleteCard, &QAction::triggered, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId)) deleteContactWithConfirm(*c);
    });

    editMenu->addSeparator();
    auto* findAct = editMenu->addAction(QStringLiteral("Find\u2026"));
    findAct->setShortcut(QKeySequence::Find);
    connect(findAct, &QAction::triggered, this, [this]() {
        m_searchEdit->setFocus();
        m_searchEdit->selectAll();
    });

    auto* viewMenu = bar->addMenu(QStringLiteral("View"));
    m_actShowLists = viewMenu->addAction(QStringLiteral("Show Lists"));
    m_actShowLists->setCheckable(true);
    m_actShowLists->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+S")));
    connect(m_actShowLists, &QAction::triggered, this, &ContactsWindow::toggleListsSidebar);

    viewMenu->addSeparator();
    auto* sortGroup = new QActionGroup(this);
    m_actSortFirst = viewMenu->addAction(QStringLiteral("Sort by First Name"));
    m_actSortFirst->setCheckable(true);
    m_actSortLast = viewMenu->addAction(QStringLiteral("Sort by Last Name"));
    m_actSortLast->setCheckable(true);
    sortGroup->addAction(m_actSortFirst);
    sortGroup->addAction(m_actSortLast);
    connect(m_actSortFirst, &QAction::triggered, this, [this]() {
        m_store.sortOrder = ContactSortOrder::FirstName;
        ContactsStoreUtil::saveStore(m_store);
        rebuildContactList();
    });
    connect(m_actSortLast, &QAction::triggered, this, [this]() {
        m_store.sortOrder = ContactSortOrder::LastName;
        ContactsStoreUtil::saveStore(m_store);
        rebuildContactList();
    });

    viewMenu->addSeparator();
    auto* dispGroup = new QActionGroup(this);
    m_actDisplayFirstBefore = viewMenu->addAction(QStringLiteral("Show First Name Before Last"));
    m_actDisplayFirstBefore->setCheckable(true);
    m_actDisplayFirstAfter = viewMenu->addAction(QStringLiteral("Show First Name Following Last"));
    m_actDisplayFirstAfter->setCheckable(true);
    dispGroup->addAction(m_actDisplayFirstBefore);
    dispGroup->addAction(m_actDisplayFirstAfter);
    connect(m_actDisplayFirstBefore, &QAction::triggered, this, [this]() {
        m_store.nameDisplay = ContactNameDisplay::FirstBeforeLast;
        ContactsStoreUtil::saveStore(m_store);
        rebuildContactList();
    });
    connect(m_actDisplayFirstAfter, &QAction::triggered, this, [this]() {
        m_store.nameDisplay = ContactNameDisplay::LastBeforeFirst;
        ContactsStoreUtil::saveStore(m_store);
        rebuildContactList();
    });

    auto* cardMenu = bar->addMenu(QStringLiteral("Card"));
    m_actOpenSeparate = cardMenu->addAction(QStringLiteral("Open in Separate Window"));
    m_actOpenSeparate->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
    connect(m_actOpenSeparate, &QAction::triggered, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId)) openInSeparateWindow(*c);
    });

    m_actToggleStar = cardMenu->addAction(QStringLiteral("Toggle Starred"));
    connect(m_actToggleStar, &QAction::triggered, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId))
        {
            m_client.setContactStarred(c->resourceId, !c->starred);
        }
    });

    cardMenu->addSeparator();
    m_actMakeMyCard = cardMenu->addAction(QStringLiteral("Make This My Card"));
    connect(m_actMakeMyCard, &QAction::triggered, this, [this]() {
        if (!m_activeResourceId.isEmpty()) makeMyCard(m_activeResourceId);
    });
    m_actGoToMyCard = cardMenu->addAction(QStringLiteral("Go to My Card"));
    connect(m_actGoToMyCard, &QAction::triggered, this, &ContactsWindow::goToMyCard);

    cardMenu->addSeparator();
    m_actFindDuplicates = cardMenu->addAction(QStringLiteral("Look for Duplicates\u2026"));
    connect(m_actFindDuplicates, &QAction::triggered, this, &ContactsWindow::promptFindDuplicates);

    m_actMergeWith = cardMenu->addAction(QStringLiteral("Merge Selected With\u2026"));
    connect(m_actMergeWith, &QAction::triggered, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId)) promptMergeWithContact(*c);
    });

    cardMenu->addSeparator();
    m_addFieldMenu = cardMenu->addMenu(QStringLiteral("Add Field"));
    auto addFieldAct = [this](const QString& label, const QString& key) {
        auto* a = m_addFieldMenu->addAction(label);
        connect(a, &QAction::triggered, this, [this, key]() { addEditorField(key); });
    };
    addFieldAct(QStringLiteral("Prefix"), QStringLiteral("prefix"));
    addFieldAct(QStringLiteral("Middle Name"), QStringLiteral("middle"));
    addFieldAct(QStringLiteral("Suffix"), QStringLiteral("suffix"));
    addFieldAct(QStringLiteral("Phonetic Name"), QStringLiteral("phonetic"));
    addFieldAct(QStringLiteral("Nickname"), QStringLiteral("nickname"));
    addFieldAct(QStringLiteral("Job Title"), QStringLiteral("jobTitle"));
    addFieldAct(QStringLiteral("Department"), QStringLiteral("department"));
    m_addFieldMenu->addSeparator();
    addFieldAct(QStringLiteral("Phone"), QStringLiteral("phone"));
    addFieldAct(QStringLiteral("Email"), QStringLiteral("email"));
    addFieldAct(QStringLiteral("URL"), QStringLiteral("url"));
    addFieldAct(QStringLiteral("Birthday"), QStringLiteral("birthday"));
    addFieldAct(QStringLiteral("Address"), QStringLiteral("address"));
    addFieldAct(QStringLiteral("Related Name"), QStringLiteral("related"));
    addFieldAct(QStringLiteral("Instant Message"), QStringLiteral("im"));

    AppMenuBuilder::addHelpMenu(bar, this, QStringLiteral("Contacts"),
                                QStringLiteral("Use Cmd+N to add a contact and Cmd+Shift+N to create a new list."));
}

void ContactsWindow::setupUi()
{
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    // --- Pane 1: Lists sidebar ---
    m_sidebar = new QWidget(m_splitter);
    m_sidebar->setObjectName(QStringLiteral("cntSidebarHost"));
    m_sidebar->setMinimumWidth(170);
    m_sidebar->setMaximumWidth(320);
    auto* sideHostOuter = new QVBoxLayout(m_sidebar);
    sideHostOuter->setContentsMargins(0, 0, 0, 0);
    sideHostOuter->setSpacing(0);
    auto* sideCard = new QFrame(m_sidebar);
    sideCard->setObjectName(QStringLiteral("cntSidebarCard"));
    sideCard->setFrameShape(QFrame::NoFrame);
    sideHostOuter->addWidget(sideCard);
    auto* sideLay = new QVBoxLayout(sideCard);
    sideLay->setContentsMargins(8, 10, 8, 8);

    auto* sbTrafficRow = new QWidget(sideCard);
    sbTrafficRow->setObjectName(QStringLiteral("unifiedSidebarTrafficRow"));
    auto* sbTrLay = new QHBoxLayout(sbTrafficRow);
    sbTrLay->setContentsMargins(2, 0, 2, 4);
    sbTrLay->setSpacing(0);
    auto* cntSbLights = new UnifiedChrome::TrafficLightsWidget(sbTrafficRow);
    cntSbLights->setObjectName(QStringLiteral("unifiedSidebarTrafficLights"));
    sbTrLay->addWidget(cntSbLights);
    sbTrLay->addStretch(1);
    sbTrafficRow->setVisible(false);
    sideLay->addWidget(sbTrafficRow);
    new UnifiedChrome::UnifiedTitleDragFilter(sbTrafficRow, this);
    sideLay->setSpacing(6);

    m_sidebarList = new ContactsSidebarListWidget(sideCard);
    m_sidebarList->setFrameShape(QFrame::NoFrame);
    m_sidebarList->setIconSize(QSize(18, 18));
    m_sidebarList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sidebarList->setTextElideMode(Qt::ElideRight);
    m_sidebarList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_sidebarList->onDropContactOnGroup = [this](const QString& resId, const QString& groupId) {
        QTimer::singleShot(0, this, [this, resId, groupId]() {
            if (!m_client.hasWriteScope())
            {
                m_statusLabel->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
                m_statusLabel->setText(QStringLiteral("Google Contacts is read-only."));
                return;
            }
            if (const auto* c = findContact(resId))
            {
                if (c->groupIds.contains(groupId))
                {
                    m_statusLabel->setStyleSheet(
                        QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexRgb)));
                    m_statusLabel->setText(QStringLiteral("Already in list."));
                    return;
                }
            }
            m_client.modifyGroupMembership(groupId, resId, true);
        });
    };
    m_sidebarList->onDropContactOnStarred = [this](const QString& resId) {
        QTimer::singleShot(0, this, [this, resId]() {
            m_client.setContactStarred(resId, true);
        });
    };
    connect(m_sidebarList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString kind = item->data(Qt::UserRole).toString();
        const QString id = item->data(Qt::UserRole + 1).toString();
        if (kind == QLatin1String("all")) selectSidebarFilter(SidebarFilter::AllContacts);
        else if (kind == QLatin1String("starred")) selectSidebarFilter(SidebarFilter::Starred);
        else if (kind == QLatin1String("account_local")) selectSidebarFilter(SidebarFilter::AccountLocal);
        else if (kind == QLatin1String("account_google")) selectSidebarFilter(SidebarFilter::AccountGoogle);
        else if (kind == QLatin1String("account_microsoft")) selectSidebarFilter(SidebarFilter::AccountMicrosoft);
        else if (kind == QLatin1String("group")) selectSidebarFilter(SidebarFilter::Group, id);
        else if (kind == QLatin1String("lastImport")) selectSidebarFilter(SidebarFilter::LastImport);
        else if (kind == QLatin1String("birthdays")) selectSidebarFilter(SidebarFilter::BirthdaysThisMonth);
        else if (kind == QLatin1String("smart")) selectSidebarFilter(SidebarFilter::SmartList, id);
    });
    connect(m_sidebarList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_sidebarList->itemAt(pos);
        if (!item) return;
        const QString kind = item->data(Qt::UserRole).toString();
        const QString id = item->data(Qt::UserRole + 1).toString();
        const QPoint gp = m_sidebarList->viewport()->mapToGlobal(pos);
        if (kind == QLatin1String("group"))
        {
            for (const auto& g : m_client.groups())
            {
                if (g.groupId == id)
                {
                    showGroupContextMenu(g, gp);
                    break;
                }
            }
        }
        else if (kind == QLatin1String("smart"))
        {
            for (const auto& sl : m_store.smartLists)
            {
                if (sl.id == id)
                {
                    showSmartListContextMenu(sl, gp);
                    break;
                }
            }
        }
    });
    sideLay->addWidget(m_sidebarList, 1);

    auto* footRow = new QHBoxLayout();
    footRow->setContentsMargins(4, 0, 4, 0);
    m_addListBtn = new QPushButton(QStringLiteral("+ Add List"), m_sidebar);
    m_addListBtn->setFlat(true);
    connect(m_addListBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        menu.setStyleSheet(finderMenuStylesheet(m_theme));
        auto* gAct = menu.addAction(QStringLiteral("New List\u2026"));
        auto* sAct = menu.addAction(QStringLiteral("New Smart List\u2026"));
        QAction* picked = menu.exec(m_addListBtn->mapToGlobal(QPoint(0, -52)));
        if (picked == gAct) promptNewGroup();
        else if (picked == sAct) promptNewOrEditSmartList();
    });
    footRow->addWidget(m_addListBtn);
    footRow->addStretch();
    sideLay->addLayout(footRow);

    // --- Pane 2: Middle contact list (with search directly above) ---
    m_listPane = new QWidget(m_splitter);
    m_listPane->setObjectName(QStringLiteral("cntListPane"));
    m_listPane->setMinimumWidth(220);
    m_listPane->setMaximumWidth(400);
    auto* listLay = new QVBoxLayout(m_listPane);
    listLay->setContentsMargins(0, 0, 0, 0);
    listLay->setSpacing(0);

    m_listHeader = new QFrame(m_listPane);
    auto* lhCol = new QVBoxLayout(m_listHeader);
    lhCol->setContentsMargins(10, 8, 10, 8);
    lhCol->setSpacing(6);

    auto* topCtrlRow = new QHBoxLayout();
    topCtrlRow->setSpacing(6);
    auto* cntLights = new UnifiedChrome::TrafficLightsWidget(m_listHeader);
    cntLights->setObjectName(QStringLiteral("unifiedToolbarTrafficLights"));
    topCtrlRow->addWidget(cntLights);
    new UnifiedChrome::UnifiedTitleDragFilter(m_listHeader, this);
    m_sidebarToggleBtn = new QToolButton(m_listHeader);
    m_sidebarToggleBtn->setText(QStringLiteral("Lists"));
    m_sidebarToggleBtn->setCheckable(true);
    m_sidebarToggleBtn->setChecked(m_store.showListsSidebar);
    connect(m_sidebarToggleBtn, &QToolButton::clicked, this, &ContactsWindow::toggleListsSidebar);
    topCtrlRow->addWidget(m_sidebarToggleBtn);
    topCtrlRow->addStretch();

    m_newContactBtn = new QPushButton(QStringLiteral("+"), m_listHeader);
    m_newContactBtn->setObjectName(QStringLiteral("cntIconBtn"));
    m_newContactBtn->setFixedSize(28, 26);
    m_newContactBtn->setToolTip(QStringLiteral("New Contact (Ctrl+N)"));
    connect(m_newContactBtn, &QPushButton::clicked, this, [this]() {
        ContactsApiUtil::ContactDetail draft;
        if (m_filter == SidebarFilter::Group && !m_selectedGroupId.isEmpty())
        {
            draft.groupIds.append(m_selectedGroupId);
        }
        enterEditMode(draft, true);
    });
    topCtrlRow->addWidget(m_newContactBtn);
    lhCol->addLayout(topCtrlRow);

    m_searchEdit = new QLineEdit(m_listHeader);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search All Contacts"));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &ContactsWindow::rebuildContactList);
    lhCol->addWidget(m_searchEdit);
    listLay->addWidget(m_listHeader);

    m_contactsList = new ContactsListWidget(m_listPane);
    m_contactsList->setFrameShape(QFrame::NoFrame);
    m_contactsList->setIconSize(QSize(30, 30));
    m_contactsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_contactsList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_contactsList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* current, QListWidgetItem*) {
                if (!current || current->data(Qt::UserRole).toString() != QLatin1String("contact")) return;
                const QString resId = current->data(Qt::UserRole + 1).toString();
                if (const auto* c = findContact(resId))
                {
                    if (m_editMode)
                    {
                        m_editMode = false;
                        m_editIsNew = false;
                        m_pendingPhotoBytes.clear();
                        m_pendingPhotoDelete = false;
                    }
                    showContactDetail(*c);
                    updateActionStates();
                    if (m_altPressed) refreshSidebarMembershipHighlight();
                }
            });
    connect(m_contactsList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item || item->data(Qt::UserRole).toString() != QLatin1String("contact")) return;
        if (const auto* c = findContact(item->data(Qt::UserRole + 1).toString()))
        {
            openInSeparateWindow(*c);
        }
    });
    connect(m_contactsList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_contactsList->itemAt(pos);
        if (!item || item->data(Qt::UserRole).toString() != QLatin1String("contact")) return;
        if (const auto* c = findContact(item->data(Qt::UserRole + 1).toString()))
        {
            m_activeResourceId = c->resourceId;
            updateActionStates();
            showContactContextMenu(*c, m_contactsList->viewport()->mapToGlobal(pos));
        }
    });
    listLay->addWidget(m_contactsList, 1);

    // --- Pane 3: Right detail card ---
    m_detailPane = new QWidget(m_splitter);
    m_detailPane->setObjectName(QStringLiteral("cntDetailPane"));
    auto* rightLay = new QVBoxLayout(m_detailPane);
    rightLay->setContentsMargins(0, 0, 0, 6);
    rightLay->setSpacing(0);

    m_readOnlyBanner = new QFrame(m_detailPane);
    m_readOnlyBanner->setVisible(false);
    auto* bannerLay = new QHBoxLayout(m_readOnlyBanner);
    bannerLay->setContentsMargins(14, 7, 14, 7);
    auto* bannerLbl = new QLabel(
        QStringLiteral("Google Contacts is read-only \u2014 reconnect Google in Internet Accounts to create or edit contacts."),
        m_readOnlyBanner);
    bannerLbl->setWordWrap(true);
    bannerLbl->setTextFormat(Qt::PlainText);
    auto* bannerBtn = new QPushButton(QStringLiteral("Internet Accounts\u2026"), m_readOnlyBanner);
    connect(bannerBtn, &QPushButton::clicked, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });
    bannerLay->addWidget(bannerLbl, 1);
    bannerLay->addWidget(bannerBtn);
    rightLay->addWidget(m_readOnlyBanner);

    m_cardToolbar = new QFrame(m_detailPane);
    auto* ctb = new QHBoxLayout(m_cardToolbar);
    ctb->setContentsMargins(14, 8, 14, 8);
    ctb->setSpacing(6);

    m_popoutBtn = new QPushButton(QStringLiteral("Pop Out"), m_cardToolbar);
    m_popoutBtn->setEnabled(false);
    connect(m_popoutBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId)) openInSeparateWindow(*c);
    });
    ctb->addWidget(m_popoutBtn);
    ctb->addStretch();

    m_starBtn = new QPushButton(QStringLiteral("\u2606"), m_cardToolbar);
    m_starBtn->setObjectName(QStringLiteral("cntIconBtn"));
    m_starBtn->setFixedSize(28, 26);
    m_starBtn->setToolTip(QStringLiteral("Toggle Starred"));
    m_starBtn->setEnabled(false);
    connect(m_starBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId))
        {
            m_client.setContactStarred(c->resourceId, !c->starred);
        }
    });
    ctb->addWidget(m_starBtn);

    m_editBtn = new QPushButton(QStringLiteral("Edit"), m_cardToolbar);
    m_editBtn->setEnabled(false);
    connect(m_editBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* c = findContact(m_activeResourceId)) enterEditMode(*c, false);
    });
    ctb->addWidget(m_editBtn);

    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), m_cardToolbar);
    m_refreshBtn->setVisible(m_client.hasCloudAccount());
    connect(m_refreshBtn, &QPushButton::clicked, &m_client, &ContactsClient::refresh);
    ctb->addWidget(m_refreshBtn);

    m_cancelEditBtn = new QPushButton(QStringLiteral("Cancel"), m_cardToolbar);
    m_cancelEditBtn->setVisible(false);
    connect(m_cancelEditBtn, &QPushButton::clicked, this, &ContactsWindow::cancelEditMode);
    ctb->addWidget(m_cancelEditBtn);

    m_addFieldBtn = new QPushButton(QStringLiteral("+ Add Field"), m_cardToolbar);
    m_addFieldBtn->setVisible(false);
    connect(m_addFieldBtn, &QPushButton::clicked, this, [this]() {
        if (m_addFieldMenu)
        {
            m_addFieldMenu->setStyleSheet(finderMenuStylesheet(m_theme));
            m_addFieldMenu->exec(m_addFieldBtn->mapToGlobal(QPoint(0, m_addFieldBtn->height())));
        }
    });
    ctb->addWidget(m_addFieldBtn);

    m_doneEditBtn = new QPushButton(QStringLiteral("Done"), m_cardToolbar);
    m_doneEditBtn->setVisible(false);
    connect(m_doneEditBtn, &QPushButton::clicked, this, &ContactsWindow::commitInlineEdit);
    ctb->addWidget(m_doneEditBtn);
    rightLay->addWidget(m_cardToolbar);

    m_scrollArea = new QScrollArea(m_detailPane);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    rightLay->addWidget(m_scrollArea, 1);

    m_statusLabel = new QLabel(QStringLiteral("Loading contacts\u2026"), m_detailPane);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setContentsMargins(18, 4, 18, 0);
    rightLay->addWidget(m_statusLabel);

    m_splitter->addWidget(m_sidebar);
    m_splitter->addWidget(m_listPane);
    m_splitter->addWidget(m_detailPane);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 0);
    m_splitter->setStretchFactor(2, 1);
    const int remW = qMax(420, m_store.windowWidth - m_store.sidebarWidth - m_store.listWidth);
    m_splitter->setSizes({m_store.sidebarWidth, m_store.listWidth, remW});
    m_sidebar->setVisible(m_store.showListsSidebar);

    setCentralWidget(m_splitter);
    rebuildSidebarLists();
    showEmptyState(QStringLiteral("No Contact Selected"),
                   QStringLiteral("Select a contact from the list to view details."), false);
}

void ContactsWindow::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    if (qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    UnifiedChrome::configureUnifiedSurface(this, spec);
    const bool showSbLights = spec.unifiedChrome && m_store.showListsSidebar && (spec.buttonSide == QLatin1String("left"));
    const bool showTbLights = spec.unifiedChrome && !showSbLights;
    if (auto* row = findChild<QWidget*>(QStringLiteral("unifiedSidebarTrafficRow")))
    {
        row->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedSidebarTrafficLights")))
    {
        lights->setTheme(spec);
        lights->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedToolbarTrafficLights")))
    {
        lights->setTheme(spec);
        lights->setVisible(showTbLights);
    }
    for (auto* df : findChildren<UnifiedChrome::UnifiedTitleDragFilter*>())
    {
        df->setEnabled(spec.unifiedChrome);
        df->setDoubleClickAction(spec.titleDoubleClick);
    }
    m_accentHex = spec.accent.isValid() ? spec.accent.name(QColor::HexRgb) : resolveMavernixAccentHex();

    QPalette pal = palette();
    pal.setColor(QPalette::Window, spec.windowBg);
    pal.setColor(QPalette::WindowText, spec.textColor);
    pal.setColor(QPalette::Base, spec.contentBg);
    pal.setColor(QPalette::AlternateBase, spec.altRowBg);
    pal.setColor(QPalette::Text, spec.textColor);
    pal.setColor(QPalette::Button, spec.buttonBg);
    pal.setColor(QPalette::ButtonText, spec.textColor);
    pal.setColor(QPalette::Highlight, spec.accent);
    pal.setColor(QPalette::HighlightedText, spec.highlightText);
    setPalette(pal);

    const bool isGlass = (spec.era == FinderEra::LiquidGlass);
    const QString divCss = finderCssColor(spec.divider);
    const QString sbBg = spec.windowTexture.isNull() ? finderCssColor(spec.sidebarBg) : QStringLiteral("transparent");
    const QString mainWinBg = isGlass ? finderCssColor(spec.contentBg) : finderCssColor(spec.windowBg);
    setStyleSheet(finderMenuStylesheet(spec) +
                  QStringLiteral("QMainWindow { background-color: %1; }"
                                 "QMenuBar { background-color: %2; color: %3; border-bottom: %4; }"
                                 "QMenuBar::item:selected { background-color: %5; color: %6; }"
                                 "QSplitter::handle { background-color: %7; width: %8px; }")
                      .arg(mainWinBg,
                           finderCssColor(spec.toolbarTop),
                           finderCssColor(spec.textColor),
                           isGlass ? QStringLiteral("none") : QStringLiteral("1px solid %1").arg(divCss),
                           finderCssColor(spec.menuHighlightBg),
                           finderCssColor(spec.menuHighlightText),
                           isGlass ? QStringLiteral("transparent") : divCss)
                      .arg(isGlass ? 4 : 1));

    if (auto* hostOuter = qobject_cast<QVBoxLayout*>(m_sidebar->layout()))
    {
        hostOuter->setContentsMargins(isGlass ? 8 : 0, isGlass ? 8 : 0, isGlass ? 4 : 0, isGlass ? 8 : 0);
    }
    m_sidebar->setStyleSheet(
        QStringLiteral("QWidget#cntSidebarHost { background-color: %1; }"
                       "QFrame#cntSidebarCard { background-color: %2; border: %3; border-radius: %4px; }"
                       "QWidget { color: %5; }")
            .arg(isGlass ? finderCssColor(spec.contentBg) : QStringLiteral("transparent"),
                 sbBg,
                 isGlass ? QStringLiteral("1px solid %1").arg(divCss) : QStringLiteral("none"))
            .arg(isGlass ? 12 : 0)
            .arg(finderCssColor(spec.sidebarText)));
    m_sidebarList->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background: transparent; }"
                       "QListWidget::item { padding: 5px 8px; border-radius: %1px; color: %2; }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128,128,128,0.14); }"
                       "QListWidget::item:selected { background-color: %3; color: %4; }")
            .arg(isGlass ? 8 : 6)
            .arg(finderCssColor(spec.sidebarText), m_accentHex, finderCssColor(spec.highlightText)));
    m_addListBtn->setStyleSheet(
        QStringLiteral("QPushButton { text-align: left; padding: 3px 6px; color: %1; border: none; background: transparent; }"
                       "QPushButton:hover { color: %2; }")
            .arg(finderCssColor(spec.sidebarMuted), finderCssColor(spec.sidebarText)));

    const QString btnQss =
        QStringLiteral("QPushButton, QToolButton { background-color: %1; color: %2; border: 1px solid %3; "
                       "border-radius: %4px; padding: 4px 10px; }"
                       "QPushButton#cntIconBtn { padding: 0px; min-width: 26px; }"
                       "QPushButton:hover, QToolButton:hover { background-color: %5; }"
                       "QPushButton:checked, QToolButton:checked { background-color: %6; color: %7; border-color: %6; }")
            .arg(finderCssColor(spec.buttonBg),
                 finderCssColor(spec.textColor),
                 finderCssColor(spec.buttonBorder))
            .arg(spec.controlRadius)
            .arg(finderCssColor(spec.buttonHover), m_accentHex, finderCssColor(spec.highlightText));

    const QString tbBg = isGlass
                             ? finderCssColor(spec.contentBg)
                             : QStringLiteral("qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2)")
                                   .arg(finderCssColor(spec.toolbarTop), finderCssColor(spec.toolbarBottom));
    const QString tbBorder = isGlass ? QStringLiteral("none")
                                     : QStringLiteral("1px solid %1").arg(finderCssColor(spec.toolbarBorder));

    m_listPane->setStyleSheet(QStringLiteral("QWidget#cntListPane { background-color: %1; }").arg(finderCssColor(spec.contentBg)));
    m_listHeader->setStyleSheet(
        QStringLiteral("QFrame { background: %1; border-bottom: %2; }").arg(tbBg, tbBorder) + btnQss);
    m_searchEdit->setStyleSheet(
        QStringLiteral("QLineEdit { background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px; padding: 3px 10px; }")
            .arg(finderCssColor(spec.searchBg), finderCssColor(spec.textColor),
                 finderCssColor(spec.searchBorder))
            .arg(spec.controlRadius));
    m_contactsList->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background-color: %1; padding: 2px 4px; }"
                       "QListWidget::item { padding: 5px 8px; border-radius: %2px; color: %3; }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128,128,128,0.12); }"
                       "QListWidget::item:selected { background-color: %4; color: %5; }")
            .arg(finderCssColor(spec.contentBg))
            .arg(isGlass ? 8 : 6)
            .arg(finderCssColor(spec.textColor), m_accentHex, finderCssColor(spec.highlightText)));

    m_detailPane->setStyleSheet(QStringLiteral("QWidget#cntDetailPane { background-color: %1; }").arg(finderCssColor(spec.contentBg)));
    m_cardToolbar->setStyleSheet(
        QStringLiteral("QFrame { background: %1; border-bottom: %2; }").arg(tbBg, tbBorder) + btnQss);
    m_readOnlyBanner->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border-bottom: 1px solid %2; }"
                       "QLabel { color: %3; font-size: 12px; background: transparent; border: none; }"
                       "QPushButton { background-color: %4; color: %3; border: 1px solid %5; border-radius: %6px; padding: 3px 10px; }")
            .arg(spec.dark ? QStringLiteral("#3a2e16") : QStringLiteral("#fff4d6"),
                 divCss,
                 finderCssColor(spec.textColor),
                 finderCssColor(spec.buttonBg),
                 finderCssColor(spec.buttonBorder))
            .arg(isGlass ? 10 : 5));
    m_scrollArea->setStyleSheet(QStringLiteral("QScrollArea { background-color: %1; border: none; }")
                                    .arg(finderCssColor(spec.contentBg)));
    m_statusLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px;").arg(finderCssColor(spec.mutedText)));

    const bool modern = (spec.era == FinderEra::BigSur || spec.era == FinderEra::LiquidGlass);
    if (m_actPrefs) m_actPrefs->setText(modern ? QStringLiteral("Settings\u2026") : QStringLiteral("Preferences\u2026"));

    m_sidebarList->setAccentColor(QColor(m_accentHex));
    m_doneEditBtn->setStyleSheet(
        QStringLiteral("QPushButton { background-color: %1; color: %2; border: none; "
                       "border-radius: %3px; padding: 4px 14px; font-weight: 600; }")
            .arg(m_accentHex, spec.highlightText.name(QColor::HexRgb))
            .arg(spec.controlRadius));

    if (m_editMode)
    {
        collectEditorDraft();
        rebuildSidebarLists();
        rebuildContactList();
        rebuildInlineEditor();
    }
    else
    {
        rebuildSidebarLists();
        rebuildContactList();
    }
    refreshPopoutWindows();
    update();
}

void ContactsWindow::syncMenuChecks()
{
    m_isApplyingUi = true;
    m_actShowLists->setChecked(m_store.showListsSidebar);
    m_sidebarToggleBtn->setChecked(m_store.showListsSidebar);
    m_actSortFirst->setChecked(m_store.sortOrder == ContactSortOrder::FirstName);
    m_actSortLast->setChecked(m_store.sortOrder == ContactSortOrder::LastName);
    m_actDisplayFirstBefore->setChecked(m_store.nameDisplay == ContactNameDisplay::FirstBeforeLast);
    m_actDisplayFirstAfter->setChecked(m_store.nameDisplay == ContactNameDisplay::LastBeforeFirst);
    m_isApplyingUi = false;
}

void ContactsWindow::selectSidebarFilter(SidebarFilter filter, const QString& id)
{
    if (m_editMode) cancelEditMode();
    m_filter = filter;
    if (filter == SidebarFilter::Group) m_selectedGroupId = id;
    else if (filter == SidebarFilter::SmartList) m_selectedSmartId = id;
    m_searchEdit->setPlaceholderText(QStringLiteral("Search %1").arg(activeListDisplayName()));
    rebuildSidebarLists();
    rebuildContactList();
}

void ContactsWindow::toggleListsSidebar()
{
    m_store.showListsSidebar = !m_store.showListsSidebar;
    m_sidebar->setVisible(m_store.showListsSidebar);
    const bool showSbLights = m_theme.unifiedChrome && m_store.showListsSidebar && (m_theme.buttonSide == QLatin1String("left"));
    const bool showTbLights = m_theme.unifiedChrome && !showSbLights;
    if (auto* row = findChild<QWidget*>(QStringLiteral("unifiedSidebarTrafficRow")))
    {
        row->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedSidebarTrafficLights")))
    {
        lights->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedToolbarTrafficLights")))
    {
        lights->setVisible(showTbLights);
    }
    syncMenuChecks();
    ContactsStoreUtil::saveStore(m_store);
}

void ContactsWindow::setAltHighlightActive(bool active)
{
    if (m_altPressed == active) return;
    m_altPressed = active;
    refreshSidebarMembershipHighlight();
}

bool ContactsWindow::contactBelongsToSidebarRow(const ContactsApiUtil::ContactDetail& contact, const QString& kind,
                                                const QString& id) const
{
    if (kind == QLatin1String("all")) return true;
    if (kind == QLatin1String("starred")) return contact.starred;
    if (kind == QLatin1String("group")) return contact.groupIds.contains(id);
    if (kind == QLatin1String("lastImport")) return m_store.lastImportIds.contains(contact.resourceId);
    if (kind == QLatin1String("birthdays")) return contact.birthdayMonth == QDate::currentDate().month();
    if (kind == QLatin1String("smart"))
    {
        for (const auto& sl : m_store.smartLists)
        {
            if (sl.id == id) return ContactsStoreUtil::matchesSmartList(contact, sl, QDate::currentDate());
        }
    }
    return false;
}

void ContactsWindow::refreshSidebarMembershipHighlight()
{
    const auto* active = (m_altPressed && !m_activeResourceId.isEmpty()) ? findContact(m_activeResourceId) : nullptr;
    const QColor hiBg = alphaColor(QColor(0x00, 0x7a, 0xff), m_theme.dark ? 0.35 : 0.22);
    for (int i = 0; i < m_sidebarList->count(); ++i)
    {
        QListWidgetItem* it = m_sidebarList->item(i);
        if (!it) continue;
        const QString kind = it->data(Qt::UserRole).toString();
        if (kind == QLatin1String("header")) continue;
        const QString id = it->data(Qt::UserRole + 1).toString();
        if (active && contactBelongsToSidebarRow(*active, kind, id))
        {
            it->setBackground(hiBg);
        }
        else
        {
            it->setBackground(QBrush());
        }
    }
}

QString ContactsWindow::activeListDisplayName() const
{
    switch (m_filter)
    {
    case SidebarFilter::AllContacts:
        return QStringLiteral("All Contacts");
    case SidebarFilter::Starred:
        return QStringLiteral("Starred");
    case SidebarFilter::AccountLocal:
        return QStringLiteral("On My Mac");
    case SidebarFilter::AccountGoogle:
        return QStringLiteral("Google");
    case SidebarFilter::AccountMicrosoft:
        return QStringLiteral("Microsoft");
    case SidebarFilter::LastImport:
        return QStringLiteral("Last Import");
    case SidebarFilter::BirthdaysThisMonth:
        return QStringLiteral("Birthdays");
    case SidebarFilter::Group:
        for (const auto& g : m_client.groups())
        {
            if (g.groupId == m_selectedGroupId) return g.name;
        }
        return QStringLiteral("List");
    case SidebarFilter::SmartList:
        for (const auto& sl : m_store.smartLists)
        {
            if (sl.id == m_selectedSmartId) return sl.name;
        }
        return QStringLiteral("Smart List");
    }
    return QStringLiteral("Contacts");
}

void ContactsWindow::rebuildSidebarLists()
{
    const QSignalBlocker blocker(m_sidebarList);
    m_sidebarList->clear();

    auto addHeader = [this](const QString& text) {
        auto* h = new QListWidgetItem(text, m_sidebarList);
        h->setFlags(Qt::NoItemFlags);
        h->setData(Qt::UserRole, QStringLiteral("header"));
        QFont f = h->font();
        f.setPixelSize(10);
        f.setBold(true);
        h->setFont(f);
        h->setForeground(m_theme.sidebarMuted);
    };

    auto addRow = [this](const QString& text, const QString& kind, const QString& id, const QColor& badgeColor,
                         const QString& glyph, bool selected) {
        auto* it = new QListWidgetItem(text, m_sidebarList);
        it->setData(Qt::UserRole, kind);
        it->setData(Qt::UserRole + 1, id);
        drawSmallCircleIcon(it, badgeColor, glyph);
        if (selected) it->setSelected(true);
        return it;
    };

    const auto& all = m_client.contacts();
    int starredCount = 0;
    int bdayCount = 0;
    int localCount = 0;
    int googleCount = 0;
    int msCount = 0;
    const int thisMonth = QDate::currentDate().month();
    for (const auto& c : all)
    {
        if (c.starred) ++starredCount;
        if (c.birthdayMonth == thisMonth) ++bdayCount;
        if (c.provider == ContactsApiUtil::ContactProvider::Local) ++localCount;
        else if (c.provider == ContactsApiUtil::ContactProvider::Microsoft) ++msCount;
        else ++googleCount;
    }

    addRow(QStringLiteral("All Contacts   (%1)").arg(all.size()), QStringLiteral("all"), QString(),
           QColor(m_accentHex), QStringLiteral("A"), m_filter == SidebarFilter::AllContacts);
    addRow(QStringLiteral("Starred   (%1)").arg(starredCount), QStringLiteral("starred"), QString(),
           QColor(0xff, 0x9f, 0x0a), QStringLiteral("\u2605"), m_filter == SidebarFilter::Starred);

    bool hasLocalGroups = false;
    bool hasGoogleGroups = false;
    bool hasMsGroups = false;
    for (const auto& g : m_client.groups())
    {
        if (g.provider == ContactsApiUtil::ContactProvider::Local) hasLocalGroups = true;
        else if (g.provider == ContactsApiUtil::ContactProvider::Microsoft) hasMsGroups = true;
        else hasGoogleGroups = true;
    }

    addHeader(QStringLiteral("ON MY MAC"));
    addRow(QStringLiteral("All On My Mac   (%1)").arg(localCount), QStringLiteral("account_local"), QString(),
           QColor(0x63, 0x63, 0x66), QStringLiteral("L"), m_filter == SidebarFilter::AccountLocal);
    if (hasLocalGroups)
    {
        for (const auto& g : m_client.groups())
        {
            if (g.provider != ContactsApiUtil::ContactProvider::Local) continue;
            int cnt = 0;
            for (const auto& c : all) if (c.groupIds.contains(g.groupId)) ++cnt;
            addRow(QStringLiteral("%1   (%2)").arg(g.name).arg(cnt), QStringLiteral("group"), g.groupId,
                   QColor(0x58, 0x56, 0xd6), g.name.left(1).toUpper(),
                   m_filter == SidebarFilter::Group && m_selectedGroupId == g.groupId);
        }
    }

    if (m_client.isGoogleEnabled() || googleCount > 0 || hasGoogleGroups)
    {
        addHeader(QStringLiteral("GOOGLE"));
        addRow(QStringLiteral("All Google   (%1)").arg(googleCount), QStringLiteral("account_google"), QString(),
               QColor(0x42, 0x85, 0xf4), QStringLiteral("G"), m_filter == SidebarFilter::AccountGoogle);
        for (const auto& g : m_client.groups())
        {
            if (g.provider != ContactsApiUtil::ContactProvider::Google) continue;
            int cnt = 0;
            for (const auto& c : all)
            {
                if (c.groupIds.contains(g.groupId)) ++cnt;
            }
            addRow(QStringLiteral("%1   (%2)").arg(g.name).arg(cnt), QStringLiteral("group"), g.groupId,
                   QColor(0x58, 0x56, 0xd6), g.name.left(1).toUpper(),
                   m_filter == SidebarFilter::Group && m_selectedGroupId == g.groupId);
        }
    }

    if (m_client.isMicrosoftEnabled() || msCount > 0 || hasMsGroups)
    {
        addHeader(QStringLiteral("MICROSOFT"));
        addRow(QStringLiteral("All Microsoft   (%1)").arg(msCount), QStringLiteral("account_microsoft"), QString(),
               QColor(0x00, 0x78, 0xd4), QStringLiteral("M"), m_filter == SidebarFilter::AccountMicrosoft);
        for (const auto& g : m_client.groups())
        {
            if (g.provider != ContactsApiUtil::ContactProvider::Microsoft) continue;
            int cnt = 0;
            for (const auto& c : all)
            {
                if (c.groupIds.contains(g.groupId)) ++cnt;
            }
            addRow(QStringLiteral("%1   (%2)").arg(g.name).arg(cnt), QStringLiteral("group"), g.groupId,
                   QColor(0x00, 0xa4, 0xef), g.name.left(1).toUpper(),
                   m_filter == SidebarFilter::Group && m_selectedGroupId == g.groupId);
        }
    }

    addHeader(QStringLiteral("SMART LISTS"));
    if (!m_store.lastImportIds.isEmpty())
    {
        int cnt = 0;
        for (const auto& c : all)
        {
            if (m_store.lastImportIds.contains(c.resourceId)) ++cnt;
        }
        addRow(QStringLiteral("Last Import   (%1)").arg(cnt), QStringLiteral("lastImport"), QString(),
               QColor(0x34, 0xc7, 0x59), QStringLiteral("\u21E9"), m_filter == SidebarFilter::LastImport);
    }
    addRow(QStringLiteral("Birthdays This Month   (%1)").arg(bdayCount), QStringLiteral("birthdays"), QString(),
           QColor(0xff, 0x2d, 0x55), QStringLiteral("\u2665"), m_filter == SidebarFilter::BirthdaysThisMonth);

    const QDate today = QDate::currentDate();
    for (const auto& sl : m_store.smartLists)
    {
        int cnt = 0;
        for (const auto& c : all)
        {
            if (ContactsStoreUtil::matchesSmartList(c, sl, today)) ++cnt;
        }
        addRow(QStringLiteral("%1   (%2)").arg(sl.name).arg(cnt), QStringLiteral("smart"), sl.id,
               QColor(0x30, 0xb0, 0xc7), QStringLiteral("\u2699"),
               m_filter == SidebarFilter::SmartList && m_selectedSmartId == sl.id);
    }

    refreshSidebarMembershipHighlight();
}

const ContactsApiUtil::ContactDetail* ContactsWindow::findContact(const QString& resourceId) const
{
    if (resourceId.isEmpty()) return nullptr;
    for (const auto& c : m_client.contacts())
    {
        if (c.resourceId == resourceId) return &c;
    }
    return nullptr;
}

QList<ContactsApiUtil::ContactDetail> ContactsWindow::contactsForCurrentFilter() const
{
    QList<ContactsApiUtil::ContactDetail> scoped;
    const QDate today = QDate::currentDate();
    for (const auto& c : m_client.contacts())
    {
        bool keep = false;
        switch (m_filter)
        {
        case SidebarFilter::AllContacts:
            keep = true;
            break;
        case SidebarFilter::Starred:
            keep = c.starred;
            break;
        case SidebarFilter::AccountLocal:
            keep = (c.provider == ContactsApiUtil::ContactProvider::Local);
            break;
        case SidebarFilter::AccountGoogle:
            keep = (c.provider == ContactsApiUtil::ContactProvider::Google);
            break;
        case SidebarFilter::AccountMicrosoft:
            keep = (c.provider == ContactsApiUtil::ContactProvider::Microsoft);
            break;
        case SidebarFilter::Group:
            keep = c.groupIds.contains(m_selectedGroupId);
            break;
        case SidebarFilter::LastImport:
            keep = m_store.lastImportIds.contains(c.resourceId);
            break;
        case SidebarFilter::BirthdaysThisMonth:
            keep = (c.birthdayMonth == today.month());
            break;
        case SidebarFilter::SmartList:
            for (const auto& sl : m_store.smartLists)
            {
                if (sl.id == m_selectedSmartId)
                {
                    keep = ContactsStoreUtil::matchesSmartList(c, sl, today);
                    break;
                }
            }
            break;
        }
        if (keep) scoped.append(c);
    }

    auto filtered = ContactsApiUtil::filterContacts(scoped, m_searchEdit->text(), false);
    const bool byLast = (m_store.sortOrder == ContactSortOrder::LastName);
    std::sort(filtered.begin(), filtered.end(), [byLast](const auto& a, const auto& b) {
        const QString ka = ContactsApiUtil::sortKey(a, byLast);
        const QString kb = ContactsApiUtil::sortKey(b, byLast);
        if (ka != kb) return ka < kb;
        return a.resourceId < b.resourceId;
    });
    return filtered;
}

void ContactsWindow::rebuildContactList()
{
    const auto filtered = contactsForCurrentFilter();
    const bool byLast = (m_store.sortOrder == ContactSortOrder::LastName);
    const bool firstBefore = (m_store.nameDisplay == ContactNameDisplay::FirstBeforeLast);

    const QSignalBlocker blocker(m_contactsList);
    m_contactsList->clear();
    int restoreRow = -1;
    int firstContactRow = -1;
    QString lastLetter;

    for (const auto& c : filtered)
    {
        const QString letter = ContactsApiUtil::sectionLetter(c, byLast);
        if (letter != lastLetter)
        {
            lastLetter = letter;
            auto* hdr = new QListWidgetItem(letter, m_contactsList);
            hdr->setFlags(Qt::NoItemFlags);
            hdr->setData(Qt::UserRole, QStringLiteral("section"));
            QFont hf = hdr->font();
            hf.setPixelSize(11);
            hf.setBold(true);
            hdr->setFont(hf);
            hdr->setForeground(m_theme.mutedText);
        }

        QString text = ContactsApiUtil::formatDisplayName(c, firstBefore);
        if (c.resourceId == m_store.myCardResourceId) text += QStringLiteral("\nMy Card");
        else if (c.starred) text += QStringLiteral("  \u2605");

        auto* item = new QListWidgetItem(text, m_contactsList);
        item->setData(Qt::UserRole, QStringLiteral("contact"));
        item->setData(Qt::UserRole + 1, c.resourceId);
        item->setIcon(QIcon(renderCircularAvatar(QPixmap(), c.initials, c.color, 30)));
        const int r = m_contactsList->count() - 1;
        if (firstContactRow < 0) firstContactRow = r;
        if (!m_activeResourceId.isEmpty() && c.resourceId == m_activeResourceId) restoreRow = r;

        if (!c.photoUrl.isEmpty())
        {
            QPointer<QListWidget> safeList(m_contactsList);
            const QString resId = c.resourceId;
            const QString initials = c.initials;
            const QString colorHex = c.color;
            m_client.fetchPhoto(c.photoUrl, c.provider, [safeList, resId, initials, colorHex](const QPixmap& pix) {
                if (!safeList || pix.isNull()) return;
                for (int i = 0; i < safeList->count(); ++i)
                {
                    QListWidgetItem* it = safeList->item(i);
                    if (it && it->data(Qt::UserRole).toString() == QLatin1String("contact") &&
                        it->data(Qt::UserRole + 1).toString() == resId)
                    {
                        it->setIcon(QIcon(renderCircularAvatar(pix, initials, colorHex, 30)));
                        break;
                    }
                }
            });
        }
    }

    if (filtered.isEmpty())
    {
        if (!m_editMode)
        {
            m_activeResourceId.clear();
            updateActionStates();
            if (m_client.isEnabled())
            {
                showEmptyState(QStringLiteral("No Contacts"),
                               QStringLiteral("No contacts match the current list or search."), false);
            }
        }
        return;
    }

    const int targetRow = (restoreRow >= 0) ? restoreRow : firstContactRow;
    if (targetRow >= 0)
    {
        m_contactsList->setCurrentRow(targetRow);
        if (!m_editMode)
        {
            const QString resId = m_contactsList->item(targetRow)->data(Qt::UserRole + 1).toString();
            if (const auto* c = findContact(resId))
            {
                showContactDetail(*c);
            }
        }
    }
    updateActionStates();
    if (m_altPressed) refreshSidebarMembershipHighlight();
}

void ContactsWindow::updateActionStates()
{
    const auto* c = findContact(m_activeResourceId);
    const bool has = (c != nullptr);
    const bool writable = m_client.hasWriteScope();

    m_popoutBtn->setVisible(!m_editMode);
    m_starBtn->setVisible(!m_editMode);
    m_editBtn->setVisible(!m_editMode);
    m_refreshBtn->setVisible(!m_editMode && m_client.hasCloudAccount());
    m_cancelEditBtn->setVisible(m_editMode);
    m_addFieldBtn->setVisible(m_editMode);
    m_doneEditBtn->setVisible(m_editMode);

    m_starBtn->setEnabled(has && writable);
    m_starBtn->setText((has && c->starred) ? QStringLiteral("\u2605") : QStringLiteral("\u2606"));
    m_editBtn->setEnabled(has && writable);
    m_popoutBtn->setEnabled(has);
    m_newContactBtn->setEnabled(writable);
    if (m_actNewContact) m_actNewContact->setEnabled(writable);
    if (m_actEditCard) m_actEditCard->setEnabled(has && writable && !m_editMode);
    if (m_actDeleteCard) m_actDeleteCard->setEnabled(has && writable);
    if (m_actOpenSeparate) m_actOpenSeparate->setEnabled(has);
    if (m_actToggleStar) m_actToggleStar->setEnabled(has && writable);
    if (m_actMakeMyCard) m_actMakeMyCard->setEnabled(has);
    if (m_actGoToMyCard) m_actGoToMyCard->setEnabled(!m_store.myCardResourceId.isEmpty() && findContact(m_store.myCardResourceId) != nullptr);
    if (m_actImportVCard) m_actImportVCard->setEnabled(writable);
    if (m_actExportOne) m_actExportOne->setEnabled(has);
    if (m_actExportList) m_actExportList->setEnabled(!m_client.contacts().isEmpty());
    if (m_actFindDuplicates) m_actFindDuplicates->setEnabled(writable && m_client.contacts().size() >= 2);
    if (m_actMergeWith) m_actMergeWith->setEnabled(writable && has && m_client.contacts().size() >= 2);
    if (m_addFieldMenu) m_addFieldMenu->setEnabled(writable && (m_editMode || has));
}

void ContactsWindow::resetDetailContainer()
{
    if (QWidget* old = m_scrollArea->takeWidget()) old->deleteLater();
    m_detailContainer = new QWidget(m_scrollArea);
    m_detailContainer->setObjectName(QStringLiteral("cntDetailContainer"));
    m_detailContainer->setStyleSheet(QStringLiteral("QWidget#cntDetailContainer { background-color: %1; }").arg(m_theme.contentBg.name(QColor::HexRgb)));
    m_detailLayout = new QVBoxLayout(m_detailContainer);
    m_detailLayout->setContentsMargins(24, 20, 24, 22);
    m_detailLayout->setSpacing(14);
    m_scrollArea->setWidget(m_detailContainer);
}

void ContactsWindow::showEmptyState(const QString& title, const QString& subtitle, bool showAccountsButton)
{
    resetDetailContainer();
    m_detailLayout->addStretch();

    auto* titleLabel = new QLabel(title, m_detailContainer);
    titleLabel->setTextFormat(Qt::PlainText);
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600; color: %1;")
                                  .arg(m_theme.textColor.name(QColor::HexRgb)));
    m_detailLayout->addWidget(titleLabel);

    auto* subLabel = new QLabel(subtitle, m_detailContainer);
    subLabel->setTextFormat(Qt::PlainText);
    subLabel->setAlignment(Qt::AlignCenter);
    subLabel->setWordWrap(true);
    subLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 13px;").arg(m_theme.mutedText.name(QColor::HexRgb)));
    m_detailLayout->addWidget(subLabel);

    if (showAccountsButton)
    {
        auto* btn = new QPushButton(QStringLiteral("Open Internet Accounts\u2026"), m_detailContainer);
        connect(btn, &QPushButton::clicked, this, []() {
            QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
        });
        m_detailLayout->addWidget(btn, 0, Qt::AlignCenter);
    }
    m_detailLayout->addStretch();
}

QPixmap ContactsWindow::renderCircularAvatar(const QPixmap& photo, const QString& initials, const QString& colorHex,
                                             int size)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    painter.setClipPath(clip);

    if (!photo.isNull())
    {
        const QPixmap scaled = photo.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int sx = (scaled.width() - size) / 2;
        const int sy = (scaled.height() - size) / 2;
        painter.drawPixmap(0, 0, scaled, sx, sy, size, size);
    }
    else
    {
        painter.fillRect(0, 0, size, size, QColor(colorHex));
        QFont f = painter.font();
        f.setPixelSize(qMax(10, size * 38 / 100));
        f.setWeight(QFont::Bold);
        painter.setFont(f);
        painter.setPen(Qt::white);
        painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, initials);
    }
    return out;
}

void ContactsWindow::copyToClipboard(const QString& text, const QString& label)
{
    if (QClipboard* cb = QApplication::clipboard()) cb->setText(text);
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexRgb)));
    m_statusLabel->setText(QStringLiteral("Copied %1 to clipboard.").arg(label));
}

void ContactsWindow::showContactDetail(const ContactsApiUtil::ContactDetail& contact)
{
    m_activeResourceId = contact.resourceId;
    resetDetailContainer();
    populateCardIntoLayout(contact, m_detailLayout, m_detailContainer, true);
}

void ContactsWindow::populateCardIntoLayout(const ContactsApiUtil::ContactDetail& contact, QVBoxLayout* targetLayout,
                                            QWidget* parentWidget, bool liveAsyncAvatar)
{
    const bool isGlass = (m_theme.era == FinderEra::LiquidGlass);
    const bool posterEra = (m_theme.era == FinderEra::BigSur || isGlass);
    const QColor tint = QColor(contact.color);
    const int avatarSize = isGlass ? 104 : (posterEra ? 88 : 72);

    auto* avatarLabel = new QLabel(parentWidget);
    avatarLabel->setFixedSize(avatarSize, avatarSize);
    avatarLabel->setPixmap(renderCircularAvatar(QPixmap(), contact.initials, contact.color, avatarSize));

    if (!contact.photoUrl.isEmpty())
    {
        const QString expectedId = contact.resourceId;
        const QString initials = contact.initials;
        const QString colorHex = contact.color;
        QPointer<QLabel> safeAvatar(avatarLabel);
        m_client.fetchPhoto(contact.photoUrl, contact.provider, [this, safeAvatar, expectedId, initials, colorHex, avatarSize, liveAsyncAvatar](const QPixmap& pix) {
            if (!safeAvatar || pix.isNull()) return;
            if (liveAsyncAvatar && m_activeResourceId != expectedId) return;
            safeAvatar->setPixmap(renderCircularAvatar(pix, initials, colorHex, avatarSize));
        });
    }

    const QString displayTitle =
        ContactsApiUtil::formatDisplayName(contact, m_store.nameDisplay == ContactNameDisplay::FirstBeforeLast) +
        (contact.starred ? QStringLiteral("  \u2605") : QString());

    QStringList subParts;
    if (!contact.nickname.isEmpty()) subParts.append(QStringLiteral("\u201C%1\u201D").arg(contact.nickname));
    if (!contact.jobTitle.isEmpty()) subParts.append(contact.jobTitle);
    if (!contact.department.isEmpty()) subParts.append(contact.department);
    if (!contact.organization.isEmpty() && !contact.isCompany) subParts.append(contact.organization);

    const QString primaryEmail = !contact.typedEmails.isEmpty() ? contact.typedEmails.first().value
                                 : (!contact.emails.isEmpty() ? contact.emails.first() : QString());
    const QString primaryPhone = !contact.typedPhones.isEmpty() ? contact.typedPhones.first().value
                                 : (!contact.phones.isEmpty() ? contact.phones.first() : QString());
    const QString primaryAddr = !contact.typedAddresses.isEmpty() ? contact.typedAddresses.first().formatted
                                : (!contact.addresses.isEmpty() ? contact.addresses.first() : QString());
    const QString primaryUrl = !contact.urls.isEmpty() ? contact.urls.first().value : QString();

    auto buildQuickActions = [&](QWidget* host) {
        auto* row = new QHBoxLayout();
        row->setSpacing(isGlass ? 10 : 8);
        const QString btnCss = isGlass
                                   ? QStringLiteral(
                                         "QPushButton { background-color: rgba(255,255,255,0.22); color: #ffffff; "
                                         "border: 1px solid rgba(255,255,255,0.34); border-radius: 19px; "
                                         "min-width: 38px; min-height: 36px; padding: 0px 10px; font-weight: 600; font-size: 11px; }"
                                         "QPushButton:hover { background-color: rgba(255,255,255,0.34); }"
                                         "QPushButton:disabled { color: rgba(255,255,255,0.45); background-color: rgba(255,255,255,0.10); border-color: rgba(255,255,255,0.18); }")
                                   : QStringLiteral(
                                         "QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
                                         "border-radius: %4px; padding: 5px 12px; font-weight: 600; }"
                                         "QPushButton:hover { background-color: %5; }"
                                         "QPushButton:disabled { color: %6; }")
                                         .arg(finderCssColor(m_theme.buttonBg),
                                              finderCssColor(m_theme.textColor),
                                              finderCssColor(m_theme.buttonBorder))
                                         .arg(qMin(m_theme.controlRadius + 2, 10))
                                         .arg(finderCssColor(m_theme.buttonHover),
                                              finderCssColor(m_theme.mutedText));

        auto* mailBtn = new QPushButton(QStringLiteral("Mail"), host);
        mailBtn->setStyleSheet(btnCss);
        mailBtn->setEnabled(!primaryEmail.isEmpty());
        connect(mailBtn, &QPushButton::clicked, host, [primaryEmail]() {
            const QUrl u = buildSafeMailtoUrl(primaryEmail);
            if (u.isValid()) QDesktopServices::openUrl(u);
        });

        auto* callBtn = new QPushButton(QStringLiteral("Call"), host);
        callBtn->setStyleSheet(btnCss);
        callBtn->setEnabled(!primaryPhone.isEmpty());
        connect(callBtn, &QPushButton::clicked, host, [this, primaryPhone]() {
            const QString clean = sanitizePhoneForTel(primaryPhone);
            if (!clean.isEmpty())
            {
                QDesktopServices::openUrl(QUrl(QStringLiteral("tel:%1").arg(clean)));
            }
            copyToClipboard(primaryPhone, QStringLiteral("phone number"));
        });

        auto* mapBtn = new QPushButton(QStringLiteral("Map"), host);
        mapBtn->setStyleSheet(btnCss);
        const QString mapUrl = ContactsStoreUtil::buildMapsSearchUrl(primaryAddr);
        mapBtn->setEnabled(!mapUrl.isEmpty());
        connect(mapBtn, &QPushButton::clicked, host, [mapUrl]() {
            const QUrl u(mapUrl);
            if (isSafeHttpsUrl(u)) QDesktopServices::openUrl(u);
        });

        auto* webBtn = new QPushButton(QStringLiteral("Website"), host);
        webBtn->setStyleSheet(btnCss);
        const QUrl safeWeb(primaryUrl, QUrl::StrictMode);
        webBtn->setEnabled(isSafeHttpUrl(safeWeb));
        connect(webBtn, &QPushButton::clicked, host, [safeWeb]() {
            if (isSafeHttpUrl(safeWeb)) QDesktopServices::openUrl(safeWeb);
        });

        auto* vcardBtn = new QPushButton(QStringLiteral("vCard"), host);
        vcardBtn->setStyleSheet(btnCss);
        const ContactsApiUtil::ContactDetail cardCopy = contact;
        connect(vcardBtn, &QPushButton::clicked, host, [this, cardCopy]() { exportSingleVCard(cardCopy); });

        if (posterEra) row->addStretch();
        row->addWidget(mailBtn);
        row->addWidget(callBtn);
        row->addWidget(mapBtn);
        row->addWidget(webBtn);
        row->addWidget(vcardBtn);
        row->addStretch();
        return row;
    };

    QVBoxLayout* cardsHostLayout = targetLayout;
    QWidget* cardsParent = parentWidget;

    if (isGlass)
    {
        QColor base = tint.isValid() ? tint : QColor(0x0a, 0x84, 0xff);
        if (base.lightness() > 145)
        {
            base = base.darker(145);
        }
        auto* glassBackdrop = new QFrame(parentWidget);
        glassBackdrop->setObjectName(QStringLiteral("cntGlassBackdrop"));
        glassBackdrop->setStyleSheet(
            QStringLiteral("QFrame#cntGlassBackdrop { background: qlineargradient(x1:0,y1:0,x2:0.25,y2:1,stop:0 %1,stop:1 %2); "
                           "border: none; border-radius: 16px; }")
                .arg(base.lighter(112).name(QColor::HexRgb),
                     base.darker(128).name(QColor::HexRgb)));
        auto* gLay = new QVBoxLayout(glassBackdrop);
        gLay->setContentsMargins(22, 26, 22, 22);
        gLay->setSpacing(10);

        gLay->addWidget(avatarLabel, 0, Qt::AlignCenter);

        auto* nameLabel = new QLabel(displayTitle, glassBackdrop);
        nameLabel->setTextFormat(Qt::PlainText);
        nameLabel->setAlignment(Qt::AlignCenter);
        nameLabel->setWordWrap(true);
        nameLabel->setStyleSheet(QStringLiteral("font-size: 26px; font-weight: 700; color: #ffffff; background: transparent; border: none;"));
        gLay->addWidget(nameLabel);

        if (!subParts.isEmpty())
        {
            auto* subLabel = new QLabel(subParts.join(QStringLiteral(" \u00B7 ")), glassBackdrop);
            subLabel->setTextFormat(Qt::PlainText);
            subLabel->setAlignment(Qt::AlignCenter);
            subLabel->setWordWrap(true);
            subLabel->setStyleSheet(QStringLiteral("color: rgba(255,255,255,0.86); font-size: 13px; background: transparent; border: none;"));
            gLay->addWidget(subLabel);
        }
        if (contact.resourceId == m_store.myCardResourceId)
        {
            auto* myLbl = new QLabel(QStringLiteral("My Card"), glassBackdrop);
            myLbl->setTextFormat(Qt::PlainText);
            myLbl->setAlignment(Qt::AlignCenter);
            myLbl->setStyleSheet(QStringLiteral("color: rgba(255,255,255,0.92); font-size: 11px; font-weight: 700; background: transparent; border: none;"));
            gLay->addWidget(myLbl);
        }
        gLay->addSpacing(6);
        gLay->addLayout(buildQuickActions(glassBackdrop));
        gLay->addSpacing(6);

        targetLayout->addWidget(glassBackdrop);
        cardsHostLayout = gLay;
        cardsParent = glassBackdrop;
    }
    else if (posterEra)
    {
        auto* poster = new QFrame(parentWidget);
        poster->setStyleSheet(
            QStringLiteral("QFrame { background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2); "
                           "border: 1px solid %3; border-radius: 14px; }")
                .arg(finderCssColor(alphaColor(tint, m_theme.dark ? 0.42 : 0.22)),
                     finderCssColor(alphaColor(tint, m_theme.dark ? 0.16 : 0.06)),
                     finderCssColor(finderScaledAlpha(m_theme.divider, 0.7))));
        auto* pLay = new QVBoxLayout(poster);
        pLay->setContentsMargins(18, 22, 18, 18);
        pLay->setSpacing(6);
        pLay->addWidget(avatarLabel, 0, Qt::AlignCenter);

        auto* nameLabel = new QLabel(displayTitle, poster);
        nameLabel->setTextFormat(Qt::PlainText);
        nameLabel->setAlignment(Qt::AlignCenter);
        nameLabel->setWordWrap(true);
        nameLabel->setStyleSheet(QStringLiteral("font-size: 24px; font-weight: 700; color: %1; background: transparent; border: none;")
                                     .arg(finderCssColor(m_theme.textColor)));
        pLay->addWidget(nameLabel);

        if (!subParts.isEmpty())
        {
            auto* subLabel = new QLabel(subParts.join(QStringLiteral(" \u00B7 ")), poster);
            subLabel->setTextFormat(Qt::PlainText);
            subLabel->setAlignment(Qt::AlignCenter);
            subLabel->setWordWrap(true);
            subLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; background: transparent; border: none;")
                                        .arg(finderCssColor(m_theme.mutedText)));
            pLay->addWidget(subLabel);
        }
        if (contact.resourceId == m_store.myCardResourceId)
        {
            auto* myLbl = new QLabel(QStringLiteral("My Card"), poster);
            myLbl->setTextFormat(Qt::PlainText);
            myLbl->setAlignment(Qt::AlignCenter);
            myLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; font-weight: 700; background: transparent; border: none;")
                                     .arg(m_accentHex));
            pLay->addWidget(myLbl);
        }
        pLay->addSpacing(6);
        pLay->addLayout(buildQuickActions(poster));
        targetLayout->addWidget(poster);
    }
    else
    {
        auto* headerRow = new QHBoxLayout();
        headerRow->setSpacing(16);
        headerRow->addWidget(avatarLabel);
        auto* nameCol = new QVBoxLayout();
        nameCol->setSpacing(3);
        nameCol->addStretch();
        auto* nameLabel = new QLabel(displayTitle, parentWidget);
        nameLabel->setTextFormat(Qt::PlainText);
        nameLabel->setWordWrap(true);
        nameLabel->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700; color: %1; background: transparent;")
                                     .arg(finderCssColor(m_theme.textColor)));
        nameCol->addWidget(nameLabel);
        if (!subParts.isEmpty())
        {
            auto* subLabel = new QLabel(subParts.join(QStringLiteral(" \u00B7 ")), parentWidget);
            subLabel->setTextFormat(Qt::PlainText);
            subLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; background: transparent;")
                                        .arg(finderCssColor(m_theme.mutedText)));
            nameCol->addWidget(subLabel);
        }
        nameCol->addStretch();
        headerRow->addLayout(nameCol, 1);
        targetLayout->addLayout(headerRow);
        targetLayout->addLayout(buildQuickActions(parentWidget));
    }

    auto addLabeledCard = [this, isGlass, cardsHostLayout, cardsParent](
                              const QString& heading, const QList<ContactsApiUtil::LabeledValue>& entries,
                              const QString& kind) {
        if (entries.isEmpty()) return;
        QFrame* card = nullptr;
        if (isGlass)
        {
            card = new QFrame(cardsParent);
            card->setFrameShape(QFrame::NoFrame);
            card->setStyleSheet(
                QStringLiteral("QFrame { background-color: rgba(255,255,255,0.18); border: none; border-radius: 14px; }"));
        }
        else
        {
            card = makeCardFrame(m_theme, cardsParent);
        }
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(6);

        auto* hLbl = new QLabel(heading.toUpper(), card);
        hLbl->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; color: %1; background: transparent; border: none;")
                                .arg(isGlass ? QStringLiteral("rgba(255,255,255,0.78)") : finderCssColor(m_theme.mutedText)));
        cl->addWidget(hLbl);

        for (const auto& lv : entries)
        {
            auto* row = new QHBoxLayout();
            row->setSpacing(10);

            auto* lblBtn = new QPushButton(lv.label, card);
            lblBtn->setFlat(true);
            lblBtn->setCursor(Qt::PointingHandCursor);
            lblBtn->setMinimumWidth(78);
            lblBtn->setStyleSheet(
                QStringLiteral("QPushButton { color: %1; font-size: 12px; font-weight: 600; text-align: right; "
                               "border: none; background: transparent; padding: 2px 4px; }"
                               "QPushButton:hover { color: %2; }")
                    .arg(isGlass ? QStringLiteral("rgba(255,255,255,0.88)") : m_accentHex,
                         isGlass ? QStringLiteral("#ffffff") : finderCssColor(m_theme.textColor)));
            connect(lblBtn, &QPushButton::clicked, card, [this, lblBtn, heading, lv, kind]() {
                showFieldContextMenu(heading, lv.value, kind, lblBtn->mapToGlobal(QPoint(0, lblBtn->height())));
            });
            row->addWidget(lblBtn, 0, Qt::AlignTop);

            auto* valLbl = new QLabel(lv.value, card);
            valLbl->setTextFormat(Qt::PlainText);
            valLbl->setWordWrap(true);
            valLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            valLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; background: transparent; border: none;")
                                      .arg(isGlass ? QStringLiteral("#ffffff") : finderCssColor(m_theme.textColor)));
            row->addWidget(valLbl, 1);
            cl->addLayout(row);
        }
        cardsHostLayout->addWidget(card);
    };

    addLabeledCard(QStringLiteral("Phone"), contact.typedPhones, QStringLiteral("phone"));
    addLabeledCard(QStringLiteral("Email"), contact.typedEmails, QStringLiteral("email"));
    addLabeledCard(QStringLiteral("URL"), contact.urls, QStringLiteral("url"));

    if (!contact.birthday.isEmpty())
    {
        addLabeledCard(QStringLiteral("Birthday"), {{QStringLiteral("birthday"), contact.birthday}},
                       QStringLiteral("text"));
    }

    if (!contact.typedAddresses.isEmpty())
    {
        QList<ContactsApiUtil::LabeledValue> addrs;
        for (const auto& pa : contact.typedAddresses)
        {
            addrs.append({pa.label, pa.formatted});
        }
        addLabeledCard(QStringLiteral("Address"), addrs, QStringLiteral("address"));
    }

    addLabeledCard(QStringLiteral("Related Names"), contact.relatedNames, QStringLiteral("text"));

    if (!contact.imHandles.isEmpty())
    {
        QList<ContactsApiUtil::LabeledValue> ims;
        for (const auto& im : contact.imHandles)
        {
            const QString val = im.protocol.isEmpty() ? im.username
                                                      : QStringLiteral("%1 (%2)").arg(im.username, im.protocol);
            ims.append({im.label, val});
        }
        addLabeledCard(QStringLiteral("Instant Messages"), ims, QStringLiteral("text"));
    }

    if (!contact.notes.isEmpty())
    {
        addLabeledCard(QStringLiteral("Notes"), {{QStringLiteral("note"), contact.notes}}, QStringLiteral("text"));
    }

    targetLayout->addStretch();
}

void ContactsWindow::openInSeparateWindow(const ContactsApiUtil::ContactDetail& contact)
{
    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    dlg->setWindowTitle(ContactsApiUtil::formatDisplayName(contact, m_store.nameDisplay == ContactNameDisplay::FirstBeforeLast));
    dlg->resize(440, 560);
    dlg->setStyleSheet(finderDialogStylesheet(m_theme));

    auto* outer = new QVBoxLayout(dlg);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea(dlg);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* container = new QWidget(scroll);
    container->setObjectName(QStringLiteral("cntPopoutContainer"));
    container->setStyleSheet(QStringLiteral("QWidget#cntPopoutContainer { background-color: %1; }").arg(m_theme.contentBg.name(QColor::HexRgb)));
    auto* lay = new QVBoxLayout(container);
    lay->setContentsMargins(18, 18, 18, 18);
    lay->setSpacing(12);
    populateCardIntoLayout(contact, lay, container, false);
    scroll->setWidget(container);
    outer->addWidget(scroll);

    m_popoutWindows.append({dlg, contact.resourceId, lay, container});
    dlg->show();
}

void ContactsWindow::refreshPopoutWindows()
{
    for (int i = m_popoutWindows.size() - 1; i >= 0; --i)
    {
        auto& entry = m_popoutWindows[i];
        if (!entry.dialog)
        {
            m_popoutWindows.removeAt(i);
            continue;
        }
        const auto* c = findContact(entry.resourceId);
        if (!c)
        {
            entry.dialog->close();
            m_popoutWindows.removeAt(i);
            continue;
        }
        entry.dialog->setStyleSheet(finderDialogStylesheet(m_theme));
        entry.container->setObjectName(QStringLiteral("cntPopoutContainer"));
        entry.container->setStyleSheet(
            QStringLiteral("QWidget#cntPopoutContainer { background-color: %1; }").arg(m_theme.contentBg.name(QColor::HexRgb)));
        while (QLayoutItem* item = entry.layout->takeAt(0))
        {
            if (QWidget* w = item->widget()) w->deleteLater();
            else if (QLayout* l = item->layout()) l->deleteLater();
            delete item;
        }
        populateCardIntoLayout(*c, entry.layout, entry.container, false);
    }
}

void ContactsWindow::enterEditMode(const ContactsApiUtil::ContactDetail& existing, bool isNew)
{
    if (!m_client.hasWriteScope())
    {
        QMessageBox::information(
            this, QStringLiteral("Read-Only Google Contacts"),
            QStringLiteral("Reconnect your Google account in Internet Accounts to grant Contacts write access."));
        return;
    }

    m_editMode = true;
    m_editIsNew = isNew;
    m_editDraft = existing;
    m_pendingPhotoBytes.clear();
    m_pendingPhotoDelete = false;
    m_visibleOptionalFields.clear();

    if (!existing.honorificPrefix.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("prefix"));
    if (!existing.middleName.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("middle"));
    if (!existing.honorificSuffix.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("suffix"));
    if (!existing.phoneticGivenName.isEmpty() || !existing.phoneticFamilyName.isEmpty())
        m_visibleOptionalFields.insert(QStringLiteral("phonetic"));
    if (!existing.nickname.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("nickname"));
    if (!existing.jobTitle.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("jobTitle"));
    if (!existing.department.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("department"));
    if (!existing.urls.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("url"));
    if (!existing.typedAddresses.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("address"));
    if (!existing.relatedNames.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("related"));
    if (!existing.imHandles.isEmpty()) m_visibleOptionalFields.insert(QStringLiteral("im"));

    m_edHasBirthday = (existing.birthdayMonth >= 1 && existing.birthdayDay >= 1);
    if (m_edHasBirthday) m_visibleOptionalFields.insert(QStringLiteral("birthday"));

    if (isNew)
    {
        if (m_filter == SidebarFilter::AccountMicrosoft ||
            (m_filter == SidebarFilter::Group && ContactsApiUtil::isMicrosoftId(m_selectedGroupId)))
        {
            m_editDraft.provider = ContactsApiUtil::ContactProvider::Microsoft;
        }
        else if (m_client.isGoogleEnabled() && m_client.hasGoogleWriteScope())
        {
            m_editDraft.provider = ContactsApiUtil::ContactProvider::Google;
        }
        else if (m_client.isMicrosoftEnabled())
        {
            m_editDraft.provider = ContactsApiUtil::ContactProvider::Microsoft;
        }
        for (const QString& f : m_store.defaultTemplateFields)
        {
            m_visibleOptionalFields.insert(f);
        }
    }
    if (m_editDraft.typedPhones.isEmpty())
    {
        m_editDraft.typedPhones.append({QStringLiteral("mobile"), QString()});
    }
    if (m_editDraft.typedEmails.isEmpty())
    {
        m_editDraft.typedEmails.append({QStringLiteral("home"), QString()});
    }

    updateActionStates();
    rebuildInlineEditor();
}

void ContactsWindow::cancelEditMode()
{
    m_editMode = false;
    m_editIsNew = false;
    m_pendingPhotoBytes.clear();
    m_pendingPhotoDelete = false;
    m_edAccountCombo = nullptr;
    m_edPrefix = m_edFirst = m_edMiddle = m_edLast = m_edSuffix = nullptr;
    m_edPhoneticFirst = m_edPhoneticLast = m_edNickname = nullptr;
    m_edCompany = m_edJobTitle = m_edDepartment = nullptr;
    m_edIsCompany = nullptr;
    m_edBirthdayDate = nullptr;
    m_edBirthdayHasYear = nullptr;
    m_edNotes = nullptr;
    m_edPhoneRows.clear();
    m_edEmailRows.clear();
    m_edUrlRows.clear();
    m_edRelationRows.clear();
    m_edImRows.clear();
    m_edAddrRows.clear();

    updateActionStates();
    if (const auto* c = findContact(m_activeResourceId))
    {
        showContactDetail(*c);
    }
    else
    {
        showEmptyState(QStringLiteral("No Contact Selected"),
                       QStringLiteral("Select a contact from the list to view details."), false);
    }
}

void ContactsWindow::addEditorField(const QString& fieldKey)
{
    if (!m_editMode)
    {
        const auto* c = findContact(m_activeResourceId);
        if (!c) return;
        enterEditMode(*c, false);
        if (!m_editMode) return;
    }
    collectEditorDraft();
    m_visibleOptionalFields.insert(fieldKey);
    if (fieldKey == QLatin1String("phone")) m_editDraft.typedPhones.append({QStringLiteral("mobile"), QString()});
    else if (fieldKey == QLatin1String("email")) m_editDraft.typedEmails.append({QStringLiteral("work"), QString()});
    else if (fieldKey == QLatin1String("url")) m_editDraft.urls.append({QStringLiteral("home page"), QString()});
    else if (fieldKey == QLatin1String("related")) m_editDraft.relatedNames.append({QStringLiteral("friend"), QString()});
    else if (fieldKey == QLatin1String("im")) m_editDraft.imHandles.append({QStringLiteral("home"), QStringLiteral("jabber"), QString()});
    else if (fieldKey == QLatin1String("address"))
    {
        ContactsApiUtil::PostalAddress pa;
        pa.label = QStringLiteral("home");
        m_editDraft.typedAddresses.append(pa);
    }
    else if (fieldKey == QLatin1String("birthday"))
    {
        m_edHasBirthday = true;
        if (m_editDraft.birthdayMonth < 1 || m_editDraft.birthdayDay < 1)
        {
            const QDate today = QDate::currentDate();
            m_editDraft.birthdayYear = today.year() - 30;
            m_editDraft.birthdayMonth = today.month();
            m_editDraft.birthdayDay = today.day();
        }
    }
    rebuildInlineEditor();
}

void ContactsWindow::promptChoosePhoto()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Choose Contact Photo"), QString(),
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        QMessageBox::warning(this, QStringLiteral("Photo Error"), QStringLiteral("Could not read selected file."));
        return;
    }
    constexpr qint64 kMaxPhotoBytes = 4 * 1024 * 1024;
    const QByteArray bytes = file.read(kMaxPhotoBytes + 1);
    if (bytes.size() > kMaxPhotoBytes)
    {
        showPlainWarning(this, QStringLiteral("Photo Too Large"),
                         QStringLiteral("Please choose an image smaller than 4 MB."));
        return;
    }
    collectEditorDraft();
    m_pendingPhotoBytes = bytes;
    m_pendingPhotoDelete = false;
    rebuildInlineEditor();
}

void ContactsWindow::removeContactPhoto()
{
    collectEditorDraft();
    m_pendingPhotoBytes.clear();
    m_pendingPhotoDelete = true;
    rebuildInlineEditor();
}

void ContactsWindow::collectEditorDraft()
{
    if (!m_editMode) return;
    if (m_edAccountCombo)
    {
        m_editDraft.provider =
            static_cast<ContactsApiUtil::ContactProvider>(m_edAccountCombo->currentData().toInt());
    }
    if (m_edPrefix) m_editDraft.honorificPrefix = m_edPrefix->text().trimmed();
    if (m_edFirst) m_editDraft.givenName = m_edFirst->text().trimmed();
    if (m_edMiddle) m_editDraft.middleName = m_edMiddle->text().trimmed();
    if (m_edLast) m_editDraft.familyName = m_edLast->text().trimmed();
    if (m_edSuffix) m_editDraft.honorificSuffix = m_edSuffix->text().trimmed();
    if (m_edPhoneticFirst) m_editDraft.phoneticGivenName = m_edPhoneticFirst->text().trimmed();
    if (m_edPhoneticLast) m_editDraft.phoneticFamilyName = m_edPhoneticLast->text().trimmed();
    if (m_edNickname) m_editDraft.nickname = m_edNickname->text().trimmed();
    if (m_edCompany) m_editDraft.organization = m_edCompany->text().trimmed();
    if (m_edJobTitle) m_editDraft.jobTitle = m_edJobTitle->text().trimmed();
    if (m_edDepartment) m_editDraft.department = m_edDepartment->text().trimmed();
    if (m_edIsCompany) m_editDraft.isCompany = m_edIsCompany->isChecked();
    if (m_edNotes) m_editDraft.notes = m_edNotes->toPlainText().trimmed();

    if (m_edHasBirthday && m_edBirthdayDate)
    {
        const QDate d = m_edBirthdayDate->date();
        m_editDraft.birthdayMonth = d.month();
        m_editDraft.birthdayDay = d.day();
        m_editDraft.birthdayYear = (m_edBirthdayHasYear && m_edBirthdayHasYear->isChecked()) ? d.year() : 0;
    }
    else if (!m_edHasBirthday)
    {
        m_editDraft.birthdayYear = 0;
        m_editDraft.birthdayMonth = 0;
        m_editDraft.birthdayDay = 0;
    }

    if (!m_edPhoneRows.isEmpty())
    {
        m_editDraft.typedPhones.clear();
        m_editDraft.phones.clear();
        for (const auto& r : m_edPhoneRows)
        {
            const QString val = r.value->text().trimmed();
            m_editDraft.typedPhones.append({r.label->currentText().trimmed().toLower(), val});
            if (!val.isEmpty()) m_editDraft.phones.append(val);
        }
    }
    if (!m_edEmailRows.isEmpty())
    {
        m_editDraft.typedEmails.clear();
        m_editDraft.emails.clear();
        for (const auto& r : m_edEmailRows)
        {
            const QString val = r.value->text().trimmed();
            m_editDraft.typedEmails.append({r.label->currentText().trimmed().toLower(), val});
            if (!val.isEmpty()) m_editDraft.emails.append(val);
        }
    }
    if (!m_edUrlRows.isEmpty())
    {
        m_editDraft.urls.clear();
        for (const auto& r : m_edUrlRows)
        {
            m_editDraft.urls.append({r.label->currentText().trimmed().toLower(), r.value->text().trimmed()});
        }
    }
    if (!m_edRelationRows.isEmpty())
    {
        m_editDraft.relatedNames.clear();
        for (const auto& r : m_edRelationRows)
        {
            m_editDraft.relatedNames.append({r.label->currentText().trimmed().toLower(), r.value->text().trimmed()});
        }
    }
    if (!m_edImRows.isEmpty())
    {
        m_editDraft.imHandles.clear();
        for (const auto& r : m_edImRows)
        {
            m_editDraft.imHandles.append({r.label->currentText().trimmed().toLower(),
                                          r.protocol->currentText().trimmed().toLower(),
                                          r.username->text().trimmed()});
        }
    }
    if (!m_edAddrRows.isEmpty())
    {
        m_editDraft.typedAddresses.clear();
        m_editDraft.addresses.clear();
        for (const auto& r : m_edAddrRows)
        {
            ContactsApiUtil::PostalAddress pa;
            pa.label = r.label->currentText().trimmed().toLower();
            pa.street = r.street->text().trimmed();
            pa.city = r.city->text().trimmed();
            pa.region = r.region->text().trimmed();
            pa.postalCode = r.postal->text().trimmed();
            pa.country = r.country->text().trimmed();
            m_editDraft.typedAddresses.append(pa);
        }
    }
}

void ContactsWindow::rebuildInlineEditor()
{
    resetDetailContainer();
    m_edAccountCombo = nullptr;
    m_edPrefix = m_edFirst = m_edMiddle = m_edLast = m_edSuffix = nullptr;
    m_edPhoneticFirst = m_edPhoneticLast = m_edNickname = nullptr;
    m_edCompany = m_edJobTitle = m_edDepartment = nullptr;
    m_edIsCompany = nullptr;
    m_edBirthdayDate = nullptr;
    m_edBirthdayHasYear = nullptr;
    m_edNotes = nullptr;
    m_edPhoneRows.clear();
    m_edEmailRows.clear();
    m_edUrlRows.clear();
    m_edRelationRows.clear();
    m_edImRows.clear();
    m_edAddrRows.clear();

    m_detailContainer->setStyleSheet(
        QStringLiteral("QWidget#cntDetailContainer { background-color: %1; color: %2; }"
                       "QLineEdit, QPlainTextEdit, QDateEdit { "
                       "background-color: %3; color: %2; border: 1px solid %4; "
                       "border-radius: %5px; padding: 4px 8px; }"
                       "QLineEdit:focus, QPlainTextEdit:focus, QDateEdit:focus { border-color: %6; }"
                       "QCheckBox { background: transparent; color: %2; }"
                       "QLabel { background: transparent; border: none; color: %2; }")
            .arg(finderCssColor(m_theme.contentBg),
                 finderCssColor(m_theme.textColor),
                 m_theme.dark ? QStringLiteral("#2c2c30") : QStringLiteral("#ffffff"),
                 finderCssColor(m_theme.buttonBorder))
            .arg(qMin(m_theme.controlRadius, 6))
            .arg(m_accentHex) +
        finderComboStylesheet(m_theme));

    auto makeRemoveBtn = [this](QWidget* parent) {
        auto* b = new QPushButton(QStringLiteral("\u2212"), parent);
        b->setFixedSize(20, 20);
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(QStringLiteral("Remove"));
        b->setStyleSheet(
            QStringLiteral("QPushButton { background-color: #ff3b30; color: #ffffff; border: none; "
                           "border-radius: 10px; font-weight: 700; font-size: 13px; padding: 0px; }"));
        return b;
    };

    auto makeAddRowBtn = [this](const QString& text, QWidget* parent) {
        auto* b = new QPushButton(QStringLiteral("+  %1").arg(text), parent);
        b->setFlat(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(
            QStringLiteral("QPushButton { color: %1; border: none; background: transparent; "
                           "font-size: 12px; font-weight: 600; text-align: left; padding: 2px 4px; }")
                .arg(m_accentHex));
        return b;
    };

    auto makeLabelCombo = [this](const QStringList& options, const QString& current, QWidget* parent) {
        auto* cb = new QComboBox(parent);
        cb->setMinimumWidth(104);
        cb->addItems(options);
        const QString want = current.trimmed().toLower();
        int idx = cb->findText(want, Qt::MatchFixedString);
        if (idx < 0 && !want.isEmpty())
        {
            cb->addItem(want);
            idx = cb->count() - 1;
        }
        cb->setCurrentIndex(qMax(0, idx));
        applyFinderComboPalette(cb, m_theme);
        return cb;
    };

    // --- Header: Avatar + Name / Company ---
    auto* hdrCard = makeCardFrame(m_theme, m_detailContainer);
    auto* hdrRow = new QHBoxLayout(hdrCard);
    hdrRow->setContentsMargins(16, 14, 16, 14);
    hdrRow->setSpacing(16);

    auto* avCol = new QVBoxLayout();
    avCol->setSpacing(6);
    auto* avLbl = new QLabel(hdrCard);
    avLbl->setFixedSize(84, 84);
    QPixmap previewPix;
    if (!m_pendingPhotoBytes.isEmpty()) previewPix.loadFromData(m_pendingPhotoBytes);
    const QString initText = m_editDraft.initials.isEmpty() ? QStringLiteral("?") : m_editDraft.initials;
    const QString initCol = m_editDraft.color.isEmpty() ? m_accentHex : m_editDraft.color;
    avLbl->setPixmap(renderCircularAvatar(previewPix, initText, initCol, 84));
    avCol->addWidget(avLbl, 0, Qt::AlignHCenter);

    if (m_pendingPhotoBytes.isEmpty() && !m_pendingPhotoDelete && !m_editDraft.photoUrl.isEmpty())
    {
        QPointer<QLabel> safeAv(avLbl);
        m_client.fetchPhoto(m_editDraft.photoUrl, m_editDraft.provider, [safeAv, initText, initCol](const QPixmap& pix) {
            if (!safeAv || pix.isNull()) return;
            safeAv->setPixmap(renderCircularAvatar(pix, initText, initCol, 84));
        });
    }

    auto* avBtns = new QHBoxLayout();
    avBtns->setSpacing(4);
    const QString smallBtnCss =
        QStringLiteral("QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
                       "border-radius: 5px; padding: 2px 7px; font-size: 11px; }")
            .arg(finderCssColor(m_theme.buttonBg),
                 finderCssColor(m_theme.textColor),
                 finderCssColor(m_theme.buttonBorder));
    auto* pickBtn = new QPushButton(QStringLiteral("Photo\u2026"), hdrCard);
    pickBtn->setStyleSheet(smallBtnCss);
    connect(pickBtn, &QPushButton::clicked, this, &ContactsWindow::promptChoosePhoto);
    auto* rmPhotoBtn = new QPushButton(QStringLiteral("Remove"), hdrCard);
    rmPhotoBtn->setStyleSheet(smallBtnCss);
    rmPhotoBtn->setEnabled(!m_pendingPhotoBytes.isEmpty() || (!m_pendingPhotoDelete && !m_editDraft.photoUrl.isEmpty()));
    connect(rmPhotoBtn, &QPushButton::clicked, this, &ContactsWindow::removeContactPhoto);
    avBtns->addWidget(pickBtn);
    avBtns->addWidget(rmPhotoBtn);
    avCol->addLayout(avBtns);
    avCol->addStretch();
    hdrRow->addLayout(avCol);

    auto* nameCol = new QVBoxLayout();
    nameCol->setSpacing(6);
    if (m_visibleOptionalFields.contains(QStringLiteral("prefix")))
    {
        m_edPrefix = new QLineEdit(m_editDraft.honorificPrefix, hdrCard);
        m_edPrefix->setPlaceholderText(QStringLiteral("Prefix"));
        nameCol->addWidget(m_edPrefix);
    }
    auto* flRow = new QHBoxLayout();
    m_edFirst = new QLineEdit(m_editDraft.givenName, hdrCard);
    m_edFirst->setPlaceholderText(QStringLiteral("First Name"));
    m_edLast = new QLineEdit(m_editDraft.familyName, hdrCard);
    m_edLast->setPlaceholderText(QStringLiteral("Last Name"));
    flRow->addWidget(m_edFirst);
    flRow->addWidget(m_edLast);
    nameCol->addLayout(flRow);

    if (m_visibleOptionalFields.contains(QStringLiteral("middle")) ||
        m_visibleOptionalFields.contains(QStringLiteral("suffix")))
    {
        auto* msRow = new QHBoxLayout();
        if (m_visibleOptionalFields.contains(QStringLiteral("middle")))
        {
            m_edMiddle = new QLineEdit(m_editDraft.middleName, hdrCard);
            m_edMiddle->setPlaceholderText(QStringLiteral("Middle Name"));
            msRow->addWidget(m_edMiddle);
        }
        if (m_visibleOptionalFields.contains(QStringLiteral("suffix")))
        {
            m_edSuffix = new QLineEdit(m_editDraft.honorificSuffix, hdrCard);
            m_edSuffix->setPlaceholderText(QStringLiteral("Suffix"));
            msRow->addWidget(m_edSuffix);
        }
        nameCol->addLayout(msRow);
    }

    if (m_visibleOptionalFields.contains(QStringLiteral("phonetic")))
    {
        auto* phRow = new QHBoxLayout();
        m_edPhoneticFirst = new QLineEdit(m_editDraft.phoneticGivenName, hdrCard);
        m_edPhoneticFirst->setPlaceholderText(QStringLiteral("Phonetic First"));
        m_edPhoneticLast = new QLineEdit(m_editDraft.phoneticFamilyName, hdrCard);
        m_edPhoneticLast->setPlaceholderText(QStringLiteral("Phonetic Last"));
        phRow->addWidget(m_edPhoneticFirst);
        phRow->addWidget(m_edPhoneticLast);
        nameCol->addLayout(phRow);
    }

    if (m_visibleOptionalFields.contains(QStringLiteral("nickname")))
    {
        m_edNickname = new QLineEdit(m_editDraft.nickname, hdrCard);
        m_edNickname->setPlaceholderText(QStringLiteral("Nickname"));
        nameCol->addWidget(m_edNickname);
    }

    auto* compRow = new QHBoxLayout();
    m_edCompany = new QLineEdit(m_editDraft.organization, hdrCard);
    m_edCompany->setPlaceholderText(QStringLiteral("Company"));
    m_edIsCompany = new QCheckBox(QStringLiteral("Company"), hdrCard);
    m_edIsCompany->setChecked(m_editDraft.isCompany);
    compRow->addWidget(m_edCompany, 1);
    compRow->addWidget(m_edIsCompany);
    nameCol->addLayout(compRow);

    if (m_editIsNew && m_client.isGoogleEnabled() && m_client.hasGoogleWriteScope() && m_client.isMicrosoftEnabled())
    {
        auto* acctRow = new QHBoxLayout();
        acctRow->addWidget(new QLabel(QStringLiteral("Account:"), hdrCard));
        m_edAccountCombo = new QComboBox(hdrCard);
        m_edAccountCombo->addItem(QStringLiteral("Google"), static_cast<int>(ContactsApiUtil::ContactProvider::Google));
        m_edAccountCombo->addItem(QStringLiteral("Microsoft"),
                                  static_cast<int>(ContactsApiUtil::ContactProvider::Microsoft));
        m_edAccountCombo->setCurrentIndex(
            m_editDraft.provider == ContactsApiUtil::ContactProvider::Microsoft ? 1 : 0);
        applyFinderComboPalette(m_edAccountCombo, m_theme);
        acctRow->addWidget(m_edAccountCombo, 1);
        nameCol->addLayout(acctRow);
    }

    if (m_visibleOptionalFields.contains(QStringLiteral("jobTitle")) ||
        m_visibleOptionalFields.contains(QStringLiteral("department")))
    {
        auto* jobRow = new QHBoxLayout();
        if (m_visibleOptionalFields.contains(QStringLiteral("jobTitle")))
        {
            m_edJobTitle = new QLineEdit(m_editDraft.jobTitle, hdrCard);
            m_edJobTitle->setPlaceholderText(QStringLiteral("Job Title"));
            jobRow->addWidget(m_edJobTitle);
        }
        if (m_visibleOptionalFields.contains(QStringLiteral("department")))
        {
            m_edDepartment = new QLineEdit(m_editDraft.department, hdrCard);
            m_edDepartment->setPlaceholderText(QStringLiteral("Department"));
            jobRow->addWidget(m_edDepartment);
        }
        nameCol->addLayout(jobRow);
    }
    hdrRow->addLayout(nameCol, 1);
    m_detailLayout->addWidget(hdrCard);

    // Helper to build repeatable LabeledValue cards
    auto buildLabeledSection = [&](const QString& heading, const QStringList& labels,
                                   const QString& placeholder, QList<ContactsApiUtil::LabeledValue>& list,
                                   QVector<LabeledRow>& outRows, const QString& addLabel,
                                   const QString& defaultLabel) {
        auto* card = makeCardFrame(m_theme, m_detailContainer);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(6);
        auto* hLbl = new QLabel(heading.toUpper(), card);
        hLbl->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; color: %1;")
                                .arg(m_theme.mutedText.name(QColor::HexRgb)));
        cl->addWidget(hLbl);

        for (int i = 0; i < list.size(); ++i)
        {
            auto* r = new QHBoxLayout();
            r->setSpacing(8);
            auto* rm = makeRemoveBtn(card);
            connect(rm, &QPushButton::clicked, this, [this, &list, i]() {
                collectEditorDraft();
                if (i < list.size()) list.removeAt(i);
                rebuildInlineEditor();
            });
            auto* cb = makeLabelCombo(labels, list[i].label, card);
            auto* ed = new QLineEdit(list[i].value, card);
            ed->setPlaceholderText(placeholder);
            r->addWidget(rm);
            r->addWidget(cb);
            r->addWidget(ed, 1);
            cl->addLayout(r);
            outRows.append({cb, ed});
        }
        auto* addBtn = makeAddRowBtn(addLabel, card);
        connect(addBtn, &QPushButton::clicked, this, [this, &list, defaultLabel]() {
            collectEditorDraft();
            list.append({defaultLabel, QString()});
            rebuildInlineEditor();
        });
        cl->addWidget(addBtn);
        m_detailLayout->addWidget(card);
    };

    buildLabeledSection(QStringLiteral("Phone"),
                        {QStringLiteral("mobile"), QStringLiteral("home"), QStringLiteral("work"),
                         QStringLiteral("main"), QStringLiteral("home fax"), QStringLiteral("work fax"),
                         QStringLiteral("other")},
                        QStringLiteral("Phone"), m_editDraft.typedPhones, m_edPhoneRows,
                        QStringLiteral("add phone"), QStringLiteral("mobile"));

    buildLabeledSection(QStringLiteral("Email"),
                        {QStringLiteral("home"), QStringLiteral("work"), QStringLiteral("other")},
                        QStringLiteral("Email"), m_editDraft.typedEmails, m_edEmailRows,
                        QStringLiteral("add email"), QStringLiteral("work"));

    if (!m_editDraft.urls.isEmpty() || m_visibleOptionalFields.contains(QStringLiteral("url")))
    {
        buildLabeledSection(QStringLiteral("URL"),
                            {QStringLiteral("home page"), QStringLiteral("home"), QStringLiteral("work"),
                             QStringLiteral("other")},
                            QStringLiteral("https://\u2026"), m_editDraft.urls, m_edUrlRows,
                            QStringLiteral("add URL"), QStringLiteral("home page"));
    }

    if (m_edHasBirthday || m_visibleOptionalFields.contains(QStringLiteral("birthday")))
    {
        auto* card = makeCardFrame(m_theme, m_detailContainer);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(6);
        auto* hLbl = new QLabel(QStringLiteral("BIRTHDAY"), card);
        hLbl->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; color: %1;")
                                .arg(m_theme.mutedText.name(QColor::HexRgb)));
        cl->addWidget(hLbl);
        if (m_edHasBirthday)
        {
            auto* r = new QHBoxLayout();
            r->setSpacing(8);
            auto* rm = makeRemoveBtn(card);
            connect(rm, &QPushButton::clicked, this, [this]() {
                collectEditorDraft();
                m_edHasBirthday = false;
                m_editDraft.birthdayYear = 0;
                m_editDraft.birthdayMonth = 0;
                m_editDraft.birthdayDay = 0;
                rebuildInlineEditor();
            });
            m_edBirthdayDate = new QDateEdit(card);
            m_edBirthdayDate->setCalendarPopup(true);
            const int y = m_editDraft.birthdayYear > 0 ? m_editDraft.birthdayYear : 2000;
            const QDate d(y, qBound(1, m_editDraft.birthdayMonth, 12), qBound(1, m_editDraft.birthdayDay, 28));
            const QDate full(y, qBound(1, m_editDraft.birthdayMonth, 12), qBound(1, m_editDraft.birthdayDay, 31));
            m_edBirthdayDate->setDate(full.isValid() ? full : d);
            m_edBirthdayHasYear = new QCheckBox(QStringLiteral("Include year"), card);
            m_edBirthdayHasYear->setChecked(m_editDraft.birthdayYear > 0);
            r->addWidget(rm);
            r->addWidget(m_edBirthdayDate);
            r->addWidget(m_edBirthdayHasYear);
            r->addStretch();
            cl->addLayout(r);
        }
        else
        {
            auto* addBtn = makeAddRowBtn(QStringLiteral("add birthday"), card);
            connect(addBtn, &QPushButton::clicked, this, [this]() {
                addEditorField(QStringLiteral("birthday"));
            });
            cl->addWidget(addBtn);
        }
        m_detailLayout->addWidget(card);
    }

    if (!m_editDraft.imHandles.isEmpty() || m_visibleOptionalFields.contains(QStringLiteral("im")))
    {
        auto* card = makeCardFrame(m_theme, m_detailContainer);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(6);
        auto* hLbl = new QLabel(QStringLiteral("INSTANT MESSAGES"), card);
        hLbl->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; color: %1;")
                                .arg(m_theme.mutedText.name(QColor::HexRgb)));
        cl->addWidget(hLbl);
        for (int i = 0; i < m_editDraft.imHandles.size(); ++i)
        {
            const auto& im = m_editDraft.imHandles[i];
            auto* r = new QHBoxLayout();
            r->setSpacing(8);
            auto* rm = makeRemoveBtn(card);
            connect(rm, &QPushButton::clicked, this, [this, i]() {
                collectEditorDraft();
                if (i < m_editDraft.imHandles.size()) m_editDraft.imHandles.removeAt(i);
                rebuildInlineEditor();
            });
            auto* lcb = makeLabelCombo({QStringLiteral("home"), QStringLiteral("work"), QStringLiteral("other")},
                                       im.label, card);
            auto* uEd = new QLineEdit(im.username, card);
            uEd->setPlaceholderText(QStringLiteral("Username"));
            auto* pCb = makeLabelCombo({QStringLiteral("jabber"), QStringLiteral("signal"), QStringLiteral("telegram"),
                                        QStringLiteral("discord"), QStringLiteral("matrix"), QStringLiteral("slack"),
                                        QStringLiteral("other")},
                                       im.protocol, card);
            r->addWidget(rm);
            r->addWidget(lcb);
            r->addWidget(uEd, 1);
            r->addWidget(pCb);
            cl->addLayout(r);
            m_edImRows.append({lcb, uEd, pCb});
        }
        auto* addBtn = makeAddRowBtn(QStringLiteral("add instant message"), card);
        connect(addBtn, &QPushButton::clicked, this, [this]() {
            collectEditorDraft();
            m_editDraft.imHandles.append({QStringLiteral("home"), QStringLiteral("jabber"), QString()});
            rebuildInlineEditor();
        });
        cl->addWidget(addBtn);
        m_detailLayout->addWidget(card);
    }

    if (!m_editDraft.relatedNames.isEmpty() || m_visibleOptionalFields.contains(QStringLiteral("related")))
    {
        buildLabeledSection(QStringLiteral("Related Names"),
                            {QStringLiteral("spouse"), QStringLiteral("partner"), QStringLiteral("manager"),
                             QStringLiteral("assistant"), QStringLiteral("parent"), QStringLiteral("child"),
                             QStringLiteral("sibling"), QStringLiteral("friend"), QStringLiteral("other")},
                            QStringLiteral("Name"), m_editDraft.relatedNames, m_edRelationRows,
                            QStringLiteral("add related name"), QStringLiteral("friend"));
    }

    if (!m_editDraft.typedAddresses.isEmpty() || m_visibleOptionalFields.contains(QStringLiteral("address")))
    {
        auto* card = makeCardFrame(m_theme, m_detailContainer);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(8);
        auto* hLbl = new QLabel(QStringLiteral("ADDRESS"), card);
        hLbl->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; color: %1;")
                                .arg(m_theme.mutedText.name(QColor::HexRgb)));
        cl->addWidget(hLbl);
        for (int i = 0; i < m_editDraft.typedAddresses.size(); ++i)
        {
            const auto& pa = m_editDraft.typedAddresses[i];
            auto* r = new QHBoxLayout();
            r->setSpacing(8);
            auto* rm = makeRemoveBtn(card);
            connect(rm, &QPushButton::clicked, this, [this, i]() {
                collectEditorDraft();
                if (i < m_editDraft.typedAddresses.size()) m_editDraft.typedAddresses.removeAt(i);
                rebuildInlineEditor();
            });
            auto* lcb = makeLabelCombo({QStringLiteral("home"), QStringLiteral("work"), QStringLiteral("other")},
                                       pa.label, card);
            r->addWidget(rm, 0, Qt::AlignTop);
            r->addWidget(lcb, 0, Qt::AlignTop);

            auto* fields = new QVBoxLayout();
            fields->setSpacing(4);
            auto* streetEd = new QLineEdit(pa.street, card);
            streetEd->setPlaceholderText(QStringLiteral("Street"));
            fields->addWidget(streetEd);
            auto* crpRow = new QHBoxLayout();
            auto* cityEd = new QLineEdit(pa.city, card);
            cityEd->setPlaceholderText(QStringLiteral("City"));
            auto* regEd = new QLineEdit(pa.region, card);
            regEd->setPlaceholderText(QStringLiteral("Region / State"));
            auto* postEd = new QLineEdit(pa.postalCode, card);
            postEd->setPlaceholderText(QStringLiteral("Postal"));
            crpRow->addWidget(cityEd, 2);
            crpRow->addWidget(regEd, 1);
            crpRow->addWidget(postEd, 1);
            fields->addLayout(crpRow);
            auto* countryEd = new QLineEdit(pa.country, card);
            countryEd->setPlaceholderText(QStringLiteral("Country or Region"));
            fields->addWidget(countryEd);
            r->addLayout(fields, 1);
            cl->addLayout(r);
            m_edAddrRows.append({lcb, streetEd, cityEd, regEd, postEd, countryEd});
        }
        auto* addBtn = makeAddRowBtn(QStringLiteral("add address"), card);
        connect(addBtn, &QPushButton::clicked, this, [this]() {
            collectEditorDraft();
            ContactsApiUtil::PostalAddress pa;
            pa.label = QStringLiteral("home");
            m_editDraft.typedAddresses.append(pa);
            rebuildInlineEditor();
        });
        cl->addWidget(addBtn);
        m_detailLayout->addWidget(card);
    }

    auto* notesCard = makeCardFrame(m_theme, m_detailContainer);
    auto* nl = new QVBoxLayout(notesCard);
    nl->setContentsMargins(14, 10, 14, 10);
    nl->setSpacing(6);
    auto* nh = new QLabel(QStringLiteral("NOTES"), notesCard);
    nh->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; color: %1;")
                          .arg(m_theme.mutedText.name(QColor::HexRgb)));
    nl->addWidget(nh);
    m_edNotes = new QPlainTextEdit(m_editDraft.notes, notesCard);
    m_edNotes->setPlaceholderText(QStringLiteral("Notes"));
    m_edNotes->setMaximumHeight(96);
    nl->addWidget(m_edNotes);
    m_detailLayout->addWidget(notesCard);
    m_detailLayout->addStretch();
}

void ContactsWindow::commitInlineEdit()
{
    collectEditorDraft();
    ContactsApiUtil::ContactDetail draft = m_editDraft;

    auto stripEmpty = [](QList<ContactsApiUtil::LabeledValue>& list) {
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [](const auto& lv) { return lv.value.trimmed().isEmpty(); }),
                   list.end());
    };
    stripEmpty(draft.typedPhones);
    stripEmpty(draft.typedEmails);
    stripEmpty(draft.urls);
    stripEmpty(draft.relatedNames);
    draft.imHandles.erase(std::remove_if(draft.imHandles.begin(), draft.imHandles.end(),
                                         [](const auto& im) { return im.username.trimmed().isEmpty(); }),
                          draft.imHandles.end());
    draft.typedAddresses.erase(
        std::remove_if(draft.typedAddresses.begin(), draft.typedAddresses.end(),
                       [](const auto& pa) {
                           return pa.street.isEmpty() && pa.city.isEmpty() && pa.region.isEmpty() &&
                                  pa.postalCode.isEmpty() && pa.country.isEmpty();
                       }),
        draft.typedAddresses.end());

    for (const auto& lv : draft.urls)
    {
        if (!isSafeHttpUrl(QUrl(lv.value, QUrl::StrictMode)))
        {
            showPlainWarning(this, QStringLiteral("Invalid URL"),
                             QStringLiteral("URL \u201C%1\u201D must start with http:// or https://.").arg(lv.value));
            return;
        }
    }

    const bool hasAnyIdentity = !draft.givenName.isEmpty() || !draft.familyName.isEmpty() ||
                                !draft.organization.isEmpty() || !draft.typedEmails.isEmpty() ||
                                !draft.typedPhones.isEmpty();
    if (!hasAnyIdentity)
    {
        QMessageBox::warning(this, QStringLiteral("Missing Details"),
                             QStringLiteral("Enter at least a name, company, phone number, or email address."));
        return;
    }

    const bool isNew = m_editIsNew;
    const QByteArray photoBytes = m_pendingPhotoBytes;
    const bool photoDelete = m_pendingPhotoDelete;
    m_editMode = false;
    m_editIsNew = false;
    m_pendingPhotoBytes.clear();
    m_pendingPhotoDelete = false;
    updateActionStates();

    if (isNew)
    {
        if (m_filter == SidebarFilter::AccountMicrosoft ||
            (m_filter == SidebarFilter::Group && ContactsApiUtil::isMicrosoftId(m_selectedGroupId)))
        {
            m_editDraft.provider = ContactsApiUtil::ContactProvider::Microsoft;
        }
        else if (m_client.isGoogleEnabled() && m_client.hasGoogleWriteScope())
        {
            m_editDraft.provider = ContactsApiUtil::ContactProvider::Google;
        }
        else if (m_client.isMicrosoftEnabled())
        {
            m_editDraft.provider = ContactsApiUtil::ContactProvider::Microsoft;
        }
        const QStringList initGroups = draft.groupIds;
        m_client.createContact(draft, [this, initGroups, photoBytes](const QString& newId) {
            for (const QString& gId : initGroups)
            {
                m_client.modifyGroupMembership(gId, newId, true);
            }
            if (!photoBytes.isEmpty())
            {
                m_client.updateContactPhoto(newId, photoBytes);
            }
        });
    }
    else
    {
        m_client.updateContact(draft);
        if (!photoBytes.isEmpty())
        {
            m_client.updateContactPhoto(draft.resourceId, photoBytes);
        }
        else if (photoDelete)
        {
            m_client.deleteContactPhoto(draft.resourceId);
        }
    }

    if (const auto* c = findContact(m_activeResourceId))
    {
        showContactDetail(*c);
    }
}

void ContactsWindow::promptNewGroup()
{
    if (m_client.isGoogleEnabled() && m_client.hasGoogleWriteScope() && m_client.isMicrosoftEnabled())
    {
        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("New List"));
        dlg.setStyleSheet(finderDialogStylesheet(m_theme));
        auto* lay = new QVBoxLayout(&dlg);
        auto* form = new QFormLayout();
        auto* nameEdit = new QLineEdit(&dlg);
        nameEdit->setPlaceholderText(QStringLiteral("List name"));
        form->addRow(QStringLiteral("Name:"), nameEdit);
        auto* acctCombo = new QComboBox(&dlg);
        acctCombo->addItem(QStringLiteral("Google"), static_cast<int>(ContactsApiUtil::ContactProvider::Google));
        acctCombo->addItem(QStringLiteral("Microsoft"), static_cast<int>(ContactsApiUtil::ContactProvider::Microsoft));
        if (m_filter == SidebarFilter::AccountMicrosoft ||
            (m_filter == SidebarFilter::Group && ContactsApiUtil::isMicrosoftId(m_selectedGroupId)))
        {
            acctCombo->setCurrentIndex(1);
        }
        applyFinderComboPalette(acctCombo, m_theme);
        form->addRow(QStringLiteral("Account:"), acctCombo);
        lay->addLayout(form);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        lay->addWidget(buttons);
        if (dlg.exec() == QDialog::Accepted)
        {
            const QString name = nameEdit->text().trimmed();
            if (!name.isEmpty())
            {
                const auto provider = static_cast<ContactsApiUtil::ContactProvider>(acctCombo->currentData().toInt());
                m_client.createGroup(name, provider);
            }
        }
        return;
    }

    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("New List"), QStringLiteral("List name:"), QLineEdit::Normal,
                              QString(), &ok)
            .trimmed();
    if (ok && !name.isEmpty()) m_client.createGroup(name);
}

void ContactsWindow::promptRenameGroup(const ContactsApiUtil::ContactGroup& group)
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("Rename List"), QStringLiteral("List name:"), QLineEdit::Normal,
                              group.name, &ok)
            .trimmed();
    if (ok && !name.isEmpty() && name != group.name)
    {
        m_client.renameGroup(group.groupId, name, group.etag);
    }
}

void ContactsWindow::deleteGroup(const ContactsApiUtil::ContactGroup& group)
{
    if (askPlainQuestion(
            this, QStringLiteral("Delete List"),
            QStringLiteral("Delete list \u201C%1\u201D? Contacts inside it will not be deleted.").arg(group.name)) ==
        QMessageBox::Yes)
    {
        if (m_filter == SidebarFilter::Group && m_selectedGroupId == group.groupId)
        {
            selectSidebarFilter(SidebarFilter::AllContacts);
        }
        m_client.deleteGroup(group.groupId);
    }
}

void ContactsWindow::promptNewOrEditSmartList(const QString& smartId)
{
    int existingIdx = -1;
    ContactSmartList rule;
    if (!smartId.isEmpty())
    {
        for (int i = 0; i < m_store.smartLists.size(); ++i)
        {
            if (m_store.smartLists[i].id == smartId)
            {
                existingIdx = i;
                rule = m_store.smartLists[i];
                break;
            }
        }
    }
    if (existingIdx < 0) rule.id = ContactsStoreUtil::newShortId();

    QDialog dlg(this);
    dlg.setWindowTitle(existingIdx >= 0 ? QStringLiteral("Edit Smart List") : QStringLiteral("New Smart List"));
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* nameEdit = new QLineEdit(rule.name, &dlg);
    form->addRow(QStringLiteral("Name:"), nameEdit);

    auto* fieldCombo = new QComboBox(&dlg);
    for (int f = 0; f <= 9; ++f)
    {
        fieldCombo->addItem(smartRuleFieldLabel(static_cast<ContactSmartRuleField>(f)), f);
    }
    fieldCombo->setCurrentIndex(qMax(0, fieldCombo->findData(static_cast<int>(rule.field))));
    applyFinderComboPalette(fieldCombo, m_theme);
    form->addRow(QStringLiteral("Match:"), fieldCombo);

    auto* valEdit = new QLineEdit(rule.containsValue, &dlg);
    valEdit->setPlaceholderText(QStringLiteral("Contains text\u2026"));
    auto syncValEnabled = [fieldCombo, valEdit]() {
        const int f = fieldCombo->currentData().toInt();
        valEdit->setEnabled(f < 7);
    };
    connect(fieldCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, syncValEnabled);
    syncValEnabled();
    form->addRow(QStringLiteral("Contains:"), valEdit);
    lay->addLayout(form);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    for (auto* b : btns->buttons()) b->setIcon(QIcon());
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted)
    {
        const QString name = nameEdit->text().trimmed();
        if (name.isEmpty()) return;
        rule.name = name;
        rule.field = static_cast<ContactSmartRuleField>(fieldCombo->currentData().toInt());
        rule.containsValue = valEdit->text().trimmed();
        if (existingIdx >= 0) m_store.smartLists[existingIdx] = rule;
        else m_store.smartLists.append(rule);
        ContactsStoreUtil::saveStore(m_store);
        rebuildSidebarLists();
        if (m_filter == SidebarFilter::SmartList && m_selectedSmartId == rule.id) rebuildContactList();
    }
}

void ContactsWindow::deleteSmartList(const QString& smartId)
{
    m_store.smartLists.erase(
        std::remove_if(m_store.smartLists.begin(), m_store.smartLists.end(),
                       [&smartId](const ContactSmartList& s) { return s.id == smartId; }),
        m_store.smartLists.end());
    ContactsStoreUtil::saveStore(m_store);
    if (m_filter == SidebarFilter::SmartList && m_selectedSmartId == smartId)
    {
        selectSidebarFilter(SidebarFilter::AllContacts);
    }
    rebuildSidebarLists();
}

void ContactsWindow::promptPreferences()
{
    const bool modern = (m_theme.era == FinderEra::BigSur || m_theme.era == FinderEra::LiquidGlass);
    QDialog dlg(this);
    dlg.setWindowTitle(modern ? QStringLiteral("Contacts Settings") : QStringLiteral("Contacts Preferences"));
    dlg.resize(450, 360);
    dlg.setStyleSheet(
        finderDialogStylesheet(m_theme) +
        QStringLiteral("QTabWidget::pane { border: 1px solid %1; border-radius: 6px; padding: 8px; } "
                       "QTabBar::tab { background: %2; color: %3; border: 1px solid %1; "
                       "padding: 5px 14px; border-top-left-radius: 6px; border-top-right-radius: 6px; } "
                       "QTabBar::tab:selected { background: %4; font-weight: 600; }")
            .arg(finderCssColor(m_theme.divider),
                 finderCssColor(m_theme.windowBg),
                 finderCssColor(m_theme.textColor),
                 finderCssColor(m_theme.contentBg)));

    auto* lay = new QVBoxLayout(&dlg);
    auto* tabs = new QTabWidget(&dlg);

    // Tab 1: General
    auto* genTab = new QWidget(tabs);
    auto* genForm = new QFormLayout(genTab);
    auto* sortCombo = new QComboBox(genTab);
    sortCombo->addItem(QStringLiteral("First Name"), static_cast<int>(ContactSortOrder::FirstName));
    sortCombo->addItem(QStringLiteral("Last Name"), static_cast<int>(ContactSortOrder::LastName));
    sortCombo->setCurrentIndex(sortCombo->findData(static_cast<int>(m_store.sortOrder)));
    applyFinderComboPalette(sortCombo, m_theme);
    genForm->addRow(QStringLiteral("Sort By:"), sortCombo);

    auto* dispCombo = new QComboBox(genTab);
    dispCombo->addItem(QStringLiteral("First name before last"), static_cast<int>(ContactNameDisplay::FirstBeforeLast));
    dispCombo->addItem(QStringLiteral("First name following last"), static_cast<int>(ContactNameDisplay::LastBeforeFirst));
    dispCombo->setCurrentIndex(dispCombo->findData(static_cast<int>(m_store.nameDisplay)));
    applyFinderComboPalette(dispCombo, m_theme);
    genForm->addRow(QStringLiteral("Show First Name:"), dispCombo);

    auto* showSidebarChk = new QCheckBox(QStringLiteral("Show Lists sidebar"), genTab);
    showSidebarChk->setChecked(m_store.showListsSidebar);
    genForm->addRow(QString(), showSidebarChk);
    tabs->addTab(genTab, QStringLiteral("General"));

    // Tab 2: Accounts
    auto* acctTab = new QWidget(tabs);
    auto* acctForm = new QFormLayout(acctTab);
    const QString email = m_client.accountEmail();
    auto* emailLbl = new QLabel(email.isEmpty() ? QStringLiteral("Not connected") : email, acctTab);
    emailLbl->setTextFormat(Qt::PlainText);
    acctForm->addRow(QStringLiteral("Google Account:"), emailLbl);

    auto* scopeLbl = new QLabel(
        m_client.hasWriteScope() ? QStringLiteral("Read & Write")
                                 : QStringLiteral("Read-only \u2014 reconnect in Internet Accounts"),
        acctTab);
    scopeLbl->setTextFormat(Qt::PlainText);
    scopeLbl->setWordWrap(true);
    acctForm->addRow(QStringLiteral("Access:"), scopeLbl);

    auto* refreshCombo = new QComboBox(acctTab);
    refreshCombo->addItem(QStringLiteral("Manually"), 0);
    refreshCombo->addItem(QStringLiteral("Every minute"), 1);
    refreshCombo->addItem(QStringLiteral("Every 5 minutes"), 5);
    refreshCombo->addItem(QStringLiteral("Every 15 minutes"), 15);
    refreshCombo->addItem(QStringLiteral("Every 30 minutes"), 30);
    refreshCombo->addItem(QStringLiteral("Every hour"), 60);
    refreshCombo->setCurrentIndex(qMax(0, refreshCombo->findData(m_store.refreshIntervalMinutes)));
    applyFinderComboPalette(refreshCombo, m_theme);
    acctForm->addRow(QStringLiteral("Refresh:"), refreshCombo);

    auto* openAcctBtn = new QPushButton(QStringLiteral("Open Internet Accounts\u2026"), acctTab);
    connect(openAcctBtn, &QPushButton::clicked, &dlg, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });
    acctForm->addRow(QString(), openAcctBtn);
    tabs->addTab(acctTab, QStringLiteral("Accounts"));

    // Tab 3: Template default fields
    auto* tplTab = new QWidget(tabs);
    auto* tplLay = new QVBoxLayout(tplTab);
    auto* tplHint = new QLabel(QStringLiteral("Fields shown by default when creating a new contact card:"), tplTab);
    tplHint->setWordWrap(true);
    tplLay->addWidget(tplHint);

    auto* tplGrid = new QHBoxLayout();
    auto* leftCol = new QVBoxLayout();
    auto* rightCol = new QVBoxLayout();
    const QList<QPair<QString, QString>> fieldDefs = {
        {QStringLiteral("prefix"), QStringLiteral("Prefix")},
        {QStringLiteral("middle"), QStringLiteral("Middle Name")},
        {QStringLiteral("suffix"), QStringLiteral("Suffix")},
        {QStringLiteral("phonetic"), QStringLiteral("Phonetic Name")},
        {QStringLiteral("nickname"), QStringLiteral("Nickname")},
        {QStringLiteral("jobTitle"), QStringLiteral("Job Title")},
        {QStringLiteral("department"), QStringLiteral("Department")},
        {QStringLiteral("url"), QStringLiteral("URL")},
        {QStringLiteral("birthday"), QStringLiteral("Birthday")},
        {QStringLiteral("address"), QStringLiteral("Address")},
        {QStringLiteral("related"), QStringLiteral("Related Name")},
        {QStringLiteral("im"), QStringLiteral("Instant Message")},
    };
    QVector<QPair<QString, QCheckBox*>> fieldChecks;
    for (int i = 0; i < fieldDefs.size(); ++i)
    {
        auto* chk = new QCheckBox(fieldDefs[i].second, tplTab);
        chk->setChecked(m_store.defaultTemplateFields.contains(fieldDefs[i].first));
        if (i < 6) leftCol->addWidget(chk);
        else rightCol->addWidget(chk);
        fieldChecks.append({fieldDefs[i].first, chk});
    }
    leftCol->addStretch();
    rightCol->addStretch();
    tplGrid->addLayout(leftCol);
    tplGrid->addLayout(rightCol);
    tplLay->addLayout(tplGrid);
    tabs->addTab(tplTab, QStringLiteral("Template"));

    lay->addWidget(tabs, 1);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    for (auto* b : btns->buttons()) b->setIcon(QIcon());
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted)
    {
        m_store.sortOrder = static_cast<ContactSortOrder>(sortCombo->currentData().toInt());
        m_store.nameDisplay = static_cast<ContactNameDisplay>(dispCombo->currentData().toInt());
        m_store.showListsSidebar = showSidebarChk->isChecked();
        m_store.refreshIntervalMinutes = refreshCombo->currentData().toInt();
        m_store.defaultTemplateFields.clear();
        for (const auto& pair : fieldChecks)
        {
            if (pair.second->isChecked()) m_store.defaultTemplateFields.append(pair.first);
        }
        ContactsStoreUtil::saveStore(m_store);
        m_sidebar->setVisible(m_store.showListsSidebar);
        const bool showSbLights = m_theme.unifiedChrome && m_store.showListsSidebar && (m_theme.buttonSide == QLatin1String("left"));
        const bool showTbLights = m_theme.unifiedChrome && !showSbLights;
        if (auto* row = findChild<QWidget*>(QStringLiteral("unifiedSidebarTrafficRow")))
        {
            row->setVisible(showSbLights);
        }
        if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedSidebarTrafficLights")))
        {
            lights->setVisible(showSbLights);
        }
        if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedToolbarTrafficLights")))
        {
            lights->setVisible(showTbLights);
        }
        applyRefreshInterval();
        syncMenuChecks();
        rebuildContactList();
    }
}

void ContactsWindow::importVCardFile()
{
    if (!m_client.hasWriteScope())
    {
        QMessageBox::information(this, QStringLiteral("Read-Only Google Contacts"),
                                 QStringLiteral("Reconnect Google in Internet Accounts to import contacts."));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import vCard"), QString(), QStringLiteral("vCard Files (*.vcf *.vcard);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        QMessageBox::warning(this, QStringLiteral("Import Error"), QStringLiteral("Could not open selected file."));
        return;
    }
    constexpr qint64 kMaxVCardFileBytes = 8 * 1024 * 1024;
    const QByteArray raw = file.read(kMaxVCardFileBytes + 1);
    if (raw.size() > kMaxVCardFileBytes)
    {
        showPlainWarning(this, QStringLiteral("File Too Large"), QStringLiteral("vCard file exceeds 8 MB limit."));
        return;
    }
    const auto parsed = ContactsVCardUtil::parseVCards(raw);
    if (parsed.isEmpty())
    {
        QMessageBox::information(this, QStringLiteral("Import vCard"),
                                 QStringLiteral("No valid contacts found in the selected file."));
        return;
    }
    constexpr int kMaxImportBatch = 250;
    const auto imported = parsed.mid(0, kMaxImportBatch);
    if (askPlainQuestion(this, QStringLiteral("Import vCard"),
                         QStringLiteral("Import %1 contact(s) into Google Contacts?").arg(imported.size())) !=
        QMessageBox::Yes)
    {
        return;
    }

    m_store.lastImportIds.clear();
    ContactsStoreUtil::saveStore(m_store);

    QPointer<ContactsWindow> self(this);
    auto batch = std::make_shared<QList<ContactsApiUtil::ContactDetail>>(imported);
    auto nextIdx = std::make_shared<int>(0);
    auto step = std::make_shared<std::function<void()>>();
    *step = [self, batch, nextIdx, step]() {
        if (!self)
        {
            *step = nullptr;
            return;
        }
        const int idx = *nextIdx;
        if (idx >= batch->size())
        {
            ContactsStoreUtil::saveStore(self->m_store);
            self->m_statusLabel->setText(QStringLiteral("Imported %1 contact(s).").arg(batch->size()));
            *step = nullptr;
            return;
        }
        *nextIdx = idx + 1;
        const bool isLast = (idx == batch->size() - 1);
        self->m_client.createContact(
            batch->at(idx),
            [self, batch, step, isLast](const QString& newId) {
                if (!self)
                {
                    *step = nullptr;
                    return;
                }
                if (!newId.isEmpty() && !self->m_store.lastImportIds.contains(newId))
                {
                    self->m_store.lastImportIds.append(newId);
                }
                if (isLast)
                {
                    ContactsStoreUtil::saveStore(self->m_store);
                    self->m_statusLabel->setText(QStringLiteral("Imported %1 contact(s).").arg(batch->size()));
                    *step = nullptr;
                }
                else
                {
                    (*step)();
                }
            },
            isLast);
    };
    m_statusLabel->setText(QStringLiteral("Importing %1 contact(s)\u2026").arg(imported.size()));
    (*step)();
}

void ContactsWindow::exportSingleVCard(const ContactsApiUtil::ContactDetail& contact)
{
    QString safeName = contact.name;
    safeName.replace(QLatin1Char('/'), QLatin1Char('_'));
    safeName.replace(QLatin1Char('\\'), QLatin1Char('_'));
    safeName = safeName.simplified();
    if (safeName.isEmpty()) safeName = QStringLiteral("contact");

    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export vCard"), safeName + QStringLiteral(".vcf"),
        QStringLiteral("vCard Files (*.vcf)"));
    if (path.isEmpty()) return;

    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
    {
        QMessageBox::warning(this, QStringLiteral("Export Error"), QStringLiteral("Could not open destination file."));
        return;
    }
    out.write(ContactsVCardUtil::serializeVCard(contact));
    if (!out.commit())
    {
        QMessageBox::warning(this, QStringLiteral("Export Error"), QStringLiteral("Failed to write vCard file."));
        return;
    }
    m_statusLabel->setText(QStringLiteral("Exported vCard for %1.").arg(contact.name));
}

void ContactsWindow::exportActiveListVCard()
{
    const auto list = contactsForCurrentFilter();
    if (list.isEmpty())
    {
        QMessageBox::information(this, QStringLiteral("Export vCard"), QStringLiteral("No contacts in the current list."));
        return;
    }
    QString safeName = activeListDisplayName();
    safeName.replace(QLatin1Char('/'), QLatin1Char('_'));
    safeName.replace(QLatin1Char(' '), QLatin1Char('-'));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export List as vCard"), safeName.toLower() + QStringLiteral(".vcf"),
        QStringLiteral("vCard Files (*.vcf)"));
    if (path.isEmpty()) return;

    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
    {
        QMessageBox::warning(this, QStringLiteral("Export Error"), QStringLiteral("Could not open destination file."));
        return;
    }
    out.write(ContactsVCardUtil::serializeVCards(list));
    if (!out.commit())
    {
        QMessageBox::warning(this, QStringLiteral("Export Error"), QStringLiteral("Failed to write vCard file."));
        return;
    }
    m_statusLabel->setText(QStringLiteral("Exported %1 contacts to vCard.").arg(list.size()));
}

void ContactsWindow::executeMergePair(const ContactsApiUtil::ContactDetail& primary,
                                      const ContactsApiUtil::ContactDetail& duplicate)
{
    if (primary.resourceId.isEmpty() || duplicate.resourceId.isEmpty() ||
        primary.resourceId == duplicate.resourceId)
    {
        return;
    }
    const auto merged = ContactsStoreUtil::mergeContacts(primary, duplicate);
    m_client.updateContact(merged);

    for (const QString& gId : duplicate.groupIds)
    {
        if (gId == QLatin1String("starred") || gId == QLatin1String("myContacts")) continue;
        if (!primary.groupIds.contains(gId))
        {
            m_client.modifyGroupMembership(gId, primary.resourceId, true);
        }
    }
    if (duplicate.starred && !primary.starred)
    {
        m_client.setContactStarred(primary.resourceId, true);
    }
    if (m_store.myCardResourceId == duplicate.resourceId)
    {
        m_store.myCardResourceId = primary.resourceId;
        ContactsStoreUtil::saveStore(m_store);
    }
    m_client.deleteContact(duplicate.resourceId);
}

void ContactsWindow::promptFindDuplicates()
{
    const auto pairs = ContactsStoreUtil::findDuplicateContacts(m_client.contacts());
    if (pairs.isEmpty())
    {
        QMessageBox::information(this, QStringLiteral("Look for Duplicates"),
                                 QStringLiteral("No duplicate contacts found."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Duplicate Contacts"));
    dlg.resize(560, 440);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));

    auto* lay = new QVBoxLayout(&dlg);
    auto* info = new QLabel(QStringLiteral("Found %1 possible duplicate pair(s):").arg(pairs.size()), &dlg);
    info->setTextFormat(Qt::PlainText);
    lay->addWidget(info);

    auto* listWidget = new QListWidget(&dlg);
    for (const auto& pair : pairs)
    {
        const auto* a = findContact(pair.primaryId);
        const auto* b = findContact(pair.duplicateId);
        if (!a || !b) continue;
        auto* it = new QListWidgetItem(
            QStringLiteral("%1  \u2194  %2   (%3)").arg(a->name, b->name, pair.reason), listWidget);
        it->setData(Qt::UserRole, pair.primaryId);
        it->setData(Qt::UserRole + 1, pair.duplicateId);
    }
    lay->addWidget(listWidget, 1);

    auto* preview = new QLabel(QStringLiteral("Select a pair to preview the merge."), &dlg);
    preview->setTextFormat(Qt::PlainText);
    preview->setWordWrap(true);
    lay->addWidget(preview);

    connect(listWidget, &QListWidget::currentItemChanged, &dlg, [this, preview](QListWidgetItem* cur, QListWidgetItem*) {
        if (!cur) return;
        const auto* a = findContact(cur->data(Qt::UserRole).toString());
        const auto* b = findContact(cur->data(Qt::UserRole + 1).toString());
        if (!a || !b) return;
        const auto merged = ContactsStoreUtil::mergeContacts(*a, *b);
        preview->setText(
            QStringLiteral("Keep: %1  |  Remove: %2\nMerged phones: %3  |  Emails: %4  |  Addresses: %5")
                .arg(a->name, b->name)
                .arg(merged.phones.size())
                .arg(merged.emails.size())
                .arg(merged.addresses.size()));
    });
    if (listWidget->count() > 0) listWidget->setCurrentRow(0);

    auto* btnRow = new QHBoxLayout();
    auto* mergeSelBtn = new QPushButton(QStringLiteral("Merge Selected"), &dlg);
    auto* mergeAllBtn = new QPushButton(QStringLiteral("Merge All"), &dlg);
    auto* closeBtns = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    for (auto* b : closeBtns->buttons()) b->setIcon(QIcon());
    connect(closeBtns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    connect(mergeSelBtn, &QPushButton::clicked, &dlg, [&]() {
        auto* cur = listWidget->currentItem();
        if (!cur) return;
        const auto* a = findContact(cur->data(Qt::UserRole).toString());
        const auto* b = findContact(cur->data(Qt::UserRole + 1).toString());
        if (!a || !b) return;
        if (askPlainQuestion(&dlg, QStringLiteral("Merge Contacts"),
                             QStringLiteral("Merge \u201C%1\u201D into \u201C%2\u201D and delete the duplicate?")
                                 .arg(b->name, a->name)) == QMessageBox::Yes)
        {
            executeMergePair(*a, *b);
            dlg.accept();
        }
    });
    connect(mergeAllBtn, &QPushButton::clicked, &dlg, [&]() {
        if (QMessageBox::question(&dlg, QStringLiteral("Merge All Duplicates"),
                                  QStringLiteral("Merge all %1 duplicate pair(s) and remove duplicate cards?")
                                      .arg(pairs.size())) != QMessageBox::Yes)
        {
            return;
        }
        QSet<QString> removedIds;
        for (const auto& pair : pairs)
        {
            if (removedIds.contains(pair.primaryId) || removedIds.contains(pair.duplicateId)) continue;
            const auto* a = findContact(pair.primaryId);
            const auto* b = findContact(pair.duplicateId);
            if (!a || !b) continue;
            executeMergePair(*a, *b);
            removedIds.insert(pair.duplicateId);
        }
        dlg.accept();
    });

    btnRow->addWidget(mergeSelBtn);
    btnRow->addWidget(mergeAllBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtns);
    lay->addLayout(btnRow);
    dlg.exec();
}

void ContactsWindow::promptMergeWithContact(const ContactsApiUtil::ContactDetail& primary)
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Merge Contact"));
    dlg.resize(440, 220);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));

    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();
    auto* targetCombo = new QComboBox(&dlg);
    for (const auto& c : m_client.contacts())
    {
        if (c.resourceId == primary.resourceId) continue;
        targetCombo->addItem(c.name, c.resourceId);
    }
    if (targetCombo->count() == 0)
    {
        QMessageBox::information(this, QStringLiteral("Merge Contact"), QStringLiteral("No other contacts to merge with."));
        return;
    }
    applyFinderComboPalette(targetCombo, m_theme);
    auto* mergeLbl = new QLabel(QStringLiteral("Merge into \u201C%1\u201D:").arg(primary.name), &dlg);
    mergeLbl->setTextFormat(Qt::PlainText);
    form->addRow(mergeLbl, targetCombo);
    lay->addLayout(form);

    auto* preview = new QLabel(&dlg);
    preview->setTextFormat(Qt::PlainText);
    preview->setWordWrap(true);
    lay->addWidget(preview);

    auto updatePreview = [&]() {
        const auto* other = findContact(targetCombo->currentData().toString());
        if (!other) return;
        const auto merged = ContactsStoreUtil::mergeContacts(primary, *other);
        preview->setText(
            QStringLiteral("Result will have %1 phone(s), %2 email(s), %3 address(es). \u201C%4\u201D will be deleted.")
                .arg(merged.phones.size())
                .arg(merged.emails.size())
                .arg(merged.addresses.size())
                .arg(other->name));
    };
    connect(targetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, updatePreview);
    updatePreview();

    lay->addStretch();
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Cancel, &dlg);
    auto* mergeBtn = btns->addButton(QStringLiteral("Merge"), QDialogButtonBox::AcceptRole);
    mergeBtn->setDefault(true);
    for (auto* b : btns->buttons()) b->setIcon(QIcon());
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted)
    {
        if (const auto* other = findContact(targetCombo->currentData().toString()))
        {
            executeMergePair(primary, *other);
        }
    }
}

void ContactsWindow::makeMyCard(const QString& resourceId)
{
    m_store.myCardResourceId = resourceId;
    ContactsStoreUtil::saveStore(m_store);
    rebuildContactList();
    updateActionStates();
}

void ContactsWindow::goToMyCard()
{
    if (m_store.myCardResourceId.isEmpty()) return;
    if (findContact(m_store.myCardResourceId))
    {
        m_activeResourceId = m_store.myCardResourceId;
        selectSidebarFilter(SidebarFilter::AllContacts);
    }
}

void ContactsWindow::deleteContactWithConfirm(const ContactsApiUtil::ContactDetail& contact)
{
    if (askPlainQuestion(this, QStringLiteral("Delete Contact"),
                         QStringLiteral("Delete \u201C%1\u201D?").arg(contact.name)) == QMessageBox::Yes)
    {
        m_client.deleteContact(contact.resourceId);
    }
}

void ContactsWindow::showContactContextMenu(const ContactsApiUtil::ContactDetail& contact, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* openAct = menu.addAction(QStringLiteral("Open in Separate Window"));
    auto* editAct = menu.addAction(QStringLiteral("Edit Card\u2026"));
    editAct->setEnabled(m_client.hasWriteScope());
    auto* starAct = menu.addAction(contact.starred ? QStringLiteral("Unstar") : QStringLiteral("Star"));
    starAct->setEnabled(m_client.hasWriteScope());

    QHash<QAction*, QString> addMap;
    QHash<QAction*, QString> remMap;
    if (contact.provider == ContactsApiUtil::ContactProvider::Google &&
        !m_client.groups().isEmpty() && m_client.hasGoogleWriteScope())
    {
        auto* grpMenu = menu.addMenu(QStringLiteral("Lists"));
        for (const auto& g : m_client.groups())
        {
            if (g.provider != ContactsApiUtil::ContactProvider::Google) continue;
            const bool inGroup = contact.groupIds.contains(g.groupId);
            QAction* act = grpMenu->addAction(
                inGroup ? QStringLiteral("\u2713  %1").arg(g.name) : QStringLiteral("    %1").arg(g.name));
            if (inGroup) remMap.insert(act, g.groupId);
            else addMap.insert(act, g.groupId);
        }
        if (grpMenu->isEmpty()) grpMenu->menuAction()->setVisible(false);
    }

    auto* myCardAct = menu.addAction(QStringLiteral("Make This My Card"));
    auto* exportAct = menu.addAction(QStringLiteral("Export vCard\u2026"));
    menu.addSeparator();
    auto* delAct = menu.addAction(QStringLiteral("Delete Contact"));
    delAct->setEnabled(m_client.hasWriteScope());

    QAction* picked = menu.exec(globalPos);
    if (!picked) return;
    if (picked == openAct) openInSeparateWindow(contact);
    else if (picked == editAct) enterEditMode(contact, false);
    else if (picked == starAct) m_client.setContactStarred(contact.resourceId, !contact.starred);
    else if (picked == myCardAct) makeMyCard(contact.resourceId);
    else if (picked == exportAct) exportSingleVCard(contact);
    else if (picked == delAct) deleteContactWithConfirm(contact);
    else if (addMap.contains(picked)) m_client.modifyGroupMembership(addMap.value(picked), contact.resourceId, true);
    else if (remMap.contains(picked)) m_client.modifyGroupMembership(remMap.value(picked), contact.resourceId, false);
}

void ContactsWindow::showGroupContextMenu(const ContactsApiUtil::ContactGroup& group, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* renAct = menu.addAction(QStringLiteral("Rename List\u2026"));
    renAct->setEnabled(m_client.hasWriteScope());
    auto* delAct = menu.addAction(QStringLiteral("Delete List"));
    delAct->setEnabled(m_client.hasWriteScope());
    QAction* picked = menu.exec(globalPos);
    if (picked == renAct) promptRenameGroup(group);
    else if (picked == delAct) deleteGroup(group);
}

void ContactsWindow::showSmartListContextMenu(const ContactSmartList& rule, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* editAct = menu.addAction(QStringLiteral("Edit Smart List\u2026"));
    auto* delAct = menu.addAction(QStringLiteral("Delete Smart List"));
    QAction* picked = menu.exec(globalPos);
    if (picked == editAct) promptNewOrEditSmartList(rule.id);
    else if (picked == delAct) deleteSmartList(rule.id);
}

void ContactsWindow::showFieldContextMenu(const QString& label, const QString& value, const QString& kind,
                                          const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* copyAct = menu.addAction(QStringLiteral("Copy %1").arg(label));
    QAction* actionAct = nullptr;
    if (kind == QLatin1String("email")) actionAct = menu.addAction(QStringLiteral("Send Email"));
    else if (kind == QLatin1String("phone")) actionAct = menu.addAction(QStringLiteral("Dial Phone"));
    else if (kind == QLatin1String("address")) actionAct = menu.addAction(QStringLiteral("Open in Maps"));
    else if (kind == QLatin1String("url")) actionAct = menu.addAction(QStringLiteral("Open Website"));

    QAction* picked = menu.exec(globalPos);
    if (!picked) return;
    if (picked == copyAct)
    {
        copyToClipboard(value, label.toLower());
    }
    else if (picked == actionAct)
    {
        if (kind == QLatin1String("email"))
        {
            const QUrl u = buildSafeMailtoUrl(value);
            if (u.isValid()) QDesktopServices::openUrl(u);
        }
        else if (kind == QLatin1String("phone"))
        {
            const QString clean = sanitizePhoneForTel(value);
            if (!clean.isEmpty()) QDesktopServices::openUrl(QUrl(QStringLiteral("tel:%1").arg(clean)));
        }
        else if (kind == QLatin1String("address"))
        {
            const QUrl u(ContactsStoreUtil::buildMapsSearchUrl(value));
            if (isSafeHttpsUrl(u)) QDesktopServices::openUrl(u);
        }
        else if (kind == QLatin1String("url"))
        {
            const QUrl u(value, QUrl::StrictMode);
            if (isSafeHttpUrl(u)) QDesktopServices::openUrl(u);
        }
    }
}
