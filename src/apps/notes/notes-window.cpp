#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "notes-window.hpp"
#include "window-state.hpp"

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
#include <QFontMetrics>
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
#include <QMimeDatabase>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPdfDocument>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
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
#include <QStyledItemDelegate>
#include <QTextBrowser>
#include <QTextCursor>
#include <QThread>
#include <QTreeWidget>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <sodium.h>

#include "google-token.hpp"
#include "notes-attachments.hpp"
#include "notes-crypto.hpp"
#include "notes-keep-import.hpp"
#include "notes-media-dialogs.hpp"

namespace
{

const char* const kNoteMimeType = "application/x-mavernix-note";
const char* const kQuickNotesFolder = "Quick Notes";
const char* const kCloudAccountId = "cloud";
const char* const kOneDriveAccountId = "onedrive";
const char* const kLocalAccountId = "local";

QString notesGoldHex(bool dark)
{
    return dark ? QStringLiteral("#ffd60a") : QStringLiteral("#d69800");
}

QColor notesGoldColor(bool dark)
{
    return dark ? QColor(QStringLiteral("#ffd60a")) : QColor(QStringLiteral("#d69800"));
}

// Crisp 2x HiDPI monochrome vector icons for macOS Notes chrome (no emoji buttons).
QIcon makeNotesIcon(const QString& name, const QColor& color, int sizePx = 16)
{
    const int scale = 2;
    QPixmap pm(sizePx * scale, sizePx * scale);
    pm.setDevicePixelRatio(scale);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    // Scale helper from 16x16 logical design grid to sizePx
    const qreal k = sizePx / 16.0;
    p.scale(k, k);

    if (name == QLatin1String("sidebar"))
    {
        p.drawRoundedRect(QRectF(2.0, 3.0, 12.0, 10.0), 2.0, 2.0);
        p.drawLine(QPointF(6.0, 3.0), QPointF(6.0, 13.0));
        p.drawLine(QPointF(3.5, 5.5), QPointF(4.6, 5.5));
        p.drawLine(QPointF(3.5, 7.5), QPointF(4.6, 7.5));
        p.drawLine(QPointF(3.5, 9.5), QPointF(4.6, 9.5));
    }
    else if (name == QLatin1String("new_folder"))
    {
        QPainterPath path;
        path.moveTo(2.0, 4.5);
        path.lineTo(6.2, 4.5);
        path.lineTo(7.4, 6.0);
        path.lineTo(13.5, 6.0);
        path.lineTo(13.5, 12.5);
        path.lineTo(2.0, 12.5);
        path.closeSubpath();
        p.drawPath(path);
        p.drawLine(QPointF(8.0, 7.8), QPointF(8.0, 10.8));
        p.drawLine(QPointF(6.5, 9.3), QPointF(9.5, 9.3));
    }
    else if (name == QLatin1String("compose"))
    {
        QPainterPath box;
        box.moveTo(9.0, 3.0);
        box.lineTo(4.0, 3.0);
        box.quadTo(2.5, 3.0, 2.5, 4.5);
        box.lineTo(2.5, 12.0);
        box.quadTo(2.5, 13.5, 4.0, 13.5);
        box.lineTo(11.5, 13.5);
        box.quadTo(13.0, 13.5, 13.0, 12.0);
        box.lineTo(13.0, 7.0);
        p.drawPath(box);
        p.drawLine(QPointF(7.2, 8.8), QPointF(13.2, 2.8));
        p.drawLine(QPointF(6.5, 9.5), QPointF(7.2, 8.8));
    }
    else if (name == QLatin1String("checklist"))
    {
        p.drawEllipse(QRectF(2.2, 3.2, 3.6, 3.6));
        p.drawLine(QPointF(7.6, 5.0), QPointF(13.6, 5.0));
        p.drawEllipse(QRectF(2.2, 9.2, 3.6, 3.6));
        p.drawLine(QPointF(3.2, 11.0), QPointF(3.9, 11.7));
        p.drawLine(QPointF(3.9, 11.7), QPointF(5.1, 10.3));
        p.drawLine(QPointF(7.6, 11.0), QPointF(13.6, 11.0));
    }
    else if (name == QLatin1String("table"))
    {
        p.drawRoundedRect(QRectF(2.2, 3.0, 11.6, 10.0), 1.6, 1.6);
        p.drawLine(QPointF(2.2, 6.4), QPointF(13.8, 6.4));
        p.drawLine(QPointF(2.2, 9.7), QPointF(13.8, 9.7));
        p.drawLine(QPointF(6.2, 3.0), QPointF(6.2, 13.0));
        p.drawLine(QPointF(10.0, 3.0), QPointF(10.0, 13.0));
    }
    else if (name == QLatin1String("attach"))
    {
        QPainterPath clip;
        clip.moveTo(11.4, 7.6);
        clip.lineTo(6.4, 12.6);
        clip.arcTo(QRectF(3.4, 9.6, 4.2, 4.2), -45, -180);
        clip.lineTo(10.4, 2.8);
        clip.arcTo(QRectF(8.6, 1.6, 3.4, 3.4), 135, -180);
        clip.lineTo(5.6, 10.2);
        clip.arcTo(QRectF(4.8, 9.4, 1.9, 1.9), -45, -180);
        clip.lineTo(9.4, 5.6);
        p.drawPath(clip);
    }
    else if (name == QLatin1String("highlight"))
    {
        p.drawEllipse(QRectF(2.0, 2.0, 12.0, 12.0));
        QPainterPath tip;
        tip.moveTo(6.4, 10.6);
        tip.lineTo(8.0, 5.0);
        tip.lineTo(9.6, 10.6);
        p.drawPath(tip);
        p.drawLine(QPointF(6.0, 10.6), QPointF(10.0, 10.6));
    }
    else if (name == QLatin1String("mic"))
    {
        p.drawRoundedRect(QRectF(6.0, 2.2, 4.0, 7.2), 2.0, 2.0);
        p.drawArc(QRectF(4.0, 5.0, 8.0, 6.2), 0, -180 * 16);
        p.drawLine(QPointF(8.0, 11.2), QPointF(8.0, 13.6));
        p.drawLine(QPointF(5.8, 13.6), QPointF(10.2, 13.6));
    }
    else if (name == QLatin1String("lock"))
    {
        p.drawRoundedRect(QRectF(3.5, 7.2, 9.0, 6.3), 1.6, 1.6);
        p.drawArc(QRectF(5.2, 2.8, 5.6, 6.4), 0, 180 * 16);
    }
    else if (name == QLatin1String("share"))
    {
        QPainterPath box;
        box.moveTo(5.6, 6.5);
        box.lineTo(3.5, 6.5);
        box.lineTo(3.5, 13.2);
        box.lineTo(12.5, 13.2);
        box.lineTo(12.5, 6.5);
        box.lineTo(10.4, 6.5);
        p.drawPath(box);
        p.drawLine(QPointF(8.0, 9.8), QPointF(8.0, 2.5));
        p.drawLine(QPointF(5.6, 4.9), QPointF(8.0, 2.5));
        p.drawLine(QPointF(10.4, 4.9), QPointF(8.0, 2.5));
    }
    else if (name == QLatin1String("more"))
    {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(3.5, 8.0), 1.15, 1.15);
        p.drawEllipse(QPointF(8.0, 8.0), 1.15, 1.15);
        p.drawEllipse(QPointF(12.5, 8.0), 1.15, 1.15);
    }
    else if (name == QLatin1String("search"))
    {
        p.drawEllipse(QRectF(2.8, 2.8, 7.4, 7.4));
        p.drawLine(QPointF(9.2, 9.2), QPointF(13.2, 13.2));
    }
    else if (name == QLatin1String("folder"))
    {
        QPainterPath path;
        path.moveTo(2.0, 4.2);
        path.lineTo(6.2, 4.2);
        path.lineTo(7.4, 5.8);
        path.lineTo(13.8, 5.8);
        path.lineTo(13.8, 12.6);
        path.lineTo(2.0, 12.6);
        path.closeSubpath();
        p.drawPath(path);
    }
    else if (name == QLatin1String("all_notes"))
    {
        p.drawRoundedRect(QRectF(2.2, 3.8, 11.6, 9.0), 1.6, 1.6);
        p.drawLine(QPointF(4.8, 6.8), QPointF(11.2, 6.8));
        p.drawLine(QPointF(4.8, 9.6), QPointF(9.2, 9.6));
    }
    else if (name == QLatin1String("quick_notes"))
    {
        p.drawRoundedRect(QRectF(3.0, 2.4, 10.0, 11.2), 2.0, 2.0);
        p.drawLine(QPointF(5.6, 6.0), QPointF(10.4, 6.0));
        p.drawLine(QPointF(5.6, 8.6), QPointF(10.4, 8.6));
        p.drawLine(QPointF(5.6, 11.0), QPointF(8.4, 11.0));
    }
    else if (name == QLatin1String("smart_folder"))
    {
        p.drawEllipse(QRectF(2.5, 2.5, 11.0, 11.0));
        p.drawEllipse(QRectF(6.2, 6.2, 3.6, 3.6));
        for (int i = 0; i < 6; ++i)
        {
            p.save();
            p.translate(8.0, 8.0);
            p.rotate(i * 60.0);
            p.drawLine(QPointF(0.0, -5.6), QPointF(0.0, -3.9));
            p.restore();
        }
    }
    else if (name == QLatin1String("trash"))
    {
        p.drawLine(QPointF(3.0, 4.4), QPointF(13.0, 4.4));
        p.drawLine(QPointF(6.2, 2.8), QPointF(9.8, 2.8));
        QPainterPath bin;
        bin.moveTo(4.2, 4.4);
        bin.lineTo(4.8, 13.0);
        bin.lineTo(11.2, 13.0);
        bin.lineTo(11.8, 4.4);
        p.drawPath(bin);
        p.drawLine(QPointF(6.8, 6.8), QPointF(6.9, 10.8));
        p.drawLine(QPointF(9.2, 6.8), QPointF(9.1, 10.8));
    }
    else if (name == QLatin1String("back"))
    {
        p.drawLine(QPointF(10.0, 3.2), QPointF(5.2, 8.0));
        p.drawLine(QPointF(5.2, 8.0), QPointF(10.0, 12.8));
    }
    else if (name == QLatin1String("pin"))
    {
        p.drawLine(QPointF(6.2, 3.0), QPointF(9.8, 3.0));
        p.drawLine(QPointF(6.8, 3.0), QPointF(6.0, 7.6));
        p.drawLine(QPointF(9.2, 3.0), QPointF(10.0, 7.6));
        p.drawLine(QPointF(4.6, 8.4), QPointF(11.4, 8.4));
        p.drawLine(QPointF(8.0, 8.4), QPointF(8.0, 13.2));
    }

    p.end();
    return QIcon(pm);
}

// Custom sidebar delegate: clean section headers, gold folder icons, right-aligned counts.
class NotesSidebarDelegate : public QStyledItemDelegate
{
  public:
    explicit NotesSidebarDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}
    void setTheme(const FinderThemeSpec& spec) { m_theme = spec; }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const QString kind = index.data(Qt::UserRole).toString();
        if (kind == QLatin1String("header"))
        {
            return QSize(option.rect.width(), 24);
        }
        return QSize(option.rect.width(), 28);
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        const QString kind = index.data(Qt::UserRole).toString();
        const QString label = index.data(Qt::UserRole + 4).toString();
        const int count = index.data(Qt::UserRole + 3).toInt();
        const QRect r = option.rect.adjusted(4, 1, -4, -1);

        if (kind == QLatin1String("header"))
        {
            QFont hf = option.font;
            hf.setPixelSize(11);
            hf.setWeight(QFont::DemiBold);
            p->setFont(hf);
            p->setPen(m_theme.sidebarMuted);
            p->drawText(r.adjusted(6, 5, -6, 0), Qt::AlignLeft | Qt::AlignVCenter, label);
            p->restore();
            return;
        }

        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        if (selected)
        {
            const QColor selBg = m_theme.dark ? QColor(255, 255, 255, 34) : QColor(0, 0, 0, 22);
            p->setPen(Qt::NoPen);
            p->setBrush(selBg);
            p->drawRoundedRect(r, 7.0, 7.0);
        }
        else if (hovered)
        {
            const QColor hovBg = m_theme.dark ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 12);
            p->setPen(Qt::NoPen);
            p->setBrush(hovBg);
            p->drawRoundedRect(r, 7.0, 7.0);
        }

        const QColor gold = notesGoldColor(m_theme.dark);
        QString iconName = QStringLiteral("folder");
        QColor iconColor = gold;
        if (kind == QLatin1String("quick_notes"))
        {
            iconName = QStringLiteral("quick_notes");
        }
        else if (kind == QLatin1String("all"))
        {
            iconName = QStringLiteral("all_notes");
        }
        else if (kind == QLatin1String("smart"))
        {
            iconName = QStringLiteral("smart_folder");
        }
        else if (kind == QLatin1String("trash"))
        {
            iconName = QStringLiteral("trash");
            iconColor = m_theme.sidebarMuted;
        }

        const int iconSize = 15;
        const int iconX = r.left() + 8;
        const int iconY = r.center().y() - iconSize / 2;
        makeNotesIcon(iconName, iconColor, iconSize).paint(p, QRect(iconX, iconY, iconSize, iconSize));

        const QString countText = QString::number(count);
        QFont cf = option.font;
        cf.setPixelSize(11);
        const QFontMetrics cfm(cf);
        const int countW = cfm.horizontalAdvance(countText) + 8;

        QFont tf = option.font;
        tf.setPixelSize(12);
        tf.setWeight(selected ? QFont::DemiBold : QFont::Normal);
        p->setFont(tf);
        p->setPen(m_theme.sidebarText);
        const QRect textRect(iconX + iconSize + 8, r.top(), r.right() - (iconX + iconSize + 8) - countW - 6, r.height());
        p->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(label, Qt::ElideRight, textRect.width()));

        p->setFont(cf);
        p->setPen(m_theme.sidebarMuted);
        p->drawText(r.adjusted(0, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter, countText);

        p->restore();
    }

  private:
    FinderThemeSpec m_theme;
};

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
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
            delete item;
        }
        else if (QLayout* sub = item->layout())
        {
            clearLayoutWidgets(sub);
            delete sub; // QLayout inherits QLayoutItem (sub == item)
        }
        else
        {
            delete item;
        }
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
    setMinimumSize(360, 260);
    MavernixWindowState::restoreAndAttachWindowState(
        this,
        quickNoteMode ? QStringLiteral("mavernix-notes-quick") : QStringLiteral("mavernix-notes-popout"),
        quickNoteMode ? QSize(460, 380) : QSize(620, 520));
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

    m_trafficLights = new UnifiedChrome::TrafficLightsWidget(m_toolbar);
    m_trafficLights->setVisible(false);
    tb->addWidget(m_trafficLights, 0, Qt::AlignVCenter);
    m_dragFilter = new UnifiedChrome::UnifiedTitleDragFilter(m_toolbar, this);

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
            const bool isLocked = entry.locked || m_ref.relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive);
            m_loading = true;
            m_editor->loadMarkdown(isLocked ? QString() : entry.content, m_store->rootDir());
            m_editor->setReadOnlyMode(entry.trashed || isLocked);
            m_loading = false;
            m_titleLabel->setText(m_quickNoteMode ? QStringLiteral("Quick Note") : entry.title);
            setWindowTitle(m_quickNoteMode ? QStringLiteral("Quick Note") : entry.title);
            m_statusLabel->setText(isLocked ? QStringLiteral("Locked") : (entry.trashed ? QStringLiteral("Read-only") : QStringLiteral("Saved")));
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
    if (m_ref.relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive))
    {
        m_dirty = false;
        m_statusLabel->setText(QStringLiteral("Locked"));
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
    const bool standalone = (parentWidget() == nullptr);
    if (standalone && qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    const bool showUnified = spec.unifiedChrome && standalone;
    if (m_trafficLights)
    {
        m_trafficLights->setTheme(spec);
        m_trafficLights->setVisible(showUnified);
    }
    if (m_dragFilter)
    {
        m_dragFilter->setEnabled(showUnified);
        m_dragFilter->setDoubleClickAction(spec.titleDoubleClick);
    }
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
    setMinimumSize(820, 500);
    MavernixWindowState::restoreAndAttachWindowState(this, QStringLiteral("mavernix-notes"), QSize(1160, 720));

    m_theme = m_themeEngine.spec();
    m_primaryStore.setAccountId(m_primaryStore.usingGoogleDrive() ? QLatin1String(kCloudAccountId)
                                : m_primaryStore.usingOneDrive()  ? QLatin1String(kOneDriveAccountId)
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
    const bool wantExtraOneDrive = m_primaryStore.usingGoogleDrive() && NotesStoreUtil::isOneDriveMounted();
    if (wantExtraOneDrive && !m_oneDriveStore)
    {
        const QString odRoot = QDir::homePath() + QStringLiteral("/OneDrive/Notes");
        m_oneDriveStore = std::make_unique<NotesStore>(odRoot, this);
        m_oneDriveStore->setAccountId(QLatin1String(kOneDriveAccountId));
        connectStoreSignals(m_oneDriveStore.get());
    }
    else if (!wantExtraOneDrive && m_oneDriveStore)
    {
        m_oneDriveStore.reset();
    }

    const bool wantLocal = m_primaryStore.usingCloudDrive() && m_prefs.enableOnMyMac;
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
    if (m_oneDriveStore && m_oneDriveStore->accountId() == accountId)
    {
        return m_oneDriveStore.get();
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
    if (m_oneDriveStore)
    {
        list.append(m_oneDriveStore.get());
    }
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
    if (m_prefs.defaultAccount == QLatin1String(kOneDriveAccountId) &&
        storeForAccount(QLatin1String(kOneDriveAccountId)))
    {
        return QLatin1String(kOneDriveAccountId);
    }
    return m_primaryStore.accountId();
}

QString NotesWindow::accountDisplayName(const QString& accountId) const
{
    if (accountId == QLatin1String(kCloudAccountId))
    {
        return QStringLiteral("Google Drive");
    }
    if (accountId == QLatin1String(kOneDriveAccountId))
    {
        return QStringLiteral("OneDrive");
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
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    AppMenuBuilder::addAppMenu(bar, this, {
        QStringLiteral("Notes"),
        QStringLiteral("Notes — Markdown notes, sketches, tables, checklists, and locked notes on Mavernix."),
        m_theme.era,
        [this]() { openPreferencesDialog(); },
        {},
        QString(),
    });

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
    fileMenu->addAction(QStringLiteral("Import from Google Keep (Takeout)…"), this,
                        &NotesWindow::importFromGoogleKeepDialog);
    fileMenu->addAction(QStringLiteral("Open Storage Folder"), this, [this]() {
        NotesStore* s = storeForAccount(m_selection.accountId);
        QDesktopServices::openUrl(QUrl::fromLocalFile(s ? s->rootDir() : m_primaryStore.rootDir()));
    });
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Close Window"), QKeySequence(QStringLiteral("Ctrl+W")), this,
                        &QWidget::close);

    // Edit
    auto* editMenu = bar->addMenu(QStringLiteral("&Edit"));
    editMenu->addAction(QStringLiteral("Undo"), QKeySequence::Undo, this, [this]() {
        if (m_rawMdMode && m_rawEditor->hasFocus())
        {
            m_rawEditor->undo();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->undo();
        }
    });
    editMenu->addAction(QStringLiteral("Redo"), QKeySequence::Redo, this, [this]() {
        if (m_rawMdMode && m_rawEditor->hasFocus())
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
        if (m_rawMdMode && m_rawEditor->hasFocus())
        {
            m_rawEditor->cut();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->cut();
        }
    });
    editMenu->addAction(QStringLiteral("Copy"), QKeySequence::Copy, this, [this]() {
        if (m_rawMdMode && m_rawEditor->hasFocus())
        {
            m_rawEditor->copy();
        }
        else if (m_richEditor && m_richEditor->hasFocus())
        {
            m_richEditor->copy();
        }
    });
    editMenu->addAction(QStringLiteral("Paste"), QKeySequence::Paste, this, [this]() {
        if (m_rawMdMode && m_rawEditor->hasFocus())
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
        QLineEdit* target = (m_prefs.galleryView && !m_galleryEditingNote && m_gallerySearchEdit)
                                ? m_gallerySearchEdit
                                : m_searchEdit;
        if (target)
        {
            target->setFocus();
            target->selectAll();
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
    m_toggleRawMdAct = viewMenu->addAction(QStringLiteral("Raw Markdown"), this,
                                           [this](bool checked) { toggleRawMarkdown(checked); });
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

    AppMenuBuilder::addHelpMenu(bar, this, QStringLiteral("Notes"),
                                QStringLiteral("Use Cmd+N to create a note, Cmd+Shift+N for a folder, and Cmd+F to search."));
}

void NotesWindow::setupUi()
{
    auto* central = new QWidget(this);
    auto* rootLay = new QVBoxLayout(central);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // --- 3-Pane Splitter (each column owns its aligned 48px header) ---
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
    sbLay->setContentsMargins(8, 0, 8, 8);
    sbLay->setSpacing(4);

    m_sidebarHeader = new QWidget(sbCard);
    m_sidebarHeader->setObjectName(QStringLiteral("notesSidebarHeader"));
    m_sidebarHeader->setFixedHeight(48);
    auto* sbhLay = new QHBoxLayout(m_sidebarHeader);
    sbhLay->setContentsMargins(4, 0, 2, 0);
    sbhLay->setSpacing(6);
    auto* lights = new UnifiedChrome::TrafficLightsWidget(m_sidebarHeader);
    lights->setObjectName(QStringLiteral("unifiedSidebarTrafficLights"));
    sbhLay->addWidget(lights);
    new UnifiedChrome::UnifiedTitleDragFilter(m_sidebarHeader, this);
    sbhLay->addStretch(1);

    m_sideNewFolderBtn = new QPushButton(m_sidebarHeader);
    m_sideNewFolderBtn->setObjectName(QStringLiteral("notesCircleBtn"));
    m_sideNewFolderBtn->setFixedSize(30, 30);
    m_sideNewFolderBtn->setToolTip(QStringLiteral("New Folder / Smart Folder"));
    m_sideNewFolderBtn->setCursor(Qt::PointingHandCursor);
    auto* sideNewFolderMenu = new QMenu(m_sideNewFolderBtn);
    sideNewFolderMenu->addAction(QStringLiteral("New Folder…"), this, [this]() { promptNewFolder(); });
    sideNewFolderMenu->addAction(QStringLiteral("New Smart Folder…"), this, [this]() { promptSmartFolderDialog(); });
    connect(sideNewFolderMenu, &QMenu::aboutToShow, this,
            [this, sideNewFolderMenu]() { sideNewFolderMenu->setStyleSheet(finderMenuStylesheet(m_theme)); });
    m_sideNewFolderBtn->setMenu(sideNewFolderMenu);
    sbhLay->addWidget(m_sideNewFolderBtn);

    m_sidebarToggleBtn = new QPushButton(m_sidebarHeader);
    m_sidebarToggleBtn->setObjectName(QStringLiteral("notesCircleBtn"));
    m_sidebarToggleBtn->setFixedSize(30, 30);
    m_sidebarToggleBtn->setToolTip(QStringLiteral("Hide Sidebar (Ctrl+Alt+S)"));
    m_sidebarToggleBtn->setCursor(Qt::PointingHandCursor);
    connect(m_sidebarToggleBtn, &QPushButton::clicked, this, [this]() { setSidebarVisible(false); });
    sbhLay->addWidget(m_sidebarToggleBtn);
    sbLay->addWidget(m_sidebarHeader);

    auto* sidebarTree = new NotesSidebarTreeWidget(sbCard);
    sidebarTree->setHeaderHidden(true);
    sidebarTree->setRootIsDecorated(false);
    sidebarTree->setFrameShape(QFrame::NoFrame);
    sidebarTree->setIndentation(14);
    sidebarTree->setUniformRowHeights(false);
    sidebarTree->setMouseTracking(true);
    sidebarTree->setItemDelegate(new NotesSidebarDelegate(sidebarTree));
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
        if (m_prefs.galleryView && m_galleryEditingNote)
        {
            m_galleryEditingNote = false;
            updateGalleryLayoutState();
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

    m_newFolderBtn = new QPushButton(QStringLiteral("New Folder"), m_sidebarPane);
    m_newFolderBtn->setFlat(true);
    m_newFolderBtn->setCursor(Qt::PointingHandCursor);
    auto* newFolderMenu = new QMenu(m_newFolderBtn);
    newFolderMenu->addAction(QStringLiteral("New Folder…"), this, [this]() { promptNewFolder(); });
    newFolderMenu->addAction(QStringLiteral("New Smart Folder…"), this, [this]() { promptSmartFolderDialog(); });
    connect(newFolderMenu, &QMenu::aboutToShow, this,
            [this, newFolderMenu]() { newFolderMenu->setStyleSheet(finderMenuStylesheet(m_theme)); });
    m_newFolderBtn->setMenu(newFolderMenu);
    sbLay->addWidget(m_newFolderBtn);

    // === Pane 2: Notes List / Gallery ===
    m_listPane = new QWidget(m_splitter);
    m_listPane->setObjectName(QStringLiteral("notesListPane"));
    m_listPane->setMinimumWidth(240);
    m_listPane->setMaximumWidth(420);
    auto* listLay = new QVBoxLayout(m_listPane);
    listLay->setContentsMargins(0, 0, 0, 0);
    listLay->setSpacing(0);

    m_listHeader = new QWidget(m_listPane);
    m_listHeader->setObjectName(QStringLiteral("notesListHeader"));
    m_listHeader->setFixedHeight(48);
    auto* lhLay = new QHBoxLayout(m_listHeader);
    lhLay->setContentsMargins(12, 4, 10, 4);
    lhLay->setSpacing(8);

    auto* listLights = new UnifiedChrome::TrafficLightsWidget(m_listHeader);
    listLights->setObjectName(QStringLiteral("unifiedToolbarTrafficLights"));
    lhLay->addWidget(listLights);
    new UnifiedChrome::UnifiedTitleDragFilter(m_listHeader, this);

    m_listSidebarToggleBtn = new QPushButton(m_listHeader);
    m_listSidebarToggleBtn->setObjectName(QStringLiteral("notesCircleBtn"));
    m_listSidebarToggleBtn->setFixedSize(30, 30);
    m_listSidebarToggleBtn->setToolTip(QStringLiteral("Show Sidebar (Ctrl+Alt+S)"));
    m_listSidebarToggleBtn->setCursor(Qt::PointingHandCursor);
    connect(m_listSidebarToggleBtn, &QPushButton::clicked, this, [this]() { setSidebarVisible(true); });
    lhLay->addWidget(m_listSidebarToggleBtn);

    auto* titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(0);
    m_folderTitleLabel = new QLabel(QStringLiteral("All Notes"), m_listHeader);
    m_folderTitleLabel->setTextFormat(Qt::PlainText);
    titleCol->addWidget(m_folderTitleLabel);
    m_notesCountLabel = new QLabel(QStringLiteral("0 notes"), m_listHeader);
    m_notesCountLabel->setTextFormat(Qt::PlainText);
    titleCol->addWidget(m_notesCountLabel);
    lhLay->addLayout(titleCol, 1);

    m_galleryComposeBtn = new QPushButton(m_listHeader);
    m_galleryComposeBtn->setObjectName(QStringLiteral("notesCircleBtn"));
    m_galleryComposeBtn->setFixedSize(30, 30);
    m_galleryComposeBtn->setToolTip(QStringLiteral("New Note (Ctrl+N)"));
    m_galleryComposeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_galleryComposeBtn, &QPushButton::clicked, this, [this]() { createNewNote(); });
    m_galleryComposeBtn->setVisible(false);
    lhLay->addWidget(m_galleryComposeBtn);

    m_gallerySearchEdit = new QLineEdit(m_listHeader);
    m_gallerySearchEdit->setPlaceholderText(QStringLiteral("Search"));
    m_gallerySearchEdit->setClearButtonEnabled(true);
    m_gallerySearchEdit->setFixedWidth(180);
    m_gallerySearchEdit->setVisible(false);
    connect(m_gallerySearchEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (m_searchEdit && m_searchEdit->text() != text)
        {
            const QSignalBlocker b(m_searchEdit);
            m_searchEdit->setText(text);
        }
        rebuildNotesView();
    });
    lhLay->addWidget(m_gallerySearchEdit);

    m_listMoreBtn = new QPushButton(m_listHeader);
    m_listMoreBtn->setObjectName(QStringLiteral("notesCircleBtn"));
    m_listMoreBtn->setFixedSize(30, 30);
    m_listMoreBtn->setToolTip(QStringLiteral("View & Sort Options"));
    m_listMoreBtn->setCursor(Qt::PointingHandCursor);
    auto* listMoreMenu = new QMenu(m_listMoreBtn);
    connect(listMoreMenu, &QMenu::aboutToShow, this, [this, listMoreMenu]() {
        listMoreMenu->clear();
        listMoreMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        QAction* asList = listMoreMenu->addAction(QStringLiteral("View as List"), this, [this]() { setViewMode(false); });
        asList->setCheckable(true);
        asList->setChecked(!m_prefs.galleryView);
        QAction* asGal = listMoreMenu->addAction(QStringLiteral("View as Gallery"), this, [this]() { setViewMode(true); });
        asGal->setCheckable(true);
        asGal->setChecked(m_prefs.galleryView);
        listMoreMenu->addSeparator();

        auto* sortMenu = listMoreMenu->addMenu(QStringLiteral("Sort By"));
        sortMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        bool asc = false;
        const auto curSort = currentSortBy(&asc);
        auto addSort = [this, sortMenu, curSort, asc](const QString& lbl, int code,
                                                      NotesStoreUtil::NoteSortBy mode, bool a) {
            QAction* act = sortMenu->addAction(lbl, this, [this, code, mode, a]() {
                if (m_selection.mode == SidebarMode::AccountFolder || m_selection.mode == SidebarMode::SmartFolder)
                {
                    m_prefs.folderSortOverrides.insert(currentEffectiveSortKey(), code);
                }
                else
                {
                    m_prefs.sortBy = mode;
                    m_prefs.sortAscending = a;
                }
                savePrefs();
                rebuildNotesView();
            });
            act->setCheckable(true);
            act->setChecked(curSort == mode && asc == a);
        };
        addSort(QStringLiteral("Date Edited (Newest First)"), 0, NotesStoreUtil::NoteSortBy::DateEdited, false);
        addSort(QStringLiteral("Date Edited (Oldest First)"), 1, NotesStoreUtil::NoteSortBy::DateEdited, true);
        addSort(QStringLiteral("Date Created (Newest First)"), 2, NotesStoreUtil::NoteSortBy::DateCreated, false);
        addSort(QStringLiteral("Date Created (Oldest First)"), 3, NotesStoreUtil::NoteSortBy::DateCreated, true);
        addSort(QStringLiteral("Title (A–Z)"), 4, NotesStoreUtil::NoteSortBy::Title, true);
        addSort(QStringLiteral("Title (Z–A)"), 5, NotesStoreUtil::NoteSortBy::Title, false);

        listMoreMenu->addSeparator();
        listMoreMenu->addAction(QStringLiteral("Import from Google Keep (Takeout)…"), this,
                                &NotesWindow::importFromGoogleKeepDialog);
        listMoreMenu->addAction(QStringLiteral("Open Storage Folder"), this, [this]() {
            NotesStore* s = storeForAccount(m_selection.accountId);
            QDesktopServices::openUrl(QUrl::fromLocalFile(s ? s->rootDir() : m_primaryStore.rootDir()));
        });
    });
    m_listMoreBtn->setMenu(listMoreMenu);
    lhLay->addWidget(m_listMoreBtn);
    listLay->addWidget(m_listHeader);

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
            const auto* n = findNote(ref);
            if (!n || (!n->locked && !ref.relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive)))
            {
                openPopoutFor(ref);
            }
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
    edLay->setContentsMargins(0, 0, 0, 0);
    edLay->setSpacing(0);

    // Per-column Editor Toolbar (Compose, grouped Format capsule, Share/More capsule, Search pill)
    m_editorToolbar = new QWidget(m_editorPane);
    m_editorToolbar->setObjectName(QStringLiteral("notesEditorToolbar"));
    m_editorToolbar->setFixedHeight(48);
    new UnifiedChrome::UnifiedTitleDragFilter(m_editorToolbar, this);
    auto* etb = new QHBoxLayout(m_editorToolbar);
    etb->setContentsMargins(14, 0, 14, 0);
    etb->setSpacing(8);

    m_backToGalleryBtn = new QPushButton(QStringLiteral("Gallery"), m_editorToolbar);
    m_backToGalleryBtn->setObjectName(QStringLiteral("notesBackBtn"));
    m_backToGalleryBtn->setCursor(Qt::PointingHandCursor);
    m_backToGalleryBtn->setVisible(false);
    connect(m_backToGalleryBtn, &QPushButton::clicked, this, [this]() {
        flushPendingSave();
        m_galleryEditingNote = false;
        updateGalleryLayoutState();
        rebuildNotesView();
    });
    etb->addWidget(m_backToGalleryBtn);

    m_newNoteBtn = new QPushButton(m_editorToolbar);
    m_newNoteBtn->setObjectName(QStringLiteral("notesCircleBtn"));
    m_newNoteBtn->setFixedSize(32, 32);
    m_newNoteBtn->setToolTip(QStringLiteral("New Note (Ctrl+N)"));
    m_newNoteBtn->setCursor(Qt::PointingHandCursor);
    connect(m_newNoteBtn, &QPushButton::clicked, this, [this]() { createNewNote(); });
    etb->addWidget(m_newNoteBtn);

    m_restoreBtn = new QPushButton(QStringLiteral("Restore"), m_editorToolbar);
    connect(m_restoreBtn, &QPushButton::clicked, this, &NotesWindow::restoreCurrentNote);
    m_restoreBtn->setVisible(false);
    etb->addWidget(m_restoreBtn);

    m_permDeleteBtn = new QPushButton(QStringLiteral("Delete Permanently"), m_editorToolbar);
    connect(m_permDeleteBtn, &QPushButton::clicked, this, &NotesWindow::deleteCurrentNotePermanently);
    m_permDeleteBtn->setVisible(false);
    etb->addWidget(m_permDeleteBtn);

    etb->addStretch(1);

    // Center format pill capsule
    m_formatCapsule = new QFrame(m_editorToolbar);
    m_formatCapsule->setObjectName(QStringLiteral("notesFormatCapsule"));
    m_formatCapsule->setFixedHeight(34);
    auto* fcLay = new QHBoxLayout(m_formatCapsule);
    fcLay->setContentsMargins(6, 0, 6, 0);
    fcLay->setSpacing(2);

    auto makeCapBtn = [this](QWidget* parent, const QString& tip) {
        auto* b = new QPushButton(parent);
        b->setObjectName(QStringLiteral("notesCapsuleIconBtn"));
        b->setFixedSize(30, 28);
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    m_aaBtn = new QPushButton(QStringLiteral("Aa"), m_formatCapsule);
    m_aaBtn->setObjectName(QStringLiteral("notesCapsuleTextBtn"));
    m_aaBtn->setFixedSize(32, 28);
    m_aaBtn->setToolTip(QStringLiteral("Paragraph & Text Formatting"));
    m_aaBtn->setCursor(Qt::PointingHandCursor);
    auto* aaMenu = new QMenu(m_aaBtn);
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
    m_aaBtn->setMenu(aaMenu);
    fcLay->addWidget(m_aaBtn);
    m_formatButtons.append(m_aaBtn);

    m_chkBtn = makeCapBtn(m_formatCapsule, QStringLiteral("Checklist (Ctrl+Shift+L)"));
    connect(m_chkBtn, &QPushButton::clicked, this, [this]() { m_richEditor->toggleListStyle(NotesFormat::ListKind::Checklist); });
    fcLay->addWidget(m_chkBtn);
    m_formatButtons.append(m_chkBtn);

    m_tblBtn = makeCapBtn(m_formatCapsule, QStringLiteral("Table"));
    auto* tblMenu = new QMenu(m_tblBtn);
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
    m_tblBtn->setMenu(tblMenu);
    fcLay->addWidget(m_tblBtn);
    m_formatButtons.append(m_tblBtn);

    m_attachBtn = makeCapBtn(m_formatCapsule, QStringLiteral("Attach Image, File, Sketch, or Link"));
    auto* attMenu = new QMenu(m_attachBtn);
    attMenu->addAction(QStringLiteral("Insert Image…"), this, &NotesWindow::attachImageDialog);
    attMenu->addAction(QStringLiteral("Insert PDF / File…"), this, &NotesWindow::attachFileDialog);
    attMenu->addAction(QStringLiteral("New Sketch…"), this, &NotesWindow::createNewSketch);
    attMenu->addAction(QStringLiteral("Insert Web Link…"), this, &NotesWindow::insertWebLinkDialog);
    connect(attMenu, &QMenu::aboutToShow, this, [this, attMenu]() { attMenu->setStyleSheet(finderMenuStylesheet(m_theme)); });
    m_attachBtn->setMenu(attMenu);
    fcLay->addWidget(m_attachBtn);
    m_formatButtons.append(m_attachBtn);

    m_hlBtn = makeCapBtn(m_formatCapsule, QStringLiteral("Highlight"));
    auto* hlMenu = new QMenu(m_hlBtn);
    hlMenu->addAction(QStringLiteral("None"), this, [this]() { m_richEditor->applyHighlight(QString()); });
    hlMenu->addAction(QStringLiteral("Purple"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("purple")); });
    hlMenu->addAction(QStringLiteral("Pink"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("pink")); });
    hlMenu->addAction(QStringLiteral("Orange"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("orange")); });
    hlMenu->addAction(QStringLiteral("Mint"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("mint")); });
    hlMenu->addAction(QStringLiteral("Blue"), this, [this]() { m_richEditor->applyHighlight(QStringLiteral("blue")); });
    connect(hlMenu, &QMenu::aboutToShow, this, [this, hlMenu]() { hlMenu->setStyleSheet(finderMenuStylesheet(m_theme)); });
    m_hlBtn->setMenu(hlMenu);
    fcLay->addWidget(m_hlBtn);
    m_formatButtons.append(m_hlBtn);

    m_recordBtn = makeCapBtn(m_formatCapsule, QStringLiteral("Record Audio"));
    connect(m_recordBtn, &QPushButton::clicked, this, &NotesWindow::toggleAudioRecording);
    fcLay->addWidget(m_recordBtn);
    m_formatButtons.append(m_recordBtn);

    m_lockBtn = makeCapBtn(m_formatCapsule, QStringLiteral("Lock / Unlock Note"));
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
    fcLay->addWidget(m_lockBtn);
    etb->addWidget(m_formatCapsule);

    etb->addStretch(1);

    // Right share + more pill capsule
    m_actionCapsule = new QFrame(m_editorToolbar);
    m_actionCapsule->setObjectName(QStringLiteral("notesActionCapsule"));
    m_actionCapsule->setFixedHeight(34);
    auto* acLay = new QHBoxLayout(m_actionCapsule);
    acLay->setContentsMargins(5, 0, 5, 0);
    acLay->setSpacing(2);

    m_shareBtn = makeCapBtn(m_actionCapsule, QStringLiteral("Share / Export"));
    auto* shareMenu = new QMenu(m_shareBtn);
    connect(shareMenu, &QMenu::aboutToShow, this, [this, shareMenu]() {
        shareMenu->clear();
        shareMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        const bool has = (findNote(m_currentRef) != nullptr);
        shareMenu->addAction(QStringLiteral("Export as PDF…"), this, &NotesWindow::exportAsPdf)->setEnabled(has);
        shareMenu->addAction(QStringLiteral("Export as HTML…"), this, &NotesWindow::exportAsHtml)->setEnabled(has);
        shareMenu->addAction(QStringLiteral("Export as Markdown…"), this, &NotesWindow::exportAsMarkdown)->setEnabled(has);
        shareMenu->addSeparator();
        shareMenu->addAction(QStringLiteral("Print…"), this, &NotesWindow::printCurrentNote)->setEnabled(has);
    });
    m_shareBtn->setMenu(shareMenu);
    acLay->addWidget(m_shareBtn);

    m_moreBtn = makeCapBtn(m_actionCapsule, QStringLiteral("More Note Actions"));
    auto* moreMenu = new QMenu(m_moreBtn);
    connect(moreMenu, &QMenu::aboutToShow, this, [this, moreMenu]() {
        moreMenu->clear();
        moreMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        const auto* n = findNote(m_currentRef);
        const bool has = (n != nullptr);
        const bool trashed = has && n->trashed;
        const bool locked = has && n->locked && !m_unlockedPasswords.contains(m_currentRef.key());
        moreMenu->addAction(n && n->pinned ? QStringLiteral("Unpin Note") : QStringLiteral("Pin Note"),
                            this, &NotesWindow::togglePinCurrent)->setEnabled(has && !trashed);
        moreMenu->addAction(QStringLiteral("Duplicate Note"), this, [this]() {
            if (!m_currentRef.isEmpty())
            {
                duplicateNote(m_currentRef);
            }
        })->setEnabled(has && !trashed);
        const auto* curForPop = findNote(m_currentRef);
        const bool canPopout = has && (!curForPop || (!curForPop->locked &&
                                                      !m_currentRef.relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive)));
        moreMenu->addAction(QStringLiteral("Open in Separate Window"), this, [this]() {
            if (!m_currentRef.isEmpty())
            {
                openPopoutFor(m_currentRef);
            }
        })->setEnabled(canPopout);
        moreMenu->addSeparator();
        QAction* rawAct = moreMenu->addAction(QStringLiteral("Raw Markdown View"), this,
                                              [this](bool checked) { toggleRawMarkdown(checked); });
        rawAct->setCheckable(true);
        rawAct->setChecked(m_rawMdMode);
        rawAct->setEnabled(has && !locked);
        moreMenu->addSeparator();
        moreMenu->addAction(QStringLiteral("Move to Recently Deleted"), this,
                            &NotesWindow::deleteCurrentNote)->setEnabled(has && !trashed);
    });
    m_moreBtn->setMenu(moreMenu);
    acLay->addWidget(m_moreBtn);
    etb->addWidget(m_actionCapsule);

    m_searchEdit = new QLineEdit(m_editorToolbar);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumWidth(130);
    m_searchEdit->setMaximumWidth(190);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (m_gallerySearchEdit && m_gallerySearchEdit->text() != text)
        {
            const QSignalBlocker b(m_gallerySearchEdit);
            m_gallerySearchEdit->setText(text);
        }
        rebuildNotesView();
    });
    etb->addWidget(m_searchEdit);

    edLay->addWidget(m_editorToolbar);

    // Optional unobtrusive banner when mavernix-gdrive.service exists but Drive isn't mounted
    m_driveBanner = new QFrame(m_editorPane);
    m_driveBanner->setObjectName(QStringLiteral("notesDriveBanner"));
    auto* dbLay = new QHBoxLayout(m_driveBanner);
    dbLay->setContentsMargins(16, 6, 12, 6);
    dbLay->setSpacing(8);
    auto* dbLbl = new QLabel(
        QStringLiteral("No cloud drive (Google Drive or OneDrive) is mounted \u2014 showing On My Mac notes."),
        m_driveBanner);
    dbLbl->setWordWrap(true);
    dbLay->addWidget(dbLbl, 1);
    auto* dbAcctBtn = new QPushButton(QStringLiteral("Open Internet Accounts"), m_driveBanner);
    dbAcctBtn->setCursor(Qt::PointingHandCursor);
    connect(dbAcctBtn, &QPushButton::clicked, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });
    dbLay->addWidget(dbAcctBtn);
    auto* dbCloseBtn = new QPushButton(QStringLiteral("\u00D7"), m_driveBanner);
    dbCloseBtn->setFixedSize(22, 22);
    dbCloseBtn->setFlat(true);
    dbCloseBtn->setCursor(Qt::PointingHandCursor);
    connect(dbCloseBtn, &QPushButton::clicked, this, [this]() {
        m_driveBannerDismissed = true;
        updateDriveBannerVisibility();
    });
    dbLay->addWidget(dbCloseBtn);
    m_driveBanner->setVisible(false);
    edLay->addWidget(m_driveBanner);

    auto* edBody = new QWidget(m_editorPane);
    auto* edBodyLay = new QVBoxLayout(edBody);
    edBodyLay->setContentsMargins(24, 6, 24, 10);
    edBodyLay->setSpacing(6);

    m_metaBtn = new QPushButton(edBody);
    m_metaBtn->setFlat(true);
    m_metaBtn->setCursor(Qt::PointingHandCursor);
    m_metaBtn->setToolTip(QStringLiteral("Click to toggle Edited / Created date"));
    connect(m_metaBtn, &QPushButton::clicked, this, [this]() {
        m_showCreatedDate = !m_showCreatedDate;
        updateDateHeaderLabel(findNote(m_currentRef));
    });
    edBodyLay->addWidget(m_metaBtn, 0, Qt::AlignCenter);

    m_noteTagsRow = new QWidget(edBody);
    m_noteTagsRow->setLayout(new QHBoxLayout(m_noteTagsRow));
    m_noteTagsRow->layout()->setContentsMargins(4, 0, 4, 0);
    m_noteTagsRow->layout()->setSpacing(4);
    m_noteTagsRow->setVisible(false);
    edBodyLay->addWidget(m_noteTagsRow);

    m_recorderBar = new AudioRecorderBar(m_theme, edBody);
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
                                        m_rawMdMode ? m_rawEditor->toPlainText()
                                                    : m_richEditor->toMarkdown());
            });
    edBodyLay->addWidget(m_recorderBar);

    m_editorStack = new QStackedWidget(edBody);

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
        if (m_loadingEditor || m_currentRef.isEmpty() || !m_rawMdMode)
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
    auto* createBtn = new QPushButton(QStringLiteral("New Note"), emptyPage);
    connect(createBtn, &QPushButton::clicked, this, [this]() { createNewNote(); });
    emptyLay->addWidget(createBtn, 0, Qt::AlignCenter);
    auto* importKeepBtn = new QPushButton(QStringLiteral("Import from Google Keep…"), emptyPage);
    importKeepBtn->setFlat(true);
    importKeepBtn->setCursor(Qt::PointingHandCursor);
    connect(importKeepBtn, &QPushButton::clicked, this, &NotesWindow::importFromGoogleKeepDialog);
    emptyLay->addWidget(importKeepBtn, 0, Qt::AlignCenter);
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
    m_unlockBtn = new QPushButton(QStringLiteral("Unlock"), m_lockedPage);
    connect(m_unlockBtn, &QPushButton::clicked, this, &NotesWindow::attemptUnlockCurrentNote);
    pwRow->addWidget(m_unlockBtn);
    pwRow->addStretch();
    lkLay->addLayout(pwRow);

    m_unlockErrorLabel = new QLabel(m_lockedPage);
    m_unlockErrorLabel->setAlignment(Qt::AlignCenter);
    m_unlockErrorLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: #ff3b30; background: transparent;"));
    lkLay->addWidget(m_unlockErrorLabel);
    lkLay->addStretch();
    m_editorStack->addWidget(m_lockedPage);

    edBodyLay->addWidget(m_editorStack, 1);

    m_attachmentsStrip = new QWidget(edBody);
    auto* attStripLay = new QVBoxLayout(m_attachmentsStrip);
    attStripLay->setContentsMargins(6, 4, 6, 4);
    attStripLay->setSpacing(6);
    m_attachmentsStrip->setVisible(false);
    edBodyLay->addWidget(m_attachmentsStrip);

    edLay->addWidget(edBody, 1);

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
    if (qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    UnifiedChrome::configureUnifiedSurface(this, spec);
    const bool showSbLights = spec.unifiedChrome && m_prefs.sidebarVisible && (spec.buttonSide == QLatin1String("left"));
    const bool showTbLights = spec.unifiedChrome && !showSbLights;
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

    const QString capBg = isGlass
                              ? (spec.dark ? QStringLiteral("rgba(255,255,255,0.10)") : QStringLiteral("rgba(255,255,255,0.92)"))
                              : finderCssColor(spec.buttonBg);
    const QString capBorder = isGlass ? finderCssColor(spec.buttonBorder) : finderCssColor(spec.buttonBorder);
    const QString capRadius = isGlass ? QStringLiteral("17px") : QStringLiteral("%1px").arg(qMax(5, spec.controlRadius));
    const QString circleRadius = isGlass ? QStringLiteral("15px") : QStringLiteral("%1px").arg(qMax(5, spec.controlRadius));
    const QString hoverFill = spec.dark ? QStringLiteral("rgba(255,255,255,0.14)") : QStringLiteral("rgba(0,0,0,0.08)");
    const QString headerBg = isGlass
                                 ? finderCssColor(spec.contentBg)
                                 : QStringLiteral("qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2)")
                                       .arg(finderCssColor(spec.toolbarTop), finderCssColor(spec.toolbarBottom));
    const QString headerBorder = isGlass ? QStringLiteral("none")
                                         : QStringLiteral("1px solid %1").arg(finderCssColor(spec.toolbarBorder));

    const QString circleBtnCss = QStringLiteral(
                                     "QPushButton#notesCircleBtn { background-color: %1; border: 1px solid %2; "
                                     "border-radius: %3; padding: 0px; color: %4; }"
                                     "QPushButton#notesCircleBtn:hover { background-color: %5; }"
                                     "QPushButton#notesCircleBtn:disabled { color: %6; }"
                                     "QPushButton#notesCircleBtn::menu-indicator { image: none; width: 0px; }")
                                     .arg(capBg, capBorder, circleRadius, finderCssColor(spec.textColor),
                                          hoverFill, finderCssColor(spec.mutedText));

    const QString searchCss = QStringLiteral(
                                  "QLineEdit { background-color: %1; border: 1px solid %2; border-radius: %3px; "
                                  "padding: 4px 10px 4px 6px; color: %4; font-size: 12px; }"
                                  "QLineEdit:focus { border-color: %5; }")
                                  .arg(finderCssColor(spec.searchBg), finderCssColor(spec.searchBorder))
                                  .arg(isGlass ? 15 : qMax(6, spec.controlRadius))
                                  .arg(finderCssColor(spec.textColor), gold);

    if (auto* sbOuter = qobject_cast<QVBoxLayout*>(m_sidebarPane->layout()))
    {
        sbOuter->setContentsMargins(isGlass ? 8 : 0, isGlass ? 8 : 0, isGlass ? 4 : 0, isGlass ? 8 : 0);
    }
    if (auto* del = static_cast<NotesSidebarDelegate*>(m_sidebarTree->itemDelegate()))
    {
        del->setTheme(spec);
    }
    m_sidebarPane->setStyleSheet(
        QStringLiteral("QWidget#notesSidebarHost { background-color: %1; }"
                       "QFrame#notesSidebarCard { background-color: %2; border: %3; border-radius: %4px; }"
                       "QWidget#notesSidebarHeader { background: transparent; border: none; }"
                       "QWidget { color: %5; }"
                       "QTreeWidget { background-color: transparent; border: none; outline: 0; color: %5; }"
                       "QTreeWidget::item { background: transparent; border: none; padding: 0px; }"
                       "QScrollArea { background: transparent; border: none; }")
            .arg(isGlass ? finderCssColor(spec.contentBg) : QStringLiteral("transparent"))
            .arg(sbBg)
            .arg(isGlass ? QStringLiteral("1px solid %1").arg(divCss) : QStringLiteral("none"))
            .arg(isGlass ? 12 : 0)
            .arg(finderCssColor(spec.sidebarText)) +
        circleBtnCss);

    m_tagsHeaderLabel->setStyleSheet(
        QStringLiteral("font-size: 11px; font-weight: 600; color: %1; padding-left: 8px; background: transparent;")
            .arg(finderCssColor(spec.sidebarMuted)));
    m_newFolderBtn->setStyleSheet(
        QStringLiteral("QPushButton { text-align: left; padding: 4px 8px; border: none; border-radius: 6px; "
                       "background: transparent; color: %1; font-size: 12px; }"
                       "QPushButton:hover { background-color: %2; color: %3; }"
                       "QPushButton::menu-indicator { image: none; width: 0px; }")
            .arg(finderCssColor(spec.sidebarMuted), hoverFill, finderCssColor(spec.sidebarText)));
    m_newFolderBtn->setIcon(makeNotesIcon(QStringLiteral("new_folder"), spec.sidebarMuted, 14));

    m_listPane->setStyleSheet(
        QStringLiteral("QWidget#notesListPane { background-color: %1; color: %2; }"
                       "QWidget#notesListHeader { background: %3; border-bottom: %4; }"
                       "QListWidget { background-color: %1; border: none; outline: 0; color: %2; }"
                       "QListWidget::item { border: none; background: transparent; padding: 0px; }"
                       "QListWidget::item:selected { background: transparent; }"
                       "QScrollArea { background-color: %1; border: none; }")
            .arg(finderCssColor(spec.contentBg), finderCssColor(spec.textColor), headerBg, headerBorder) +
        circleBtnCss + searchCss);

    m_folderTitleLabel->setStyleSheet(
        QStringLiteral("font-size: 13px; font-weight: 700; color: %1; background: transparent;")
            .arg(finderCssColor(spec.textColor)));
    m_notesCountLabel->setStyleSheet(
        QStringLiteral("font-size: 11px; color: %1; background: transparent;")
            .arg(finderCssColor(spec.mutedText)));
    m_trashBanner->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border-bottom: 1px solid %2; }"
                       "QLabel { font-size: 11px; color: %3; background: transparent; border: none; }"
                       "QPushButton { padding: 3px 10px; border: 1px solid %2; border-radius: 5px; font-size: 11px;"
                       "background-color: %4; color: %5; }")
            .arg(finderCssColor(spec.altRowBg), divCss, finderCssColor(spec.mutedText),
                 finderCssColor(spec.buttonBg), finderCssColor(spec.textColor)));

    m_editorPane->setStyleSheet(QStringLiteral("QWidget#notesEditorPane { background-color: %1; color: %2; }")
                                    .arg(finderCssColor(spec.contentBg), finderCssColor(spec.textColor)));
    m_editorToolbar->setStyleSheet(
        QStringLiteral("QWidget#notesEditorToolbar { background: %1; border-bottom: %2; }"
                       "QFrame#notesFormatCapsule, QFrame#notesActionCapsule { "
                       "background-color: %3; border: 1px solid %4; border-radius: %5; }"
                       "QPushButton#notesCapsuleIconBtn, QPushButton#notesCapsuleTextBtn { "
                       "background: transparent; border: none; border-radius: 12px; padding: 0px; color: %6; "
                       "font-size: 13px; font-weight: 500; }"
                       "QPushButton#notesCapsuleIconBtn:hover, QPushButton#notesCapsuleTextBtn:hover { "
                       "background-color: %7; }"
                       "QPushButton#notesCapsuleIconBtn:disabled, QPushButton#notesCapsuleTextBtn:disabled { "
                       "color: %8; }"
                       "QPushButton#notesCapsuleIconBtn::menu-indicator, "
                       "QPushButton#notesCapsuleTextBtn::menu-indicator { image: none; width: 0px; }"
                       "QPushButton#notesBackBtn { background-color: %3; border: 1px solid %4; "
                       "border-radius: %9; padding: 4px 12px; color: %6; font-size: 12px; font-weight: 500; }"
                       "QPushButton#notesBackBtn:hover { background-color: %7; }")
            .arg(headerBg, headerBorder, capBg, capBorder, capRadius,
                 finderCssColor(spec.textColor), hoverFill, finderCssColor(spec.mutedText), circleRadius) +
        circleBtnCss + searchCss);

    m_driveBanner->setStyleSheet(
        QStringLiteral("QFrame#notesDriveBanner { background-color: %1; border-bottom: 1px solid %2; }"
                       "QLabel { font-size: 12px; color: %3; background: transparent; border: none; }"
                       "QPushButton { background-color: %4; color: %3; border: 1px solid %2; "
                       "border-radius: 6px; padding: 3px 10px; font-size: 11px; }"
                       "QPushButton:hover { background-color: %5; }")
            .arg(spec.dark ? QStringLiteral("#2d2c28") : QStringLiteral("#fff9e6"),
                 divCss, finderCssColor(spec.textColor), finderCssColor(spec.buttonBg), hoverFill));

    // Refresh crisp monochrome vector icons to match the active theme color.
    const QColor icCol = spec.textColor;
    m_sideNewFolderBtn->setIcon(makeNotesIcon(QStringLiteral("new_folder"), icCol, 16));
    m_sidebarToggleBtn->setIcon(makeNotesIcon(QStringLiteral("sidebar"), icCol, 16));
    m_listSidebarToggleBtn->setIcon(makeNotesIcon(QStringLiteral("sidebar"), icCol, 16));
    m_listMoreBtn->setIcon(makeNotesIcon(QStringLiteral("more"), icCol, 16));
    m_galleryComposeBtn->setIcon(makeNotesIcon(QStringLiteral("compose"), icCol, 16));
    m_backToGalleryBtn->setIcon(makeNotesIcon(QStringLiteral("back"), icCol, 14));
    m_newNoteBtn->setIcon(makeNotesIcon(QStringLiteral("compose"), icCol, 16));
    m_chkBtn->setIcon(makeNotesIcon(QStringLiteral("checklist"), icCol, 16));
    m_tblBtn->setIcon(makeNotesIcon(QStringLiteral("table"), icCol, 16));
    m_attachBtn->setIcon(makeNotesIcon(QStringLiteral("attach"), icCol, 16));
    m_hlBtn->setIcon(makeNotesIcon(QStringLiteral("highlight"), icCol, 16));
    m_recordBtn->setIcon(makeNotesIcon(QStringLiteral("mic"), icCol, 16));
    m_lockBtn->setIcon(makeNotesIcon(QStringLiteral("lock"), icCol, 16));
    m_shareBtn->setIcon(makeNotesIcon(QStringLiteral("share"), icCol, 16));
    m_moreBtn->setIcon(makeNotesIcon(QStringLiteral("more"), icCol, 16));

    // Add/update leading monochrome search icons
    for (QLineEdit* se : {m_searchEdit, m_gallerySearchEdit})
    {
        if (!se) continue;
        const auto acts = se->actions();
        for (QAction* a : acts)
        {
            if (a->property("notesSearchIcon").toBool())
            {
                se->removeAction(a);
                a->deleteLater();
            }
        }
        QAction* sAct = se->addAction(makeNotesIcon(QStringLiteral("search"), spec.mutedText, 14),
                                      QLineEdit::LeadingPosition);
        sAct->setProperty("notesSearchIcon", true);
    }

    m_metaBtn->setStyleSheet(
        QStringLiteral("QPushButton { color: %1; font-size: 11px; border: none; background: transparent; padding: 2px 6px; }"
                       "QPushButton:hover { color: %2; }")
            .arg(finderCssColor(spec.mutedText), finderCssColor(spec.textColor)));
    m_emptyTitleLabel->setStyleSheet(
        QStringLiteral("font-size: 18px; font-weight: 600; color: %1; background: transparent;")
            .arg(finderCssColor(spec.mutedText)));
    m_permDeleteBtn->setStyleSheet(QStringLiteral("color: #ff3b30; font-weight: 600;"));

    applyEditorFontSize();
    if (m_recorderBar)
    {
        m_recorderBar->applyTheme(spec);
    }
    updateDriveBannerVisibility();
    rebuildTagsBar();
    rebuildNotesView();
    rebuildNoteTagsBar(findNote(m_currentRef));
    m_sidebarTree->viewport()->update();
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
    auto* quickItem = new QTreeWidgetItem(m_sidebarTree);
    quickItem->setData(0, Qt::UserRole, QStringLiteral("quick_notes"));
    quickItem->setData(0, Qt::UserRole + 3, quickCount);
    quickItem->setData(0, Qt::UserRole + 4, QStringLiteral("Quick Notes"));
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

        auto* header = new QTreeWidgetItem(m_sidebarTree);
        header->setFlags(Qt::ItemIsEnabled);
        header->setData(0, Qt::UserRole, QStringLiteral("header"));
        header->setData(0, Qt::UserRole + 4, title);

        auto* allItem = new QTreeWidgetItem(m_sidebarTree);
        allItem->setData(0, Qt::UserRole, QStringLiteral("all"));
        allItem->setData(0, Qt::UserRole + 1, acctId);
        allItem->setData(0, Qt::UserRole + 3, allCount);
        allItem->setData(0, Qt::UserRole + 4, QStringLiteral("All %1").arg(title));
        if (m_selection.mode == SidebarMode::AccountAll && m_selection.accountId == acctId)
        {
            toSelect = allItem;
        }

        auto* rootItem = new QTreeWidgetItem(m_sidebarTree);
        rootItem->setData(0, Qt::UserRole, QStringLiteral("root"));
        rootItem->setData(0, Qt::UserRole + 1, acctId);
        rootItem->setData(0, Qt::UserRole + 3, rootCount);
        rootItem->setData(0, Qt::UserRole + 4, QStringLiteral("Notes"));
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
            auto* fItem = parentItem ? new QTreeWidgetItem(parentItem) : new QTreeWidgetItem(m_sidebarTree);
            fItem->setData(0, Qt::UserRole, QStringLiteral("folder"));
            fItem->setData(0, Qt::UserRole + 1, acctId);
            fItem->setData(0, Qt::UserRole + 2, folderPath);
            fItem->setData(0, Qt::UserRole + 3, count);
            fItem->setData(0, Qt::UserRole + 4, leaf);
            fItem->setExpanded(true);
            folderItems.insert(folderPath, fItem);
            if (m_selection.mode == SidebarMode::AccountFolder && m_selection.accountId == acctId &&
                m_selection.folderPath == folderPath)
            {
                toSelect = fItem;
            }
        }

        auto* trashItem = new QTreeWidgetItem(m_sidebarTree);
        trashItem->setData(0, Qt::UserRole, QStringLiteral("trash"));
        trashItem->setData(0, Qt::UserRole + 1, acctId);
        trashItem->setData(0, Qt::UserRole + 3, trashCount);
        trashItem->setData(0, Qt::UserRole + 4, QStringLiteral("Recently Deleted"));
        if (m_selection.mode == SidebarMode::AccountTrash && m_selection.accountId == acctId)
        {
            toSelect = trashItem;
        }
    };

    if (m_primaryStore.usingGoogleDrive())
    {
        buildAccountSection(&m_primaryStore, QStringLiteral("Google Drive"));
        if (m_oneDriveStore)
        {
            buildAccountSection(m_oneDriveStore.get(), QStringLiteral("OneDrive"));
        }
        if (m_localStore)
        {
            buildAccountSection(m_localStore.get(), QStringLiteral("On My Mac"));
        }
    }
    else if (m_primaryStore.usingOneDrive())
    {
        buildAccountSection(&m_primaryStore, QStringLiteral("OneDrive"));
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
        auto* sfHeader = new QTreeWidgetItem(m_sidebarTree);
        sfHeader->setFlags(Qt::ItemIsEnabled);
        sfHeader->setData(0, Qt::UserRole, QStringLiteral("header"));
        sfHeader->setData(0, Qt::UserRole + 4, QStringLiteral("Smart Folders"));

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
            auto* sfItem = new QTreeWidgetItem(m_sidebarTree);
            sfItem->setData(0, Qt::UserRole, QStringLiteral("smart"));
            sfItem->setData(0, Qt::UserRole + 2, sf.id);
            sfItem->setData(0, Qt::UserRole + 3, count);
            sfItem->setData(0, Qt::UserRole + 4, sf.name);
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

    updateDriveBannerVisibility();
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

    const QString selFill = m_theme.dark ? QStringLiteral("rgba(255,214,10,0.28)") : QStringLiteral("#fce89c");
    const QString sepColor = m_theme.dark ? QStringLiteral("rgba(255,255,255,0.09)") : QStringLiteral("rgba(0,0,0,0.08)");
    const QIcon folderIcon = makeNotesIcon(QStringLiteral("folder"), m_theme.mutedText, 11);

    QString lastGroup;
    QListWidgetItem* restoreItem = nullptr;

    for (int idx = 0; idx < entries.size(); ++idx)
    {
        const ScopedEntry& se = entries[idx];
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
            hdr->setSizeHint(QSize(0, 32));
            auto* hdrLbl = new QLabel(group, m_notesList);
            hdrLbl->setTextFormat(Qt::PlainText);
            hdrLbl->setStyleSheet(
                QStringLiteral("font-size: 13px; font-weight: 700; color: %1; padding: 10px 14px 4px 14px; "
                               "background: transparent;")
                    .arg(finderCssColor(m_theme.textColor)));
            m_notesList->setItemWidget(hdr, hdrLbl);
        }

        const NoteRef ref{se.accountId, n.relPath};
        const bool isSelected = (ref == m_currentRef);
        const bool nextSelected = (idx + 1 < entries.size()) &&
                                  (NoteRef{entries[idx + 1].accountId, entries[idx + 1].entry.relPath} == m_currentRef);

        auto* item = new QListWidgetItem(m_notesList);
        item->setData(Qt::UserRole, ref.key());
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
        item->setSizeHint(QSize(0, 78));

        auto* outer = new QWidget(m_notesList);
        outer->setStyleSheet(QStringLiteral("background: transparent;"));
        auto* outerLay = new QVBoxLayout(outer);
        outerLay->setContentsMargins(8, 2, 8, 2);
        outerLay->setSpacing(0);

        auto* card = new QFrame(outer);
        card->setObjectName(QStringLiteral("noteRowCard"));
        card->setStyleSheet(
            QStringLiteral("QFrame#noteRowCard { background-color: %1; border-radius: 10px; border: none; }")
                .arg(isSelected ? selFill : QStringLiteral("transparent")));
        auto* hLay = new QHBoxLayout(card);
        hLay->setContentsMargins(12, 8, 12, 7);
        hLay->setSpacing(10);

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        const QString titlePrefix =
            (n.locked ? QStringLiteral("\U0001F512 ") : QString()) + (n.pinned ? QStringLiteral("\u2605 ") : QString());
        auto* titleLbl = new QLabel(titlePrefix + n.title, card);
        titleLbl->setTextFormat(Qt::PlainText);
        titleLbl->setStyleSheet(
            QStringLiteral("font-size: 13px; font-weight: 700; color: %1; background: transparent;")
                .arg(finderCssColor(m_theme.textColor)));
        textCol->addWidget(titleLbl);

        const QString when = formatModified(sortBy == NotesStoreUtil::NoteSortBy::DateCreated && n.createdEpoch > 0
                                                ? n.createdEpoch
                                                : n.modifiedEpoch);
        QString subText = when;
        if (!n.snippet.isEmpty())
        {
            subText += (subText.isEmpty() ? QString() : QStringLiteral("  ")) + n.snippet;
        }
        auto* subLbl = new QLabel(subText, card);
        subLbl->setTextFormat(Qt::PlainText);
        subLbl->setStyleSheet(
            QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                .arg(finderCssColor(m_theme.mutedText)));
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
        auto* metaRow = new QHBoxLayout();
        metaRow->setContentsMargins(0, 1, 0, 0);
        metaRow->setSpacing(4);
        auto* fIconLbl = new QLabel(card);
        fIconLbl->setPixmap(folderIcon.pixmap(QSize(11, 11)));
        fIconLbl->setStyleSheet(QStringLiteral("background: transparent;"));
        metaRow->addWidget(fIconLbl);
        auto* metaLbl = new QLabel(metaParts.join(QStringLiteral("  \u00B7  ")), card);
        metaLbl->setTextFormat(Qt::PlainText);
        metaLbl->setStyleSheet(
            QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                .arg(finderCssColor(m_theme.mutedText)));
        metaRow->addWidget(metaLbl, 1);
        textCol->addLayout(metaRow);

        hLay->addLayout(textCol, 1);

        const QString thumbPath = resolveThumbnailPath(se.accountId, n.firstImageRelPath);
        if (!thumbPath.isEmpty())
        {
            const QPixmap pm = roundedThumbnail(thumbPath, 48);
            if (!pm.isNull())
            {
                auto* imgLbl = new QLabel(card);
                imgLbl->setFixedSize(48, 48);
                imgLbl->setPixmap(pm);
                imgLbl->setStyleSheet(QStringLiteral("background: transparent;"));
                hLay->addWidget(imgLbl);
            }
        }

        outerLay->addWidget(card, 1);

        if (!isSelected && !nextSelected && idx + 1 < entries.size())
        {
            auto* div = new QFrame(outer);
            div->setFixedHeight(1);
            div->setStyleSheet(QStringLiteral("background-color: %1; border: none; margin: 0 12px;").arg(sepColor));
            outerLay->addWidget(div);
        }

        m_notesList->setItemWidget(item, outer);
        if (isSelected)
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
            [this](const NoteRef& dbl) {
                flushPendingSave();
                loadNoteIntoEditor(dbl);
                m_galleryEditingNote = true;
                updateGalleryLayoutState();
            },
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
    ++m_unlockRequestId;
    if (m_unlockPwEdit) m_unlockPwEdit->setEnabled(true);
    if (m_unlockBtn) m_unlockBtn->setEnabled(true);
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
    m_editorStack->setCurrentIndex(m_rawMdMode ? 1 : 0);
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
    const QString text = m_rawMdMode ? m_rawEditor->toPlainText() : m_richEditor->toMarkdown();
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
    const bool editingRich = hasNote && !trashed && !stillLocked && !m_rawMdMode;

    for (QPushButton* btn : m_formatButtons)
    {
        btn->setEnabled(editingRich);
    }
    m_toggleRawMdAct->setEnabled(hasNote && !stillLocked);
    m_toggleRawMdAct->setChecked(m_rawMdMode);
    m_restoreBtn->setVisible(trashed);
    m_permDeleteBtn->setVisible(trashed);
}

void NotesWindow::applyLinePrefix(const QString& prefix)
{
    if (!m_rawMdMode)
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
    if (!m_rawMdMode)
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
    m_metaBtn->setText(QStringLiteral("Linked note not found: %1").arg(trimmed));
}

void NotesWindow::promptInsertCustomTable()
{
    if (m_rawMdMode || m_currentRef.isEmpty())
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
        m_rawMdMode = false;
        const NoteRef ref{accountId, rel};
        loadNoteIntoEditor(ref);
        if (m_prefs.galleryView)
        {
            m_galleryEditingNote = true;
            updateGalleryLayoutState();
        }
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
    const auto* note = findNote(ref);
    if ((note && note->locked) || ref.relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive))
    {
        return;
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
    popAct->setEnabled(!note->locked && !ref.relPath.endsWith(QLatin1String(".md.locked"), Qt::CaseInsensitive));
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
        m_rawMdMode = enabled;
        updateToolbarState();
        return;
    }
    if (note->locked && !m_unlockedContents.contains(m_currentRef.key()))
    {
        updateToolbarState();
        return;
    }
    m_rawMdMode = enabled;
    if (enabled)
    {
        const QString md = m_richEditor->toMarkdown();
        if (m_dirty)
        {
            flushPendingSave();
        }
        if (note->locked)
        {
            m_unlockedContents.insert(m_currentRef.key(), md);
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
            flushPendingSave();
        }
        if (note->locked)
        {
            m_unlockedContents.insert(m_currentRef.key(), md);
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
    if (!gallery)
    {
        m_galleryEditingNote = false;
    }
    m_viewListAct->setChecked(!gallery);
    m_viewGalleryAct->setChecked(gallery);
    updateGalleryLayoutState();
    savePrefs();
    rebuildNotesView();
}

void NotesWindow::updateGalleryLayoutState()
{
    const bool showFullGallery = m_prefs.galleryView && !m_galleryEditingNote;
    const bool editingFromGallery = m_prefs.galleryView && m_galleryEditingNote;

    if (showFullGallery)
    {
        m_listPane->setMaximumWidth(QWIDGETSIZE_MAX);
        m_listPane->setVisible(true);
        m_editorPane->setVisible(false);
        m_backToGalleryBtn->setVisible(false);
        if (m_galleryComposeBtn) m_galleryComposeBtn->setVisible(true);
        if (m_gallerySearchEdit) m_gallerySearchEdit->setVisible(true);
    }
    else if (editingFromGallery)
    {
        m_listPane->setVisible(false);
        m_editorPane->setVisible(true);
        m_backToGalleryBtn->setVisible(true);
        if (m_galleryComposeBtn) m_galleryComposeBtn->setVisible(false);
        if (m_gallerySearchEdit) m_gallerySearchEdit->setVisible(false);
    }
    else
    {
        m_listPane->setMaximumWidth(420);
        m_listPane->setVisible(true);
        m_editorPane->setVisible(true);
        m_backToGalleryBtn->setVisible(false);
        if (m_galleryComposeBtn) m_galleryComposeBtn->setVisible(false);
        if (m_gallerySearchEdit) m_gallerySearchEdit->setVisible(false);
    }
}

void NotesWindow::setSidebarVisible(bool visible)
{
    m_prefs.sidebarVisible = visible;
    m_sidebarPane->setVisible(visible);
    if (m_listSidebarToggleBtn)
    {
        m_listSidebarToggleBtn->setVisible(!visible);
    }
    const bool showSbLights = m_theme.unifiedChrome && visible && (m_theme.buttonSide == QLatin1String("left"));
    const bool showTbLights = m_theme.unifiedChrome && !showSbLights;
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedSidebarTrafficLights")))
    {
        lights->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedToolbarTrafficLights")))
    {
        lights->setVisible(showTbLights);
    }
    m_toggleSidebarAct->setChecked(visible);
    savePrefs();
}

void NotesWindow::updateDriveBannerVisibility()
{
    if (!m_driveBanner)
    {
        return;
    }
    const QString unitPath = QDir::homePath() + QStringLiteral("/.config/systemd/user/mavernix-gdrive.service");
    const QString odUnitPath = QDir::homePath() + QStringLiteral("/.config/systemd/user/mavernix-onedrive.service");
    const bool unitExists = QFileInfo::exists(unitPath) || QFileInfo::exists(odUnitPath);
    const bool shouldShow = unitExists && !m_primaryStore.usingCloudDrive() && !m_driveBannerDismissed;
    m_driveBanner->setVisible(shouldShow);
}

void NotesWindow::importFromGoogleKeepDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Import from Google Keep (Takeout)"));
    dlg.setMinimumWidth(460);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));

    auto* lay = new QVBoxLayout(&dlg);
    auto* intro = new QLabel(
        QStringLiteral("Google Keep has no public consumer OAuth API, so import uses a one-time export from "
                       "takeout.google.com (select <b>Keep</b>, download the ZIP or extract the <b>Keep/</b> folder)."),
        &dlg);
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto* form = new QFormLayout();
    auto* pathEdit = new QLineEdit(&dlg);
    pathEdit->setPlaceholderText(QStringLiteral("Select Takeout .zip or Keep/ folder…"));
    auto* pickRow = new QHBoxLayout();
    pickRow->addWidget(pathEdit, 1);
    auto* zipBtn = new QPushButton(QStringLiteral("Choose ZIP…"), &dlg);
    auto* dirBtn = new QPushButton(QStringLiteral("Choose Folder…"), &dlg);
    pickRow->addWidget(zipBtn);
    pickRow->addWidget(dirBtn);
    connect(zipBtn, &QPushButton::clicked, &dlg, [this, pathEdit]() {
        const QString p = QFileDialog::getOpenFileName(
            this, QStringLiteral("Select Google Takeout ZIP"), QDir::homePath() + QStringLiteral("/Downloads"),
            QStringLiteral("ZIP Archives (*.zip);;All Files (*)"));
        if (!p.isEmpty()) pathEdit->setText(p);
    });
    connect(dirBtn, &QPushButton::clicked, &dlg, [this, pathEdit]() {
        const QString p = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Select Extracted Keep Folder"), QDir::homePath() + QStringLiteral("/Downloads"));
        if (!p.isEmpty()) pathEdit->setText(p);
    });
    form->addRow(QStringLiteral("Source:"), pickRow);

    auto* folderEdit = new QLineEdit(QStringLiteral("Google Keep"), &dlg);
    folderEdit->setPlaceholderText(QStringLiteral("Leave blank for root Notes"));
    form->addRow(QStringLiteral("Target Folder:"), folderEdit);

    auto* labelsAsFoldersChk = new QCheckBox(QStringLiteral("Use Keep labels as folders (otherwise #tags)"), &dlg);
    form->addRow(QString(), labelsAsFoldersChk);
    auto* archivedChk = new QCheckBox(QStringLiteral("Import archived notes into 'Archived' folder"), &dlg);
    archivedChk->setChecked(true);
    form->addRow(QString(), archivedChk);
    auto* trashedChk = new QCheckBox(QStringLiteral("Include trashed notes (placed in Recently Deleted)"), &dlg);
    form->addRow(QString(), trashedChk);
    auto* dedupeChk = new QCheckBox(QStringLiteral("Skip duplicates already in Notes"), &dlg);
    dedupeChk->setChecked(true);
    form->addRow(QString(), dedupeChk);
    lay->addLayout(form);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    clearDialogButtonIcons(box);
    box->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Import"));
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    if (dlg.exec() != QDialog::Accepted)
    {
        return;
    }
    const QString srcPath = pathEdit->text().trimmed();
    if (srcPath.isEmpty())
    {
        return;
    }
    NotesStore* targetStore = storeForAccount(defaultAccountId());
    if (!targetStore)
    {
        return;
    }

    NotesKeepImport::KeepImportOptions opts;
    opts.targetFolder = NotesStoreUtil::sanitizeFolderPath(folderEdit->text());
    opts.labelsAsFolders = labelsAsFoldersChk->isChecked();
    opts.importArchived = archivedChk->isChecked();
    opts.importTrashed = trashedChk->isChecked();
    opts.skipDuplicates = dedupeChk->isChecked();

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QFileInfo fi(srcPath);
    const auto res = (fi.isFile() && srcPath.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
                         ? NotesKeepImport::importFromZip(srcPath, targetStore, opts)
                         : NotesKeepImport::importFromDirectory(srcPath, targetStore, opts);
    QApplication::restoreOverrideCursor();

    if (!res.ok)
    {
        QMessageBox::warning(this, QStringLiteral("Google Keep Import Failed"), res.errorMessage);
        return;
    }

    refreshNoteLinkCandidates();
    rebuildSidebar();
    rebuildTagsBar();
    rebuildNotesView();
    const auto entries = filteredEntries();
    if (!entries.isEmpty())
    {
        loadNoteIntoEditor(NoteRef{entries.first().accountId, entries.first().entry.relPath});
    }

    QString summary = QStringLiteral("Imported %1 note%2 (%3 attachment%4).")
                          .arg(res.imported)
                          .arg(res.imported == 1 ? QString() : QStringLiteral("s"))
                          .arg(res.attachmentsImported)
                          .arg(res.attachmentsImported == 1 ? QString() : QStringLiteral("s"));
    if (res.archivedCount > 0)
    {
        summary += QStringLiteral("\nArchived: %1").arg(res.archivedCount);
    }
    if (res.trashedCount > 0)
    {
        summary += QStringLiteral("\nMoved to Recently Deleted: %1").arg(res.trashedCount);
    }
    if (res.skippedDuplicates > 0)
    {
        summary += QStringLiteral("\nSkipped duplicates: %1").arg(res.skippedDuplicates);
    }
    if (res.skippedTrashed > 0)
    {
        summary += QStringLiteral("\nSkipped trashed: %1").arg(res.skippedTrashed);
    }
    if (res.errors > 0)
    {
        summary += QStringLiteral("\nErrors: %1").arg(res.errors);
    }
    QMessageBox::information(this, QStringLiteral("Google Keep Import Complete"), summary);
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
    if (m_primaryStore.usingOneDrive() || m_oneDriveStore)
    {
        acctCombo->addItem(QStringLiteral("OneDrive"), QLatin1String(kOneDriveAccountId));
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
    enableLocal->setChecked(m_prefs.enableOnMyMac || !m_primaryStore.usingCloudDrive());
    enableLocal->setEnabled(m_primaryStore.usingCloudDrive());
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
        if (!m_prefs.lockPasswordHash.isEmpty())
        {
            bool okCur = false;
            const QString curPw = QInputDialog::getText(&dlg, QStringLiteral("Verify Current Password"),
                                                        QStringLiteral("Current password:"), QLineEdit::Password,
                                                        QString(), &okCur);
            if (!okCur || !NotesCrypto::verifyPassword(curPw, m_prefs.lockPasswordHash))
            {
                if (okCur)
                {
                    QMessageBox::warning(&dlg, QStringLiteral("Wrong Password"),
                                         QStringLiteral("Current password is incorrect."));
                }
                return;
            }
        }
        bool ok1 = false;
        const QString pw = QInputDialog::getText(
            &dlg, QStringLiteral("Locked Notes Password"),
            QStringLiteral("New password (at least %1 characters):").arg(NotesCrypto::kMinLockPasswordLength),
            QLineEdit::Password, QString(), &ok1);
        if (!ok1 || pw.isEmpty())
        {
            return;
        }
        if (pw.size() < NotesCrypto::kMinLockPasswordLength)
        {
            QMessageBox::warning(
                &dlg, QStringLiteral("Password Too Short"),
                QStringLiteral("Password must be at least %1 characters.").arg(NotesCrypto::kMinLockPasswordLength));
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
        if (!m_prefs.lockPasswordHash.isEmpty())
        {
            bool okCur = false;
            const QString curPw = QInputDialog::getText(&dlg, QStringLiteral("Verify Current Password"),
                                                        QStringLiteral("Current password:"), QLineEdit::Password,
                                                        QString(), &okCur);
            if (!okCur || !NotesCrypto::verifyPassword(curPw, m_prefs.lockPasswordHash))
            {
                if (okCur)
                {
                    QMessageBox::warning(&dlg, QStringLiteral("Wrong Password"),
                                         QStringLiteral("Current password is incorrect."));
                }
                return;
            }
        }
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
    if (m_primaryStore.usingCloudDrive())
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
    const auto* note = findNote(m_currentRef);
    const bool isLocked = note && note->locked;
    const auto kind = static_cast<NotesAttachments::AttachmentKind>(kindInt);
    const QString snippet = insertAsImage ? QStringLiteral("![%1](%2)").arg(displayName, relPath)
                                          : QStringLiteral("[%1](%2)").arg(displayName, relPath);
    m_richEditor->insertAttachmentMarkdown(snippet, store->rootDir());
    flushPendingSave();
    rebuildAttachmentsStrip(m_currentRef.accountId,
                            m_rawMdMode ? m_rawEditor->toPlainText() : m_richEditor->toMarkdown());

    if (!isLocked && (kind == NotesAttachments::AttachmentKind::Image || kind == NotesAttachments::AttachmentKind::Pdf))
    {
        NotesAttachments::runOcrAsync(this, absPath, kind, [this, store, relPath](const QString& text) {
            if (!text.trimmed().isEmpty())
            {
                store->setOcrText(relPath, text);
            }
        });
    }
}

namespace
{
bool confirmAttachUnencrypted(QWidget* parent, const NotesStoreUtil::NoteEntry* note)
{
    if (!note || !note->locked)
    {
        return true;
    }
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setTextFormat(Qt::PlainText);
    box.setWindowTitle(QStringLiteral("Locked Note Attachment"));
    box.setText(QStringLiteral(
        "Attachments added to a locked note are stored unencrypted on disk and in cloud sync.\n\nAttach anyway?"));
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    box.setDefaultButton(QMessageBox::No);
    return box.exec() == QMessageBox::Yes;
}
} // namespace

void NotesWindow::attachImageDialog()
{
    NotesStore* store = storeForAccount(m_currentRef.accountId);
    if (!store || m_currentRef.isEmpty() || !confirmAttachUnencrypted(this, findNote(m_currentRef)))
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
    if (!store || m_currentRef.isEmpty() || !confirmAttachUnencrypted(this, findNote(m_currentRef)))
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
    if (!store || m_currentRef.isEmpty() || !confirmAttachUnencrypted(this, findNote(m_currentRef)))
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
    if (!store || m_currentRef.isEmpty() || !confirmAttachUnencrypted(this, findNote(m_currentRef)))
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
    if (!store || m_currentRef.isEmpty() || !confirmAttachUnencrypted(this, findNote(m_currentRef)))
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
        const QFileInfo fi(abs);
        const QString suffix = fi.suffix().toLower();
        static const QSet<QString> kBlockedExts = {
            QStringLiteral("desktop"), QStringLiteral("sh"),       QStringLiteral("bash"),
            QStringLiteral("zsh"),     QStringLiteral("py"),       QStringLiteral("pl"),
            QStringLiteral("rb"),      QStringLiteral("js"),       QStringLiteral("mjs"),
            QStringLiteral("html"),    QStringLiteral("htm"),      QStringLiteral("xhtml"),
            QStringLiteral("svg"),     QStringLiteral("svgz"),     QStringLiteral("appimage"),
            QStringLiteral("run"),     QStringLiteral("bin"),      QStringLiteral("elf"),
            QStringLiteral("jar"),     QStringLiteral("exe"),      QStringLiteral("bat"),
            QStringLiteral("cmd"),     QStringLiteral("ps1"),      QStringLiteral("vbs"),
        };
        const QMimeType mime = QMimeDatabase().mimeTypeForFile(abs);
        const QString mimeName = mime.name();
        const bool blockedMime =
            mimeName == QLatin1String("application/x-executable") ||
            mimeName == QLatin1String("application/x-sharedlib") ||
            mimeName == QLatin1String("application/x-shellscript") ||
            mimeName == QLatin1String("application/x-desktop") ||
            mimeName == QLatin1String("text/html") ||
            mimeName == QLatin1String("image/svg+xml");

        QMessageBox box(this);
        box.setTextFormat(Qt::PlainText);
        if (kBlockedExts.contains(suffix) || blockedMime)
        {
            box.setIcon(QMessageBox::Warning);
            box.setWindowTitle(QStringLiteral("Blocked File Type"));
            box.setText(QStringLiteral("Opening \"%1\" (%2) directly is blocked for safety.\n\nReveal its folder instead?")
                            .arg(fi.fileName(), mimeName));
            auto* revealBtn = box.addButton(QStringLiteral("Reveal in Folder"), QMessageBox::AcceptRole);
            box.addButton(QMessageBox::Cancel);
            box.exec();
            if (box.clickedButton() == revealBtn)
            {
                QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absolutePath()));
            }
            return;
        }
        box.setIcon(QMessageBox::Question);
        box.setWindowTitle(QStringLiteral("Open Attachment"));
        box.setText(QStringLiteral("Open \"%1\" (%2) with its default application?")
                        .arg(fi.fileName(), mimeName));
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
        box.setDefaultButton(QMessageBox::No);
        if (box.exec() == QMessageBox::Yes)
        {
            QDesktopServices::openUrl(QUrl::fromLocalFile(abs));
        }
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
        const auto* note = findNote(m_currentRef);
        if (!note || !note->locked)
        {
            NotesAttachments::runOcrAsync(this, abs, NotesAttachments::AttachmentKind::Image,
                                          [this, store, relPath](const QString& text) {
                                              store->setOcrText(relPath, text);
                                          });
        }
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
            const auto* curNote = findNote(m_currentRef);
            const bool isLockedNote = curNote && curNote->locked;
            auto* card = new AudioPlayerCard(abs, rel, QFileInfo(abs).fileName(), m_theme, m_attachmentsStrip,
                                             isLockedNote);
            if (!isLockedNote)
            {
                connect(card, &AudioPlayerCard::transcriptChanged, this,
                        [store](const QString& audioRel, const QString& txt) { store->setOcrText(audioRel, txt); });
            }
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
        const QString pw = QInputDialog::getText(
            this, QStringLiteral("Set Locked Notes Password"),
            QStringLiteral("Create a password (at least %1 characters):").arg(NotesCrypto::kMinLockPasswordLength),
            QLineEdit::Password, QString(), &ok1);
        if (!ok1 || pw.isEmpty())
        {
            return false;
        }
        if (pw.size() < NotesCrypto::kMinLockPasswordLength)
        {
            QMessageBox::warning(
                this, QStringLiteral("Password Too Short"),
                QStringLiteral("Password must be at least %1 characters.").arg(NotesCrypto::kMinLockPasswordLength));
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
    if (store->usingCloudDrive())
    {
        QMessageBox warn(this);
        warn.setIcon(QMessageBox::Warning);
        warn.setTextFormat(Qt::PlainText);
        warn.setWindowTitle(QStringLiteral("Lock Cloud Note"));
        warn.setText(QStringLiteral(
            "This note is stored in a cloud-synced folder. Earlier unencrypted copies may remain in your cloud provider's Trash or version history until removed there.\n\nLock this note?"));
        warn.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
        warn.setDefaultButton(QMessageBox::No);
        if (warn.exec() != QMessageBox::Yes)
        {
            return;
        }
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
    const NoteRef ref = m_currentRef;
    QString pw = m_unlockPwEdit->text();
    if (pw.isEmpty())
    {
        m_unlockErrorLabel->setText(QStringLiteral("Enter password."));
        return;
    }
    QByteArray rawBytes;
    if (!store->readLockedNoteBytes(ref.relPath, &rawBytes))
    {
        if (!pw.isEmpty())
        {
            sodium_memzero(pw.data(), static_cast<size_t>(pw.size()) * sizeof(QChar));
        }
        m_unlockErrorLabel->setText(QStringLiteral("Could not read locked note."));
        return;
    }

    const quint64 reqId = ++m_unlockRequestId;
    m_unlockPwEdit->setEnabled(false);
    if (m_unlockBtn) m_unlockBtn->setEnabled(false);
    m_unlockErrorLabel->setText(QStringLiteral("Unlocking…"));

    QPointer<NotesWindow> self(this);
    QThread* worker = QThread::create([self, reqId, ref, rawBytes = std::move(rawBytes), pw]() mutable {
        NotesCrypto::DecryptedNote dec = NotesCrypto::decryptNote(rawBytes, pw);
        QMetaObject::invokeMethod(
            qApp,
            [self, reqId, ref, pw = std::move(pw), dec = std::move(dec)]() mutable {
                auto scrub = [](QString& s) {
                    if (!s.isEmpty())
                    {
                        sodium_memzero(s.data(), static_cast<size_t>(s.size()) * sizeof(QChar));
                        s.clear();
                    }
                };
                if (!self)
                {
                    scrub(pw);
                    scrub(dec.plaintext);
                    return;
                }
                if (reqId != self->m_unlockRequestId || self->m_currentRef != ref)
                {
                    scrub(pw);
                    scrub(dec.plaintext);
                    return;
                }
                self->m_unlockPwEdit->setEnabled(true);
                if (self->m_unlockBtn) self->m_unlockBtn->setEnabled(true);
                if (!dec.ok)
                {
                    scrub(pw);
                    scrub(dec.plaintext);
                    self->m_unlockErrorLabel->setText(QStringLiteral("Incorrect password."));
                    self->m_unlockPwEdit->selectAll();
                    self->m_unlockPwEdit->setFocus();
                    return;
                }
                self->m_unlockedPasswords.insert(ref.key(), std::move(pw));
                self->m_unlockedContents.insert(ref.key(), std::move(dec.plaintext));
                self->m_unlockPwEdit->clear();
                self->m_unlockErrorLabel->clear();
                self->resetLockTimer();
                self->loadNoteIntoEditor(ref);
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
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
    const int mins = qBound(0, m_prefs.lockTimeoutMinutes, 1440);
    if (mins > 0 && !m_unlockedPasswords.isEmpty())
    {
        m_lockTimer.start(mins * 60 * 1000);
    }
}

void NotesWindow::clearUnlockedMemory()
{
    for (auto it = m_unlockedPasswords.begin(); it != m_unlockedPasswords.end(); ++it)
    {
        if (!it.value().isEmpty())
        {
            sodium_memzero(it.value().data(), static_cast<size_t>(it.value().size()) * sizeof(QChar));
        }
    }
    for (auto it = m_unlockedContents.begin(); it != m_unlockedContents.end(); ++it)
    {
        if (!it.value().isEmpty())
        {
            sodium_memzero(it.value().data(), static_cast<size_t>(it.value().size()) * sizeof(QChar));
        }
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
    const QString md = m_rawMdMode ? m_rawEditor->toPlainText() : m_richEditor->toMarkdown();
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
