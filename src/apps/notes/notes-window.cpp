#include "notes-window.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPdfDocument>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPrintDialog>
#include <QPrinter>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTreeWidget>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

#include "google-token.hpp"
#include "notes-attachments.hpp"
#include "notes-crypto.hpp"
#include "notes-media-dialogs.hpp"

namespace
{

const char* const kNoteMimeType = "application/x-mavernix-note";
const char* const kQuickNotesFolder = "Quick Notes";
const char* const kCloudAccountId = "cloud";
const char* const kLocalAccountId = "local";

QString notesGoldHex(bool dark)
{
    return dark ? QStringLiteral("#ffd60a") : QStringLiteral("#d69800");
}

QColor notesGoldColor(bool dark)
{
    return dark ? QColor(QStringLiteral("#ffd60a")) : QColor(QStringLiteral("#d69800"));
}

QString rgbaCss(const QColor& c)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

void clearDialogButtonIcons(QDialogButtonBox* box)
{
    if (!box)
    {
        return;
    }
    for (QAbstractButton* btn : box->buttons())
    {
        btn->setIcon(QIcon());
    }
}

void clearLayoutWidgets(QLayout* layout)
{
    if (!layout)
    {
        return;
    }
    while (QLayoutItem* item = layout->takeAt(0))
    {
        if (QWidget* w = item->widget())
        {
            w->deleteLater();
        }
        else if (QLayout* sub = item->layout())
        {
            clearLayoutWidgets(sub);
            delete sub;
        }
        delete item;
    }
}

QPixmap roundedThumbnail(const QString& path, int sizePx)
{
    QPixmap src(path);
    if (src.isNull())
    {
        return QPixmap();
    }
    const QPixmap scaled = src.scaled(sizePx, sizePx, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int x = (scaled.width() - sizePx) / 2;
    const int y = (scaled.height() - sizePx) / 2;
    const QPixmap cropped = scaled.copy(x, y, sizePx, sizePx);

    QPixmap out(sizePx, sizePx);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, sizePx, sizePx), 7.0, 7.0);
    p.setClipPath(clip);
    p.drawPixmap(0, 0, cropped);
    return out;
}

// Simple wrapping flow layout for #tag pills.
class FlowLayout : public QLayout
{
  public:
    explicit FlowLayout(QWidget* parent = nullptr, int hSpacing = 5, int vSpacing = 5)
        : QLayout(parent), m_hSpace(hSpacing), m_vSpace(vSpacing)
    {
    }
    ~FlowLayout() override
    {
        QLayoutItem* item = nullptr;
        while ((item = takeAt(0)) != nullptr)
        {
            delete item;
        }
    }

    void addItem(QLayoutItem* item) override { m_items.append(item); }
    int horizontalSpacing() const { return m_hSpace; }
    int verticalSpacing() const { return m_vSpace; }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return doLayout(QRect(0, 0, width, 0), true); }
    int count() const override { return m_items.size(); }
    QLayoutItem* itemAt(int index) const override { return m_items.value(index); }
    QSize minimumSize() const override
    {
        QSize s;
        for (const QLayoutItem* item : m_items)
        {
            s = s.expandedTo(item->minimumSize());
        }
        const QMargins m = contentsMargins();
        return s + QSize(m.left() + m.right(), m.top() + m.bottom());
    }
    void setGeometry(const QRect& rect) override
    {
        QLayout::setGeometry(rect);
        doLayout(rect, false);
    }
    QSize sizeHint() const override { return minimumSize(); }
    QLayoutItem* takeAt(int index) override
    {
        return (index >= 0 && index < m_items.size()) ? m_items.takeAt(index) : nullptr;
    }

  private:
    int doLayout(const QRect& rect, bool testOnly) const
    {
        const QMargins m = contentsMargins();
        const QRect eff = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
        int x = eff.x();
        int y = eff.y();
        int lineHeight = 0;

        for (QLayoutItem* item : m_items)
        {
            const QSize hint = item->sizeHint();
            int nextX = x + hint.width() + m_hSpace;
            if (nextX - m_hSpace > eff.right() && lineHeight > 0)
            {
                x = eff.x();
                y = y + lineHeight + m_vSpace;
                nextX = x + hint.width() + m_hSpace;
                lineHeight = 0;
            }
            if (!testOnly)
            {
                item->setGeometry(QRect(QPoint(x, y), hint));
            }
            x = nextX;
            lineHeight = qMax(lineHeight, hint.height());
        }
        return y + lineHeight - rect.y() + m.bottom();
    }

    QList<QLayoutItem*> m_items;
    int m_hSpace = 5;
    int m_vSpace = 5;
};

// Wayland-safe draggable QListWidget for Notes List View.
class NotesListWidget : public QListWidget
{
  public:
    explicit NotesListWidget(QWidget* parent = nullptr) : QListWidget(parent)
    {
        setDragEnabled(true);
        setDragDropMode(QAbstractItemView::DragOnly);
        setSelectionMode(QAbstractItemView::SingleSelection);
    }

  protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            m_dragStartPos = event->pos();
        }
        QListWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!(event->buttons() & Qt::LeftButton))
        {
            return;
        }
        if ((event->pos() - m_dragStartPos).manhattanLength() < QApplication::startDragDistance())
        {
            return;
        }
        QListWidgetItem* item = itemAt(m_dragStartPos);
        if (!item || !(item->flags() & Qt::ItemIsSelectable))
        {
            return;
        }
        const QString noteKey = item->data(Qt::UserRole).toString();
        if (noteKey.isEmpty())
        {
            return;
        }

        // Parent QDrag to window() so ephemeral row rebuilds on Wayland never wedge future drags.
        auto* drag = new QDrag(window());
        auto* mime = new QMimeData();
        mime->setData(QLatin1String(kNoteMimeType), noteKey.toUtf8());
        drag->setMimeData(mime);
        drag->exec(Qt::MoveAction);
    }

  private:
    QPoint m_dragStartPos;
};

// Wayland-safe drop target sidebar QTreeWidget.
class NotesSidebarTreeWidget : public QTreeWidget
{
  public:
    using DropHandler = std::function<void(const QString& noteKey, const QString& kind, const QString& accountId,
                                           const QString& folderPath)>;

    explicit NotesSidebarTreeWidget(QWidget* parent = nullptr) : QTreeWidget(parent)
    {
        setAcceptDrops(true);
        setDragDropMode(QAbstractItemView::DropOnly);
        setDropIndicatorShown(true);
    }

    void setDropHandler(DropHandler handler) { m_onDrop = std::move(handler); }

  protected:
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kNoteMimeType)))
        {
            event->acceptProposedAction();
            return;
        }
        event->ignore();
    }

    void dragMoveEvent(QDragMoveEvent* event) override
    {
        if (!event->mimeData()->hasFormat(QLatin1String(kNoteMimeType)))
        {
            event->ignore();
            return;
        }
        QTreeWidgetItem* target = itemAt(event->position().toPoint());
        if (isValidDropTarget(target))
        {
            event->acceptProposedAction();
            return;
        }
        event->ignore();
    }

    void dropEvent(QDropEvent* event) override
    {
        if (!event->mimeData()->hasFormat(QLatin1String(kNoteMimeType)))
        {
            event->ignore();
            return;
        }
        QTreeWidgetItem* target = itemAt(event->position().toPoint());
        if (!isValidDropTarget(target))
        {
            event->ignore();
            return;
        }
        const QString noteKey = QString::fromUtf8(event->mimeData()->data(QLatin1String(kNoteMimeType)));
        const QString kind = target->data(0, Qt::UserRole).toString();
        const QString accountId = target->data(0, Qt::UserRole + 1).toString();
        const QString folderPath = target->data(0, Qt::UserRole + 2).toString();
        event->acceptProposedAction();

        if (m_onDrop && !noteKey.isEmpty())
        {
            DropHandler handler = m_onDrop;
            QTimer::singleShot(0, this, [handler = std::move(handler), noteKey, kind, accountId, folderPath]() {
                handler(noteKey, kind, accountId, folderPath);
            });
        }
    }

  private:
    static bool isValidDropTarget(QTreeWidgetItem* item)
    {
        if (!item)
        {
            return false;
        }
        const QString kind = item->data(0, Qt::UserRole).toString();
        return kind == QLatin1String("root") || kind == QLatin1String("folder") ||
               kind == QLatin1String("trash") || kind == QLatin1String("quick_notes");
    }

    DropHandler m_onDrop;
};

// Clickable, draggable Gallery Card widget.
class NoteGalleryCard : public QFrame
{
  public:
    NoteGalleryCard(const NoteRef& ref, const QString& title, const QString& dateText, const QString& snippet,
                    const QString& folderBadge, bool pinned, const QString& thumbPath, bool selected,
                    const FinderThemeSpec& theme, std::function<void(const NoteRef&)> onClick,
                    std::function<void(const NoteRef&)> onDoubleClick,
                    std::function<void(const NoteRef&, const QPoint&)> onContextMenu, QWidget* parent = nullptr)
        : QFrame(parent), m_ref(ref), m_onClick(std::move(onClick)), m_onDoubleClick(std::move(onDoubleClick)),
          m_onContextMenu(std::move(onContextMenu))
    {
        setFrameShape(QFrame::StyledPanel);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(164, 152);
        setContextMenuPolicy(Qt::CustomContextMenu);

        const QColor gold = notesGoldColor(theme.dark);
        const QColor cardBg = theme.contentBg;
        const QColor borderCol = selected ? gold : theme.divider;
        const int borderW = selected ? 2 : 1;
        setStyleSheet(
            QStringLiteral("NoteGalleryCard { background-color: %1; border: %2px solid %3; border-radius: 10px; }")
                .arg(finderCssColor(cardBg))
                .arg(borderW)
                .arg(finderCssColor(borderCol)));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(8, 8, 8, 7);
        lay->setSpacing(4);

        // Mini preview area (thumbnail or text excerpt)
        auto* previewFrame = new QFrame(this);
        previewFrame->setFixedHeight(78);
        previewFrame->setStyleSheet(
            QStringLiteral("QFrame { background-color: %1; border-radius: 6px; border: none; }")
                .arg(theme.altRowBg.name(QColor::HexRgb)));
        auto* pLay = new QVBoxLayout(previewFrame);
        pLay->setContentsMargins(6, 5, 6, 5);

        if (!thumbPath.isEmpty())
        {
            const QPixmap pm(thumbPath);
            if (!pm.isNull())
            {
                auto* imgLabel = new QLabel(previewFrame);
                imgLabel->setAlignment(Qt::AlignCenter);
                imgLabel->setPixmap(pm.scaled(136, 68, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
                imgLabel->setStyleSheet(QStringLiteral("background: transparent; border-radius: 4px;"));
                pLay->setContentsMargins(0, 0, 0, 0);
                pLay->addWidget(imgLabel);
            }
        }
        else
        {
            auto* excerpt = new QLabel(snippet.isEmpty() ? title : snippet, previewFrame);
            excerpt->setTextFormat(Qt::PlainText);
            excerpt->setWordWrap(true);
            excerpt->setAlignment(Qt::AlignLeft | Qt::AlignTop);
            excerpt->setStyleSheet(
                QStringLiteral("background: transparent; font-size: 9px; color: %1;")
                    .arg(theme.mutedText.name(QColor::HexRgb)));
            pLay->addWidget(excerpt);
        }
        lay->addWidget(previewFrame);

        const QString pinMark = pinned ? QStringLiteral("\u2605 ") : QString();
        auto* titleLbl = new QLabel(pinMark + title, this);
        titleLbl->setTextFormat(Qt::PlainText);
        titleLbl->setStyleSheet(
            QStringLiteral("font-size: 12px; font-weight: 600; color: %1; border: none; background: transparent;")
                .arg(theme.textColor.name(QColor::HexRgb)));
        titleLbl->setMaximumHeight(18);
        lay->addWidget(titleLbl);

        auto* metaRow = new QHBoxLayout();
        metaRow->setContentsMargins(0, 0, 0, 0);
        metaRow->setSpacing(4);
        auto* dateLbl = new QLabel(dateText, this);
        dateLbl->setTextFormat(Qt::PlainText);
        dateLbl->setStyleSheet(
            QStringLiteral("font-size: 10px; color: %1; border: none; background: transparent;")
                .arg(theme.mutedText.name(QColor::HexRgb)));
        metaRow->addWidget(dateLbl);
        metaRow->addStretch();
        if (!folderBadge.isEmpty())
        {
            auto* fLbl = new QLabel(folderBadge, this);
            fLbl->setTextFormat(Qt::PlainText);
            fLbl->setStyleSheet(
                QStringLiteral("font-size: 10px; color: %1; border: none; background: transparent;")
                    .arg(theme.mutedText.name(QColor::HexRgb)));
            metaRow->addWidget(fLbl);
        }
        lay->addLayout(metaRow);

        connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            if (m_onContextMenu)
            {
                m_onContextMenu(m_ref, mapToGlobal(pos));
            }
        });
    }

  protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            m_dragStart = event->pos();
            if (m_onClick)
            {
                m_onClick(m_ref);
            }
        }
        QFrame::mousePressEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_onDoubleClick)
        {
            m_onDoubleClick(m_ref);
        }
        QFrame::mouseDoubleClickEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!(event->buttons() & Qt::LeftButton))
        {
            return;
        }
        if ((event->pos() - m_dragStart).manhattanLength() < QApplication::startDragDistance())
        {
            return;
        }
        auto* drag = new QDrag(window());
        auto* mime = new QMimeData();
        mime->setData(QLatin1String(kNoteMimeType), m_ref.key().toUtf8());
        drag->setMimeData(mime);
        drag->exec(Qt::MoveAction);
    }

  private:
    NoteRef m_ref;
    QPoint m_dragStart;
    std::function<void(const NoteRef&)> m_onClick;
    std::function<void(const NoteRef&)> m_onDoubleClick;
    std::function<void(const NoteRef&, const QPoint&)> m_onContextMenu;
};

} // namespace

NoteRef NoteRef::fromKey(const QString& key)
{
    const int colon = key.indexOf(QLatin1Char(':'));
    if (colon <= 0 || colon + 1 >= key.size())
    {
        return {};
    }
    return NoteRef{key.left(colon), key.mid(colon + 1)};
}

// ============================================================================
// NotePopoutWindow
// ============================================================================

NotePopoutWindow::NotePopoutWindow(NotesStore* store, const NoteRef& ref, int fontSizePt,
                                   FinderThemeEngine* themeEngine, bool quickNoteMode, QWidget* parent)
    : QMainWindow(parent), m_store(store), m_ref(ref), m_quickNoteMode(quickNoteMode), m_fontSizePt(fontSizePt),
      m_themeEngine(themeEngine)
{
    setAttribute(Qt::WA_DeleteOnClose, true);
    resize(quickNoteMode ? 460 : 620, quickNoteMode ? 380 : 520);
    setMinimumSize(360, 260);
    if (quickNoteMode)
    {
        setWindowFlags(windowFlags() | Qt::WindowStaysOnTopHint);
    }

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(500);
    connect(&m_saveTimer, &QTimer::timeout, this, &NotePopoutWindow::flushSave);

    auto* central = new QWidget(this);
    auto* lay = new QVBoxLayout(central);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    m_toolbar = new QWidget(central);
    m_toolbar->setObjectName(QStringLiteral("notesToolbar"));
    auto* tb = new QHBoxLayout(m_toolbar);
    tb->setContentsMargins(12, 7, 12, 7);
    tb->setSpacing(8);

    m_titleLabel = new QLabel(quickNoteMode ? QStringLiteral("Quick Note") : QStringLiteral("Note"), m_toolbar);
    m_titleLabel->setTextFormat(Qt::PlainText);
    m_titleLabel->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 13px; background: transparent;"));
    tb->addWidget(m_titleLabel, 1);

    m_statusLabel = new QLabel(m_toolbar);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setStyleSheet(QStringLiteral("font-size: 11px; background: transparent;"));
    tb->addWidget(m_statusLabel);

    if (quickNoteMode)
    {
        auto* openMainBtn = new QPushButton(QStringLiteral("Open in Notes"), m_toolbar);
        connect(openMainBtn, &QPushButton::clicked, this, [this]() {
            flushSave();
            emit openInMainRequested(m_ref);
        });
        tb->addWidget(openMainBtn);
    }

    auto* aaBtn = new QPushButton(QStringLiteral("Aa"), m_toolbar);
    aaBtn->setToolTip(QStringLiteral("Formatting"));
    auto* aaMenu = new QMenu(aaBtn);
    aaMenu->addAction(QStringLiteral("Title"), this, [this]() { m_editor->setParagraphStyle(NotesFormat::ParagraphStyle::Title); });
    aaMenu->addAction(QStringLiteral("Heading"), this, [this]() { m_editor->setParagraphStyle(NotesFormat::ParagraphStyle::Heading); });
    aaMenu->addAction(QStringLiteral("Subheading"), this, [this]() { m_editor->setParagraphStyle(NotesFormat::ParagraphStyle::Subheading); });
    aaMenu->addAction(QStringLiteral("Body"), this, [this]() { m_editor->setParagraphStyle(NotesFormat::ParagraphStyle::Body); });
    aaMenu->addAction(QStringLiteral("Monostyled"), this, [this]() { m_editor->setParagraphStyle(NotesFormat::ParagraphStyle::Monostyled); });
    aaMenu->addAction(QStringLiteral("Block Quote"), this, [this]() { m_editor->setParagraphStyle(NotesFormat::ParagraphStyle::Quote); });
    aaMenu->addSeparator();
    aaMenu->addAction(QStringLiteral("Bold"), this, [this]() { m_editor->toggleBold(); });
    aaMenu->addAction(QStringLiteral("Italic"), this, [this]() { m_editor->toggleItalic(); });
    aaMenu->addAction(QStringLiteral("Underline"), this, [this]() { m_editor->toggleUnderline(); });
    aaMenu->addAction(QStringLiteral("Strikethrough"), this, [this]() { m_editor->toggleStrikethrough(); });
    aaMenu->addSeparator();
    aaMenu->addAction(QStringLiteral("Bulleted List"), this, [this]() { m_editor->toggleListStyle(NotesFormat::ListKind::Bullet); });
    aaMenu->addAction(QStringLiteral("Dashed List"), this, [this]() { m_editor->toggleListStyle(NotesFormat::ListKind::Dashed); });
    aaMenu->addAction(QStringLiteral("Numbered List"), this, [this]() { m_editor->toggleListStyle(NotesFormat::ListKind::Numbered); });
    aaMenu->addAction(QStringLiteral("Divider"), this, [this]() { m_editor->insertDivider(); });
    aaBtn->setMenu(aaMenu);
    tb->addWidget(aaBtn);

    auto* chkBtn = new QPushButton(QStringLiteral("\u2611"), m_toolbar);
    chkBtn->setToolTip(QStringLiteral("Checklist"));
    connect(chkBtn, &QPushButton::clicked, this, [this]() { m_editor->toggleListStyle(NotesFormat::ListKind::Checklist); });
    tb->addWidget(chkBtn);

    lay->addWidget(m_toolbar);

    m_editor = new NotesTextEdit(central);
    connect(m_editor, &NotesTextEdit::documentEdited, this, [this]() {
        if (m_loading)
        {
            return;
        }
        m_dirty = true;
        m_statusLabel->setText(QStringLiteral("Saving…"));
        m_saveTimer.start();
    });
    connect(m_editor, &NotesTextEdit::noteLinkClicked, this, &NotePopoutWindow::noteLinkClicked);
    lay->addWidget(m_editor, 1);

    setCentralWidget(central);

    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+S")), this), &QShortcut::activated, this,
            &NotePopoutWindow::flushSave);
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+W")), this), &QShortcut::activated, this,
            &QWidget::close);

    if (m_themeEngine)
    {
        applyTheme(m_themeEngine->spec());
        connect(m_themeEngine, &FinderThemeEngine::themeChanged, this, &NotePopoutWindow::applyTheme);
    }
    loadContent();
}

void NotePopoutWindow::paintEvent(QPaintEvent* event)
{
    if (!m_theme.windowTexture.isNull())
    {
        QPainter p(this);
        p.drawTiledPixmap(rect(), m_theme.windowTexture);
    }
    QMainWindow::paintEvent(event);
}

void NotePopoutWindow::closeEvent(QCloseEvent* event)
{
    flushSave();
    QMainWindow::closeEvent(event);
}

void NotePopoutWindow::loadContent()
{
    if (!m_store)
    {
        return;
    }
    for (const auto& entry : m_store->notes())
    {
        if (entry.relPath == m_ref.relPath)
        {
            m_loading = true;
            m_editor->loadMarkdown(entry.content, m_store->rootDir());
            m_editor->setReadOnlyMode(entry.trashed);
            m_loading = false;
            m_titleLabel->setText(m_quickNoteMode ? QStringLiteral("Quick Note") : entry.title);
            setWindowTitle(m_quickNoteMode ? QStringLiteral("Quick Note") : entry.title);
            m_statusLabel->setText(entry.trashed ? QStringLiteral("Read-only") : QStringLiteral("Saved"));
            return;
        }
    }
    m_statusLabel->setText(QStringLiteral("Missing"));
}

void NotePopoutWindow::syncFromStore()
{
    if (m_dirty || !m_store)
    {
        return;
    }
    for (const auto& entry : m_store->notes())
    {
        if (entry.relPath == m_ref.relPath)
        {
            if (m_editor->toMarkdown() != entry.content)
            {
                m_loading = true;
                m_editor->loadMarkdown(entry.content, m_store->rootDir());
                m_loading = false;
            }
            m_titleLabel->setText(m_quickNoteMode ? QStringLiteral("Quick Note") : entry.title);
            setWindowTitle(m_quickNoteMode ? QStringLiteral("Quick Note") : entry.title);
            return;
        }
    }
}

void NotePopoutWindow::flushSave()
{
    m_saveTimer.stop();
    if (!m_dirty || !m_store)
    {
        return;
    }
    m_dirty = false;
    const QString text = m_editor->toMarkdown();
    if (m_store->saveNote(m_ref.relPath, text))
    {
        const auto parsed = NotesStoreUtil::extractTitleAndSnippet(text);
        if (!m_quickNoteMode)
        {
            m_titleLabel->setText(parsed.first);
            setWindowTitle(parsed.first);
        }
        m_statusLabel->setText(QStringLiteral("Saved"));
        emit noteSaved(m_ref);
    }
    else
    {
        m_statusLabel->setText(QStringLiteral("Save failed"));
    }
}

void NotePopoutWindow::setEditorFontSize(int pt)
{
    m_fontSizePt = qBound(11, pt, 22);
    applyTheme(m_theme);
}

void NotePopoutWindow::setEditorOptions(bool autoSortChecked, const QString& mathNotesMode)
{
    if (m_editor)
    {
        m_editor->setAutoSortCheckedItems(autoSortChecked);
        m_editor->setMathNotesMode(mathNotesMode);
    }
}

void NotePopoutWindow::setNoteLinkCandidates(const QList<NoteLinkCandidate>& candidates)
{
    if (m_editor)
    {
        m_editor->setNoteLinkCandidates(candidates);
    }
}

void NotePopoutWindow::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    const bool isGlass = (spec.era == FinderEra::LiquidGlass);
    const QString tbGrad = isGlass
                               ? QStringLiteral("QWidget#notesToolbar { background: %1; border-bottom: none; color: %2; }")
                                     .arg(finderCssColor(spec.contentBg), finderCssColor(spec.textColor))
                               : QStringLiteral(
                                     "QWidget#notesToolbar { background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2);"
                                     "border-bottom: 1px solid %3; color: %4; }")
                                     .arg(finderCssColor(spec.toolbarTop))
                                     .arg(finderCssColor(spec.toolbarBottom))
                                     .arg(finderCssColor(spec.toolbarBorder))
                                     .arg(finderCssColor(spec.textColor));
    m_toolbar->setStyleSheet(tbGrad);
    m_statusLabel->setStyleSheet(
        QStringLiteral("font-size: 11px; color: %1; background: transparent; border: none;")
            .arg(finderCssColor(spec.mutedText)));
    m_titleLabel->setStyleSheet(
        QStringLiteral("font-weight: 600; font-size: 13px; color: %1; background: transparent; border: none;")
            .arg(finderCssColor(spec.textColor)));
    m_editor->applyTheme(spec, m_fontSizePt);
    setStyleSheet(finderDialogStylesheet(spec));
    update();
}

// ============================================================================
// NotesWindow
// ============================================================================

NotesWindow::NotesWindow(QWidget* parent)
    : QMainWindow(parent), m_themeEngine(this), m_primaryStore(QString(), this),
      m_prefs(NotesStoreUtil::loadNotesPrefs())
{
    setWindowTitle(QStringLiteral("Notes"));
    resize(1160, 720);
    setMinimumSize(820, 500);

    m_theme = m_themeEngine.spec();
    m_primaryStore.setAccountId(m_primaryStore.usingGoogleDrive() ? QLatin1String(kCloudAccountId)
                                                                  : QLatin1String(kLocalAccountId));
    syncLocalStorePresence();
    connectStoreSignals(&m_primaryStore);

    m_selection.mode = SidebarMode::AccountAll;
    m_selection.accountId = m_primaryStore.accountId();

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(600);
    connect(&m_saveTimer, &QTimer::timeout, this, &NotesWindow::flushPendingSave);

    m_lockTimer.setSingleShot(true);
    connect(&m_lockTimer, &QTimer::timeout, this, &NotesWindow::lockAllNotes);
    resetLockTimer();

    setupMenus();
    setupUi();

    connect(&m_themeEngine, &FinderThemeEngine::themeChanged, this, &NotesWindow::applyEraTheme);
    applyEraTheme(m_themeEngine.spec());

    setSidebarVisible(m_prefs.sidebarVisible);
    setViewMode(m_prefs.galleryView);
    m_richEditor->setAutoSortCheckedItems(m_prefs.autoSortCheckedItems);
    m_richEditor->setMathNotesMode(m_prefs.mathNotesMode);
    refreshNoteLinkCandidates();
    rebuildSidebar();
    rebuildTagsBar();
    rebuildNotesView();

    const auto entries = filteredEntries();
    if (!entries.isEmpty())
    {
        loadNoteIntoEditor(NoteRef{entries.first().accountId, entries.first().entry.relPath});
    }
    else
    {
        loadNoteIntoEditor({});
    }
}

NotesWindow::~NotesWindow() = default;

NotePopoutWindow* NotesWindow::createStandaloneQuickNoteWindow(QWidget* parent)
{
    auto* themeEngine = new FinderThemeEngine();
    auto prefs = NotesStoreUtil::loadNotesPrefs();
    NotesStore* store = nullptr;

    NotesStore primary;
    const QString cloudId = primary.usingGoogleDrive() ? QLatin1String(kCloudAccountId) : QLatin1String(kLocalAccountId);
    primary.setAccountId(cloudId);

    QString targetAccount = prefs.defaultAccount;
    QString targetRoot;
    if (primary.usingGoogleDrive() && targetAccount == QLatin1String(kLocalAccountId) && prefs.enableOnMyMac)
    {
        targetRoot = QDir::homePath() + QStringLiteral("/.local/share/mavernix/notes");
    }
    else
    {
        targetRoot = primary.rootDir();
        targetAccount = cloudId;
    }

    store = new NotesStore(targetRoot);
    store->setAccountId(targetAccount);

    NoteRef ref;
    if (prefs.resumeLastQuickNote && !prefs.lastQuickNoteKey.isEmpty())
    {
        const NoteRef candidate = NoteRef::fromKey(prefs.lastQuickNoteKey);
        if (candidate.accountId == targetAccount)
        {
            for (const auto& entry : store->notes())
            {
                if (!entry.trashed && entry.relPath == candidate.relPath)
                {
                    ref = candidate;
                    break;
                }
            }
        }
    }

    if (ref.isEmpty())
    {
        store->createFolderPath(QLatin1String(kQuickNotesFolder));
        const QString initContent = NotesStore::initialContentForStyle(prefs.newNoteStartsWith);
        const QString rel = store->createNote(QLatin1String(kQuickNotesFolder), initContent);
        ref = NoteRef{targetAccount, rel};
        prefs.lastQuickNoteKey = ref.key();
        NotesStoreUtil::saveNotesPrefs(prefs);
    }

    auto* pop = new NotePopoutWindow(store, ref, prefs.defaultTextSize, themeEngine, true, parent);
    pop->setEditorOptions(prefs.autoSortCheckedItems, prefs.mathNotesMode);
    store->setParent(pop);
    themeEngine->setParent(pop);
    QObject::connect(pop, &NotePopoutWindow::openInMainRequested, pop, [](const NoteRef&) {
        QProcess::startDetached(QStringLiteral("mavernix-notes"), {});
    });
    return pop;
}

void NotesWindow::paintEvent(QPaintEvent* event)
{
    if (!m_theme.windowTexture.isNull())
    {
        QPainter p(this);
        p.drawTiledPixmap(rect(), m_theme.windowTexture);
    }
    QMainWindow::paintEvent(event);
}

void NotesWindow::closeEvent(QCloseEvent* event)
{
    if (m_recorderBar && m_recorderBar->isRecording())
    {
        m_recorderBar->stopAndCancel();
    }
    flushPendingSave();
    clearUnlockedMemory();
    savePrefs();
    QMainWindow::closeEvent(event);
}

void NotesWindow::syncLocalStorePresence()
{
    const bool wantLocal = m_primaryStore.usingGoogleDrive() && m_prefs.enableOnMyMac;
    if (wantLocal && !m_localStore)
    {
        const QString localRoot = QDir::homePath() + QStringLiteral("/.local/share/mavernix/notes");
        m_localStore = std::make_unique<NotesStore>(localRoot, this);
        m_localStore->setAccountId(QLatin1String(kLocalAccountId));
        connectStoreSignals(m_localStore.get());
    }
    else if (!wantLocal && m_localStore)
    {
        if (m_currentRef.accountId == QLatin1String(kLocalAccountId))
        {
            flushPendingSave();
            m_currentRef = {};
        }
        if (m_selection.accountId == QLatin1String(kLocalAccountId))
        {
            m_selection.mode = SidebarMode::AccountAll;
            m_selection.accountId = m_primaryStore.accountId();
            m_selection.folderPath.clear();
        }
        m_localStore.reset();
    }
}

void NotesWindow::connectStoreSignals(NotesStore* store)
{
    if (!store)
    {
        return;
    }
    connect(store, &NotesStore::notesChanged, this, [this]() {
        if (m_syncingFromPopout)
        {
            return;
        }
        rebuildSidebar();
        rebuildTagsBar();
        rebuildNotesView();
        refreshNoteLinkCandidates();
        for (NotePopoutWindow* pop : m_popouts)
        {
            if (pop)
            {
                pop->syncFromStore();
            }
        }
    });
}

NotesStore* NotesWindow::storeForAccount(const QString& accountId) const
{
    if (m_primaryStore.accountId() == accountId)
    {
        return const_cast<NotesStore*>(&m_primaryStore);
    }
    if (m_localStore && m_localStore->accountId() == accountId)
    {
        return m_localStore.get();
    }
    return nullptr;
}

QList<NotesStore*> NotesWindow::activeStores() const
{
    QList<NotesStore*> list;
    list.append(const_cast<NotesStore*>(&m_primaryStore));
    if (m_localStore)
    {
        list.append(m_localStore.get());
    }
    return list;
}

QString NotesWindow::defaultAccountId() const
{
    if (m_prefs.defaultAccount == QLatin1String(kLocalAccountId) && storeForAccount(QLatin1String(kLocalAccountId)))
    {
        return QLatin1String(kLocalAccountId);
    }
    return m_primaryStore.accountId();
}

QString NotesWindow::accountDisplayName(const QString& accountId) const
{
    if (accountId == QLatin1String(kCloudAccountId))
    {
        return QStringLiteral("Google Drive");
    }
    return QStringLiteral("On My Mac");
}

const NotesStoreUtil::NoteEntry* NotesWindow::findNote(const NoteRef& ref) const
{
    NotesStore* store = storeForAccount(ref.accountId);
    if (!store)
    {
        return nullptr;
    }
    for (const auto& note : store->notes())
    {
        if (note.relPath == ref.relPath)
        {
            return &note;
        }
    }
    return nullptr;
}

const NotesStoreUtil::SmartFolder* NotesWindow::findSmartFolder(const QString& id) const
{
    for (const auto& sf : m_prefs.smartFolders)
    {
        if (sf.id == id)
        {
            return &sf;
        }
    }
    return nullptr;
}

QString NotesWindow::currentEffectiveSortKey() const
{
    if (m_selection.mode == SidebarMode::AccountFolder)
    {
        return m_selection.accountId + QLatin1Char(':') + m_selection.folderPath;
    }
    if (m_selection.mode == SidebarMode::SmartFolder)
    {
        return QStringLiteral("smart:") + m_selection.smartFolderId;
    }
    return QStringLiteral("global");
}

NotesStoreUtil::NoteSortBy NotesWindow::currentSortBy(bool* ascendingOut) const
{
    const QString key = currentEffectiveSortKey();
    if (m_prefs.folderSortOverrides.contains(key))
    {
        const int encoded = m_prefs.folderSortOverrides.value(key);
        // encoded: 0=Edited desc, 1=Edited asc, 2=Created desc, 3=Created asc, 4=Title asc, 5=Title desc
        if (ascendingOut)
        {
            *ascendingOut = (encoded == 1 || encoded == 3 || encoded == 4);
        }
        if (encoded == 2 || encoded == 3)
        {
            return NotesStoreUtil::NoteSortBy::DateCreated;
        }
        if (encoded == 4 || encoded == 5)
        {
            return NotesStoreUtil::NoteSortBy::Title;
        }
        return NotesStoreUtil::NoteSortBy::DateEdited;
    }
    if (ascendingOut)
    {
        *ascendingOut = m_prefs.sortAscending;
    }
    return m_prefs.sortBy;
}

QList<NotesWindow::ScopedEntry> NotesWindow::filteredEntries() const
{
    bool asc = false;
    const auto sortBy = currentSortBy(&asc);
    const QString query = m_searchEdit ? m_searchEdit->text() : QString();
    const bool trashOnly = (m_selection.mode == SidebarMode::AccountTrash);

    QList<ScopedEntry> combined;

    auto collectFrom = [&](NotesStore* store, const QString& folderFilter, bool includeSubfolders,
                           const NotesStoreUtil::SmartFolder* sf) {
        if (!store)
        {
            return;
        }
        const auto filtered = NotesStoreUtil::filterAndSortNotesEx(store->notes(), folderFilter, query, trashOnly,
                                                                   sortBy, asc, m_activeTags, sf, includeSubfolders, 0);
        for (const auto& entry : filtered)
        {
            combined.append(ScopedEntry{store->accountId(), entry});
        }
    };

    switch (m_selection.mode)
    {
    case SidebarMode::QuickNotes:
        for (NotesStore* s : activeStores())
        {
            collectFrom(s, QLatin1String(kQuickNotesFolder), true, nullptr);
        }
        break;
    case SidebarMode::SmartFolder: {
        const auto* sf = findSmartFolder(m_selection.smartFolderId);
        if (sf)
        {
            for (NotesStore* s : activeStores())
            {
                collectFrom(s, QStringLiteral("__ALL__"), true, sf);
            }
        }
        break;
    }
    case SidebarMode::AccountAll:
        collectFrom(storeForAccount(m_selection.accountId), QStringLiteral("__ALL__"), true, nullptr);
        break;
    case SidebarMode::AccountRoot:
        collectFrom(storeForAccount(m_selection.accountId), QString(), false, nullptr);
        break;
    case SidebarMode::AccountFolder:
        collectFrom(storeForAccount(m_selection.accountId), m_selection.folderPath, true, nullptr);
        break;
    case SidebarMode::AccountTrash:
        collectFrom(storeForAccount(m_selection.accountId), QStringLiteral("__TRASH__"), false, nullptr);
        break;
    }

    // Re-sort across stores when multiple accounts are combined.
    std::sort(combined.begin(), combined.end(), [trashOnly, sortBy, asc](const ScopedEntry& a, const ScopedEntry& b) {
        if (!trashOnly && a.entry.pinned != b.entry.pinned)
        {
            return a.entry.pinned;
        }
        if (sortBy == NotesStoreUtil::NoteSortBy::Title)
        {
            const int cmp = a.entry.title.compare(b.entry.title, Qt::CaseInsensitive);
            if (cmp != 0)
            {
                return asc ? (cmp < 0) : (cmp > 0);
            }
            return a.entry.modifiedEpoch > b.entry.modifiedEpoch;
        }
        const qint64 va = (sortBy == NotesStoreUtil::NoteSortBy::DateCreated)
                              ? (a.entry.createdEpoch > 0 ? a.entry.createdEpoch : a.entry.modifiedEpoch)
                              : a.entry.modifiedEpoch;
        const qint64 vb = (sortBy == NotesStoreUtil::NoteSortBy::DateCreated)
                              ? (b.entry.createdEpoch > 0 ? b.entry.createdEpoch : b.entry.modifiedEpoch)
                              : b.entry.modifiedEpoch;
        if (va != vb)
        {
            return asc ? (va < vb) : (va > vb);
        }
        return a.entry.title.compare(b.entry.title, Qt::CaseInsensitive) < 0;
    });

    return combined;
}

QStringList NotesWindow::allDistinctTags() const
{
    QStringList out;
    QSet<QString> seen;
    for (NotesStore* store : activeStores())
    {
        for (const auto& note : store->notes())
        {
            if (note.trashed)
            {
                continue;
            }
            for (const QString& tag : note.tags)
            {
                const QString lower = tag.toLower();
                if (!seen.contains(lower))
                {
                    seen.insert(lower);
                    out.append(tag);
                }
            }
        }
    }
    out.sort(Qt::CaseInsensitive);
    return out;
}

void NotesWindow::setupMenus()
{
    auto* bar = menuBar();

    // File
    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(QStringLiteral("New Note"), QKeySequence(QStringLiteral("Ctrl+N")), this,
                        [this]() { createNewNote(); });
    fileMenu->addAction(QStringLiteral("New Quick Note"), QKeySequence(QStringLiteral("Ctrl+Shift+Q")), this,
                        &NotesWindow::openQuickNoteWindow);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("New Folder…"), QKeySequence(QStringLiteral("Ctrl+Shift+N")), this,
                        [this]() { promptNewFolder(); });
    fileMenu->addAction(QStringLiteral("New Smart Folder…"), QKeySequence(QStringLiteral("Ctrl+Alt+N")), this,
                        [this]() { promptSmartFolderDialog(); });
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Duplicate Note"), this, [this]() {
        if (!m_currentRef.isEmpty())
        {
            duplicateNote(m_currentRef);
        }
    });
    fileMenu->addAction(QStringLiteral("Pin / Unpin Note"), this, &NotesWindow::togglePinCurrent);
    fileMenu->addAction(QStringLiteral("Move to Recently Deleted"), this, &NotesWindow::deleteCurrentNote);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Export as PDF…"), this, &NotesWindow::exportAsPdf);
    fileMenu->addAction(QStringLiteral("Export as HTML…"), this, &NotesWindow::exportAsHtml);
    fileMenu->addAction(QStringLiteral("Export as Markdown…"), this, &NotesWindow::exportAsMarkdown);
    fileMenu->addAction(QStringLiteral("Print…"), QKeySequence::Print, this, &NotesWindow::printCurrentNote);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Lock All Notes"), QKeySequence(QStringLiteral("Ctrl+Alt+L")), this,
                        &NotesWindow::lockAllNotes);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Open Storage Folder"), this, [this]() {
        NotesStore* s = storeForAccount(m_selection.accountId);
        QDesktopServices::openUrl(QUrl::fromLocalFile(s ? s->rootDir() : m_primaryStore.rootDir()));
    });
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Preferences…"), QKeySequence(QStringLiteral("Ctrl+,")), this,
                        &NotesWindow::openPreferencesDialog);
    fileMenu->addAction(QStringLiteral("Close Window"), QKeySequence(QStringLiteral("Ctrl+W")), this,
                        &QWidget::close);

    // Edit
    auto* editMenu = bar->addMenu(QStringLiteral("&Edit"));
    editMenu->addAction(QStringLiteral("Undo"), QKeySequence::Undo, this, [this]() {
        if (m_rawMdBtn->isChecked() && m_rawEditor->hasFocus())
        {
            m_rawEditor->undo();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->undo();
        }
    });
    editMenu->addAction(QStringLiteral("Redo"), QKeySequence::Redo, this, [this]() {
        if (m_rawMdBtn->isChecked() && m_rawEditor->hasFocus())
        {
            m_rawEditor->redo();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->redo();
        }
    });
    editMenu->addSeparator();
    editMenu->addAction(QStringLiteral("Cut"), QKeySequence::Cut, this, [this]() {
        if (m_rawMdBtn->isChecked() && m_rawEditor->hasFocus())
        {
            m_rawEditor->cut();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->cut();
        }
    });
    editMenu->addAction(QStringLiteral("Copy"), QKeySequence::Copy, this, [this]() {
        if (m_rawMdBtn->isChecked() && m_rawEditor->hasFocus())
        {
            m_rawEditor->copy();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->copy();
        }
    });
    editMenu->addAction(QStringLiteral("Paste"), QKeySequence::Paste, this, [this]() {
        if (m_rawMdBtn->isChecked() && m_rawEditor->hasFocus())
        {
            m_rawEditor->paste();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->paste();
        }
    });
    editMenu->addSeparator();
    editMenu->addAction(QStringLiteral("Find in Notes"), QKeySequence(QStringLiteral("Ctrl+F")), this, [this]() {
        if (m_searchEdit)
        {
            m_searchEdit->setFocus();
            m_searchEdit->selectAll();
        }
    });

    // Format
    auto* fmtMenu = bar->addMenu(QStringLiteral("F&ormat"));
    fmtMenu->addAction(QStringLiteral("Title"), QKeySequence(QStringLiteral("Ctrl+Shift+T")), this,
                       [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Title); });
    fmtMenu->addAction(QStringLiteral("Heading"), QKeySequence(QStringLiteral("Ctrl+Shift+H")), this,
                       [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Heading); });
    fmtMenu->addAction(QStringLiteral("Subheading"), QKeySequence(QStringLiteral("Ctrl+Shift+J")), this,
                       [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Subheading); });
    fmtMenu->addAction(QStringLiteral("Body"), QKeySequence(QStringLiteral("Ctrl+Shift+B")), this,
                       [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Body); });
    fmtMenu->addAction(QStringLiteral("Monostyled"), QKeySequence(QStringLiteral("Ctrl+Shift+M")), this,
                       [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Monostyled); });
    fmtMenu->addAction(QStringLiteral("Block Quote"), this,
                       [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Quote); });
    fmtMenu->addSeparator();
    fmtMenu->addAction(QStringLiteral("Bold"), QKeySequence(QStringLiteral("Ctrl+B")), this,
                       [this]() { m_richEditor->toggleBold(); });
    fmtMenu->addAction(QStringLiteral("Italic"), QKeySequence(QStringLiteral("Ctrl+I")), this,
                       [this]() { m_richEditor->toggleItalic(); });
    fmtMenu->addAction(QStringLiteral("Underline"), QKeySequence(QStringLiteral("Ctrl+U")), this,
                       [this]() { m_richEditor->toggleUnderline(); });
    fmtMenu->addAction(QStringLiteral("Strikethrough"), QKeySequence(QStringLiteral("Ctrl+Shift+X")), this,
                       [this]() { m_richEditor->toggleStrikethrough(); });
    auto* hlMenu = fmtMenu->addMenu(QStringLiteral("Highlight"));
    hlMenu->addAction(QStringLiteral("None"), this, [this]() { m_richEditor->applyHighlight(QString()); });
    hlMenu->addAction(QStringLiteral("Purple"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("purple")); });
    hlMenu->addAction(QStringLiteral("Pink"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("pink")); });
    hlMenu->addAction(QStringLiteral("Orange"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("orange")); });
    hlMenu->addAction(QStringLiteral("Mint"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("mint")); });
    hlMenu->addAction(QStringLiteral("Blue"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("blue")); });
    fmtMenu->addSeparator();
    fmtMenu->addAction(QStringLiteral("Bulleted List"), this,
                       [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Bullet); });
    fmtMenu->addAction(QStringLiteral("Dashed List"), this,
                       [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Dashed); });
    fmtMenu->addAction(QStringLiteral("Numbered List"), this,
                       [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Numbered); });
    fmtMenu->addAction(QStringLiteral("Checklist"), QKeySequence(QStringLiteral("Ctrl+Shift+L")), this,
                       [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Checklist); });
    fmtMenu->addSeparator();
    fmtMenu->addAction(QStringLiteral("Insert Divider"), QKeySequence(QStringLiteral("Ctrl+L")), this,
                       [this]() { m_richEditor->insertDivider(); });
    fmtMenu->addAction(QStringLiteral("Insert Table…"), this, &NotesWindow::promptInsertCustomTable);
    fmtMenu->addSeparator();
    fmtMenu->addAction(QStringLiteral("Expand All Sections"), this,
                       [this]() { m_richEditor->expandAllSections(); });
    fmtMenu->addAction(QStringLiteral("Collapse All Sections"), this,
                       [this]() { m_richEditor->collapseAllSections(); });

    // View
    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    auto* viewGroup = new QActionGroup(this);
    m_viewListAct = viewMenu->addAction(QStringLiteral("As List"), QKeySequence(QStringLiteral("Ctrl+1")), this,
                                        [this]() { setViewMode(false); });
    m_viewListAct->setCheckable(true);
    m_viewGalleryAct = viewMenu->addAction(QStringLiteral("As Gallery"), QKeySequence(QStringLiteral("Ctrl+2")), this,
                                           [this]() { setViewMode(true); });
    m_viewGalleryAct->setCheckable(true);
    viewGroup->addAction(m_viewListAct);
    viewGroup->addAction(m_viewGalleryAct);
    viewMenu->addSeparator();
    m_toggleSidebarAct = viewMenu->addAction(QStringLiteral("Show Folders Sidebar"),
                                             QKeySequence(QStringLiteral("Ctrl+Alt+S")), this,
                                             [this](bool checked) { setSidebarVisible(checked); });
    m_toggleSidebarAct->setCheckable(true);
    m_toggleRawMdAct = viewMenu->addAction(QStringLiteral("Raw Markdown"), this, [this](bool checked) {
        if (m_rawMdBtn)
        {
            m_rawMdBtn->setChecked(checked);
        }
    });
    m_toggleRawMdAct->setCheckable(true);
    viewMenu->addSeparator();

    auto* sortMenu = viewMenu->addMenu(QStringLiteral("Sort By"));
    auto addSortChoice = [this, sortMenu](const QString& label, NotesStoreUtil::NoteSortBy mode, bool asc) {
        sortMenu->addAction(label, this, [this, mode, asc]() {
            m_prefs.sortBy = mode;
            m_prefs.sortAscending = asc;
            m_prefs.folderSortOverrides.remove(currentEffectiveSortKey());
            savePrefs();
            rebuildNotesView();
        });
    };
    addSortChoice(QStringLiteral("Date Edited (Newest First)"), NotesStoreUtil::NoteSortBy::DateEdited, false);
    addSortChoice(QStringLiteral("Date Edited (Oldest First)"), NotesStoreUtil::NoteSortBy::DateEdited, true);
    addSortChoice(QStringLiteral("Date Created (Newest First)"), NotesStoreUtil::NoteSortBy::DateCreated, false);
    addSortChoice(QStringLiteral("Date Created (Oldest First)"), NotesStoreUtil::NoteSortBy::DateCreated, true);
    addSortChoice(QStringLiteral("Title (A–Z)"), NotesStoreUtil::NoteSortBy::Title, true);
    addSortChoice(QStringLiteral("Title (Z–A)"), NotesStoreUtil::NoteSortBy::Title, false);

    // Window
    auto* winMenu = bar->addMenu(QStringLiteral("&Window"));
    winMenu->addAction(QStringLiteral("Open Note in Separate Window"), this, [this]() {
        if (!m_currentRef.isEmpty())
        {
            openPopoutFor(m_currentRef);
        }
    });
}

void NotesWindow::setupUi()
{
    auto* central = new QWidget(this);
    auto* rootLay = new QVBoxLayout(central);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // --- Unified Era Toolbar ---
    m_toolbar = new QWidget(central);
    m_toolbar->setObjectName(QStringLiteral("notesToolbar"));
    m_toolbar->setFixedHeight(44);
    auto* tb = new QHBoxLayout(m_toolbar);
    tb->setContentsMargins(10, 6, 10, 6);
    tb->setSpacing(5);

    m_sidebarToggleBtn = new QPushButton(QStringLiteral("\u2630"), m_toolbar);
    m_sidebarToggleBtn->setToolTip(QStringLiteral("Show/Hide Sidebar (Ctrl+Alt+S)"));
    m_sidebarToggleBtn->setCheckable(true);
    m_sidebarToggleBtn->setFixedWidth(30);
    connect(m_sidebarToggleBtn, &QPushButton::clicked, this, [this](bool on) { setSidebarVisible(on); });
    tb->addWidget(m_sidebarToggleBtn);

    m_listViewBtn = new QPushButton(QStringLiteral("List"), m_toolbar);
    m_listViewBtn->setToolTip(QStringLiteral("List View (Ctrl+1)"));
    m_listViewBtn->setCheckable(true);
    connect(m_listViewBtn, &QPushButton::clicked, this, [this]() { setViewMode(false); });
    tb->addWidget(m_listViewBtn);

    m_galleryViewBtn = new QPushButton(QStringLiteral("Gallery"), m_toolbar);
    m_galleryViewBtn->setToolTip(QStringLiteral("Gallery View (Ctrl+2)"));
    m_galleryViewBtn->setCheckable(true);
    connect(m_galleryViewBtn, &QPushButton::clicked, this, [this]() { setViewMode(true); });
    tb->addWidget(m_galleryViewBtn);

    tb->addSpacing(4);

    m_newNoteBtn = new QPushButton(QStringLiteral("+ New"), m_toolbar);
    m_newNoteBtn->setToolTip(QStringLiteral("New Note (Ctrl+N)"));
    connect(m_newNoteBtn, &QPushButton::clicked, this, [this]() { createNewNote(); });
    tb->addWidget(m_newNoteBtn);

    m_deleteBtn = new QPushButton(QStringLiteral("Trash"), m_toolbar);
    m_deleteBtn->setToolTip(QStringLiteral("Move to Recently Deleted"));
    connect(m_deleteBtn, &QPushButton::clicked, this, &NotesWindow::deleteCurrentNote);
    tb->addWidget(m_deleteBtn);

    m_restoreBtn = new QPushButton(QStringLiteral("Restore"), m_toolbar);
    connect(m_restoreBtn, &QPushButton::clicked, this, &NotesWindow::restoreCurrentNote);
    m_restoreBtn->setVisible(false);
    tb->addWidget(m_restoreBtn);

    m_permDeleteBtn = new QPushButton(QStringLiteral("Delete Permanently"), m_toolbar);
    connect(m_permDeleteBtn, &QPushButton::clicked, this, &NotesWindow::deleteCurrentNotePermanently);
    m_permDeleteBtn->setVisible(false);
    tb->addWidget(m_permDeleteBtn);

    tb->addSpacing(6);

    auto* aaBtn = new QPushButton(QStringLiteral("Aa"), m_toolbar);
    aaBtn->setToolTip(QStringLiteral("Paragraph & Text Formatting"));
    auto* aaMenu = new QMenu(aaBtn);
    aaMenu->addAction(QStringLiteral("Title"), this, [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Title); });
    aaMenu->addAction(QStringLiteral("Heading"), this, [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Heading); });
    aaMenu->addAction(QStringLiteral("Subheading"), this, [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Subheading); });
    aaMenu->addAction(QStringLiteral("Body"), this, [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Body); });
    aaMenu->addAction(QStringLiteral("Monostyled"), this, [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Monostyled); });
    aaMenu->addAction(QStringLiteral("Block Quote"), this, [this]() { m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Quote); });
    aaMenu->addSeparator();
    aaMenu->addAction(QStringLiteral("Bold (Ctrl+B)"), this, [this]() { m_richEditor->toggleBold(); });
    aaMenu->addAction(QStringLiteral("Italic (Ctrl+I)"), this, [this]() { m_richEditor->toggleItalic(); });
    aaMenu->addAction(QStringLiteral("Underline (Ctrl+U)"), this, [this]() { m_richEditor->toggleUnderline(); });
    aaMenu->addAction(QStringLiteral("Strikethrough"), this, [this]() { m_richEditor->toggleStrikethrough(); });
    aaMenu->addSeparator();
    aaMenu->addAction(QStringLiteral("Bulleted List"), this, [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Bullet); });
    aaMenu->addAction(QStringLiteral("Dashed List"), this, [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Dashed); });
    aaMenu->addAction(QStringLiteral("Numbered List"), this, [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Numbered); });
    aaMenu->addAction(QStringLiteral("Checklist"), this, [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Checklist); });
    aaMenu->addSeparator();
    aaMenu->addAction(QStringLiteral("Insert Divider (Ctrl+L)"), this, [this]() { m_richEditor->insertDivider(); });
    aaMenu->addAction(QStringLiteral("Expand All Sections"), this, [this]() { m_richEditor->expandAllSections(); });
    aaMenu->addAction(QStringLiteral("Collapse All Sections"), this, [this]() { m_richEditor->collapseAllSections(); });
    connect(aaMenu, &QMenu::aboutToShow, this, [this, aaMenu]() { aaMenu->setStyleSheet(finderMenuStylesheet(m_theme)); });
    aaBtn->setMenu(aaMenu);
    tb->addWidget(aaBtn);
    m_formatButtons.append(aaBtn);

    auto* chkBtn = new QPushButton(QStringLiteral("\u2611"), m_toolbar);
    chkBtn->setToolTip(QStringLiteral("Checklist (Ctrl+Shift+L)"));
    connect(chkBtn, &QPushButton::clicked, this, [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Checklist); });
    tb->addWidget(chkBtn);
    m_formatButtons.append(chkBtn);

    auto* tblBtn = new QPushButton(QStringLiteral("\u229E"), m_toolbar);
    tblBtn->setToolTip(QStringLiteral("Table"));
    auto* tblMenu = new QMenu(tblBtn);
    connect(tblMenu, &QMenu::aboutToShow, this, [this, tblMenu]() {
        tblMenu->clear();
        tblMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        tblMenu->addAction(QStringLiteral("Insert 2\u00D72 Table"), this, [this]() { m_richEditor->insertTable(2, 2); });
        tblMenu->addAction(QStringLiteral("Insert 3\u00D73 Table"), this, [this]() { m_richEditor->insertTable(3, 3); });
        tblMenu->addAction(QStringLiteral("Insert Custom Table…"), this, &NotesWindow::promptInsertCustomTable);
        if (m_richEditor->isInTable())
        {
            tblMenu->addSeparator();
            tblMenu->addAction(QStringLiteral("Add Row Above"), this, [this]() { m_richEditor->addTableRow(false); });
            tblMenu->addAction(QStringLiteral("Add Row Below"), this, [this]() { m_richEditor->addTableRow(true); });
            tblMenu->addAction(QStringLiteral("Add Column Left"), this, [this]() { m_richEditor->addTableColumn(false); });
            tblMenu->addAction(QStringLiteral("Add Column Right"), this, [this]() { m_richEditor->addTableColumn(true); });
            tblMenu->addSeparator();
            tblMenu->addAction(QStringLiteral("Delete Row"), this, [this]() { m_richEditor->deleteTableRow(); });
            tblMenu->addAction(QStringLiteral("Delete Column"), this, [this]() { m_richEditor->deleteTableColumn(); });
            tblMenu->addAction(QStringLiteral("Delete Table"), this, [this]() { m_richEditor->deleteTable(); });
        }
    });
    tblBtn->setMenu(tblMenu);
    tb->addWidget(tblBtn);
    m_formatButtons.append(tblBtn);

    auto* hlBtn = new QPushButton(QStringLiteral("Hl"), m_toolbar);
    hlBtn->setToolTip(QStringLiteral("Highlight"));
    auto* hlMenu = new QMenu(hlBtn);
    hlMenu->addAction(QStringLiteral("None"), this, [this]() { m_richEditor->applyHighlight(QString()); });
    hlMenu->addAction(QStringLiteral("Purple"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("purple")); });
    hlMenu->addAction(QStringLiteral("Pink"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("pink")); });
    hlMenu->addAction(QStringLiteral("Orange"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("orange")); });
    hlMenu->addAction(QStringLiteral("Mint"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("mint")); });
    hlMenu->addAction(QStringLiteral("Blue"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("blue")); });
    connect(hlMenu, &QMenu::aboutToShow, this, [this, hlMenu]() { hlMenu->setStyleSheet(finderMenuStylesheet(m_theme)); });
    hlBtn->setMenu(hlMenu);
    tb->addWidget(hlBtn);
    m_formatButtons.append(hlBtn);

    tb->addStretch(1);

    m_attachBtn = new QPushButton(QStringLiteral("\U0001F4CE"), m_toolbar);
    m_attachBtn->setToolTip(QStringLiteral("Attach Image, File, Sketch, or Link"));
    auto* attMenu = new QMenu(m_attachBtn);
    attMenu->addAction(QStringLiteral("Insert Image…"), this, &NotesWindow::attachImageDialog);
    attMenu->addAction(QStringLiteral("Insert PDF / File…"), this, &NotesWindow::attachFileDialog);
    attMenu->addAction(QStringLiteral("New Sketch…"), this, &NotesWindow::createNewSketch);
    attMenu->addAction(QStringLiteral("Insert Web Link…"), this, &NotesWindow::insertWebLinkDialog);
    connect(attMenu, &QMenu::aboutToShow, this, [this, attMenu]() { attMenu->setStyleSheet(finderMenuStylesheet(m_theme)); });
    m_attachBtn->setMenu(attMenu);
    tb->addWidget(m_attachBtn);
    m_formatButtons.append(m_attachBtn);

    m_recordBtn = new QPushButton(QStringLiteral("\U0001F399"), m_toolbar);
    m_recordBtn->setToolTip(QStringLiteral("Record Audio"));
    connect(m_recordBtn, &QPushButton::clicked, this, &NotesWindow::toggleAudioRecording);
    tb->addWidget(m_recordBtn);
    m_formatButtons.append(m_recordBtn);

    m_lockBtn = new QPushButton(QStringLiteral("\U0001F512"), m_toolbar);
    m_lockBtn->setToolTip(QStringLiteral("Lock / Unlock Note"));
    auto* lockMenu = new QMenu(m_lockBtn);
    connect(lockMenu, &QMenu::aboutToShow, this, [this, lockMenu]() {
        lockMenu->clear();
        lockMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        const auto* n = findNote(m_currentRef);
        if (n && !n->trashed)
        {
            if (n->locked)
            {
                lockMenu->addAction(QStringLiteral("Remove Lock…"), this, &NotesWindow::removeLockCurrentNote);
            }
            else
            {
                lockMenu->addAction(QStringLiteral("Lock This Note"), this, &NotesWindow::lockCurrentNote);
            }
        }
        lockMenu->addAction(QStringLiteral("Lock All Notes (Ctrl+Alt+L)"), this, &NotesWindow::lockAllNotes);
    });
    m_lockBtn->setMenu(lockMenu);
    tb->addWidget(m_lockBtn);

    m_rawMdBtn = new QPushButton(QStringLiteral("Raw MD"), m_toolbar);
    m_rawMdBtn->setToolTip(QStringLiteral("Toggle Raw Markdown View"));
    m_rawMdBtn->setCheckable(true);
    connect(m_rawMdBtn, &QPushButton::toggled, this, &NotesWindow::toggleRawMarkdown);
    tb->addWidget(m_rawMdBtn);

    m_pinBtn = new QPushButton(QStringLiteral("Pin"), m_toolbar);
    m_pinBtn->setCheckable(true);
    connect(m_pinBtn, &QPushButton::clicked, this, &NotesWindow::togglePinCurrent);
    tb->addWidget(m_pinBtn);

    m_sortCombo = new QComboBox(m_toolbar);
    m_sortCombo->setToolTip(QStringLiteral("Sort Notes"));
    m_sortCombo->setMinimumWidth(122);
    m_sortCombo->addItem(QStringLiteral("Date Edited"), 0);
    m_sortCombo->addItem(QStringLiteral("Date Edited \u2191"), 1);
    m_sortCombo->addItem(QStringLiteral("Date Created"), 2);
    m_sortCombo->addItem(QStringLiteral("Date Created \u2191"), 3);
    m_sortCombo->addItem(QStringLiteral("Title (A\u2013Z)"), 4);
    m_sortCombo->addItem(QStringLiteral("Title (Z\u2013A)"), 5);
    connect(m_sortCombo, &QComboBox::activated, this, [this](int idx) {
        const int code = m_sortCombo->itemData(idx).toInt();
        if (m_selection.mode == SidebarMode::AccountFolder || m_selection.mode == SidebarMode::SmartFolder)
        {
            m_prefs.folderSortOverrides.insert(currentEffectiveSortKey(), code);
        }
        else
        {
            m_prefs.sortBy = (code == 2 || code == 3)
                                 ? NotesStoreUtil::NoteSortBy::DateCreated
                                 : ((code == 4 || code == 5) ? NotesStoreUtil::NoteSortBy::Title
                                                             : NotesStoreUtil::NoteSortBy::DateEdited);
            m_prefs.sortAscending = (code == 1 || code == 3 || code == 4);
        }
        savePrefs();
        rebuildNotesView();
    });
    tb->addWidget(m_sortCombo);

    m_searchEdit = new QLineEdit(m_toolbar);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedWidth(180);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &NotesWindow::rebuildNotesView);
    tb->addWidget(m_searchEdit);

    rootLay->addWidget(m_toolbar);

    // --- 3-Pane Splitter ---
    m_splitter = new QSplitter(Qt::Horizontal, central);
    m_splitter->setChildrenCollapsible(false);

    // === Pane 1: Collapsible Sidebar ===
    m_sidebarPane = new QWidget(m_splitter);
    m_sidebarPane->setObjectName(QStringLiteral("notesSidebarHost"));
    m_sidebarPane->setMinimumWidth(190);
    m_sidebarPane->setMaximumWidth(280);
    auto* sbOuter = new QVBoxLayout(m_sidebarPane);
    sbOuter->setContentsMargins(0, 0, 0, 0);
    sbOuter->setSpacing(0);
    auto* sbCard = new QFrame(m_sidebarPane);
    sbCard->setObjectName(QStringLiteral("notesSidebarCard"));
    sbCard->setFrameShape(QFrame::NoFrame);
    sbOuter->addWidget(sbCard);
    auto* sbLay = new QVBoxLayout(sbCard);
    sbLay->setContentsMargins(8, 10, 8, 8);
    sbLay->setSpacing(6);

    auto* sidebarTree = new NotesSidebarTreeWidget(sbCard);
    sidebarTree->setHeaderHidden(true);
    sidebarTree->setFrameShape(QFrame::NoFrame);
    sidebarTree->setIndentation(14);
    sidebarTree->setContextMenuPolicy(Qt::CustomContextMenu);
    sidebarTree->setDropHandler([this](const QString& noteKey, const QString& kind, const QString& accountId,
                                       const QString& folderPath) {
        const NoteRef ref = NoteRef::fromKey(noteKey);
        if (ref.isEmpty())
        {
            return;
        }
        if (kind == QLatin1String("trash"))
        {
            deleteNote(ref);
        }
        else if (kind == QLatin1String("quick_notes"))
        {
            moveNote(ref, defaultAccountId(), QLatin1String(kQuickNotesFolder));
        }
        else if (kind == QLatin1String("root"))
        {
            moveNote(ref, accountId, QString());
        }
        else if (kind == QLatin1String("folder"))
        {
            moveNote(ref, accountId, folderPath);
        }
    });
    connect(sidebarTree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        if (!item)
        {
            return;
        }
        const QString kind = item->data(0, Qt::UserRole).toString();
        if (kind.isEmpty() || kind == QLatin1String("header"))
        {
            return;
        }
        flushPendingSave();
        if (kind == QLatin1String("quick_notes"))
        {
            m_selection = {SidebarMode::QuickNotes, defaultAccountId(), QLatin1String(kQuickNotesFolder), QString()};
        }
        else if (kind == QLatin1String("all"))
        {
            m_selection = {SidebarMode::AccountAll, item->data(0, Qt::UserRole + 1).toString(), QString(), QString()};
        }
        else if (kind == QLatin1String("root"))
        {
            m_selection = {SidebarMode::AccountRoot, item->data(0, Qt::UserRole + 1).toString(), QString(), QString()};
        }
        else if (kind == QLatin1String("folder"))
        {
            m_selection = {SidebarMode::AccountFolder, item->data(0, Qt::UserRole + 1).toString(),
                           item->data(0, Qt::UserRole + 2).toString(), QString()};
        }
        else if (kind == QLatin1String("trash"))
        {
            m_selection = {SidebarMode::AccountTrash, item->data(0, Qt::UserRole + 1).toString(), QString(), QString()};
        }
        else if (kind == QLatin1String("smart"))
        {
            m_selection = {SidebarMode::SmartFolder, defaultAccountId(), QString(),
                           item->data(0, Qt::UserRole + 2).toString()};
        }
        rebuildNotesView();
        const auto entries = filteredEntries();
        if (!entries.isEmpty())
        {
            loadNoteIntoEditor(NoteRef{entries.first().accountId, entries.first().entry.relPath});
        }
        else
        {
            loadNoteIntoEditor({});
        }
    });
    connect(sidebarTree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QTreeWidgetItem* item = m_sidebarTree->itemAt(pos);
        if (!item)
        {
            return;
        }
        const QString kind = item->data(0, Qt::UserRole).toString();
        const QString accountId = item->data(0, Qt::UserRole + 1).toString();
        const QString dataPath = item->data(0, Qt::UserRole + 2).toString();

        QMenu menu(this);
        menu.setStyleSheet(finderMenuStylesheet(m_theme));
        if (kind == QLatin1String("folder"))
        {
            QAction* subAct = menu.addAction(QStringLiteral("New Subfolder…"));
            QAction* renAct = menu.addAction(QStringLiteral("Rename Folder…"));
            QAction* delAct = menu.addAction(QStringLiteral("Delete Folder…"));
            menu.addSeparator();
            QAction* resetSortAct = menu.addAction(QStringLiteral("Reset Sort Order"));
            QAction* chosen = menu.exec(m_sidebarTree->viewport()->mapToGlobal(pos));
            if (chosen == subAct)
            {
                promptNewFolder(accountId, dataPath);
            }
            else if (chosen == renAct)
            {
                promptRenameFolder(accountId, dataPath);
            }
            else if (chosen == delAct)
            {
                promptDeleteFolder(accountId, dataPath);
            }
            else if (chosen == resetSortAct)
            {
                m_prefs.folderSortOverrides.remove(accountId + QLatin1Char(':') + dataPath);
                savePrefs();
                rebuildNotesView();
            }
        }
        else if (kind == QLatin1String("smart"))
        {
            QAction* editAct = menu.addAction(QStringLiteral("Edit Smart Folder…"));
            QAction* delAct = menu.addAction(QStringLiteral("Delete Smart Folder"));
            QAction* chosen = menu.exec(m_sidebarTree->viewport()->mapToGlobal(pos));
            if (chosen == editAct)
            {
                promptSmartFolderDialog(dataPath);
            }
            else if (chosen == delAct)
            {
                deleteSmartFolder(dataPath);
            }
        }
        else if (kind == QLatin1String("trash"))
        {
            QAction* emptyAct = menu.addAction(QStringLiteral("Empty Recently Deleted…"));
            if (menu.exec(m_sidebarTree->viewport()->mapToGlobal(pos)) == emptyAct)
            {
                m_selection = {SidebarMode::AccountTrash, accountId, QString(), QString()};
                emptyCurrentTrash();
            }
        }
    });
    m_sidebarTree = sidebarTree;
    sbLay->addWidget(m_sidebarTree, 1);

    m_tagsHeaderLabel = new QLabel(QStringLiteral("TAGS"), m_sidebarPane);
    sbLay->addWidget(m_tagsHeaderLabel);

    m_tagsScroll = new QScrollArea(m_sidebarPane);
    m_tagsScroll->setWidgetResizable(true);
    m_tagsScroll->setFrameShape(QFrame::NoFrame);
    m_tagsScroll->setMaximumHeight(112);
    m_tagsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tagsContainer = new QWidget(m_tagsScroll);
    m_tagsContainer->setLayout(new FlowLayout(m_tagsContainer, 4, 4));
    m_tagsScroll->setWidget(m_tagsContainer);
    sbLay->addWidget(m_tagsScroll);

    m_newFolderBtn = new QPushButton(QStringLiteral("+ New Folder"), m_sidebarPane);
    auto* newFolderMenu = new QMenu(m_newFolderBtn);
    newFolderMenu->addAction(QStringLiteral("New Folder…"), this, [this]() { promptNewFolder(); });
    newFolderMenu->addAction(QStringLiteral("New Smart Folder…"), this, [this]() { promptSmartFolderDialog(); });
    m_newFolderBtn->setMenu(newFolderMenu);
    sbLay->addWidget(m_newFolderBtn);

    // === Pane 2: Notes List / Gallery ===
    m_listPane = new QWidget(m_splitter);
    m_listPane->setObjectName(QStringLiteral("notesListPane"));
    m_listPane->setMinimumWidth(240);
    m_listPane->setMaximumWidth(440);
    auto* listLay = new QVBoxLayout(m_listPane);
    listLay->setContentsMargins(0, 0, 0, 0);
    listLay->setSpacing(0);

    auto* listHeader = new QWidget(m_listPane);
    auto* lhLay = new QHBoxLayout(listHeader);
    lhLay->setContentsMargins(12, 10, 12, 6);
    m_folderTitleLabel = new QLabel(QStringLiteral("All Notes"), listHeader);
    m_folderTitleLabel->setTextFormat(Qt::PlainText);
    lhLay->addWidget(m_folderTitleLabel, 1);
    m_notesCountLabel = new QLabel(QStringLiteral("0"), listHeader);
    lhLay->addWidget(m_notesCountLabel);
    listLay->addWidget(listHeader);

    m_trashBanner = new QFrame(m_listPane);
    auto* tbBannerLay = new QHBoxLayout(m_trashBanner);
    tbBannerLay->setContentsMargins(10, 6, 10, 6);
    tbBannerLay->setSpacing(6);
    m_trashBannerLabel = new QLabel(QStringLiteral("Notes are deleted after 30 days."), m_trashBanner);
    m_trashBannerLabel->setWordWrap(true);
    tbBannerLay->addWidget(m_trashBannerLabel, 1);
    m_emptyTrashBtn = new QPushButton(QStringLiteral("Empty"), m_trashBanner);
    connect(m_emptyTrashBtn, &QPushButton::clicked, this, &NotesWindow::emptyCurrentTrash);
    tbBannerLay->addWidget(m_emptyTrashBtn);
    m_trashBanner->setVisible(false);
    listLay->addWidget(m_trashBanner);

    m_listStack = new QStackedWidget(m_listPane);

    m_notesList = new NotesListWidget(m_listStack);
    m_notesList->setFrameShape(QFrame::NoFrame);
    m_notesList->setUniformItemSizes(false);
    m_notesList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_notesList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* current, QListWidgetItem*) {
                if (!current || !(current->flags() & Qt::ItemIsSelectable))
                {
                    return;
                }
                const NoteRef ref = NoteRef::fromKey(current->data(Qt::UserRole).toString());
                if (!ref.isEmpty() && ref != m_currentRef)
                {
                    flushPendingSave();
                    loadNoteIntoEditor(ref);
                }
            });
    connect(m_notesList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item || !(item->flags() & Qt::ItemIsSelectable))
        {
            return;
        }
        const NoteRef ref = NoteRef::fromKey(item->data(Qt::UserRole).toString());
        if (!ref.isEmpty())
        {
            openPopoutFor(ref);
        }
    });
    connect(m_notesList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_notesList->itemAt(pos);
        if (!item || !(item->flags() & Qt::ItemIsSelectable))
        {
            return;
        }
        const NoteRef ref = NoteRef::fromKey(item->data(Qt::UserRole).toString());
        if (!ref.isEmpty())
        {
            showNoteContextMenu(ref, m_notesList->viewport()->mapToGlobal(pos));
        }
    });
    m_listStack->addWidget(m_notesList);

    m_galleryScroll = new QScrollArea(m_listStack);
    m_galleryScroll->setWidgetResizable(true);
    m_galleryScroll->setFrameShape(QFrame::NoFrame);
    m_galleryGridHost = new QWidget(m_galleryScroll);
    m_galleryGridHost->setLayout(new FlowLayout(m_galleryGridHost, 10, 10));
    m_galleryGridHost->layout()->setContentsMargins(10, 10, 10, 10);
    m_galleryScroll->setWidget(m_galleryGridHost);
    m_listStack->addWidget(m_galleryScroll);

    listLay->addWidget(m_listStack, 1);

    // === Pane 3: Editor & Preview ===
    m_editorPane = new QWidget(m_splitter);
    m_editorPane->setObjectName(QStringLiteral("notesEditorPane"));
    auto* edLay = new QVBoxLayout(m_editorPane);
    edLay->setContentsMargins(12, 8, 12, 8);
    edLay->setSpacing(6);

    m_metaBtn = new QPushButton(m_editorPane);
    m_metaBtn->setFlat(true);
    m_metaBtn->setCursor(Qt::PointingHandCursor);
    m_metaBtn->setToolTip(QStringLiteral("Click to toggle Edited / Created date"));
    connect(m_metaBtn, &QPushButton::clicked, this, [this]() {
        m_showCreatedDate = !m_showCreatedDate;
        updateDateHeaderLabel(findNote(m_currentRef));
    });
    edLay->addWidget(m_metaBtn, 0, Qt::AlignCenter);

    m_noteTagsRow = new QWidget(m_editorPane);
    m_noteTagsRow->setLayout(new QHBoxLayout(m_noteTagsRow));
    m_noteTagsRow->layout()->setContentsMargins(4, 0, 4, 0);
    m_noteTagsRow->layout()->setSpacing(4);
    m_noteTagsRow->setVisible(false);
    edLay->addWidget(m_noteTagsRow);

    m_recorderBar = new AudioRecorderBar(m_theme, m_editorPane);
    connect(m_recorderBar, &AudioRecorderBar::recordingFinished, this,
            [this](const QString& relPath, const QString& displayName) {
                NotesStore* store = storeForAccount(m_currentRef.accountId);
                if (!store || m_currentRef.isEmpty())
                {
                    return;
                }
                const QString snippet = QStringLiteral("[\U0001F399 %1](%2)").arg(displayName, relPath);
                m_richEditor->insertAttachmentMarkdown(snippet, store->rootDir());
                flushPendingSave();
                rebuildAttachmentsStrip(m_currentRef.accountId,
                                        m_rawMdBtn->isChecked() ? m_rawEditor->toPlainText()
                                                                : m_richEditor->toMarkdown());
            });
    edLay->addWidget(m_recorderBar);

    m_editorStack = new QStackedWidget(m_editorPane);

    // Page 0: Live Rich WYSIWYG editor + optional Math Suggestion banner
    auto* richPage = new QWidget(m_editorStack);
    auto* richLay = new QVBoxLayout(richPage);
    richLay->setContentsMargins(0, 0, 0, 0);
    richLay->setSpacing(0);

    m_richEditor = new NotesTextEdit(richPage);
    connect(m_richEditor, &NotesTextEdit::documentEdited, this, [this]() {
        if (m_loadingEditor || m_currentRef.isEmpty())
        {
            return;
        }
        m_dirty = true;
        m_metaBtn->setText(QStringLiteral("Saving…"));
        m_saveTimer.start();
    });
    connect(m_richEditor, &NotesTextEdit::noteLinkClicked, this, &NotesWindow::navigateToNoteLink);
    connect(m_richEditor, &NotesTextEdit::imagePasted, this, &NotesWindow::handlePastedImage);
    connect(m_richEditor, &NotesTextEdit::filesDropped, this, &NotesWindow::handleDroppedFiles);
    connect(m_richEditor, &NotesTextEdit::imageDoubleClicked, this, &NotesWindow::openImageMarkup);
    connect(m_richEditor, &NotesTextEdit::attachmentLinkClicked, this, &NotesWindow::openAttachment);
    connect(m_richEditor, &NotesTextEdit::mathSuggestionReady, this, [this](const QString& result) {
        m_mathSuggestLabel->setText(QStringLiteral("= %1").arg(result));
        m_mathSuggestBar->setVisible(true);
    });
    connect(m_richEditor, &NotesTextEdit::mathSuggestionCleared, this, [this]() {
        m_mathSuggestBar->setVisible(false);
    });
    richLay->addWidget(m_richEditor, 1);

    m_mathSuggestBar = new QFrame(richPage);
    auto* msLay = new QHBoxLayout(m_mathSuggestBar);
    msLay->setContentsMargins(12, 5, 12, 5);
    msLay->setSpacing(8);
    m_mathSuggestLabel = new QLabel(m_mathSuggestBar);
    m_mathSuggestLabel->setTextFormat(Qt::PlainText);
    msLay->addWidget(m_mathSuggestLabel);
    auto* msInsertBtn = new QPushButton(QStringLiteral("Insert (Tab)"), m_mathSuggestBar);
    connect(msInsertBtn, &QPushButton::clicked, m_richEditor, &NotesTextEdit::insertMathSuggestion);
    msLay->addWidget(msInsertBtn);
    msLay->addStretch();
    auto* msDismissBtn = new QPushButton(QStringLiteral("\u00D7"), m_mathSuggestBar);
    msDismissBtn->setFixedWidth(24);
    connect(msDismissBtn, &QPushButton::clicked, m_richEditor, &NotesTextEdit::dismissMathSuggestion);
    msLay->addWidget(msDismissBtn);
    m_mathSuggestBar->setVisible(false);
    richLay->addWidget(m_mathSuggestBar);

    m_editorStack->addWidget(richPage);

    // Page 1: Raw Markdown source editor
    m_rawEditor = new QPlainTextEdit(m_editorStack);
    m_rawEditor->setFrameShape(QFrame::NoFrame);
    connect(m_rawEditor, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_loadingEditor || m_currentRef.isEmpty() || !m_rawMdBtn->isChecked())
        {
            return;
        }
        m_dirty = true;
        m_metaBtn->setText(QStringLiteral("Saving…"));
        m_saveTimer.start();
    });
    m_editorStack->addWidget(m_rawEditor);

    auto* emptyPage = new QWidget(m_editorStack);
    auto* emptyLay = new QVBoxLayout(emptyPage);
    emptyLay->addStretch();
    m_emptyTitleLabel = new QLabel(QStringLiteral("No Note Selected"), emptyPage);
    m_emptyTitleLabel->setAlignment(Qt::AlignCenter);
    emptyLay->addWidget(m_emptyTitleLabel);
    auto* createBtn = new QPushButton(QStringLiteral("Create a Note"), emptyPage);
    connect(createBtn, &QPushButton::clicked, this, [this]() { createNewNote(); });
    emptyLay->addWidget(createBtn, 0, Qt::AlignCenter);
    emptyLay->addStretch();
    m_editorStack->addWidget(emptyPage);

    // Page 3: Locked note unlock overlay
    m_lockedPage = new QWidget(m_editorStack);
    auto* lkLay = new QVBoxLayout(m_lockedPage);
    lkLay->addStretch();
    auto* lkIcon = new QLabel(QStringLiteral("\U0001F512"), m_lockedPage);
    lkIcon->setAlignment(Qt::AlignCenter);
    lkIcon->setStyleSheet(QStringLiteral("font-size: 40px; background: transparent;"));
    lkLay->addWidget(lkIcon);
    auto* lkTitle = new QLabel(QStringLiteral("This Note is Locked"), m_lockedPage);
    lkTitle->setAlignment(Qt::AlignCenter);
    lkTitle->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 700; background: transparent;"));
    lkLay->addWidget(lkTitle);
    m_lockedHintLabel = new QLabel(m_lockedPage);
    m_lockedHintLabel->setTextFormat(Qt::PlainText);
    m_lockedHintLabel->setAlignment(Qt::AlignCenter);
    m_lockedHintLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: palette(mid); background: transparent;"));
    lkLay->addWidget(m_lockedHintLabel);

    auto* pwRow = new QHBoxLayout();
    pwRow->addStretch();
    m_unlockPwEdit = new QLineEdit(m_lockedPage);
    m_unlockPwEdit->setEchoMode(QLineEdit::Password);
    m_unlockPwEdit->setPlaceholderText(QStringLiteral("Enter password"));
    m_unlockPwEdit->setFixedWidth(220);
    connect(m_unlockPwEdit, &QLineEdit::returnPressed, this, &NotesWindow::attemptUnlockCurrentNote);
    pwRow->addWidget(m_unlockPwEdit);
    auto* unlockBtn = new QPushButton(QStringLiteral("Unlock"), m_lockedPage);
    connect(unlockBtn, &QPushButton::clicked, this, &NotesWindow::attemptUnlockCurrentNote);
    pwRow->addWidget(unlockBtn);
    pwRow->addStretch();
    lkLay->addLayout(pwRow);

    m_unlockErrorLabel = new QLabel(m_lockedPage);
    m_unlockErrorLabel->setAlignment(Qt::AlignCenter);
    m_unlockErrorLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: #ff3b30; background: transparent;"));
    lkLay->addWidget(m_unlockErrorLabel);
    lkLay->addStretch();
    m_editorStack->addWidget(m_lockedPage);

    edLay->addWidget(m_editorStack, 1);

    m_attachmentsStrip = new QWidget(m_editorPane);
    auto* attStripLay = new QVBoxLayout(m_attachmentsStrip);
    attStripLay->setContentsMargins(6, 4, 6, 4);
    attStripLay->setSpacing(6);
    m_attachmentsStrip->setVisible(false);
    edLay->addWidget(m_attachmentsStrip);

    m_openDirBtn = new QPushButton(QStringLiteral("Open Folder"), m_editorPane);
    m_openDirBtn->setFlat(true);
    connect(m_openDirBtn, &QPushButton::clicked, this, [this]() {
        NotesStore* s = storeForAccount(m_currentRef.isEmpty() ? m_selection.accountId : m_currentRef.accountId);
        QDesktopServices::openUrl(QUrl::fromLocalFile(s ? s->rootDir() : m_primaryStore.rootDir()));
    });

    auto* statusRow = new QHBoxLayout();
    m_statusLabel = new QLabel(m_editorPane);
    m_statusLabel->setTextFormat(Qt::PlainText);
    statusRow->addWidget(m_statusLabel, 1);
    statusRow->addWidget(m_openDirBtn);
    edLay->addLayout(statusRow);

    m_splitter->addWidget(m_sidebarPane);
    m_splitter->addWidget(m_listPane);
    m_splitter->addWidget(m_editorPane);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 0);
    m_splitter->setStretchFactor(2, 1);
    m_splitter->setSizes({215, 290, 655});

    rootLay->addWidget(m_splitter, 1);
    setCentralWidget(central);

    // Shortcuts that shouldn't fire blindly inside QPlainTextEdit
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+S")), this), &QShortcut::activated, this,
            &NotesWindow::flushPendingSave);
    auto* delShortcut = new QShortcut(QKeySequence(Qt::Key_Delete), this);
    connect(delShortcut, &QShortcut::activated, this, [this]() {
        if ((m_richEditor && m_richEditor->hasFocus()) || (m_rawEditor && m_rawEditor->hasFocus()))
        {
            return;
        }
        if (m_searchEdit && m_searchEdit->hasFocus())
        {
            return;
        }
        deleteCurrentNote();
    });

    updateToolbarState();
}

void NotesWindow::applyEraTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    const bool isGlass = (spec.era == FinderEra::LiquidGlass);
    const QString gold = notesGoldHex(spec.dark);
    const QString divCss = finderCssColor(spec.divider);
    const QString sbBg =
        spec.windowTexture.isNull() ? finderCssColor(spec.sidebarBg) : QStringLiteral("transparent");
    const QString mainWinBg = isGlass ? finderCssColor(spec.contentBg) : finderCssColor(spec.windowBg);

    const QString baseCss = QStringLiteral("QMainWindow { background-color: %1; color: %2; }"
                                           "QMenuBar { background-color: %3; color: %2; border-bottom: %4; }"
                                           "QMenuBar::item:selected { background-color: %5; color: %6; }"
                                           "QSplitter::handle { background-color: %7; width: %8px; }")
                                .arg(mainWinBg)
                                .arg(finderCssColor(spec.textColor))
                                .arg(isGlass ? finderCssColor(spec.contentBg) : finderCssColor(spec.toolbarTop))
                                .arg(isGlass ? QStringLiteral("none") : QStringLiteral("1px solid %1").arg(divCss))
                                .arg(finderCssColor(spec.accent))
                                .arg(finderCssColor(spec.highlightText))
                                .arg(isGlass ? QStringLiteral("transparent") : divCss)
                                .arg(isGlass ? 4 : 1) +
                            finderMenuStylesheet(spec);
    setStyleSheet(baseCss);

    const QString tbBg = isGlass
                             ? finderCssColor(spec.contentBg)
                             : QStringLiteral("qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2)")
                                   .arg(finderCssColor(spec.toolbarTop), finderCssColor(spec.toolbarBottom));
    m_toolbar->setStyleSheet(
        QStringLiteral("QWidget#notesToolbar { background: %1; border-bottom: %2; color: %3; }"
                       "QPushButton { background-color: %4; border: 1px solid %5; border-radius: %6px;"
                       "padding: 4px 9px; color: %3; font-size: 12px; }"
                       "QPushButton:hover { background-color: %7; }"
                       "QPushButton:checked { background-color: %8; color: #1a1a1a; border-color: %8; font-weight: 600; }"
                       "QPushButton:disabled { color: %9; }"
                       "QLineEdit { background-color: %10; border: 1px solid %11; border-radius: %6px;"
                       "padding: 3px 10px; color: %3; font-size: 12px; }")
            .arg(tbBg)
            .arg(isGlass ? QStringLiteral("none") : QStringLiteral("1px solid %1").arg(finderCssColor(spec.toolbarBorder)))
            .arg(finderCssColor(spec.textColor))
            .arg(finderCssColor(spec.buttonBg))
            .arg(finderCssColor(spec.buttonBorder))
            .arg(spec.controlRadius)
            .arg(finderCssColor(spec.buttonHover))
            .arg(gold)
            .arg(finderCssColor(spec.mutedText))
            .arg(finderCssColor(spec.searchBg))
            .arg(finderCssColor(spec.searchBorder)) +
        finderComboStylesheet(spec));

    applyFinderComboPalette(m_sortCombo, spec);

    if (auto* sbOuter = qobject_cast<QVBoxLayout*>(m_sidebarPane->layout()))
    {
        sbOuter->setContentsMargins(isGlass ? 8 : 0, isGlass ? 8 : 0, isGlass ? 4 : 0, isGlass ? 8 : 0);
    }
    m_sidebarPane->setStyleSheet(
        QStringLiteral("QWidget#notesSidebarHost { background-color: %1; }"
                       "QFrame#notesSidebarCard { background-color: %2; border: %3; border-radius: %4px; }"
                       "QWidget { color: %5; }"
                       "QTreeWidget { background-color: transparent; border: none; outline: 0; color: %5; }"
                       "QTreeWidget::item { padding: 4px 6px; border-radius: %6px; }"
                       "QTreeWidget::item:hover:!selected { background-color: %7; }"
                       "QTreeWidget::item:selected { background-color: %8; color: #1a1a1a; font-weight: 600; }"
                       "QScrollArea { background: transparent; border: none; }")
            .arg(isGlass ? finderCssColor(spec.contentBg) : QStringLiteral("transparent"))
            .arg(sbBg)
            .arg(isGlass ? QStringLiteral("1px solid %1").arg(divCss) : QStringLiteral("none"))
            .arg(isGlass ? 12 : 0)
            .arg(finderCssColor(spec.sidebarText))
            .arg(spec.selectionRadius)
            .arg(rgbaCss(spec.dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 14)))
            .arg(gold));

    m_tagsHeaderLabel->setStyleSheet(
        QStringLiteral("font-size: 10px; font-weight: 700; color: %1; letter-spacing: 0.6px; padding-left: 4px;"
                       "background: transparent;")
            .arg(finderCssColor(spec.sidebarMuted)));
    m_newFolderBtn->setStyleSheet(
        QStringLiteral("QPushButton { text-align: left; padding: 5px 10px; border: 1px solid %1; border-radius: %2px;"
                       "background-color: %3; color: %4; font-size: 12px; }"
                       "QPushButton:hover { background-color: %5; }"
                       "QPushButton::menu-indicator { subcontrol-position: right center; right: 6px; }")
            .arg(finderCssColor(spec.buttonBorder))
            .arg(spec.controlRadius)
            .arg(finderCssColor(spec.buttonBg))
            .arg(finderCssColor(spec.textColor))
            .arg(finderCssColor(spec.buttonHover)));

    m_listPane->setStyleSheet(
        QStringLiteral("QWidget#notesListPane { background-color: %1; color: %2; }"
                       "QListWidget { background-color: %1; border: none; outline: 0; color: %2; }"
                       "QListWidget::item { border-bottom: 1px solid %3; }"
                       "QListWidget::item:selected { background-color: %4; border-radius: %5px; }"
                       "QScrollArea { background-color: %1; border: none; }")
            .arg(finderCssColor(spec.contentBg))
            .arg(finderCssColor(spec.textColor))
            .arg(finderCssColor(isGlass ? finderScaledAlpha(spec.divider, 0.6) : spec.divider))
            .arg(isGlass ? (spec.dark ? QStringLiteral("rgba(255,214,10,0.28)") : QStringLiteral("rgba(255,214,10,0.32)"))
                         : rgbaCss(spec.dark ? QColor(255, 214, 10, 56) : QColor(214, 152, 0, 56)))
            .arg(isGlass ? 10 : 6));

    m_folderTitleLabel->setStyleSheet(
        QStringLiteral("font-size: 15px; font-weight: 700; color: %1; background: transparent;")
            .arg(finderCssColor(spec.textColor)));
    m_notesCountLabel->setStyleSheet(
        QStringLiteral("font-size: 12px; color: %1; background: transparent;")
            .arg(finderCssColor(spec.mutedText)));
    m_trashBanner->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border-bottom: 1px solid %2; }"
                       "QLabel { font-size: 11px; color: %3; background: transparent; border: none; }"
                       "QPushButton { padding: 3px 10px; border: 1px solid %2; border-radius: 5px; font-size: 11px;"
                       "background-color: %4; color: %5; }")
            .arg(finderCssColor(spec.altRowBg))
            .arg(divCss)
            .arg(finderCssColor(spec.mutedText))
            .arg(finderCssColor(spec.buttonBg))
            .arg(finderCssColor(spec.textColor)));

    m_editorPane->setStyleSheet(QStringLiteral("QWidget#notesEditorPane { background-color: %1; color: %2; }")
                                    .arg(finderCssColor(spec.contentBg))
                                    .arg(finderCssColor(spec.textColor)));
    m_metaBtn->setStyleSheet(
        QStringLiteral("QPushButton { color: %1; font-size: 11px; border: none; background: transparent; padding: 2px 6px; }"
                       "QPushButton:hover { color: %2; }")
            .arg(finderCssColor(spec.mutedText))
            .arg(finderCssColor(spec.textColor)));
    m_emptyTitleLabel->setStyleSheet(
        QStringLiteral("font-size: 18px; font-weight: 600; color: %1; background: transparent;")
            .arg(finderCssColor(spec.mutedText)));
    m_statusLabel->setStyleSheet(
        QStringLiteral("font-size: 11px; color: %1; background: transparent;")
            .arg(finderCssColor(spec.mutedText)));
    m_openDirBtn->setStyleSheet(
        QStringLiteral("QPushButton { font-size: 11px; color: %1; border: none; background: transparent; }"
                       "QPushButton:hover { text-decoration: underline; }")
            .arg(gold));
    m_permDeleteBtn->setStyleSheet(QStringLiteral("color: #ff3b30; font-weight: 600;"));

    applyEditorFontSize();
    if (m_recorderBar)
    {
        m_recorderBar->applyTheme(spec);
    }
    rebuildTagsBar();
    rebuildNotesView();
    rebuildNoteTagsBar(findNote(m_currentRef));
    update();
}

void NotesWindow::applyEditorFontSize()
{
    const int pt = qBound(11, m_prefs.defaultTextSize, 22);
    m_richEditor->applyTheme(m_theme, pt);
    const QString rawCss =
        QStringLiteral("QPlainTextEdit { background-color: %1; color: %2; padding: 14px 20px; font-size: %3pt; "
                       "font-family: monospace; border: none; }")
            .arg(finderCssColor(m_theme.contentBg))
            .arg(finderCssColor(m_theme.textColor))
            .arg(qMax(10, pt - 1));
    m_rawEditor->setStyleSheet(rawCss);
    const QString gold = notesGoldHex(m_theme.dark);
    m_mathSuggestBar->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border-top: 1px solid %2; }"
                       "QLabel { font-weight: 600; color: %3; background: transparent; border: none; }"
                       "QPushButton { padding: 3px 10px; border: 1px solid %2; border-radius: 5px;"
                       "background-color: %4; color: %5; font-size: 11px; }")
            .arg(finderCssColor(m_theme.altRowBg))
            .arg(finderCssColor(m_theme.divider))
            .arg(gold)
            .arg(finderCssColor(m_theme.buttonBg))
            .arg(finderCssColor(m_theme.textColor)));
    for (NotePopoutWindow* pop : m_popouts)
    {
        if (pop)
        {
            pop->setEditorFontSize(pt);
        }
    }
}

void NotesWindow::rebuildSidebar()
{
    const QSignalBlocker blocker(m_sidebarTree);
    m_sidebarTree->clear();

    QTreeWidgetItem* toSelect = nullptr;

    // Quick Notes top entry
    int quickCount = 0;
    for (NotesStore* s : activeStores())
    {
        for (const auto& n : s->notes())
        {
            if (!n.trashed && (n.folder == QLatin1String(kQuickNotesFolder) ||
                               n.folder.startsWith(QLatin1String(kQuickNotesFolder) + QLatin1Char('/'))))
            {
                quickCount++;
            }
        }
    }
    auto* quickItem = new QTreeWidgetItem(m_sidebarTree, {QStringLiteral("Quick Notes  (%1)").arg(quickCount)});
    quickItem->setData(0, Qt::UserRole, QStringLiteral("quick_notes"));
    if (m_selection.mode == SidebarMode::QuickNotes)
    {
        toSelect = quickItem;
    }

    auto buildAccountSection = [&](NotesStore* store, const QString& title) {
        if (!store)
        {
            return;
        }
        const QString acctId = store->accountId();
        int allCount = 0;
        int rootCount = 0;
        int trashCount = 0;
        QHash<QString, int> directCounts;
        for (const auto& n : store->notes())
        {
            if (n.trashed)
            {
                trashCount++;
            }
            else
            {
                allCount++;
                if (n.folder.isEmpty())
                {
                    rootCount++;
                }
                else
                {
                    directCounts[n.folder]++;
                }
            }
        }

        auto recursiveCount = [&](const QString& folderPath) {
            int total = directCounts.value(folderPath);
            const QString prefix = folderPath + QLatin1Char('/');
            for (auto it = directCounts.begin(); it != directCounts.end(); ++it)
            {
                if (it.key().startsWith(prefix))
                {
                    total += it.value();
                }
            }
            return total;
        };

        auto* header = new QTreeWidgetItem(m_sidebarTree, {title.toUpper()});
        header->setFlags(Qt::ItemIsEnabled);
        header->setData(0, Qt::UserRole, QStringLiteral("header"));
        QFont hf = header->font(0);
        hf.setPointSize(9);
        hf.setBold(true);
        header->setFont(0, hf);
        header->setForeground(0, m_theme.sidebarMuted);

        auto* allItem = new QTreeWidgetItem(
            m_sidebarTree, {QStringLiteral("All %1  (%2)").arg(title).arg(allCount)});
        allItem->setData(0, Qt::UserRole, QStringLiteral("all"));
        allItem->setData(0, Qt::UserRole + 1, acctId);
        if (m_selection.mode == SidebarMode::AccountAll && m_selection.accountId == acctId)
        {
            toSelect = allItem;
        }

        auto* rootItem = new QTreeWidgetItem(m_sidebarTree, {QStringLiteral("Notes  (%1)").arg(rootCount)});
        rootItem->setData(0, Qt::UserRole, QStringLiteral("root"));
        rootItem->setData(0, Qt::UserRole + 1, acctId);
        if (m_selection.mode == SidebarMode::AccountRoot && m_selection.accountId == acctId)
        {
            toSelect = rootItem;
        }

        QHash<QString, QTreeWidgetItem*> folderItems;
        for (const QString& folderPath : store->folders())
        {
            const int slash = folderPath.lastIndexOf(QLatin1Char('/'));
            const QString leaf = (slash >= 0) ? folderPath.mid(slash + 1) : folderPath;
            const QString parentPath = (slash >= 0) ? folderPath.left(slash) : QString();
            const int count = recursiveCount(folderPath);
            QTreeWidgetItem* parentItem = folderItems.value(parentPath, nullptr);
            auto* fItem = parentItem
                              ? new QTreeWidgetItem(parentItem, {QStringLiteral("%1  (%2)").arg(leaf).arg(count)})
                              : new QTreeWidgetItem(m_sidebarTree, {QStringLiteral("%1  (%2)").arg(leaf).arg(count)});
            fItem->setData(0, Qt::UserRole, QStringLiteral("folder"));
            fItem->setData(0, Qt::UserRole + 1, acctId);
            fItem->setData(0, Qt::UserRole + 2, folderPath);
            fItem->setExpanded(true);
            folderItems.insert(folderPath, fItem);
            if (m_selection.mode == SidebarMode::AccountFolder && m_selection.accountId == acctId &&
                m_selection.folderPath == folderPath)
            {
                toSelect = fItem;
            }
        }

        auto* trashItem =
            new QTreeWidgetItem(m_sidebarTree, {QStringLiteral("Recently Deleted  (%1)").arg(trashCount)});
        trashItem->setData(0, Qt::UserRole, QStringLiteral("trash"));
        trashItem->setData(0, Qt::UserRole + 1, acctId);
        if (m_selection.mode == SidebarMode::AccountTrash && m_selection.accountId == acctId)
        {
            toSelect = trashItem;
        }
    };

    if (m_primaryStore.usingGoogleDrive())
    {
        buildAccountSection(&m_primaryStore, QStringLiteral("Google Drive"));
        if (m_localStore)
        {
            buildAccountSection(m_localStore.get(), QStringLiteral("On My Mac"));
        }
    }
    else
    {
        buildAccountSection(&m_primaryStore, QStringLiteral("On My Mac"));
    }

    if (!m_prefs.smartFolders.isEmpty())
    {
        auto* sfHeader = new QTreeWidgetItem(m_sidebarTree, {QStringLiteral("SMART FOLDERS")});
        sfHeader->setFlags(Qt::ItemIsEnabled);
        sfHeader->setData(0, Qt::UserRole, QStringLiteral("header"));
        QFont hf = sfHeader->font(0);
        hf.setPointSize(9);
        hf.setBold(true);
        sfHeader->setFont(0, hf);
        sfHeader->setForeground(0, m_theme.sidebarMuted);

        for (const auto& sf : m_prefs.smartFolders)
        {
            int count = 0;
            for (NotesStore* s : activeStores())
            {
                for (const auto& n : s->notes())
                {
                    if (NotesStoreUtil::noteMatchesSmartFolder(n, sf))
                    {
                        count++;
                    }
                }
            }
            auto* sfItem = new QTreeWidgetItem(m_sidebarTree, {QStringLiteral("%1  (%2)").arg(sf.name).arg(count)});
            sfItem->setData(0, Qt::UserRole, QStringLiteral("smart"));
            sfItem->setData(0, Qt::UserRole + 2, sf.id);
            if (m_selection.mode == SidebarMode::SmartFolder && m_selection.smartFolderId == sf.id)
            {
                toSelect = sfItem;
            }
        }
    }

    if (toSelect)
    {
        m_sidebarTree->setCurrentItem(toSelect);
    }
}

void NotesWindow::rebuildTagsBar()
{
    QLayout* lay = m_tagsContainer->layout();
    clearLayoutWidgets(lay);

    const QStringList tags = allDistinctTags();
    const bool hasAny = !tags.isEmpty();
    m_tagsHeaderLabel->setVisible(hasAny);
    m_tagsScroll->setVisible(hasAny);
    if (!hasAny)
    {
        m_activeTags.clear();
        return;
    }

    const QString gold = notesGoldHex(m_theme.dark);
    const QString pillCss = QStringLiteral(
                                "QPushButton { padding: 2px 8px; border-radius: 10px; font-size: 11px;"
                                "border: 1px solid %1; background-color: %2; color: %3; }"
                                "QPushButton:checked { background-color: %4; color: #1a1a1a; border-color: %4; font-weight: 600; }")
                                .arg(finderCssColor(m_theme.buttonBorder))
                                .arg(finderCssColor(m_theme.buttonBg))
                                .arg(finderCssColor(m_theme.textColor))
                                .arg(gold);

    auto* allBtn = new QPushButton(QStringLiteral("All Tags"), m_tagsContainer);
    allBtn->setCheckable(true);
    allBtn->setChecked(m_activeTags.isEmpty());
    allBtn->setStyleSheet(pillCss);
    connect(allBtn, &QPushButton::clicked, this, [this]() {
        m_activeTags.clear();
        rebuildTagsBar();
        rebuildNotesView();
    });
    lay->addWidget(allBtn);

    for (const QString& tag : tags)
    {
        auto* btn = new QPushButton(QStringLiteral("#%1").arg(tag), m_tagsContainer);
        btn->setCheckable(true);
        const bool isActive = m_activeTags.contains(tag, Qt::CaseInsensitive);
        btn->setChecked(isActive);
        btn->setStyleSheet(pillCss);
        connect(btn, &QPushButton::clicked, this, [this, tag](bool checked) {
            if (checked)
            {
                if (!m_activeTags.contains(tag, Qt::CaseInsensitive))
                {
                    m_activeTags.append(tag);
                }
            }
            else
            {
                for (int i = m_activeTags.size() - 1; i >= 0; --i)
                {
                    if (m_activeTags[i].compare(tag, Qt::CaseInsensitive) == 0)
                    {
                        m_activeTags.removeAt(i);
                    }
                }
            }
            rebuildTagsBar();
            rebuildNotesView();
        });
        lay->addWidget(btn);
    }
}

void NotesWindow::updateHeaderAndBanner(int count)
{
    QString title = QStringLiteral("All Notes");
    switch (m_selection.mode)
    {
    case SidebarMode::QuickNotes:
        title = QStringLiteral("Quick Notes");
        break;
    case SidebarMode::AccountAll:
        title = QStringLiteral("All %1").arg(accountDisplayName(m_selection.accountId));
        break;
    case SidebarMode::AccountRoot:
        title = QStringLiteral("Notes");
        break;
    case SidebarMode::AccountFolder: {
        const int slash = m_selection.folderPath.lastIndexOf(QLatin1Char('/'));
        title = (slash >= 0) ? m_selection.folderPath.mid(slash + 1) : m_selection.folderPath;
        break;
    }
    case SidebarMode::AccountTrash:
        title = QStringLiteral("Recently Deleted");
        break;
    case SidebarMode::SmartFolder: {
        const auto* sf = findSmartFolder(m_selection.smartFolderId);
        title = sf ? sf->name : QStringLiteral("Smart Folder");
        break;
    }
    }
    m_folderTitleLabel->setText(title);
    m_notesCountLabel->setText(count == 1 ? QStringLiteral("1 note") : QStringLiteral("%1 notes").arg(count));
    const bool isTrash = (m_selection.mode == SidebarMode::AccountTrash);
    m_trashBanner->setVisible(isTrash);
    m_emptyTrashBtn->setEnabled(isTrash && count > 0);

    // Sync sort combo
    bool asc = false;
    const auto sortBy = currentSortBy(&asc);
    int code = 0;
    if (sortBy == NotesStoreUtil::NoteSortBy::DateEdited)
    {
        code = asc ? 1 : 0;
    }
    else if (sortBy == NotesStoreUtil::NoteSortBy::DateCreated)
    {
        code = asc ? 3 : 2;
    }
    else
    {
        code = asc ? 4 : 5;
    }
    const QSignalBlocker blocker(m_sortCombo);
    const int idx = m_sortCombo->findData(code);
    if (idx >= 0)
    {
        m_sortCombo->setCurrentIndex(idx);
    }

    NotesStore* activeStore = storeForAccount(m_selection.accountId);
    const bool isCloud = activeStore && activeStore->usingGoogleDrive();
    m_statusLabel->setText(isCloud ? QStringLiteral("Google Drive \u00B7 ~/Google Drive/Notes")
                                   : QStringLiteral("On My Mac \u00B7 ~/.local/share/mavernix/notes"));
}

void NotesWindow::rebuildNotesView()
{
    const auto entries = filteredEntries();
    const bool trashOnly = (m_selection.mode == SidebarMode::AccountTrash);
    updateHeaderAndBanner(entries.size());

    if (m_prefs.galleryView)
    {
        m_listStack->setCurrentIndex(1);
        rebuildGalleryView(entries, trashOnly);
    }
    else
    {
        m_listStack->setCurrentIndex(0);
        rebuildListView(entries, trashOnly);
    }
}

void NotesWindow::rebuildListView(const QList<ScopedEntry>& entries, bool trashOnly)
{
    const QSignalBlocker blocker(m_notesList);
    m_notesList->clear();

    bool asc = false;
    const auto sortBy = currentSortBy(&asc);
    const bool groupByDate = (sortBy != NotesStoreUtil::NoteSortBy::Title);
    const qint64 nowEpoch = QDateTime::currentSecsSinceEpoch();

    QString lastGroup;
    QListWidgetItem* restoreItem = nullptr;

    for (const ScopedEntry& se : entries)
    {
        const auto& n = se.entry;
        QString group;
        if (!trashOnly && n.pinned)
        {
            group = QStringLiteral("Pinned");
        }
        else if (groupByDate)
        {
            const qint64 ts = (sortBy == NotesStoreUtil::NoteSortBy::DateCreated && n.createdEpoch > 0)
                                  ? n.createdEpoch
                                  : n.modifiedEpoch;
            group = NotesStoreUtil::dateGroupLabel(ts, nowEpoch);
        }

        if (!group.isEmpty() && group != lastGroup)
        {
            lastGroup = group;
            auto* hdr = new QListWidgetItem(m_notesList);
            hdr->setFlags(Qt::NoItemFlags);
            hdr->setSizeHint(QSize(0, 26));
            auto* hdrLbl = new QLabel(group, m_notesList);
            hdrLbl->setTextFormat(Qt::PlainText);
            hdrLbl->setStyleSheet(
                QStringLiteral("font-size: 11px; font-weight: 700; color: %1; padding: 6px 10px 2px 10px;"
                               "background-color: %2;")
                    .arg(m_theme.mutedText.name(QColor::HexRgb))
                    .arg(m_theme.contentBg.name(QColor::HexRgb)));
            m_notesList->setItemWidget(hdr, hdrLbl);
        }

        const NoteRef ref{se.accountId, n.relPath};
        auto* item = new QListWidgetItem(m_notesList);
        item->setData(Qt::UserRole, ref.key());
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
        item->setSizeHint(QSize(0, 68));

        auto* row = new QWidget(m_notesList);
        row->setStyleSheet(QStringLiteral("background: transparent;"));
        auto* hLay = new QHBoxLayout(row);
        hLay->setContentsMargins(10, 7, 10, 7);
        hLay->setSpacing(8);

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        const QString titlePrefix =
            (n.locked ? QStringLiteral("\U0001F512 ") : QString()) + (n.pinned ? QStringLiteral("\u2605 ") : QString());
        auto* titleLbl = new QLabel(titlePrefix + n.title, row);
        titleLbl->setTextFormat(Qt::PlainText);
        titleLbl->setStyleSheet(
            QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;")
                .arg(m_theme.textColor.name(QColor::HexRgb)));
        textCol->addWidget(titleLbl);

        const QString when = formatModified(sortBy == NotesStoreUtil::NoteSortBy::DateCreated && n.createdEpoch > 0
                                                ? n.createdEpoch
                                                : n.modifiedEpoch);
        QString subText = when;
        if (!n.snippet.isEmpty())
        {
            subText += (subText.isEmpty() ? QString() : QStringLiteral("  ")) + n.snippet;
        }
        auto* subLbl = new QLabel(subText, row);
        subLbl->setTextFormat(Qt::PlainText);
        subLbl->setStyleSheet(
            QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                .arg(m_theme.mutedText.name(QColor::HexRgb)));
        textCol->addWidget(subLbl);

        QStringList metaParts;
        if (trashOnly)
        {
            const qint64 refEpoch = n.trashedEpoch > 0 ? n.trashedEpoch : n.modifiedEpoch;
            const qint64 ageDays = qMax<qint64>(0, (nowEpoch - refEpoch) / 86400);
            const qint64 remaining = qMax<qint64>(0, 30 - ageDays);
            metaParts.append(QStringLiteral("%1d left").arg(remaining));
            if (!n.originalFolder.isEmpty())
            {
                metaParts.append(n.originalFolder);
            }
        }
        else
        {
            metaParts.append(n.folder.isEmpty() ? QStringLiteral("Notes") : n.folder);
            if (n.hasChecklist)
            {
                metaParts.append(QStringLiteral("\u2611"));
            }
            if (m_localStore)
            {
                metaParts.append(accountDisplayName(se.accountId));
            }
        }
        auto* metaLbl = new QLabel(metaParts.join(QStringLiteral("  \u00B7  ")), row);
        metaLbl->setTextFormat(Qt::PlainText);
        metaLbl->setStyleSheet(
            QStringLiteral("font-size: 10px; color: %1; background: transparent;")
                .arg(m_theme.mutedText.name(QColor::HexRgb)));
        textCol->addWidget(metaLbl);

        hLay->addLayout(textCol, 1);

        const QString thumbPath = resolveThumbnailPath(se.accountId, n.firstImageRelPath);
        if (!thumbPath.isEmpty())
        {
            const QPixmap pm = roundedThumbnail(thumbPath, 44);
            if (!pm.isNull())
            {
                auto* imgLbl = new QLabel(row);
                imgLbl->setFixedSize(44, 44);
                imgLbl->setPixmap(pm);
                imgLbl->setStyleSheet(QStringLiteral("background: transparent;"));
                hLay->addWidget(imgLbl);
            }
        }

        m_notesList->setItemWidget(item, row);
        if (ref == m_currentRef)
        {
            restoreItem = item;
        }
    }

    if (restoreItem)
    {
        m_notesList->setCurrentItem(restoreItem);
    }
}

void NotesWindow::rebuildGalleryView(const QList<ScopedEntry>& entries, bool trashOnly)
{
    QLayout* lay = m_galleryGridHost->layout();
    clearLayoutWidgets(lay);

    for (const ScopedEntry& se : entries)
    {
        const auto& n = se.entry;
        const NoteRef ref{se.accountId, n.relPath};
        const QString folderBadge = trashOnly ? QStringLiteral("Deleted")
                                              : (n.folder.isEmpty() ? QStringLiteral("Notes") : n.folder);
        const QString thumbPath = resolveThumbnailPath(se.accountId, n.firstImageRelPath);
        auto* card = new NoteGalleryCard(
            ref, n.title, formatModified(n.modifiedEpoch), n.snippet, folderBadge, n.pinned, thumbPath,
            ref == m_currentRef, m_theme,
            [this](const NoteRef& clicked) {
                if (clicked != m_currentRef)
                {
                    flushPendingSave();
                    loadNoteIntoEditor(clicked);
                    rebuildGalleryView(filteredEntries(), m_selection.mode == SidebarMode::AccountTrash);
                }
            },
            [this](const NoteRef& dbl) { openPopoutFor(dbl); },
            [this](const NoteRef& ctxRef, const QPoint& gp) { showNoteContextMenu(ctxRef, gp); }, m_galleryGridHost);
        lay->addWidget(card);
    }
}

void NotesWindow::updateDateHeaderLabel(const NotesStoreUtil::NoteEntry* note)
{
    if (!note)
    {
        m_metaBtn->setText(QString());
        m_metaBtn->setVisible(false);
        return;
    }
    m_metaBtn->setVisible(true);
    const qint64 epoch = m_showCreatedDate && note->createdEpoch > 0 ? note->createdEpoch : note->modifiedEpoch;
    const QDateTime dt = QDateTime::fromSecsSinceEpoch(epoch > 0 ? epoch : QDateTime::currentSecsSinceEpoch());
    const QString prefix = note->trashed ? QStringLiteral("Recently Deleted \u00B7 ")
                                         : (m_showCreatedDate ? QStringLiteral("Created ") : QStringLiteral("Edited "));
    m_metaBtn->setText(prefix + dt.toString(QStringLiteral("MMMM d, yyyy 'at' h:mm AP")));
}

void NotesWindow::rebuildNoteTagsBar(const NotesStoreUtil::NoteEntry* note)
{
    QLayout* lay = m_noteTagsRow->layout();
    clearLayoutWidgets(lay);
    if (!note || note->tags.isEmpty())
    {
        m_noteTagsRow->setVisible(false);
        return;
    }
    m_noteTagsRow->setVisible(true);
    const QString gold = notesGoldHex(m_theme.dark);
    for (const QString& tag : note->tags)
    {
        auto* chip = new QPushButton(QStringLiteral("#%1").arg(tag), m_noteTagsRow);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setStyleSheet(
            QStringLiteral("QPushButton { padding: 1px 8px; border-radius: 9px; font-size: 11px;"
                           "border: 1px solid %1; background-color: %2; color: %3; }")
                .arg(gold)
                .arg(rgbaCss(m_theme.dark ? QColor(255, 214, 10, 36) : QColor(214, 152, 0, 28)))
                .arg(gold));
        connect(chip, &QPushButton::clicked, this, [this, tag]() {
            m_activeTags = {tag};
            rebuildTagsBar();
            rebuildNotesView();
        });
        lay->addWidget(chip);
    }
    static_cast<QHBoxLayout*>(lay)->addStretch();
}

void NotesWindow::loadNoteIntoEditor(const NoteRef& ref)
{
    m_currentRef = ref;
    m_dirty = false;
    m_saveTimer.stop();

    const NotesStoreUtil::NoteEntry* note = findNote(ref);
    NotesStore* store = storeForAccount(ref.accountId);
    if (!note || !store)
    {
        m_loadingEditor = true;
        m_richEditor->loadMarkdown(QString(), QString());
        m_rawEditor->clear();
        m_loadingEditor = false;
        updateDateHeaderLabel(nullptr);
        rebuildNoteTagsBar(nullptr);
        m_attachmentsStrip->setVisible(false);
        m_editorStack->setCurrentIndex(2);
        updateToolbarState();
        return;
    }

    if (note->locked && !m_unlockedPasswords.contains(ref.key()))
    {
        m_loadingEditor = true;
        m_richEditor->loadMarkdown(QString(), QString());
        m_rawEditor->clear();
        m_loadingEditor = false;
        updateDateHeaderLabel(note);
        rebuildNoteTagsBar(nullptr);
        m_attachmentsStrip->setVisible(false);
        m_lockedHintLabel->setText(m_prefs.lockPasswordHint.isEmpty()
                                       ? QString()
                                       : QStringLiteral("Hint: %1").arg(m_prefs.lockPasswordHint));
        m_lockedHintLabel->setVisible(!m_prefs.lockPasswordHint.isEmpty());
        m_unlockPwEdit->clear();
        m_unlockErrorLabel->clear();
        m_pinBtn->setChecked(note->pinned);
        m_editorStack->setCurrentIndex(3);
        updateToolbarState();
        return;
    }

    const QString displayContent =
        note->locked ? m_unlockedContents.value(ref.key()) : note->content;
    if (note->locked)
    {
        resetLockTimer();
    }

    m_loadingEditor = true;
    m_richEditor->loadMarkdown(displayContent, store->rootDir());
    m_richEditor->setReadOnlyMode(note->trashed);
    m_rawEditor->setPlainText(displayContent);
    m_rawEditor->setReadOnly(note->trashed);
    m_loadingEditor = false;

    updateDateHeaderLabel(note);
    rebuildNoteTagsBar(note);
    rebuildAttachmentsStrip(ref.accountId, displayContent);
    m_pinBtn->setChecked(note->pinned);
    m_editorStack->setCurrentIndex(m_rawMdBtn->isChecked() ? 1 : 0);
    updateToolbarState();
}

void NotesWindow::flushPendingSave()
{
    m_saveTimer.stop();
    if (!m_dirty || m_currentRef.isEmpty())
    {
        return;
    }
    const NotesStoreUtil::NoteEntry* note = findNote(m_currentRef);
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!note || !store || note->trashed)
    {
        m_dirty = false;
        return;
    }
    const QString text = m_rawMdBtn->isChecked() ? m_rawEditor->toPlainText() : m_richEditor->toMarkdown();
    m_dirty = false;
    bool ok = false;
    if (note->locked)
    {
        const QString pw = m_unlockedPasswords.value(m_currentRef.key());
        if (!pw.isEmpty())
        {
            ok = store->saveLockedNote(m_currentRef.relPath, text, pw);
            if (ok)
            {
                m_unlockedContents.insert(m_currentRef.key(), text);
                resetLockTimer();
            }
        }
    }
    else
    {
        ok = store->saveNote(m_currentRef.relPath, text);
    }
    if (ok)
    {
        const auto* updated = findNote(m_currentRef);
        updateDateHeaderLabel(updated);
        rebuildNoteTagsBar(updated);
    }
    else
    {
        m_metaBtn->setText(QStringLiteral("Save failed"));
    }
}

void NotesWindow::updateToolbarState()
{
    const NotesStoreUtil::NoteEntry* note = findNote(m_currentRef);
    const bool hasNote = (note != nullptr);
    const bool trashed = hasNote && note->trashed;
    const bool stillLocked = hasNote && note->locked && !m_unlockedPasswords.contains(m_currentRef.key());
    const bool editingRich = hasNote && !trashed && !stillLocked && !m_rawMdBtn->isChecked();

    for (QPushButton* btn : m_formatButtons)
    {
        btn->setEnabled(editingRich);
    }
    m_rawMdBtn->setEnabled(hasNote && !stillLocked);
    m_toggleRawMdAct->setEnabled(hasNote && !stillLocked);
    m_toggleRawMdAct->setChecked(m_rawMdBtn->isChecked());
    m_pinBtn->setVisible(!trashed);
    m_pinBtn->setEnabled(hasNote && !trashed);
    m_deleteBtn->setVisible(!trashed);
    m_deleteBtn->setEnabled(hasNote && !trashed);
    m_restoreBtn->setVisible(trashed);
    m_permDeleteBtn->setVisible(trashed);
}

void NotesWindow::applyLinePrefix(const QString& prefix)
{
    if (!m_rawMdBtn->isChecked())
    {
        if (prefix == QLatin1String("# "))
        {
            m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Title);
        }
        else if (prefix == QLatin1String("## "))
        {
            m_richEditor->setParagraphStyle(NotesFormat::ParagraphStyle::Heading);
        }
        else if (prefix == QLatin1String("- "))
        {
            m_richEditor->toggleListStyle(NotesFormat::ListKind::Bullet);
        }
        else if (prefix == QLatin1String("- [ ] "))
        {
            m_richEditor->toggleListStyle(NotesFormat::ListKind::Checklist);
        }
        return;
    }
    if (!m_rawEditor || m_rawEditor->isReadOnly())
    {
        return;
    }
    QTextCursor cursor = m_rawEditor->textCursor();
    cursor.beginEditBlock();
    cursor.movePosition(QTextCursor::StartOfLine);
    cursor.insertText(prefix);
    cursor.endEditBlock();
    m_rawEditor->setTextCursor(cursor);
    m_rawEditor->setFocus();
}

void NotesWindow::wrapSelection(const QString& marker)
{
    if (!m_rawMdBtn->isChecked())
    {
        if (marker == QLatin1String("**"))
        {
            m_richEditor->toggleBold();
        }
        else if (marker == QLatin1String("*"))
        {
            m_richEditor->toggleItalic();
        }
        return;
    }
    if (!m_rawEditor || m_rawEditor->isReadOnly())
    {
        return;
    }
    QTextCursor cursor = m_rawEditor->textCursor();
    const QString selected = cursor.selectedText();
    cursor.insertText(marker + selected + marker);
    if (selected.isEmpty())
    {
        cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, marker.size());
        m_rawEditor->setTextCursor(cursor);
    }
    m_rawEditor->setFocus();
}

void NotesWindow::refreshNoteLinkCandidates()
{
    QList<NoteLinkCandidate> candidates;
    for (NotesStore* store : activeStores())
    {
        for (const auto& entry : store->notes())
        {
            if (entry.trashed)
            {
                continue;
            }
            const NoteRef ref{store->accountId(), entry.relPath};
            candidates.append(NoteLinkCandidate{entry.title, ref.key(), entry.folder});
        }
    }
    if (m_richEditor)
    {
        m_richEditor->setNoteLinkCandidates(candidates);
    }
    for (NotePopoutWindow* pop : m_popouts)
    {
        if (pop)
        {
            pop->setNoteLinkCandidates(candidates);
        }
    }
}

void NotesWindow::navigateToNoteLink(const QString& target)
{
    const QString trimmed = target.trimmed();
    if (trimmed.isEmpty())
    {
        return;
    }
    flushPendingSave();

    const NoteRef direct = NoteRef::fromKey(trimmed);
    if (!direct.isEmpty() && findNote(direct))
    {
        loadNoteIntoEditor(direct);
        rebuildNotesView();
        return;
    }
    for (NotesStore* store : activeStores())
    {
        for (const auto& entry : store->notes())
        {
            if (!entry.trashed && entry.title.compare(trimmed, Qt::CaseInsensitive) == 0)
            {
                loadNoteIntoEditor(NoteRef{store->accountId(), entry.relPath});
                rebuildNotesView();
                return;
            }
        }
    }
    m_statusLabel->setText(QStringLiteral("Linked note not found: %1").arg(trimmed));
}

void NotesWindow::promptInsertCustomTable()
{
    if (m_rawMdBtn->isChecked() || m_currentRef.isEmpty())
    {
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Insert Table"));
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));
    auto* form = new QFormLayout(&dlg);
    auto* rowsSpin = new QSpinBox(&dlg);
    rowsSpin->setRange(1, 30);
    rowsSpin->setValue(3);
    auto* colsSpin = new QSpinBox(&dlg);
    colsSpin->setRange(1, 12);
    colsSpin->setValue(3);
    form->addRow(QStringLiteral("Rows:"), rowsSpin);
    form->addRow(QStringLiteral("Columns:"), colsSpin);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    clearDialogButtonIcons(box);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(box);
    if (dlg.exec() == QDialog::Accepted)
    {
        m_richEditor->insertTable(rowsSpin->value(), colsSpin->value());
    }
}

void NotesWindow::createNewNote(const QString& forcedFolder, const QString& forcedAccount)
{
    flushPendingSave();
    QString accountId = forcedAccount.isEmpty() ? m_selection.accountId : forcedAccount;
    if (!storeForAccount(accountId))
    {
        accountId = defaultAccountId();
    }
    QString targetFolder = forcedFolder;
    if (targetFolder.isNull())
    {
        if (m_selection.mode == SidebarMode::AccountFolder)
        {
            targetFolder = m_selection.folderPath;
        }
        else if (m_selection.mode == SidebarMode::QuickNotes)
        {
            targetFolder = QLatin1String(kQuickNotesFolder);
        }
        else
        {
            targetFolder.clear();
            if (m_selection.mode == SidebarMode::AccountTrash)
            {
                m_selection.mode = SidebarMode::AccountAll;
            }
        }
    }

    NotesStore* store = storeForAccount(accountId);
    if (!store)
    {
        return;
    }
    const QString initContent = NotesStore::initialContentForStyle(m_prefs.newNoteStartsWith);
    const QString rel = store->createNote(targetFolder, initContent);
    if (!rel.isEmpty())
    {
        m_rawMdBtn->setChecked(false);
        const NoteRef ref{accountId, rel};
        loadNoteIntoEditor(ref);
        refreshNoteLinkCandidates();
        rebuildSidebar();
        rebuildNotesView();
        m_richEditor->setFocus();
    }
}

void NotesWindow::openQuickNoteWindow()
{
    QString targetAccount = defaultAccountId();
    NotesStore* store = storeForAccount(targetAccount);
    if (!store)
    {
        return;
    }

    NoteRef ref;
    if (m_prefs.resumeLastQuickNote && !m_prefs.lastQuickNoteKey.isEmpty())
    {
        const NoteRef candidate = NoteRef::fromKey(m_prefs.lastQuickNoteKey);
        const auto* existing = findNote(candidate);
        if (existing && !existing->trashed && storeForAccount(candidate.accountId))
        {
            ref = candidate;
            store = storeForAccount(candidate.accountId);
        }
    }

    if (ref.isEmpty())
    {
        store->createFolderPath(QLatin1String(kQuickNotesFolder));
        const QString rel = store->createNote(QLatin1String(kQuickNotesFolder),
                                              NotesStore::initialContentForStyle(m_prefs.newNoteStartsWith));
        ref = NoteRef{store->accountId(), rel};
        m_prefs.lastQuickNoteKey = ref.key();
        savePrefs();
    }

    for (NotePopoutWindow* pop : m_popouts)
    {
        if (pop && pop->noteRef() == ref)
        {
            pop->raise();
            pop->activateWindow();
            return;
        }
    }

    auto* pop = new NotePopoutWindow(store, ref, m_prefs.defaultTextSize, &m_themeEngine, true, nullptr);
    pop->setEditorOptions(m_prefs.autoSortCheckedItems, m_prefs.mathNotesMode);
    m_popouts.append(pop);
    refreshNoteLinkCandidates();
    connect(pop, &QObject::destroyed, this, [this, pop]() { m_popouts.removeAll(pop); });
    connect(pop, &NotePopoutWindow::noteSaved, this, [this](const NoteRef& savedRef) {
        m_syncingFromPopout = true;
        if (savedRef == m_currentRef && !m_dirty)
        {
            loadNoteIntoEditor(savedRef);
        }
        rebuildSidebar();
        rebuildNotesView();
        m_syncingFromPopout = false;
    });
    connect(pop, &NotePopoutWindow::openInMainRequested, this, [this](const NoteRef& r) {
        raise();
        activateWindow();
        loadNoteIntoEditor(r);
    });
    connect(pop, &NotePopoutWindow::noteLinkClicked, this, [this](const QString& target) {
        raise();
        activateWindow();
        navigateToNoteLink(target);
    });
    pop->show();
}

void NotesWindow::openPopoutFor(const NoteRef& ref)
{
    for (NotePopoutWindow* pop : m_popouts)
    {
        if (pop && pop->noteRef() == ref)
        {
            pop->raise();
            pop->activateWindow();
            return;
        }
    }
    NotesStore* store = storeForAccount(ref.accountId);
    if (!store)
    {
        return;
    }
    flushPendingSave();
    auto* pop = new NotePopoutWindow(store, ref, m_prefs.defaultTextSize, &m_themeEngine, false, nullptr);
    pop->setEditorOptions(m_prefs.autoSortCheckedItems, m_prefs.mathNotesMode);
    m_popouts.append(pop);
    refreshNoteLinkCandidates();
    connect(pop, &QObject::destroyed, this, [this, pop]() { m_popouts.removeAll(pop); });
    connect(pop, &NotePopoutWindow::noteSaved, this, [this](const NoteRef& savedRef) {
        m_syncingFromPopout = true;
        if (savedRef == m_currentRef && !m_dirty)
        {
            loadNoteIntoEditor(savedRef);
        }
        rebuildSidebar();
        rebuildNotesView();
        m_syncingFromPopout = false;
    });
    connect(pop, &NotePopoutWindow::noteLinkClicked, this, [this](const QString& target) {
        raise();
        activateWindow();
        navigateToNoteLink(target);
    });
    pop->show();
}

void NotesWindow::promptNewFolder(const QString& accountId, const QString& parentFolder)
{
    const QString acct = accountId.isEmpty() ? defaultAccountId() : accountId;
    NotesStore* store = storeForAccount(acct);
    if (!store)
    {
        return;
    }

    bool ok = false;
    const QString name = QInputDialog::getText(this, parentFolder.isEmpty() ? QStringLiteral("New Folder")
                                                                            : QStringLiteral("New Subfolder"),
                                               QStringLiteral("Folder name:"), QLineEdit::Normal, QString(), &ok)
                             .trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }
    const QString fullPath = parentFolder.isEmpty() ? name : (parentFolder + QLatin1Char('/') + name);
    if (!store->createFolderPath(fullPath))
    {
        QMessageBox::warning(this, QStringLiteral("Invalid Folder Name"),
                             QStringLiteral("Folder names cannot be empty, start with '.', exceed 4 levels, or contain slashes."));
        return;
    }
    m_selection = {SidebarMode::AccountFolder, acct, NotesStoreUtil::sanitizeFolderPath(fullPath), QString()};
    rebuildSidebar();
    rebuildNotesView();
}

void NotesWindow::promptRenameFolder(const QString& accountId, const QString& oldPath)
{
    NotesStore* store = storeForAccount(accountId);
    if (!store)
    {
        return;
    }
    const int slash = oldPath.lastIndexOf(QLatin1Char('/'));
    const QString parentPath = (slash >= 0) ? oldPath.left(slash) : QString();
    const QString oldLeaf = (slash >= 0) ? oldPath.mid(slash + 1) : oldPath;

    bool ok = false;
    const QString newLeaf = QInputDialog::getText(this, QStringLiteral("Rename Folder"),
                                                  QStringLiteral("New folder name:"), QLineEdit::Normal, oldLeaf, &ok)
                                .trimmed();
    if (!ok || newLeaf.isEmpty() || newLeaf == oldLeaf)
    {
        return;
    }
    const QString newPath = parentPath.isEmpty() ? newLeaf : (parentPath + QLatin1Char('/') + newLeaf);
    if (!store->renameFolder(oldPath, newPath))
    {
        QMessageBox::warning(this, QStringLiteral("Rename Failed"),
                             QStringLiteral("Could not rename folder to \"%1\".").arg(newPath));
        return;
    }
    if (m_selection.mode == SidebarMode::AccountFolder && m_selection.accountId == accountId &&
        m_selection.folderPath == oldPath)
    {
        m_selection.folderPath = newPath;
    }
    if (m_currentRef.accountId == accountId && m_currentRef.relPath.startsWith(oldPath + QLatin1Char('/')))
    {
        m_currentRef.relPath = newPath + m_currentRef.relPath.mid(oldPath.size());
    }
    rebuildSidebar();
    rebuildNotesView();
}

void NotesWindow::promptDeleteFolder(const QString& accountId, const QString& folderPath)
{
    NotesStore* store = storeForAccount(accountId);
    if (!store)
    {
        return;
    }
    if (QMessageBox::question(
            this, QStringLiteral("Delete Folder"),
            QStringLiteral("Delete folder \"%1\"? Notes inside will move to Recently Deleted.").arg(folderPath)) !=
        QMessageBox::Yes)
    {
        return;
    }
    flushPendingSave();
    if (store->deleteFolder(folderPath))
    {
        if (m_selection.mode == SidebarMode::AccountFolder && m_selection.accountId == accountId &&
            (m_selection.folderPath == folderPath ||
             m_selection.folderPath.startsWith(folderPath + QLatin1Char('/'))))
        {
            m_selection.mode = SidebarMode::AccountAll;
            m_selection.folderPath.clear();
        }
        loadNoteIntoEditor({});
        rebuildSidebar();
        rebuildNotesView();
    }
}

void NotesWindow::promptSmartFolderDialog(const QString& existingId)
{
    NotesStoreUtil::SmartFolder sf;
    bool editing = false;
    if (!existingId.isEmpty())
    {
        if (const auto* found = findSmartFolder(existingId))
        {
            sf = *found;
            editing = true;
        }
    }
    if (sf.id.isEmpty())
    {
        sf.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    QDialog dlg(this);
    dlg.setWindowTitle(editing ? QStringLiteral("Edit Smart Folder") : QStringLiteral("New Smart Folder"));
    dlg.setMinimumWidth(380);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme) + finderComboStylesheet(m_theme));

    auto* form = new QFormLayout(&dlg);
    form->setContentsMargins(16, 16, 16, 14);
    form->setSpacing(10);

    auto* nameEdit = new QLineEdit(sf.name, &dlg);
    nameEdit->setPlaceholderText(QStringLiteral("e.g. Work Checklists"));
    form->addRow(QStringLiteral("Name:"), nameEdit);

    auto* matchCombo = new QComboBox(&dlg);
    matchCombo->addItem(QStringLiteral("All selected rules (AND)"), true);
    matchCombo->addItem(QStringLiteral("Any selected rule (OR)"), false);
    matchCombo->setCurrentIndex(sf.matchAll ? 0 : 1);
    applyFinderComboPalette(matchCombo, m_theme);
    form->addRow(QStringLiteral("Match:"), matchCombo);

    auto* tagsEdit = new QLineEdit(sf.requiredTags.join(QStringLiteral(", ")), &dlg);
    tagsEdit->setPlaceholderText(QStringLiteral("tag1, tag2"));
    form->addRow(QStringLiteral("Tags:"), tagsEdit);

    auto* textEdit = new QLineEdit(sf.textContains, &dlg);
    textEdit->setPlaceholderText(QStringLiteral("Text contained in note"));
    form->addRow(QStringLiteral("Contains:"), textEdit);

    auto* checklistCombo = new QComboBox(&dlg);
    checklistCombo->addItem(QStringLiteral("Any"), 0);
    checklistCombo->addItem(QStringLiteral("Has checklists"), 1);
    checklistCombo->addItem(QStringLiteral("No checklists"), 2);
    checklistCombo->setCurrentIndex(sf.checklistFilter);
    applyFinderComboPalette(checklistCombo, m_theme);
    form->addRow(QStringLiteral("Checklists:"), checklistCombo);

    auto* attachCombo = new QComboBox(&dlg);
    attachCombo->addItem(QStringLiteral("Any"), 0);
    attachCombo->addItem(QStringLiteral("Has attachments"), 1);
    attachCombo->addItem(QStringLiteral("No attachments"), 2);
    attachCombo->setCurrentIndex(sf.attachmentFilter);
    applyFinderComboPalette(attachCombo, m_theme);
    form->addRow(QStringLiteral("Attachments:"), attachCombo);

    auto* pinnedCombo = new QComboBox(&dlg);
    pinnedCombo->addItem(QStringLiteral("Any"), 0);
    pinnedCombo->addItem(QStringLiteral("Pinned only"), 1);
    pinnedCombo->addItem(QStringLiteral("Unpinned only"), 2);
    pinnedCombo->setCurrentIndex(sf.pinnedFilter);
    applyFinderComboPalette(pinnedCombo, m_theme);
    form->addRow(QStringLiteral("Pinned:"), pinnedCombo);

    auto* daysCombo = new QComboBox(&dlg);
    daysCombo->addItem(QStringLiteral("Any time"), 0);
    daysCombo->addItem(QStringLiteral("Last 7 days"), 7);
    daysCombo->addItem(QStringLiteral("Last 30 days"), 30);
    daysCombo->addItem(QStringLiteral("Last 90 days"), 90);
    const int dIdx = daysCombo->findData(sf.modifiedWithinDays);
    daysCombo->setCurrentIndex(dIdx >= 0 ? dIdx : 0);
    applyFinderComboPalette(daysCombo, m_theme);
    form->addRow(QStringLiteral("Modified:"), daysCombo);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    clearDialogButtonIcons(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted)
    {
        return;
    }

    const QString name = nameEdit->text().trimmed();
    if (name.isEmpty())
    {
        return;
    }
    sf.name = name;
    sf.matchAll = matchCombo->currentData().toBool();
    sf.requiredTags.clear();
    for (const QString& part : tagsEdit->text().split(QLatin1Char(',')))
    {
        QString clean = part.trimmed();
        if (clean.startsWith(QLatin1Char('#')))
        {
            clean = clean.mid(1);
        }
        if (!clean.isEmpty())
        {
            sf.requiredTags.append(clean);
        }
    }
    sf.textContains = textEdit->text().trimmed();
    sf.checklistFilter = checklistCombo->currentData().toInt();
    sf.attachmentFilter = attachCombo->currentData().toInt();
    sf.pinnedFilter = pinnedCombo->currentData().toInt();
    sf.modifiedWithinDays = daysCombo->currentData().toInt();

    if (editing)
    {
        for (auto& existing : m_prefs.smartFolders)
        {
            if (existing.id == sf.id)
            {
                existing = sf;
                break;
            }
        }
    }
    else
    {
        m_prefs.smartFolders.append(sf);
    }
    savePrefs();
    m_selection = {SidebarMode::SmartFolder, defaultAccountId(), QString(), sf.id};
    rebuildSidebar();
    rebuildNotesView();
}

void NotesWindow::deleteSmartFolder(const QString& id)
{
    for (int i = m_prefs.smartFolders.size() - 1; i >= 0; --i)
    {
        if (m_prefs.smartFolders[i].id == id)
        {
            m_prefs.smartFolders.removeAt(i);
        }
    }
    savePrefs();
    if (m_selection.mode == SidebarMode::SmartFolder && m_selection.smartFolderId == id)
    {
        m_selection.mode = SidebarMode::AccountAll;
        m_selection.smartFolderId.clear();
    }
    rebuildSidebar();
    rebuildNotesView();
}

void NotesWindow::duplicateNote(const NoteRef& ref)
{
    NotesStore* store = storeForAccount(ref.accountId);
    if (!store)
    {
        return;
    }
    flushPendingSave();
    const QString dupRel = store->duplicateNote(ref.relPath);
    if (!dupRel.isEmpty())
    {
        loadNoteIntoEditor(NoteRef{ref.accountId, dupRel});
        rebuildNotesView();
    }
}

void NotesWindow::deleteCurrentNote()
{
    if (!m_currentRef.isEmpty())
    {
        deleteNote(m_currentRef);
    }
}

void NotesWindow::deleteNote(const NoteRef& ref)
{
    NotesStore* store = storeForAccount(ref.accountId);
    if (!store)
    {
        return;
    }
    flushPendingSave();
    if (store->moveToTrash(ref.relPath) && ref == m_currentRef)
    {
        const auto entries = filteredEntries();
        loadNoteIntoEditor(entries.isEmpty() ? NoteRef{} : NoteRef{entries.first().accountId, entries.first().entry.relPath});
    }
}

void NotesWindow::restoreCurrentNote()
{
    if (!m_currentRef.isEmpty())
    {
        restoreNote(m_currentRef);
    }
}

void NotesWindow::restoreNote(const NoteRef& ref)
{
    NotesStore* store = storeForAccount(ref.accountId);
    if (!store)
    {
        return;
    }
    const QString restored = store->restoreFromTrash(ref.relPath);
    if (!restored.isEmpty() && ref == m_currentRef)
    {
        const auto entries = filteredEntries();
        loadNoteIntoEditor(entries.isEmpty() ? NoteRef{} : NoteRef{entries.first().accountId, entries.first().entry.relPath});
    }
}

void NotesWindow::deleteCurrentNotePermanently()
{
    if (!m_currentRef.isEmpty())
    {
        deleteNotePermanently(m_currentRef);
    }
}

void NotesWindow::deleteNotePermanently(const NoteRef& ref)
{
    const auto* note = findNote(ref);
    NotesStore* store = storeForAccount(ref.accountId);
    if (!note || !store || !note->trashed)
    {
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Delete Permanently"),
                              QStringLiteral("Permanently delete \"%1\"? This cannot be undone.").arg(note->title)) !=
        QMessageBox::Yes)
    {
        return;
    }
    if (store->deletePermanently(ref.relPath) && ref == m_currentRef)
    {
        const auto entries = filteredEntries();
        loadNoteIntoEditor(entries.isEmpty() ? NoteRef{} : NoteRef{entries.first().accountId, entries.first().entry.relPath});
    }
}

void NotesWindow::emptyCurrentTrash()
{
    NotesStore* store = storeForAccount(m_selection.accountId);
    if (!store)
    {
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Empty Recently Deleted"),
                              QStringLiteral("Permanently delete all notes in Recently Deleted? This cannot be undone.")) !=
        QMessageBox::Yes)
    {
        return;
    }
    store->emptyTrash();
    if (m_selection.mode == SidebarMode::AccountTrash)
    {
        loadNoteIntoEditor({});
    }
    rebuildSidebar();
    rebuildNotesView();
}

void NotesWindow::togglePinCurrent()
{
    if (!m_currentRef.isEmpty())
    {
        togglePinNote(m_currentRef);
    }
}

void NotesWindow::togglePinNote(const NoteRef& ref)
{
    const auto* note = findNote(ref);
    NotesStore* store = storeForAccount(ref.accountId);
    if (!note || !store || note->trashed)
    {
        return;
    }
    flushPendingSave();
    store->setPinned(ref.relPath, !note->pinned);
    if (ref == m_currentRef)
    {
        loadNoteIntoEditor(ref);
    }
}

void NotesWindow::moveNote(const NoteRef& ref, const QString& targetAccountId, const QString& targetFolder)
{
    NotesStore* srcStore = storeForAccount(ref.accountId);
    NotesStore* dstStore = storeForAccount(targetAccountId);
    const auto* entry = findNote(ref);
    if (!srcStore || !dstStore || !entry || entry->trashed)
    {
        return;
    }
    flushPendingSave();

    if (srcStore == dstStore)
    {
        const QString moved = srcStore->moveNoteToFolder(ref.relPath, targetFolder);
        if (!moved.isEmpty() && ref == m_currentRef)
        {
            m_currentRef = NoteRef{ref.accountId, moved};
        }
    }
    else
    {
        const QString content = entry->content;
        const bool wasPinned = entry->pinned;
        if (!targetFolder.isEmpty())
        {
            dstStore->createFolderPath(targetFolder);
        }
        const QString newRel = dstStore->createNote(targetFolder, content);
        if (!newRel.isEmpty())
        {
            if (wasPinned)
            {
                dstStore->setPinned(newRel, true);
            }
            srcStore->moveToTrash(ref.relPath);
            if (ref == m_currentRef)
            {
                m_currentRef = NoteRef{targetAccountId, newRel};
                loadNoteIntoEditor(m_currentRef);
            }
        }
    }
    rebuildSidebar();
    rebuildNotesView();
}

void NotesWindow::showNoteContextMenu(const NoteRef& ref, const QPoint& globalPos)
{
    const auto* note = findNote(ref);
    if (!note)
    {
        return;
    }
    flushPendingSave();

    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    if (note->trashed)
    {
        QAction* restoreAct = menu.addAction(QStringLiteral("Restore Note"));
        QAction* delAct = menu.addAction(QStringLiteral("Delete Permanently"));
        QAction* chosen = menu.exec(globalPos);
        if (chosen == restoreAct)
        {
            restoreNote(ref);
        }
        else if (chosen == delAct)
        {
            deleteNotePermanently(ref);
        }
        return;
    }

    QAction* popAct = menu.addAction(QStringLiteral("Open in Separate Window"));
    QAction* pinAct = menu.addAction(note->pinned ? QStringLiteral("Unpin Note") : QStringLiteral("Pin Note"));
    QAction* dupAct = menu.addAction(QStringLiteral("Duplicate Note"));
    QMenu* moveMenu = menu.addMenu(QStringLiteral("Move to Folder"));
    moveMenu->setStyleSheet(finderMenuStylesheet(m_theme));

    struct MoveTarget
    {
        QString acct;
        QString folder;
    };
    QHash<QAction*, MoveTarget> moveTargets;

    for (NotesStore* store : activeStores())
    {
        const QString acct = store->accountId();
        QMenu* acctMenu = activeStores().size() > 1 ? moveMenu->addMenu(accountDisplayName(acct)) : moveMenu;
        if (acctMenu != moveMenu)
        {
            acctMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        }
        QAction* rootAct = acctMenu->addAction(QStringLiteral("Notes"));
        moveTargets.insert(rootAct, {acct, QString()});
        for (const QString& f : store->folders())
        {
            QAction* fAct = acctMenu->addAction(f);
            moveTargets.insert(fAct, {acct, f});
        }
    }

    menu.addSeparator();
    QAction* trashAct = menu.addAction(QStringLiteral("Move to Recently Deleted"));

    QAction* chosen = menu.exec(globalPos);
    if (chosen == popAct)
    {
        openPopoutFor(ref);
    }
    else if (chosen == pinAct)
    {
        togglePinNote(ref);
    }
    else if (chosen == dupAct)
    {
        duplicateNote(ref);
    }
    else if (chosen == trashAct)
    {
        deleteNote(ref);
    }
    else if (chosen && moveTargets.contains(chosen))
    {
        const MoveTarget target = moveTargets.value(chosen);
        moveNote(ref, target.acct, target.folder);
    }
}

void NotesWindow::toggleRawMarkdown(bool enabled)
{
    const auto* note = findNote(m_currentRef);
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!note || !store)
    {
        updateToolbarState();
        return;
    }
    if (enabled)
    {
        const QString md = m_richEditor->toMarkdown();
        if (m_dirty)
        {
            m_saveTimer.stop();
            m_dirty = false;
            store->saveNote(m_currentRef.relPath, md);
        }
        m_loadingEditor = true;
        m_rawEditor->setPlainText(md);
        m_rawEditor->setReadOnly(note->trashed);
        m_loadingEditor = false;
        m_editorStack->setCurrentIndex(1);
    }
    else
    {
        const QString md = m_rawEditor->toPlainText();
        if (m_dirty)
        {
            m_saveTimer.stop();
            m_dirty = false;
            store->saveNote(m_currentRef.relPath, md);
        }
        m_loadingEditor = true;
        m_richEditor->loadMarkdown(md, store->rootDir());
        m_richEditor->setReadOnlyMode(note->trashed);
        m_loadingEditor = false;
        m_editorStack->setCurrentIndex(0);
    }
    updateToolbarState();
}

void NotesWindow::setViewMode(bool gallery)
{
    m_prefs.galleryView = gallery;
    m_listViewBtn->setChecked(!gallery);
    m_galleryViewBtn->setChecked(gallery);
    m_viewListAct->setChecked(!gallery);
    m_viewGalleryAct->setChecked(gallery);
    savePrefs();
    rebuildNotesView();
}

void NotesWindow::setSidebarVisible(bool visible)
{
    m_prefs.sidebarVisible = visible;
    m_sidebarPane->setVisible(visible);
    m_sidebarToggleBtn->setChecked(visible);
    m_toggleSidebarAct->setChecked(visible);
    savePrefs();
}

void NotesWindow::openPreferencesDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Notes Preferences"));
    dlg.setMinimumWidth(420);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme) + finderComboStylesheet(m_theme));

    auto* form = new QFormLayout(&dlg);
    form->setContentsMargins(18, 18, 18, 14);
    form->setSpacing(12);

    auto* sortCombo = new QComboBox(&dlg);
    sortCombo->addItem(QStringLiteral("Date Edited (Newest First)"), 0);
    sortCombo->addItem(QStringLiteral("Date Edited (Oldest First)"), 1);
    sortCombo->addItem(QStringLiteral("Date Created (Newest First)"), 2);
    sortCombo->addItem(QStringLiteral("Date Created (Oldest First)"), 3);
    sortCombo->addItem(QStringLiteral("Title (A\u2013Z)"), 4);
    sortCombo->addItem(QStringLiteral("Title (Z\u2013A)"), 5);
    int currentCode = 0;
    if (m_prefs.sortBy == NotesStoreUtil::NoteSortBy::DateEdited)
    {
        currentCode = m_prefs.sortAscending ? 1 : 0;
    }
    else if (m_prefs.sortBy == NotesStoreUtil::NoteSortBy::DateCreated)
    {
        currentCode = m_prefs.sortAscending ? 3 : 2;
    }
    else
    {
        currentCode = m_prefs.sortAscending ? 4 : 5;
    }
    sortCombo->setCurrentIndex(qMax(0, sortCombo->findData(currentCode)));
    applyFinderComboPalette(sortCombo, m_theme);
    form->addRow(QStringLiteral("Sort notes by:"), sortCombo);

    auto* startCombo = new QComboBox(&dlg);
    startCombo->addItem(QStringLiteral("Title"), QStringLiteral("title"));
    startCombo->addItem(QStringLiteral("Heading"), QStringLiteral("heading"));
    startCombo->addItem(QStringLiteral("Subheading"), QStringLiteral("subheading"));
    startCombo->addItem(QStringLiteral("Body"), QStringLiteral("body"));
    startCombo->setCurrentIndex(qMax(0, startCombo->findData(m_prefs.newNoteStartsWith)));
    applyFinderComboPalette(startCombo, m_theme);
    form->addRow(QStringLiteral("New notes start with:"), startCombo);

    auto* acctCombo = new QComboBox(&dlg);
    if (m_primaryStore.usingGoogleDrive())
    {
        acctCombo->addItem(QStringLiteral("Google Drive"), QLatin1String(kCloudAccountId));
    }
    acctCombo->addItem(QStringLiteral("On My Mac"), QLatin1String(kLocalAccountId));
    acctCombo->setCurrentIndex(qMax(0, acctCombo->findData(m_prefs.defaultAccount)));
    applyFinderComboPalette(acctCombo, m_theme);
    form->addRow(QStringLiteral("Default account:"), acctCombo);

    auto* resumeQuick = new QCheckBox(QStringLiteral("Resume last Quick Note"), &dlg);
    resumeQuick->setChecked(m_prefs.resumeLastQuickNote);
    form->addRow(QString(), resumeQuick);

    auto* autoSortChk = new QCheckBox(QStringLiteral("Automatically sort checked items"), &dlg);
    autoSortChk->setChecked(m_prefs.autoSortCheckedItems);
    form->addRow(QString(), autoSortChk);

    auto* mathCombo = new QComboBox(&dlg);
    mathCombo->addItem(QStringLiteral("Insert Results"), QStringLiteral("insert"));
    mathCombo->addItem(QStringLiteral("Suggest Results"), QStringLiteral("suggest"));
    mathCombo->addItem(QStringLiteral("Off"), QStringLiteral("off"));
    mathCombo->setCurrentIndex(qMax(0, mathCombo->findData(m_prefs.mathNotesMode)));
    applyFinderComboPalette(mathCombo, m_theme);
    form->addRow(QStringLiteral("Math Notes:"), mathCombo);

    auto* enableLocal = new QCheckBox(QStringLiteral("Enable the On My Mac account"), &dlg);
    enableLocal->setChecked(m_prefs.enableOnMyMac || !m_primaryStore.usingGoogleDrive());
    enableLocal->setEnabled(m_primaryStore.usingGoogleDrive());
    form->addRow(QString(), enableLocal);

    auto* sizeRow = new QWidget(&dlg);
    auto* srLay = new QHBoxLayout(sizeRow);
    srLay->setContentsMargins(0, 0, 0, 0);
    auto* sizeSlider = new QSlider(Qt::Horizontal, sizeRow);
    sizeSlider->setRange(11, 22);
    sizeSlider->setValue(m_prefs.defaultTextSize);
    auto* sizeValLbl = new QLabel(QStringLiteral("%1 pt").arg(m_prefs.defaultTextSize), sizeRow);
    sizeValLbl->setFixedWidth(42);
    connect(sizeSlider, &QSlider::valueChanged, sizeValLbl,
            [sizeValLbl](int v) { sizeValLbl->setText(QStringLiteral("%1 pt").arg(v)); });
    srLay->addWidget(sizeSlider, 1);
    srLay->addWidget(sizeValLbl);
    form->addRow(QStringLiteral("Default text size:"), sizeRow);

    // Locked Notes controls
    auto* lockRow = new QWidget(&dlg);
    auto* lockLay = new QHBoxLayout(lockRow);
    lockLay->setContentsMargins(0, 0, 0, 0);
    auto* setPwBtn = new QPushButton(m_prefs.lockPasswordHash.isEmpty() ? QStringLiteral("Set Password…")
                                                                        : QStringLiteral("Change Password…"),
                                     lockRow);
    auto* resetPwBtn = new QPushButton(QStringLiteral("Reset Password…"), lockRow);
    resetPwBtn->setEnabled(!m_prefs.lockPasswordHash.isEmpty());
    connect(setPwBtn, &QPushButton::clicked, &dlg, [this, &dlg, setPwBtn, resetPwBtn]() {
        bool ok1 = false;
        const QString pw = QInputDialog::getText(&dlg, QStringLiteral("Locked Notes Password"),
                                                 QStringLiteral("New password:"), QLineEdit::Password, QString(), &ok1);
        if (!ok1 || pw.isEmpty())
        {
            return;
        }
        bool ok2 = false;
        const QString confirm = QInputDialog::getText(&dlg, QStringLiteral("Confirm Password"),
                                                      QStringLiteral("Re-enter password:"), QLineEdit::Password,
                                                      QString(), &ok2);
        if (!ok2 || pw != confirm)
        {
            QMessageBox::warning(&dlg, QStringLiteral("Mismatch"), QStringLiteral("Passwords did not match."));
            return;
        }
        bool ok3 = false;
        const QString hint = QInputDialog::getText(&dlg, QStringLiteral("Password Hint"),
                                                   QStringLiteral("Optional hint (stored unencrypted):"),
                                                   QLineEdit::Normal, m_prefs.lockPasswordHint, &ok3);
        const QString hash = NotesCrypto::hashPassword(pw);
        if (!hash.isEmpty())
        {
            m_prefs.lockPasswordHash = hash;
            m_prefs.lockPasswordHint = ok3 ? hint.trimmed() : QString();
            setPwBtn->setText(QStringLiteral("Change Password…"));
            resetPwBtn->setEnabled(true);
            savePrefs();
        }
    });
    connect(resetPwBtn, &QPushButton::clicked, &dlg, [this, &dlg, setPwBtn, resetPwBtn]() {
        if (QMessageBox::question(
                &dlg, QStringLiteral("Reset Lock Password"),
                QStringLiteral("Clear the saved password? Previously locked notes will still require their original password to unlock.")) ==
            QMessageBox::Yes)
        {
            m_prefs.lockPasswordHash.clear();
            m_prefs.lockPasswordHint.clear();
            setPwBtn->setText(QStringLiteral("Set Password…"));
            resetPwBtn->setEnabled(false);
            savePrefs();
        }
    });
    lockLay->addWidget(setPwBtn);
    lockLay->addWidget(resetPwBtn);
    lockLay->addStretch();
    form->addRow(QStringLiteral("Locked notes:"), lockRow);

    auto* lockTimeoutCombo = new QComboBox(&dlg);
    lockTimeoutCombo->addItem(QStringLiteral("5 minutes"), 5);
    lockTimeoutCombo->addItem(QStringLiteral("15 minutes"), 15);
    lockTimeoutCombo->addItem(QStringLiteral("30 minutes"), 30);
    lockTimeoutCombo->addItem(QStringLiteral("1 hour"), 60);
    lockTimeoutCombo->addItem(QStringLiteral("Never"), 0);
    const int ltIdx = lockTimeoutCombo->findData(m_prefs.lockTimeoutMinutes);
    lockTimeoutCombo->setCurrentIndex(ltIdx >= 0 ? ltIdx : 1);
    applyFinderComboPalette(lockTimeoutCombo, m_theme);
    form->addRow(QStringLiteral("Auto-lock after:"), lockTimeoutCombo);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    clearDialogButtonIcons(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted)
    {
        return;
    }

    const int sc = sortCombo->currentData().toInt();
    m_prefs.sortBy = (sc == 2 || sc == 3)
                         ? NotesStoreUtil::NoteSortBy::DateCreated
                         : ((sc == 4 || sc == 5) ? NotesStoreUtil::NoteSortBy::Title
                                                 : NotesStoreUtil::NoteSortBy::DateEdited);
    m_prefs.sortAscending = (sc == 1 || sc == 3 || sc == 4);
    m_prefs.newNoteStartsWith = startCombo->currentData().toString();
    m_prefs.defaultAccount = acctCombo->currentData().toString();
    m_prefs.resumeLastQuickNote = resumeQuick->isChecked();
    m_prefs.autoSortCheckedItems = autoSortChk->isChecked();
    m_prefs.mathNotesMode = mathCombo->currentData().toString();
    if (m_primaryStore.usingGoogleDrive())
    {
        m_prefs.enableOnMyMac = enableLocal->isChecked();
    }
    m_prefs.defaultTextSize = sizeSlider->value();
    m_prefs.lockTimeoutMinutes = lockTimeoutCombo->currentData().toInt();

    savePrefs();
    resetLockTimer();
    syncLocalStorePresence();
    m_richEditor->setAutoSortCheckedItems(m_prefs.autoSortCheckedItems);
    m_richEditor->setMathNotesMode(m_prefs.mathNotesMode);
    for (NotePopoutWindow* pop : m_popouts)
    {
        if (pop)
        {
            pop->setEditorOptions(m_prefs.autoSortCheckedItems, m_prefs.mathNotesMode);
        }
    }
    applyEditorFontSize();
    rebuildSidebar();
    rebuildTagsBar();
    rebuildNotesView();
}

void NotesWindow::savePrefs()
{
    NotesStoreUtil::saveNotesPrefs(m_prefs);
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

QString NotesWindow::resolveThumbnailPath(const QString& accountId, const QString& firstImageRelPath) const
{
    if (firstImageRelPath.isEmpty())
    {
        return QString();
    }
    NotesStore* store = storeForAccount(accountId);
    if (!store)
    {
        return QString();
    }
    const QString rootCanon = QFileInfo(store->rootDir()).canonicalFilePath();
    const QFileInfo imgInfo(store->rootDir() + QLatin1Char('/') + firstImageRelPath);
    if (!imgInfo.exists() || imgInfo.isSymLink())
    {
        return QString();
    }
    const QString imgCanon = imgInfo.canonicalFilePath();
    if (rootCanon.isEmpty() || imgCanon.isEmpty() || !imgCanon.startsWith(rootCanon + QLatin1Char('/')))
    {
        return QString();
    }
    return imgCanon;
}

// ============================================================================
// Phase 43C: Attachments, Audio, Markup, PDF, Locked Notes & Export/Print
// ============================================================================

void NotesWindow::handleAttachmentImported(const QString& relPath, const QString& absPath, const QString& displayName,
                                           int kindInt, bool insertAsImage)
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store || m_currentRef.isEmpty())
    {
        return;
    }
    const auto kind = static_cast<NotesAttachments::AttachmentKind>(kindInt);
    const QString snippet = insertAsImage ? QStringLiteral("![%1](%2)").arg(displayName, relPath)
                                          : QStringLiteral("[%1](%2)").arg(displayName, relPath);
    m_richEditor->insertAttachmentMarkdown(snippet, store->rootDir());
    flushPendingSave();
    rebuildAttachmentsStrip(m_currentRef.accountId,
                            m_rawMdBtn->isChecked() ? m_rawEditor->toPlainText() : m_richEditor->toMarkdown());

    if (kind == NotesAttachments::AttachmentKind::Image || kind == NotesAttachments::AttachmentKind::Pdf)
    {
        NotesAttachments::runOcrAsync(this, absPath, kind, [this, store, relPath](const QString& text) {
            if (!text.trimmed().isEmpty())
            {
                store->setOcrText(relPath, text);
            }
        });
    }
}

void NotesWindow::attachImageDialog()
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store || m_currentRef.isEmpty())
    {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Insert Image"), QString(),
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.gif *.bmp)"));
    if (path.isEmpty())
    {
        return;
    }
    const auto imp = NotesAttachments::importFile(store->rootDir(), m_currentRef.relPath, path);
    if (!imp.ok)
    {
        QMessageBox::warning(this, QStringLiteral("Attach Failed"), imp.error);
        return;
    }
    handleAttachmentImported(imp.relPath, imp.absPath, imp.displayName, static_cast<int>(imp.kind), true);
}

void NotesWindow::attachFileDialog()
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store || m_currentRef.isEmpty())
    {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Insert PDF / File"));
    if (path.isEmpty())
    {
        return;
    }
    const auto imp = NotesAttachments::importFile(store->rootDir(), m_currentRef.relPath, path);
    if (!imp.ok)
    {
        QMessageBox::warning(this, QStringLiteral("Attach Failed"), imp.error);
        return;
    }
    handleAttachmentImported(imp.relPath, imp.absPath, imp.displayName, static_cast<int>(imp.kind),
                             imp.kind == NotesAttachments::AttachmentKind::Image);
}

void NotesWindow::createNewSketch()
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store || m_currentRef.isEmpty())
    {
        return;
    }
    QString relPath;
    const QString absPath =
        NotesAttachments::allocateAttachmentPath(store->rootDir(), m_currentRef.relPath, QStringLiteral("sketch.png"), &relPath);
    if (absPath.isEmpty())
    {
        return;
    }
    ImageMarkupDialog dlg(absPath, true, m_theme, this);
    if (dlg.exec() == QDialog::Accepted)
    {
        handleAttachmentImported(relPath, absPath, QFileInfo(absPath).fileName(),
                                 static_cast<int>(NotesAttachments::AttachmentKind::Image), true);
    }
}

void NotesWindow::insertWebLinkDialog()
{
    if (m_currentRef.isEmpty())
    {
        return;
    }
    bool okUrl = false;
    const QString urlStr = QInputDialog::getText(this, QStringLiteral("Insert Web Link"), QStringLiteral("URL:"),
                                                 QLineEdit::Normal, QStringLiteral("https://"), &okUrl)
                               .trimmed();
    if (!okUrl || !isSafeHttpUrl(QUrl(urlStr)))
    {
        return;
    }
    bool okLbl = false;
    const QString label = QInputDialog::getText(this, QStringLiteral("Link Label"), QStringLiteral("Display text:"),
                                                QLineEdit::Normal, urlStr, &okLbl)
                              .trimmed();
    const QString finalLbl = (okLbl && !label.isEmpty()) ? label : urlStr;
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store)
    {
        return;
    }
    m_richEditor->insertAttachmentMarkdown(QStringLiteral("[%1](%2)").arg(finalLbl, urlStr), store->rootDir());
}

void NotesWindow::handleDroppedFiles(const QList<QUrl>& urls)
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store || m_currentRef.isEmpty())
    {
        return;
    }
    for (const QUrl& u : urls)
    {
        const QString local = u.toLocalFile();
        if (local.isEmpty())
        {
            continue;
        }
        const auto imp = NotesAttachments::importFile(store->rootDir(), m_currentRef.relPath, local);
        if (imp.ok)
        {
            handleAttachmentImported(imp.relPath, imp.absPath, imp.displayName, static_cast<int>(imp.kind),
                                     imp.kind == NotesAttachments::AttachmentKind::Image);
        }
    }
}

void NotesWindow::handlePastedImage(const QImage& image)
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store || m_currentRef.isEmpty())
    {
        return;
    }
    const auto imp = NotesAttachments::importImage(store->rootDir(), m_currentRef.relPath, image);
    if (imp.ok)
    {
        handleAttachmentImported(imp.relPath, imp.absPath, imp.displayName, static_cast<int>(imp.kind), true);
    }
}

void NotesWindow::openAttachment(const QString& relPath)
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store)
    {
        return;
    }
    const QString abs = NotesAttachments::resolveSafeAttachmentPath(store->rootDir(), relPath);
    if (abs.isEmpty())
    {
        return;
    }
    const auto kind = NotesAttachments::classifyAttachment(abs);
    if (kind == NotesAttachments::AttachmentKind::Image)
    {
        openImageMarkup(relPath);
    }
    else if (kind == NotesAttachments::AttachmentKind::Pdf)
    {
        PdfViewerDialog dlg(abs, m_theme, this);
        dlg.exec();
    }
    else
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(abs));
    }
}

void NotesWindow::openImageMarkup(const QString& relPath)
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store)
    {
        return;
    }
    const QString abs = NotesAttachments::resolveSafeAttachmentPath(store->rootDir(), relPath);
    if (abs.isEmpty())
    {
        return;
    }
    ImageMarkupDialog dlg(abs, false, m_theme, this);
    if (dlg.exec() == QDialog::Accepted)
    {
        const QString md = m_richEditor->toMarkdown();
        m_loadingEditor = true;
        m_richEditor->loadMarkdown(md, store->rootDir());
        m_loadingEditor = false;
        NotesAttachments::runOcrAsync(this, abs, NotesAttachments::AttachmentKind::Image,
                                      [this, store, relPath](const QString& text) {
                                          store->setOcrText(relPath, text);
                                      });
    }
}

void NotesWindow::rebuildAttachmentsStrip(const QString& accountId, const QString& markdown)
{
    clearLayoutWidgets(m_attachmentsStrip->layout());
    NotesStore* store = storeForAccount(accountId);
    if (!store)
    {
        m_attachmentsStrip->setVisible(false);
        return;
    }

    const QStringList rels = NotesAttachments::extractAttachmentRelPaths(markdown);
    int shown = 0;
    auto* lay = static_cast<QVBoxLayout*>(m_attachmentsStrip->layout());

    auto* chipsRow = new QHBoxLayout();
    chipsRow->setContentsMargins(0, 0, 0, 0);
    chipsRow->setSpacing(8);
    int chipCount = 0;

    for (const QString& rel : rels)
    {
        const QString abs = NotesAttachments::resolveSafeAttachmentPath(store->rootDir(), rel);
        if (abs.isEmpty())
        {
            continue;
        }
        const auto kind = NotesAttachments::classifyAttachment(abs);
        if (kind == NotesAttachments::AttachmentKind::Image)
        {
            continue; // Already rendered inline in rich editor
        }
        if (kind == NotesAttachments::AttachmentKind::Audio)
        {
            auto* card = new AudioPlayerCard(abs, rel, QFileInfo(abs).fileName(), m_theme, m_attachmentsStrip);
            connect(card, &AudioPlayerCard::transcriptChanged, this,
                    [store](const QString& audioRel, const QString& txt) { store->setOcrText(audioRel, txt); });
            lay->addWidget(card);
            shown++;
        }
        else if (kind == NotesAttachments::AttachmentKind::Pdf)
        {
            auto* pdfCard = new QPushButton(m_attachmentsStrip);
            pdfCard->setCursor(Qt::PointingHandCursor);
            pdfCard->setStyleSheet(
                QStringLiteral("QPushButton { padding: 6px 10px; border: 1px solid %1; border-radius: 8px;"
                               "background-color: %2; color: %3; font-size: 11px; }")
                    .arg(finderCssColor(m_theme.divider))
                    .arg(finderCssColor(m_theme.altRowBg))
                    .arg(finderCssColor(m_theme.textColor)));
            QPdfDocument doc;
            if (doc.load(abs) == QPdfDocument::Error::None && doc.pageCount() > 0)
            {
                const QImage thumb = doc.render(0, QSize(36, 46));
                if (!thumb.isNull())
                {
                    pdfCard->setIcon(QIcon(QPixmap::fromImage(thumb)));
                    pdfCard->setIconSize(QSize(32, 42));
                }
            }
            pdfCard->setText(QFileInfo(abs).fileName());
            connect(pdfCard, &QPushButton::clicked, this, [this, rel]() { openAttachment(rel); });
            chipsRow->addWidget(pdfCard);
            chipCount++;
            shown++;
        }
        else
        {
            auto* chip = new QPushButton(QStringLiteral("\U0001F4CE ") + QFileInfo(abs).fileName(), m_attachmentsStrip);
            chip->setStyleSheet(
                QStringLiteral("QPushButton { padding: 4px 10px; border: 1px solid %1; border-radius: 8px;"
                               "background-color: %2; color: %3; font-size: 11px; }")
                    .arg(finderCssColor(m_theme.divider))
                    .arg(finderCssColor(m_theme.altRowBg))
                    .arg(finderCssColor(m_theme.textColor)));
            connect(chip, &QPushButton::clicked, this, [this, rel]() { openAttachment(rel); });
            chipsRow->addWidget(chip);
            chipCount++;
            shown++;
        }
    }

    if (chipCount > 0)
    {
        chipsRow->addStretch();
        lay->addLayout(chipsRow);
    }
    else
    {
        delete chipsRow;
    }
    m_attachmentsStrip->setVisible(shown > 0);
}

void NotesWindow::toggleAudioRecording()
{
    if (!m_recorderBar || m_currentRef.isEmpty())
    {
        return;
    }
    if (m_recorderBar->isRecording())
    {
        m_recorderBar->stopAndCancel();
        return;
    }
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store)
    {
        return;
    }
    QString relPath;
    const QString name = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) + QStringLiteral("-recording.m4a");
    const QString absPath = NotesAttachments::allocateAttachmentPath(store->rootDir(), m_currentRef.relPath, name, &relPath);
    if (absPath.isEmpty())
    {
        return;
    }
    QString err;
    if (!m_recorderBar->startRecording(absPath, relPath, &err))
    {
        QMessageBox::warning(this, QStringLiteral("Recording Unavailable"),
                             err.isEmpty() ? QStringLiteral("Could not start audio recording.") : err);
    }
}

bool NotesWindow::ensureLockPasswordSet(QString* passwordOut)
{
    if (m_prefs.lockPasswordHash.isEmpty())
    {
        bool ok1 = false;
        const QString pw = QInputDialog::getText(this, QStringLiteral("Set Locked Notes Password"),
                                                 QStringLiteral("Create a password for locked notes:"),
                                                 QLineEdit::Password, QString(), &ok1);
        if (!ok1 || pw.isEmpty())
        {
            return false;
        }
        bool ok2 = false;
        const QString confirm = QInputDialog::getText(this, QStringLiteral("Confirm Password"),
                                                      QStringLiteral("Re-enter password:"), QLineEdit::Password,
                                                      QString(), &ok2);
        if (!ok2 || pw != confirm)
        {
            QMessageBox::warning(this, QStringLiteral("Mismatch"), QStringLiteral("Passwords did not match."));
            return false;
        }
        const QString hash = NotesCrypto::hashPassword(pw);
        if (hash.isEmpty())
        {
            return false;
        }
        m_prefs.lockPasswordHash = hash;
        savePrefs();
        if (passwordOut)
        {
            *passwordOut = pw;
        }
        return true;
    }

    bool ok = false;
    const QString pw = QInputDialog::getText(this, QStringLiteral("Lock Note"),
                                             QStringLiteral("Enter locked notes password:"), QLineEdit::Password,
                                             QString(), &ok);
    if (!ok || pw.isEmpty())
    {
        return false;
    }
    if (!NotesCrypto::verifyPassword(pw, m_prefs.lockPasswordHash))
    {
        QMessageBox::warning(this, QStringLiteral("Wrong Password"), QStringLiteral("Incorrect locked notes password."));
        return false;
    }
    if (passwordOut)
    {
        *passwordOut = pw;
    }
    return true;
}

void NotesWindow::lockCurrentNote()
{
    const auto* note = findNote(m_currentRef);
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!note || !store || note->trashed || note->locked)
    {
        return;
    }
    flushPendingSave();
    QString pw;
    if (!ensureLockPasswordSet(&pw))
    {
        return;
    }
    const QString newRel = store->lockNote(m_currentRef.relPath, pw);
    if (!newRel.isEmpty())
    {
        m_currentRef = NoteRef{m_currentRef.accountId, newRel};
        loadNoteIntoEditor(m_currentRef);
        rebuildNotesView();
    }
}

void NotesWindow::removeLockCurrentNote()
{
    const auto* note = findNote(m_currentRef);
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!note || !store || !note->locked)
    {
        return;
    }
    QString pw = m_unlockedPasswords.value(m_currentRef.key());
    if (pw.isEmpty())
    {
        bool ok = false;
        pw = QInputDialog::getText(this, QStringLiteral("Remove Lock"),
                                   QStringLiteral("Enter note password:"), QLineEdit::Password, QString(), &ok);
        if (!ok || pw.isEmpty())
        {
            return;
        }
    }
    const QString newRel = store->removeLock(m_currentRef.relPath, pw);
    if (newRel.isEmpty())
    {
        QMessageBox::warning(this, QStringLiteral("Unlock Failed"), QStringLiteral("Incorrect password."));
        return;
    }
    m_unlockedPasswords.remove(m_currentRef.key());
    m_unlockedContents.remove(m_currentRef.key());
    m_currentRef = NoteRef{m_currentRef.accountId, newRel};
    loadNoteIntoEditor(m_currentRef);
    rebuildNotesView();
}

void NotesWindow::attemptUnlockCurrentNote()
{
    const auto* note = findNote(m_currentRef);
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!note || !store || !note->locked)
    {
        return;
    }
    const QString pw = m_unlockPwEdit->text();
    QString plaintext;
    if (!store->unlockNoteContent(m_currentRef.relPath, pw, &plaintext))
    {
        m_unlockErrorLabel->setText(QStringLiteral("Incorrect password."));
        m_unlockPwEdit->selectAll();
        return;
    }
    m_unlockedPasswords.insert(m_currentRef.key(), pw);
    m_unlockedContents.insert(m_currentRef.key(), plaintext);
    m_unlockPwEdit->clear();
    m_unlockErrorLabel->clear();
    resetLockTimer();
    loadNoteIntoEditor(m_currentRef);
}

void NotesWindow::lockAllNotes()
{
    flushPendingSave();
    clearUnlockedMemory();
    if (!m_currentRef.isEmpty())
    {
        const auto* note = findNote(m_currentRef);
        if (note && note->locked)
        {
            loadNoteIntoEditor(m_currentRef);
        }
    }
}

void NotesWindow::resetLockTimer()
{
    m_lockTimer.stop();
    if (m_prefs.lockTimeoutMinutes > 0 && !m_unlockedPasswords.isEmpty())
    {
        m_lockTimer.start(m_prefs.lockTimeoutMinutes * 60 * 1000);
    }
}

void NotesWindow::clearUnlockedMemory()
{
    for (auto it = m_unlockedPasswords.begin(); it != m_unlockedPasswords.end(); ++it)
    {
        it.value().fill(QLatin1Char('\0'));
    }
    for (auto it = m_unlockedContents.begin(); it != m_unlockedContents.end(); ++it)
    {
        it.value().fill(QLatin1Char('\0'));
    }
    m_unlockedPasswords.clear();
    m_unlockedContents.clear();
    m_lockTimer.stop();
}

void NotesWindow::exportAsPdf()
{
    const auto* note = findNote(m_currentRef);
    if (!note)
    {
        return;
    }
    const QString suggested = NotesStoreUtil::slugifyTitle(note->title) + QStringLiteral(".pdf");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export as PDF"), suggested,
                                                      QStringLiteral("PDF Files (*.pdf)"));
    if (path.isEmpty())
    {
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    m_richEditor->document()->print(&printer);
}

void NotesWindow::exportAsHtml()
{
    const auto* note = findNote(m_currentRef);
    if (!note)
    {
        return;
    }
    const QString suggested = NotesStoreUtil::slugifyTitle(note->title) + QStringLiteral(".html");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export as HTML"), suggested,
                                                      QStringLiteral("HTML Files (*.html)"));
    if (path.isEmpty())
    {
        return;
    }
    QSaveFile sf(path);
    if (sf.open(QIODevice::WriteOnly))
    {
        sf.write(m_richEditor->document()->toHtml().toUtf8());
        sf.commit();
    }
}

void NotesWindow::exportAsMarkdown()
{
    const auto* note = findNote(m_currentRef);
    if (!note)
    {
        return;
    }
    const QString suggested = NotesStoreUtil::slugifyTitle(note->title) + QStringLiteral(".md");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export as Markdown"), suggested,
                                                      QStringLiteral("Markdown Files (*.md)"));
    if (path.isEmpty())
    {
        return;
    }
    const QString md = m_rawMdBtn->isChecked() ? m_rawEditor->toPlainText() : m_richEditor->toMarkdown();
    QSaveFile sf(path);
    if (sf.open(QIODevice::WriteOnly))
    {
        sf.write(md.toUtf8());
        sf.commit();
    }
}

void NotesWindow::printCurrentNote()
{
    if (!findNote(m_currentRef))
    {
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dlg(&printer, this);
    if (dlg.exec() == QDialog::Accepted)
    {
        m_richEditor->document()->print(&printer);
    }
}
