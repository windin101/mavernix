#include "finder-views.hpp"
#include "finder-tags.hpp"
#include "finder-thumbs.hpp"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRunnable>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

QVector<FinderEntry> entriesForSelection(QAbstractItemView* view)
{
    QVector<FinderEntry> out;
    auto* model = qobject_cast<FinderDirModel*>(view->model());
    if (!model)
    {
        return out;
    }
    const QModelIndexList rows = view->selectionModel()
        ? view->selectionModel()->selectedRows(0)
        : QModelIndexList();
    if (!rows.isEmpty())
    {
        for (const QModelIndex& idx : rows)
        {
            out.push_back(model->entryAt(idx.row()));
        }
        return out;
    }
    const QModelIndexList idxs = view->selectionModel()
        ? view->selectionModel()->selectedIndexes()
        : QModelIndexList();
    for (const QModelIndex& idx : idxs)
    {
        if (idx.column() == 0)
        {
            out.push_back(model->entryAt(idx.row()));
        }
    }
    return out;
}

void selectStemInEditor(QWidget* editor, const QModelIndex& index)
{
    auto* edit = qobject_cast<QLineEdit*>(editor);
    if (!edit)
    {
        return;
    }
    const QString name = index.data(Qt::EditRole).toString();
    const bool isDir = index.data(FinderDirModel::RoleIsDir).toBool();
    edit->setText(name);
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (!isDir && dot > 0)
    {
        edit->setSelection(0, dot);
    }
    else
    {
        edit->selectAll();
    }
}

class FinderRenameDelegate : public QStyledItemDelegate
{
  public:
    explicit FinderRenameDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent) {}

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        selectStemInEditor(editor, index);
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(p, option, index);
        if (index.column() != FinderDirModel::ColName)
        {
            return;
        }
        const QStringList tags = index.data(FinderDirModel::RoleTags).toStringList();
        if (tags.isEmpty())
        {
            return;
        }
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        const int shown = qMin(3, static_cast<int>(tags.size()));
        const qreal d = 7.0;
        if (option.rect.height() > 40)
        {
            // Icon view: draw stacked tag dots top-right of icon area.
            const qreal cy = option.rect.top() + 12.0;
            for (int i = 0; i < shown; ++i)
            {
                const QColor c = finderTagColor(tags[i]);
                const qreal cx = option.rect.right() - 12.0 - (shown - 1 - i) * 5.0;
                p->setPen(QPen(c.darker(125), 0.7));
                p->setBrush(c);
                p->drawEllipse(QPointF(cx, cy), d / 2.0, d / 2.0);
            }
        }
        else
        {
            // List view: draw tag dots at right edge of Name column.
            const qreal cy = option.rect.center().y();
            for (int i = 0; i < shown; ++i)
            {
                const QColor c = finderTagColor(tags[i]);
                const qreal cx = option.rect.right() - 10.0 - (shown - 1 - i) * 6.0;
                p->setPen(QPen(c.darker(125), 0.7));
                p->setBrush(c);
                p->drawEllipse(QPointF(cx, cy), d / 2.0, d / 2.0);
            }
        }
        p->restore();
        if (auto* iv = qobject_cast<const FinderIconView*>(option.widget))
        {
            if (iv->showItemInfo())
            {
                if (const auto* m = qobject_cast<const FinderDirModel*>(index.model()))
                {
                    const FinderEntry e = m->entryAt(index.row());
                    const QString info = e.isDir
                        ? QStringLiteral("%1 items").arg(QDir(e.fullPath).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size())
                        : formatByteSize(e.size);
                    p->save();
                    QFont sf = option.font;
                    sf.setPixelSize(qMax(9, iv->textSize() - 2));
                    p->setFont(sf);
                    p->setPen(option.palette.color(QPalette::PlaceholderText));
                    const QRect r = iv->isLabelRight()
                        ? option.rect.adjusted(iv->gridIconSize() + 8, iv->textSize() + 6, -4, -2)
                        : option.rect.adjusted(2, option.rect.height() - (iv->textSize() + 4), -2, -1);
                    p->drawText(r, iv->isLabelRight() ? (Qt::AlignLeft | Qt::AlignVCenter) : (Qt::AlignHCenter | Qt::AlignBottom), info);
                    p->restore();
                }
            }
        }
    }
};

class MillerRowDelegate : public QStyledItemDelegate
{
  public:
    explicit MillerRowDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent) {}

    void setTheme(const FinderThemeSpec& spec) { m_theme = spec; }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        selectStemInEditor(editor, index);
    }

    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        editor->setGeometry(option.rect.adjusted(28, 1, -6, -1));
    }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        return QSize(200, 24);
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool isDir = index.data(FinderDirModel::RoleIsDir).toBool();

        QRect bg = option.rect.adjusted(4, 1, -4, -1);
        if (selected)
        {
            if (m_theme.glossySelection)
            {
                QLinearGradient grad(option.rect.topLeft(), option.rect.bottomLeft());
                grad.setColorAt(0.0, m_theme.accent.lighter(124));
                grad.setColorAt(1.0, m_theme.accent.darker(110));
                p->fillRect(option.rect, grad);
            }
            else
            {
                p->setPen(Qt::NoPen);
                p->setBrush(m_theme.accent);
                p->drawRoundedRect(bg, m_theme.selectionRadius, m_theme.selectionRadius);
            }
        }

        const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
        const QRect iconRect(option.rect.left() + 8, option.rect.center().y() - 8, 16, 16);
        icon.paint(p, iconRect);

        const QColor fg = selected ? m_theme.highlightText : m_theme.textColor;
        const QStringList tags = index.data(FinderDirModel::RoleTags).toStringList();
        const int tagReserve = tags.isEmpty() ? 0 : (qMin(3, static_cast<int>(tags.size())) * 6 + 10);
        const int rightReserve = (isDir ? 22 : 8) + tagReserve;
        const QRect textRect(iconRect.right() + 6, option.rect.top(),
                             option.rect.right() - iconRect.right() - rightReserve, option.rect.height());
        p->setPen(fg);
        p->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data(Qt::DisplayRole).toString(),
                                                Qt::ElideRight, textRect.width()));

        if (!tags.isEmpty())
        {
            const int shown = qMin(3, static_cast<int>(tags.size()));
            const qreal cy = option.rect.center().y();
            const qreal baseRight = option.rect.right() - (isDir ? 22.0 : 10.0);
            for (int i = 0; i < shown; ++i)
            {
                const QColor c = finderTagColor(tags[i]);
                const qreal cx = baseRight - (shown - 1 - i) * 6.0;
                p->setPen(QPen(c.darker(125), 0.7));
                p->setBrush(c);
                p->drawEllipse(QPointF(cx, cy), 3.5, 3.5);
            }
        }

        if (isDir)
        {
            p->setPen(QPen(selected ? m_theme.highlightText : m_theme.mutedText, 1.5,
                           Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const int cx = option.rect.right() - 12;
            const int cy = option.rect.center().y();
            p->drawLine(QPointF(cx - 2.5, cy - 3.5), QPointF(cx + 1.5, cy));
            p->drawLine(QPointF(cx + 1.5, cy), QPointF(cx - 2.5, cy + 3.5));
        }
        p->restore();
    }

  private:
    FinderThemeSpec m_theme;
};

class ColumnResizeHandle : public QWidget
{
  public:
    std::function<void(int deltaX)> onDrag;

    explicit ColumnResizeHandle(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setFixedWidth(5);
        setCursor(Qt::SplitHCursor);
    }

    void setColor(const QColor& c) { m_color = c; update(); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setPen(m_color);
        p.drawLine(width() / 2, 0, width() / 2, height());
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton)
        {
            m_dragging = true;
            m_lastX = e->globalPosition().toPoint().x();
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (m_dragging && onDrag)
        {
            const int x = e->globalPosition().toPoint().x();
            const int dx = x - m_lastX;
            m_lastX = x;
            onDrag(dx);
        }
    }

    void mouseReleaseEvent(QMouseEvent*) override
    {
        m_dragging = false;
    }

  private:
    bool m_dragging = false;
    int m_lastX = 0;
    QColor m_color = QColor(0xc8, 0xc8, 0xcc);
};

QString permissionsString(const QFileInfo& fi)
{
    const auto p = fi.permissions();
    auto tri = [&](QFileDevice::Permission r, QFileDevice::Permission w, QFileDevice::Permission x) {
        QString s;
        s += p.testFlag(r) ? QLatin1Char('r') : QLatin1Char('-');
        s += p.testFlag(w) ? QLatin1Char('w') : QLatin1Char('-');
        s += p.testFlag(x) ? QLatin1Char('x') : QLatin1Char('-');
        return s;
    };
    return tri(QFileDevice::ReadOwner, QFileDevice::WriteOwner, QFileDevice::ExeOwner) +
           tri(QFileDevice::ReadGroup, QFileDevice::WriteGroup, QFileDevice::ExeGroup) +
           tri(QFileDevice::ReadOther, QFileDevice::WriteOther, QFileDevice::ExeOther);
}

QString qssViewColors(const FinderThemeSpec& spec, const QString& selector)
{
    return QStringLiteral(
               "%1 { background: %2; color: %3; border: none; outline: none; "
               "selection-background-color: %4; selection-color: %5; } "
               "%1::item:selected { background: %4; color: %5; border-radius: %6px; }")
        .arg(selector,
             spec.contentBg.name(QColor::HexArgb),
             spec.textColor.name(QColor::HexArgb),
             spec.accent.name(QColor::HexArgb),
             spec.highlightText.name(QColor::HexArgb))
        .arg(spec.selectionRadius);
}

} // namespace

FinderIconView::FinderIconView(QWidget* parent)
    : QListView(parent)
{
    setViewMode(QListView::IconMode);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Snap);
    setUniformItemSizes(true);
    setWordWrap(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionRectVisible(true);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::MoveAction);
    setFrameShape(QFrame::NoFrame);
    setSpacing(10);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setEditTriggers(QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    setItemDelegate(new FinderRenameDelegate(this));
    setGridIconSize(64);
    if (QScrollBar* sb = verticalScrollBar())
    {
        connect(sb, &QScrollBar::rangeChanged, this, [this](int min, int max) {
            setViewportMargins(0, 0, max > min ? 10 : 0, 0);
        });
    }

    connect(this, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (auto* m = qobject_cast<FinderDirModel*>(model()))
        {
            const FinderEntry e = m->entryAt(idx.row());
            if (!e.fullPath.isEmpty())
            {
                emit entryActivated(e);
            }
        }
    });
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        emit contextMenuForEntries(viewport()->mapToGlobal(pos), entriesForSelection(this));
    });
}

void FinderIconView::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier)
    {
        emit quickLookRequested();
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentIndex().isValid())
    {
        editSelected();
        event->accept();
        return;
    }
    if ((event->modifiers() & Qt::ControlModifier) &&
        (event->key() == Qt::Key_O || event->key() == Qt::Key_Down) &&
        currentIndex().isValid())
    {
        if (auto* m = qobject_cast<FinderDirModel*>(model()))
        {
            const FinderEntry e = m->entryAt(currentIndex().row());
            if (!e.fullPath.isEmpty())
            {
                emit entryActivated(e);
                event->accept();
                return;
            }
        }
    }
    QListView::keyPressEvent(event);
}

void FinderIconView::updateGridMetrics()
{
    setIconSize(QSize(m_iconPx, m_iconPx));
    setViewMode(m_labelRight ? QListView::ListMode : QListView::IconMode);
    setWrapping(true);
    setFlow(m_labelRight ? QListView::TopToBottom : QListView::LeftToRight);
    setResizeMode(QListView::Adjust);
    setSpacing(qMax(2, m_gridSpacingPx / 4));
    const int infoExtra = m_showItemInfo ? (m_textPx + 4) : 0;
    if (m_labelRight)
    {
        setGridSize(QSize(m_iconPx + 140 + m_gridSpacingPx, qMax(m_iconPx, m_textPx + 8 + infoExtra) + qMax(8, m_gridSpacingPx / 2)));
    }
    else
    {
        setGridSize(QSize(m_iconPx + 24 + m_gridSpacingPx, m_iconPx + 20 + m_textPx + infoExtra + qMax(8, m_gridSpacingPx / 2)));
    }
    QFont f = font();
    f.setPixelSize(m_textPx);
    setFont(f);
    viewport()->update();
}

void FinderIconView::setGridIconSize(int px)
{
    m_iconPx = qBound(32, px, 128);
    updateGridMetrics();
}

void FinderIconView::setGridSpacing(int px)
{
    m_gridSpacingPx = qBound(8, px, 80);
    updateGridMetrics();
}

void FinderIconView::setTextSize(int px)
{
    m_textPx = qBound(10, px, 16);
    updateGridMetrics();
}

void FinderIconView::setLabelPosition(bool right)
{
    m_labelRight = right;
    updateGridMetrics();
}

void FinderIconView::setShowItemInfo(bool on)
{
    m_showItemInfo = on;
    updateGridMetrics();
}

void FinderIconView::applyTheme(const FinderThemeSpec& spec)
{
    setStyleSheet(qssViewColors(spec, QStringLiteral("QListView")) + finderScrollBarStylesheet(spec));
}

bool FinderIconView::editSelected()
{
    if (!selectionModel())
    {
        return false;
    }
    const QModelIndexList idxs = selectionModel()->selectedIndexes();
    for (const QModelIndex& idx : idxs)
    {
        if (idx.isValid() && idx.column() == FinderDirModel::ColName)
        {
            setCurrentIndex(idx);
            edit(idx);
            return true;
        }
    }
    return false;
}

FinderListView::FinderListView(QWidget* parent)
    : QTreeView(parent)
{
    setRootIsDecorated(false);
    setItemsExpandable(false);
    setUniformRowHeights(true);
    setAlternatingRowColors(true);
    setAllColumnsShowFocus(true);
    setSortingEnabled(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::MoveAction);
    setFrameShape(QFrame::NoFrame);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setEditTriggers(QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    setItemDelegateForColumn(FinderDirModel::ColName, new FinderRenameDelegate(this));

    header()->setStretchLastSection(true);
    header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    header()->setSortIndicator(FinderDirModel::ColName, Qt::AscendingOrder);

    connect(this, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (auto* m = qobject_cast<FinderDirModel*>(model()))
        {
            const FinderEntry e = m->entryAt(idx.row());
            if (!e.fullPath.isEmpty())
            {
                emit entryActivated(e);
            }
        }
    });
    connect(header(), &QHeaderView::sortIndicatorChanged, this, [this](int col, Qt::SortOrder order) {
        if (auto* m = qobject_cast<FinderDirModel*>(model()))
        {
            m->setSort(col, order, m->foldersFirst());
        }
    });
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        emit contextMenuForEntries(viewport()->mapToGlobal(pos), entriesForSelection(this));
    });
}

void FinderListView::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier)
    {
        emit quickLookRequested();
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentIndex().isValid())
    {
        editSelected();
        event->accept();
        return;
    }
    if ((event->modifiers() & Qt::ControlModifier) &&
        (event->key() == Qt::Key_O || event->key() == Qt::Key_Down) &&
        currentIndex().isValid())
    {
        if (auto* m = qobject_cast<FinderDirModel*>(model()))
        {
            const FinderEntry e = m->entryAt(currentIndex().row());
            if (!e.fullPath.isEmpty())
            {
                emit entryActivated(e);
                event->accept();
                return;
            }
        }
    }
    QTreeView::keyPressEvent(event);
}

void FinderListView::applyTheme(const FinderThemeSpec& spec)
{
    setStyleSheet(QStringLiteral(
                      "QTreeView { background: %1; alternate-background-color: %2; color: %3; "
                      "border: none; outline: none; selection-background-color: %4; selection-color: %5; } "
                      "QTreeView::item { height: 24px; padding-left: 4px; padding-right: 4px; } "
                      "QTreeView::item:selected { background: %4; color: %5; } "
                      "QHeaderView::section { background: %1; color: %6; border: none; "
                      "border-bottom: 1px solid %7; border-right: 1px solid %7; "
                      "padding: 4px 8px; font-weight: 600; font-size: 11px; }")
                      .arg(spec.contentBg.name(QColor::HexArgb),
                           spec.altRowBg.name(QColor::HexArgb),
                           spec.textColor.name(QColor::HexArgb),
                           spec.accent.name(QColor::HexArgb),
                           spec.highlightText.name(QColor::HexArgb),
                           spec.mutedText.name(QColor::HexArgb),
                           spec.divider.name(QColor::HexArgb)) +
                  finderScrollBarStylesheet(spec));
    header()->resizeSection(FinderDirModel::ColName, 300);
    header()->resizeSection(FinderDirModel::ColModified, 160);
    header()->resizeSection(FinderDirModel::ColSize, 90);
}

bool FinderListView::editSelected()
{
    if (!selectionModel())
    {
        return false;
    }
    const QModelIndexList rows = selectionModel()->selectedRows(FinderDirModel::ColName);
    if (!rows.isEmpty())
    {
        setCurrentIndex(rows.first());
        edit(rows.first());
        return true;
    }
    const QModelIndex cur = currentIndex();
    if (cur.isValid())
    {
        const QModelIndex nameIdx = cur.siblingAtColumn(FinderDirModel::ColName);
        edit(nameIdx);
        return true;
    }
    return false;
}

FinderColumnView::FinderColumnView(QWidget* parent)
    : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_strip = new QWidget(m_scroll);
    m_strip->setObjectName(QStringLiteral("finderColStrip"));
    m_stripLayout = new QHBoxLayout(m_strip);
    m_stripLayout->setContentsMargins(0, 0, 0, 0);
    m_stripLayout->setSpacing(0);
    m_stripLayout->addStretch(1);

    // Build reusable right-hand file preview pane.
    m_previewPane = new QWidget(m_strip);
    m_previewPane->setObjectName(QStringLiteral("finderPreviewPane"));
    m_previewPane->setFixedWidth(280);
    auto* pvLayout = new QVBoxLayout(m_previewPane);
    pvLayout->setContentsMargins(18, 22, 18, 18);
    pvLayout->setSpacing(8);

    m_previewImage = new QLabel(m_previewPane);
    m_previewImage->setAlignment(Qt::AlignCenter);
    m_previewImage->setMinimumHeight(140);
    pvLayout->addWidget(m_previewImage);

    m_previewName = new QLabel(m_previewPane);
    m_previewName->setTextFormat(Qt::PlainText);
    m_previewName->setAlignment(Qt::AlignCenter);
    m_previewName->setWordWrap(true);
    QFont nf = m_previewName->font();
    nf.setBold(true);
    nf.setPixelSize(14);
    m_previewName->setFont(nf);
    pvLayout->addWidget(m_previewName);

    m_previewKind = new QLabel(m_previewPane);
    m_previewKind->setTextFormat(Qt::PlainText);
    m_previewKind->setAlignment(Qt::AlignCenter);
    pvLayout->addWidget(m_previewKind);

    m_previewMeta = new QLabel(m_previewPane);
    m_previewMeta->setTextFormat(Qt::PlainText);
    m_previewMeta->setWordWrap(true);
    m_previewMeta->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    pvLayout->addWidget(m_previewMeta);

    m_previewOpenBtn = new QPushButton(QStringLiteral("Open"), m_previewPane);
    connect(m_previewOpenBtn, &QPushButton::clicked, this, [this]() {
        if (!m_previewEntry.fullPath.isEmpty())
        {
            emit entryActivated(m_previewEntry);
        }
    });
    pvLayout->addWidget(m_previewOpenBtn, 0, Qt::AlignHCenter);
    pvLayout->addStretch(1);
    m_previewPane->hide();

    m_scroll->setWidget(m_strip);
    root->addWidget(m_scroll);
}

void FinderColumnView::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    const QString bgCss = QStringLiteral("QWidget#finderColStrip { background: %1; color: %2; }")
                              .arg(spec.contentBg.name(QColor::HexArgb),
                                   spec.textColor.name(QColor::HexArgb));
    m_strip->setStyleSheet(bgCss);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: %1; border: none; }")
                                .arg(spec.contentBg.name(QColor::HexArgb)));
    m_previewPane->setStyleSheet(QStringLiteral("QWidget#finderPreviewPane { background: %1; color: %2; }")
                                     .arg(spec.contentBg.name(QColor::HexArgb),
                                          spec.textColor.name(QColor::HexArgb)));
    m_previewKind->setStyleSheet(QStringLiteral("color: %1;").arg(spec.mutedText.name(QColor::HexArgb)));
    m_previewMeta->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;")
                                     .arg(spec.mutedText.name(QColor::HexArgb)));

    for (const ColumnPane& col : m_columns)
    {
        if (auto* del = static_cast<MillerRowDelegate*>(col.view->itemDelegate()))
        {
            del->setTheme(spec);
        }
        col.view->setStyleSheet(QStringLiteral("QListView { background: %1; color: %2; border: none; outline: none; }")
                                    .arg(spec.contentBg.name(QColor::HexArgb),
                                         spec.textColor.name(QColor::HexArgb)));
        col.view->viewport()->update();
        if (col.handle)
        {
            static_cast<ColumnResizeHandle*>(col.handle)->setColor(spec.divider);
        }
    }
}

void FinderColumnView::clearColumnsFrom(int startIndex)
{
    hideFilePreview();
    while (m_columns.size() > startIndex)
    {
        ColumnPane pane = m_columns.takeLast();
        m_stripLayout->removeWidget(pane.container);
        pane.container->deleteLater();
        pane.model->deleteLater();
    }
}

void FinderColumnView::navigateTo(const QString& path, bool showHidden)
{
    const QString cleaned = QDir::cleanPath(path);
    m_showHidden = showHidden;
    m_currentPath = cleaned;
    clearColumnsFrom(0);

    // Anchor at $HOME when browsing inside $HOME for compact, natural macOS columns.
    const QString home = QDir::cleanPath(QDir::homePath());
    QString anchor = QStringLiteral("/");
    QString rel;
    if (cleaned == home || cleaned.startsWith(home + QLatin1Char('/')))
    {
        anchor = home;
        rel = (cleaned == home) ? QString() : cleaned.mid(home.size() + 1);
    }
    else if (cleaned != QStringLiteral("/"))
    {
        rel = cleaned.mid(1);
    }

    const QStringList parts = rel.isEmpty() ? QStringList() : rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString cur = anchor;
    if (parts.isEmpty())
    {
        appendColumn(cur);
    }
    else
    {
        for (int i = 0; i < parts.size(); ++i)
        {
            const QString next = QDir::cleanPath(cur + QLatin1Char('/') + parts[i]);
            appendColumn(cur, next);
            cur = next;
        }
        appendColumn(cur);
    }
    m_activeColumnIndex = static_cast<int>(m_columns.size()) - 1;
    scrollToRight();
}

void FinderColumnView::appendColumn(const QString& path, const QString& selectChildPath)
{
    const int colIdx = static_cast<int>(m_columns.size());
    auto* container = new QWidget(m_strip);
    container->setFixedWidth(225);
    auto* hbox = new QHBoxLayout(container);
    hbox->setContentsMargins(0, 0, 0, 0);
    hbox->setSpacing(0);

    auto* view = new QListView(container);
    auto* model = new FinderDirModel(this);
    model->setSort(m_sortColumn, m_sortOrder, m_foldersFirst);
    model->setShowExtensions(m_showExtensions);
    model->setWarnExtensionChange(m_warnExtensionChange);
    model->setFilterText(m_filterText);
    view->setModel(model);
    view->setModelColumn(FinderDirModel::ColName);
    view->setFrameShape(QFrame::NoFrame);
    view->setUniformItemSizes(true);
    view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view->setDragEnabled(true);
    view->setAcceptDrops(true);
    view->setDropIndicatorShown(true);
    view->setDragDropMode(QAbstractItemView::DragDrop);
    view->setDefaultDropAction(Qt::MoveAction);
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    view->setEditTriggers(QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    auto* delegate = new MillerRowDelegate(view);
    delegate->setTheme(m_theme);
    view->setItemDelegate(delegate);
    view->setStyleSheet(QStringLiteral("QListView { background: %1; color: %2; border: none; outline: none; }")
                            .arg(m_theme.contentBg.name(QColor::HexArgb),
                                 m_theme.textColor.name(QColor::HexArgb)));
    view->installEventFilter(this);

    auto* handle = new ColumnResizeHandle(container);
    handle->setColor(m_theme.divider);
    handle->onDrag = [container](int dx) {
        container->setFixedWidth(qBound(150, container->width() + dx, 480));
    };

    hbox->addWidget(view, 1);
    hbox->addWidget(handle);

    const int insertPos = qMax(0, m_stripLayout->count() - 1);
    m_stripLayout->insertWidget(insertPos, container);

    ColumnPane pane;
    pane.container = container;
    pane.view = view;
    pane.model = model;
    pane.handle = handle;
    pane.path = QDir::cleanPath(path);
    m_columns.push_back(pane);

    connect(model, &FinderDirModel::loadFinished, this,
            [this, model, view, selectChildPath, path](int itemCount, qint64 freeBytes, const QString& err) {
                if (!selectChildPath.isEmpty())
                {
                    const int row = model->rowForPath(selectChildPath);
                    if (row >= 0)
                    {
                        view->setCurrentIndex(model->index(row, 0));
                        view->scrollTo(model->index(row, 0));
                    }
                }
                if (!m_columns.isEmpty() && m_columns.last().model == model)
                {
                    m_currentPath = QDir::cleanPath(path);
                    emit pathChanged(m_currentPath, itemCount, freeBytes, err);
                }
            });

    connect(view, &QAbstractItemView::clicked, this, [this, colIdx, model](const QModelIndex& idx) {
        if (!idx.isValid())
        {
            return;
        }
        m_activeColumnIndex = colIdx;
        const FinderEntry entry = model->entryAt(idx.row());
        clearColumnsFrom(colIdx + 1);
        if (entry.isDir)
        {
            appendColumn(entry.fullPath);
            m_currentPath = entry.fullPath;
            scrollToRight();
        }
        else
        {
            showFilePreview(entry);
            scrollToRight();
        }
    });

    connect(view, &QAbstractItemView::doubleClicked, this, [this, model](const QModelIndex& idx) {
        const FinderEntry entry = model->entryAt(idx.row());
        if (!entry.fullPath.isEmpty() && !entry.isDir)
        {
            emit entryActivated(entry);
        }
    });

    connect(view, &QWidget::customContextMenuRequested, this, [this, view](const QPoint& pos) {
        emit contextMenuForEntries(view->viewport()->mapToGlobal(pos), entriesForSelection(view));
    });
    connect(model, &FinderDirModel::filesDropped, this, &FinderColumnView::filesDropped);
    connect(model, &FinderDirModel::renameFailed, this, &FinderColumnView::renameFailed);

    model->loadDirectory(path, m_showHidden);
}

void FinderColumnView::showFilePreview(const FinderEntry& entry)
{
    m_previewEntry = entry;
    const quint64 gen = ++m_previewGen;
    m_previewName->setText(entry.displayName);
    m_previewKind->setText(entry.kind);

    QIcon icon = QIcon::fromTheme(entry.iconName);
    if (icon.isNull())
    {
        icon = QIcon::fromTheme(QStringLiteral("text-x-generic"));
    }
    m_previewImage->setPixmap(icon.pixmap(96, 96));

    const QFileInfo fi(entry.fullPath);
    QStringList meta;
    meta << QStringLiteral("Size: %1").arg(formatByteSize(entry.size));
    if (entry.modified.isValid())
    {
        meta << QStringLiteral("Modified: %1").arg(entry.modified.toString(QStringLiteral("d MMM yyyy, HH:mm")));
    }
    meta << QStringLiteral("Permissions: %1").arg(permissionsString(fi));
    if (entry.isSymlink)
    {
        meta << QStringLiteral("Points to: %1").arg(sanitizeDisplayName(fi.symLinkTarget()));
    }
    m_previewMeta->setText(meta.join(QLatin1Char('\n')));

    const int insertPos = qMax(0, m_stripLayout->count() - 1);
    m_stripLayout->insertWidget(insertPos, m_previewPane);
    m_previewPane->show();

    // Decode & scale image/SVG/PDF/video previews asynchronously off the UI thread.
    const PreviewKind pk = classifyPreviewPath(entry.fullPath, entry.isDir, entry.isSymlink);
    const bool wantsVisual =
        !entry.isSymlink && fi.isFile() &&
        (((pk == PreviewKind::Image || pk == PreviewKind::Svg) && fi.size() > 0 && fi.size() <= 20LL * 1024 * 1024) ||
         ((pk == PreviewKind::Pdf || pk == PreviewKind::Video) && isThumbnailEligiblePath(entry.fullPath) && fi.size() > 0));
    if (wantsVisual)
    {
        const QString fullPath = entry.fullPath;
        QPointer<FinderColumnView> self(this);
        class PreviewTask : public QRunnable
        {
          public:
            PreviewTask(QPointer<FinderColumnView> view, quint64 g, QString p, PreviewKind k)
                : m_view(std::move(view)), m_gen(g), m_path(std::move(p)), m_kind(k)
            {
                setAutoDelete(true);
            }
            void run() override
            {
                QImage img;
                if (m_kind == PreviewKind::Image || m_kind == PreviewKind::Svg)
                {
                    const bool isSvg = (m_kind == PreviewKind::Svg);
                    const bool isSvgz = m_path.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive);
                    const qint64 maxBytes = isSvg ? (2LL * 1024 * 1024) : (20LL * 1024 * 1024);
                    if (isSvgz || !m_path.startsWith(QLatin1Char('/')))
                    {
                        return;
                    }
                    const int fd = ::open(QFile::encodeName(m_path).constData(),
                                          O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
                    if (fd < 0)
                    {
                        return;
                    }
                    struct stat st{};
                    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
                        st.st_size <= 0 || st.st_size > maxBytes)
                    {
                        ::close(fd);
                        return;
                    }
                    QFile file;
                    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
                    {
                        ::close(fd);
                        return;
                    }
                    QImageReader reader(&file);
                    reader.setAutoTransform(true);
                    const QSize imgSize = reader.size();
                    if (!reader.canRead())
                    {
                        return;
                    }
                    if (isSvg)
                    {
                        reader.setScaledSize((imgSize.isValid() && imgSize.width() > 0 && imgSize.height() > 0)
                                                 ? imgSize.scaled(QSize(220, 180), Qt::KeepAspectRatio)
                                                 : QSize(200, 160));
                        img = reader.read();
                    }
                    else if (imgSize.isValid() && imgSize.width() > 0 && imgSize.height() > 0 &&
                             imgSize.width() <= 4096 && imgSize.height() <= 4096)
                    {
                        reader.setScaledSize(imgSize.scaled(QSize(220, 180), Qt::KeepAspectRatio));
                        img = reader.read();
                    }
                }
                else if (m_kind == PreviewKind::Pdf)
                {
                    img = renderPdfPageToImage(m_path, 220, 4000);
                }
                else if (m_kind == PreviewKind::Video)
                {
                    img = extractVideoFrameToImage(m_path, 220, 4000);
                }
                if (img.isNull())
                {
                    return;
                }
                if (QCoreApplication* app = QCoreApplication::instance())
                {
                    const quint64 g = m_gen;
                    QMetaObject::invokeMethod(
                        app,
                        [view = m_view, g, img]() {
                            if (!view || g != view->m_previewGen || !view->m_previewPane->isVisible())
                            {
                                return;
                            }
                            const QPixmap pm = QPixmap::fromImage(img);
                            if (!pm.isNull())
                            {
                                view->m_previewImage->setPixmap(pm);
                            }
                        },
                        Qt::QueuedConnection);
                }
            }

          private:
            QPointer<FinderColumnView> m_view;
            quint64 m_gen = 0;
            QString m_path;
            PreviewKind m_kind = PreviewKind::Generic;
        };
        QThreadPool::globalInstance()->start(new PreviewTask(self, gen, fullPath, pk));
    }
}

void FinderColumnView::hideFilePreview()
{
    ++m_previewGen;
    if (m_previewPane && m_previewPane->isVisible())
    {
        m_stripLayout->removeWidget(m_previewPane);
        m_previewPane->hide();
    }
    m_previewEntry = {};
}

void FinderColumnView::refreshAll()
{
    for (ColumnPane& col : m_columns)
    {
        col.model->refresh();
    }
}

void FinderColumnView::setFilterText(const QString& filter)
{
    m_filterText = filter;
    if (!m_columns.isEmpty())
    {
        m_columns.last().model->setFilterText(filter);
    }
}

void FinderColumnView::setShowHidden(bool showHidden)
{
    m_showHidden = showHidden;
    for (ColumnPane& col : m_columns)
    {
        col.model->loadDirectory(col.path, showHidden);
    }
}

void FinderColumnView::setShowExtensions(bool showExtensions)
{
    m_showExtensions = showExtensions;
    for (ColumnPane& col : m_columns)
    {
        col.model->setShowExtensions(showExtensions);
    }
}

void FinderColumnView::setUseRelativeDates(bool enabled)
{
    m_useRelativeDates = enabled;
    for (ColumnPane& col : m_columns)
    {
        col.model->setUseRelativeDates(enabled);
    }
}

void FinderColumnView::selectAll()
{
    if (m_activeColumnIndex >= 0 && m_activeColumnIndex < m_columns.size())
    {
        m_columns[m_activeColumnIndex].view->selectAll();
    }
}

void FinderColumnView::setWarnExtensionChange(bool warn)
{
    m_warnExtensionChange = warn;
    for (ColumnPane& col : m_columns)
    {
        col.model->setWarnExtensionChange(warn);
    }
}

void FinderColumnView::setSort(int column, Qt::SortOrder order, bool foldersFirst)
{
    m_sortColumn = column;
    m_sortOrder = order;
    m_foldersFirst = foldersFirst;
    for (ColumnPane& col : m_columns)
    {
        col.model->setSort(column, order, foldersFirst);
    }
}

void FinderColumnView::notifyIconsChanged()
{
    for (ColumnPane& col : m_columns)
    {
        col.model->notifyIconsChanged();
        col.view->viewport()->update();
    }
    if (m_previewPane && m_previewPane->isVisible() && !m_previewEntry.fullPath.isEmpty())
    {
        showFilePreview(m_previewEntry);
    }
}

QVector<FinderEntry> FinderColumnView::selectedEntries() const
{
    if (m_activeColumnIndex >= 0 && m_activeColumnIndex < m_columns.size())
    {
        return entriesForSelection(m_columns[m_activeColumnIndex].view);
    }
    return {};
}

QVector<FinderEntry> FinderColumnView::currentColumnEntries() const
{
    QVector<FinderEntry> out;
    if (m_activeColumnIndex >= 0 && m_activeColumnIndex < m_columns.size())
    {
        const FinderDirModel* m = m_columns[m_activeColumnIndex].model;
        if (m)
        {
            const int n = m->rowCount();
            out.reserve(n);
            for (int i = 0; i < n; ++i)
            {
                out.push_back(m->entryAt(i));
            }
        }
    }
    return out;
}

bool FinderColumnView::editSelected()
{
    if (m_activeColumnIndex < 0 || m_activeColumnIndex >= m_columns.size())
    {
        return false;
    }
    QListView* view = m_columns[m_activeColumnIndex].view;
    if (!view || !view->selectionModel())
    {
        return false;
    }
    const QModelIndexList idxs = view->selectionModel()->selectedIndexes();
    for (const QModelIndex& idx : idxs)
    {
        if (idx.isValid() && idx.column() == FinderDirModel::ColName)
        {
            view->setCurrentIndex(idx);
            view->edit(idx);
            return true;
        }
    }
    return false;
}

void FinderColumnView::scrollToRight()
{
    QTimer::singleShot(30, this, [this]() {
        if (auto* sb = m_scroll->horizontalScrollBar())
        {
            sb->setValue(sb->maximum());
        }
    });
}

bool FinderColumnView::eventFilter(QObject* obj, QEvent* event)
{
    if (event->type() == QEvent::KeyPress)
    {
        auto* ke = static_cast<QKeyEvent*>(event);
        int colIdx = -1;
        for (int i = 0; i < m_columns.size(); ++i)
        {
            if (m_columns[i].view == obj)
            {
                colIdx = i;
                break;
            }
        }
        if (colIdx >= 0)
        {
            if (ke->key() == Qt::Key_Space && ke->modifiers() == Qt::NoModifier)
            {
                emit quickLookRequested();
                return true;
            }
            if (ke->key() == Qt::Key_Left && colIdx > 0)
            {
                m_activeColumnIndex = colIdx - 1;
                m_columns[colIdx - 1].view->setFocus();
                return true;
            }
            if (ke->key() == Qt::Key_Right && colIdx + 1 < m_columns.size())
            {
                m_activeColumnIndex = colIdx + 1;
                m_columns[colIdx + 1].view->setFocus();
                if (!m_columns[colIdx + 1].view->currentIndex().isValid() &&
                    m_columns[colIdx + 1].model->rowCount() > 0)
                {
                    m_columns[colIdx + 1].view->setCurrentIndex(m_columns[colIdx + 1].model->index(0, 0));
                }
                return true;
            }
            if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) &&
                m_columns[colIdx].view->currentIndex().isValid())
            {
                m_activeColumnIndex = colIdx;
                editSelected();
                return true;
            }
            if ((ke->modifiers() & Qt::ControlModifier) &&
                (ke->key() == Qt::Key_O || ke->key() == Qt::Key_Down) &&
                m_columns[colIdx].view->currentIndex().isValid())
            {
                const FinderEntry e = m_columns[colIdx].model->entryAt(m_columns[colIdx].view->currentIndex().row());
                if (!e.fullPath.isEmpty())
                {
                    if (e.isDir)
                    {
                        clearColumnsFrom(colIdx + 1);
                        appendColumn(e.fullPath);
                        scrollToRight();
                    }
                    else
                    {
                        emit entryActivated(e);
                    }
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(obj, event);
}
