#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "reminders-window.hpp"
#include "google-token.hpp"
#include "window-state.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>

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

} // namespace
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimeEdit>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace
{

QColor alphaColor(const QColor& base, double alpha)
{
    return finderScaledAlpha(base, alpha);
}

void drawListGlyph(QPainter& p, const QRectF& r, const QString& iconId, const QColor& fg)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const QPointF c = r.center();
    const qreal s = qMin(r.width(), r.height()) * 0.30;

    if (iconId == QLatin1String("cart"))
    {
        p.drawLine(QPointF(c.x() - s, c.y() - s * 0.7), QPointF(c.x() - s * 0.55, c.y() - s * 0.7));
        p.drawLine(QPointF(c.x() - s * 0.55, c.y() - s * 0.7), QPointF(c.x() - s * 0.25, c.y() + s * 0.35));
        p.drawLine(QPointF(c.x() - s * 0.25, c.y() + s * 0.35), QPointF(c.x() + s * 0.85, c.y() + s * 0.35));
        p.drawLine(QPointF(c.x() + s * 0.85, c.y() + s * 0.35), QPointF(c.x() + s, c.y() - s * 0.35));
        p.drawLine(QPointF(c.x() - s * 0.45, c.y() - s * 0.35), QPointF(c.x() + s, c.y() - s * 0.35));
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(c.x() - s * 0.1, c.y() + s * 0.75), 1.3, 1.3);
        p.drawEllipse(QPointF(c.x() + s * 0.65, c.y() + s * 0.75), 1.3, 1.3);
    }
    else if (iconId == QLatin1String("heart"))
    {
        QPainterPath h;
        h.moveTo(c.x(), c.y() + s * 0.75);
        h.cubicTo(c.x() - s * 1.15, c.y() + s * 0.05, c.x() - s * 0.9, c.y() - s * 0.95, c.x(), c.y() - s * 0.25);
        h.cubicTo(c.x() + s * 0.9, c.y() - s * 0.95, c.x() + s * 1.15, c.y() + s * 0.05, c.x(), c.y() + s * 0.75);
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawPath(h);
    }
    else if (iconId == QLatin1String("star"))
    {
        QPolygonF poly;
        for (int i = 0; i < 10; ++i)
        {
            const double ang = -M_PI / 2.0 + i * M_PI / 5.0;
            const double rad = (i % 2 == 0) ? s * 0.95 : s * 0.42;
            poly << QPointF(c.x() + std::cos(ang) * rad, c.y() + std::sin(ang) * rad);
        }
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawPolygon(poly);
    }
    else if (iconId == QLatin1String("flag"))
    {
        p.drawLine(QPointF(c.x() - s * 0.45, c.y() - s * 0.8), QPointF(c.x() - s * 0.45, c.y() + s * 0.85));
        QPolygonF fl;
        fl << QPointF(c.x() - s * 0.45, c.y() - s * 0.78) << QPointF(c.x() + s * 0.85, c.y() - s * 0.35)
           << QPointF(c.x() - s * 0.45, c.y() + s * 0.08);
        p.setBrush(fg);
        p.drawPolygon(fl);
    }
    else if (iconId == QLatin1String("home"))
    {
        QPainterPath roof;
        roof.moveTo(c.x() - s * 0.85, c.y());
        roof.lineTo(c.x(), c.y() - s * 0.8);
        roof.lineTo(c.x() + s * 0.85, c.y());
        p.drawPath(roof);
        p.drawRect(QRectF(c.x() - s * 0.55, c.y(), s * 1.1, s * 0.75));
    }
    else if (iconId == QLatin1String("bolt") || iconId == QLatin1String("work"))
    {
        QPolygonF bolt;
        bolt << QPointF(c.x() + s * 0.15, c.y() - s * 0.9) << QPointF(c.x() - s * 0.55, c.y() + s * 0.08)
             << QPointF(c.x() + s * 0.02, c.y() + s * 0.08) << QPointF(c.x() - s * 0.18, c.y() + s * 0.9)
             << QPointF(c.x() + s * 0.55, c.y() - s * 0.08) << QPointF(c.x() - s * 0.02, c.y() - s * 0.08);
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawPolygon(bolt);
    }
    else if (iconId == QLatin1String("folder"))
    {
        QPainterPath fp;
        fp.moveTo(c.x() - s * 0.85, c.y() - s * 0.55);
        fp.lineTo(c.x() - s * 0.15, c.y() - s * 0.55);
        fp.lineTo(c.x() + s * 0.05, c.y() - s * 0.30);
        fp.lineTo(c.x() + s * 0.85, c.y() - s * 0.30);
        fp.lineTo(c.x() + s * 0.85, c.y() + s * 0.65);
        fp.lineTo(c.x() - s * 0.85, c.y() + s * 0.65);
        fp.closeSubpath();
        p.drawPath(fp);
    }
    else if (iconId == QLatin1String("calendar"))
    {
        p.drawRoundedRect(QRectF(c.x() - s * 0.78, c.y() - s * 0.62, s * 1.56, s * 1.40), 2.0, 2.0);
        p.drawLine(QPointF(c.x() - s * 0.78, c.y() - s * 0.15), QPointF(c.x() + s * 0.78, c.y() - s * 0.15));
    }
    else if (iconId == QLatin1String("check"))
    {
        p.drawLine(QPointF(c.x() - s * 0.65, c.y() + s * 0.05), QPointF(c.x() - s * 0.15, c.y() + s * 0.55));
        p.drawLine(QPointF(c.x() - s * 0.15, c.y() + s * 0.55), QPointF(c.x() + s * 0.7, c.y() - s * 0.55));
    }
    else if (iconId == QLatin1String("inbox"))
    {
        p.drawRoundedRect(QRectF(c.x() - s * 0.78, c.y() - s * 0.55, s * 1.56, s * 1.2), 2.0, 2.0);
        p.drawLine(QPointF(c.x() - s * 0.78, c.y() + s * 0.12), QPointF(c.x() - s * 0.3, c.y() + s * 0.12));
        p.drawLine(QPointF(c.x() + s * 0.3, c.y() + s * 0.12), QPointF(c.x() + s * 0.78, c.y() + s * 0.12));
        p.drawLine(QPointF(c.x() - s * 0.3, c.y() + s * 0.12), QPointF(c.x() - s * 0.15, c.y() + s * 0.34));
        p.drawLine(QPointF(c.x() + s * 0.3, c.y() + s * 0.12), QPointF(c.x() + s * 0.15, c.y() + s * 0.34));
        p.drawLine(QPointF(c.x() - s * 0.15, c.y() + s * 0.34), QPointF(c.x() + s * 0.15, c.y() + s * 0.34));
    }
    else
    {
        // Classic 3-bullet list
        p.setBrush(fg);
        for (int i = -1; i <= 1; ++i)
        {
            const qreal y = c.y() + i * (s * 0.55);
            p.drawEllipse(QPointF(c.x() - s * 0.62, y), 1.1, 1.1);
            p.drawLine(QPointF(c.x() - s * 0.22, y), QPointF(c.x() + s * 0.75, y));
        }
    }
    p.restore();
}

QIcon makeListBadgeIcon(const QString& colorHex, const QString& iconId, int size = 22)
{
    QIcon icon;
    for (int scale : {1, 2})
    {
        QPixmap pm(size * scale, size * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(colorHex));
        p.drawEllipse(QRectF(1, 1, size - 2, size - 2));
        drawListGlyph(p, QRectF(0, 0, size, size), iconId, Qt::white);
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon makeFolderBadgeIcon(const QColor& muted)
{
    QPixmap pm(22, 22);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    drawListGlyph(p, QRectF(0, 0, 22, 22), QStringLiteral("folder"), muted);
    return QIcon(pm);
}

QString priorityPrefix(ReminderPriority prio)
{
    switch (prio)
    {
    case ReminderPriority::Low:
        return QStringLiteral("! ");
    case ReminderPriority::Medium:
        return QStringLiteral("!! ");
    case ReminderPriority::High:
        return QStringLiteral("!!! ");
    default:
        return {};
    }
}

QString dueBadgeStyle(const RemindersApiUtil::Task& task, const QString& accentHex, const QColor& muted)
{
    if (task.completed)
    {
        return QStringLiteral("color: %1; background: transparent; font-size: 11px; padding: 1px 6px;")
            .arg(muted.name(QColor::HexRgb));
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
            .arg(accentHex, alphaColor(QColor(accentHex), 0.16).name(QColor::HexArgb));
    }
    return QStringLiteral(
        "color: %1; background-color: rgba(128, 128, 128, 0.14); border-radius: 6px; "
        "font-size: 11px; padding: 1px 6px;")
        .arg(muted.name(QColor::HexRgb));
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

// --- Custom-painted macOS Smart List Tile ---

class SmartTileButton : public QPushButton
{
  public:
    SmartTileButton(const QString& label, const QString& iconId, const QColor& color, QWidget* parent = nullptr)
        : QPushButton(parent), m_label(label), m_iconId(iconId), m_color(color)
    {
        setMinimumHeight(58);
        setMaximumHeight(64);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
    }

    void setState(int count, bool active, const FinderThemeSpec& theme)
    {
        m_count = count;
        m_active = active;
        m_theme = theme;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool isGlass = (m_theme.era == FinderEra::LiquidGlass);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(r, isGlass ? 12.0 : 11.0, isGlass ? 12.0 : 11.0);

        if (m_active)
        {
            QLinearGradient g(r.topLeft(), r.bottomRight());
            g.setColorAt(0.0, m_color.lighter(115));
            g.setColorAt(1.0, m_color.darker(108));
            p.fillPath(path, g);
        }
        else
        {
            const QColor baseBg = m_theme.dark ? QColor(44, 44, 48) : QColor(255, 255, 255);
            p.fillPath(path, underMouse() ? baseBg.darker(m_theme.dark ? 90 : 103) : baseBg);
            const QColor borderCol = isGlass
                                         ? (m_theme.dark ? QColor(255, 255, 255, 26) : QColor(0, 0, 0, 16))
                                         : m_theme.divider;
            p.setPen(QPen(borderCol, 1.0));
            p.drawPath(path);
        }

        // Circular icon badge top-left
        const QRectF badge(r.left() + 9, r.top() + 8, 22, 22);
        p.setPen(Qt::NoPen);
        p.setBrush(m_active ? QColor(255, 255, 255, 64) : m_color);
        p.drawEllipse(badge);
        drawListGlyph(p, badge, m_iconId, Qt::white);

        // Count top-right
        QFont cf = font();
        cf.setPixelSize(18);
        cf.setBold(true);
        p.setFont(cf);
        p.setPen(m_active ? Qt::white : m_theme.sidebarText);
        p.drawText(QRectF(r.left() + 34, r.top() + 6, r.width() - 44, 24),
                   Qt::AlignRight | Qt::AlignVCenter, QString::number(m_count));

        // Title bottom-left
        QFont lf = font();
        lf.setPixelSize(11);
        lf.setWeight(QFont::DemiBold);
        p.setFont(lf);
        p.setPen(m_active ? QColor(255, 255, 255, 240) : m_theme.sidebarMuted);
        p.drawText(QRectF(r.left() + 10, r.bottom() - 23, r.width() - 16, 17),
                   Qt::AlignLeft | Qt::AlignVCenter, m_label);
    }

  private:
    QString m_label;
    QString m_iconId;
    QColor m_color;
    int m_count = 0;
    bool m_active = false;
    FinderThemeSpec m_theme;
};

// --- Drag-and-drop MIME helpers & custom widgets ---

namespace
{

constexpr const char* kMimeReminder = "application/x-mavernix-reminder";
constexpr const char* kMimeList = "application/x-mavernix-list";

QByteArray encodeReminderMime(const QString& listId, const QString& taskId)
{
    return QJsonDocument(QJsonObject{
                             {QStringLiteral("listId"), listId},
                             {QStringLiteral("taskId"), taskId},
                         })
        .toJson(QJsonDocument::Compact);
}

bool decodeReminderMime(const QMimeData* mime, QString& listId, QString& taskId)
{
    if (!mime || !mime->hasFormat(QLatin1String(kMimeReminder)))
    {
        return false;
    }
    const QJsonObject o = QJsonDocument::fromJson(mime->data(QLatin1String(kMimeReminder))).object();
    listId = o.value(QStringLiteral("listId")).toString();
    taskId = o.value(QStringLiteral("taskId")).toString();
    return !listId.isEmpty() && !taskId.isEmpty();
}

QByteArray encodeListMime(const QString& listId)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("listId"), listId}}).toJson(QJsonDocument::Compact);
}

bool decodeListMime(const QMimeData* mime, QString& listId)
{
    if (!mime || !mime->hasFormat(QLatin1String(kMimeList)))
    {
        return false;
    }
    listId = QJsonDocument::fromJson(mime->data(QLatin1String(kMimeList)))
                 .object()
                 .value(QStringLiteral("listId"))
                 .toString();
    return !listId.isEmpty();
}

class DraggableTaskWidget : public QFrame
{
  public:
    DraggableTaskWidget(const QString& listId, const QString& taskId, QWidget* parent = nullptr)
        : QFrame(parent), m_listId(listId), m_taskId(taskId)
    {
        setAttribute(Qt::WA_StyledBackground, true);
    }

    std::function<void()> onClick;
    std::function<void()> onDoubleClick;
    std::function<void(const QPoint& globalPos)> onContextMenu;

  protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            m_dragStart = event->pos();
            m_dragging = true;
            if (onClick) onClick();
            event->accept();
            return;
        }
        QFrame::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_dragging && (event->buttons() & Qt::LeftButton) &&
            (event->pos() - m_dragStart).manhattanLength() >= QApplication::startDragDistance())
        {
            m_dragging = false;
            QObject* dragParent = window() ? static_cast<QObject*>(window()) : static_cast<QObject*>(this);
            auto* drag = new QDrag(dragParent);
            auto* mime = new QMimeData();
            mime->setData(QLatin1String(kMimeReminder), encodeReminderMime(m_listId, m_taskId));
            drag->setMimeData(mime);
            QPixmap pm = grab();
            if (!pm.isNull())
            {
                QPixmap translucent(pm.size());
                translucent.setDevicePixelRatio(pm.devicePixelRatio());
                translucent.fill(Qt::transparent);
                QPainter p(&translucent);
                p.setOpacity(0.82);
                p.drawPixmap(0, 0, pm);
                p.end();
                drag->setPixmap(translucent);
                drag->setHotSpot(QPoint(qMin(event->pos().x(), pm.width() / 2), pm.height() / 2));
            }
            drag->exec(Qt::MoveAction);
            return;
        }
        QFrame::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        m_dragging = false;
        QFrame::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && onDoubleClick)
        {
            onDoubleClick();
            event->accept();
            return;
        }
        QFrame::mouseDoubleClickEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent* event) override
    {
        if (onContextMenu)
        {
            onContextMenu(event->globalPos());
            event->accept();
            return;
        }
        QFrame::contextMenuEvent(event);
    }

  private:
    QString m_listId;
    QString m_taskId;
    QPoint m_dragStart;
    bool m_dragging = false;
};

} // namespace

class RemindersTaskListWidget : public QListWidget
{
  public:
    enum class DropMode
    {
        None,
        Above,
        OnNest,
        Below,
        OnSection
    };

    explicit RemindersTaskListWidget(QWidget* parent = nullptr) : QListWidget(parent)
    {
        setDragDropMode(QAbstractItemView::NoDragDrop);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
    }

    void setAccentColor(const QColor& c) { m_accent = c.isValid() ? c : QColor(0x00, 0x7a, 0xff); }

    std::function<void(const QString& srcList, const QString& srcTask,
                       const QString& targetList, const QString& targetTask, bool after)>
        onDropReorderTask;
    std::function<void(const QString& srcList, const QString& srcTask,
                       const QString& targetList, const QString& targetTask)>
        onDropNestTask;
    std::function<void(const QString& srcList, const QString& srcTask, const QString& sectionId)> onDropOnSection;

  protected:
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kMimeReminder)))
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
        if (!event->mimeData()->hasFormat(QLatin1String(kMimeReminder)))
        {
            clearDropHint();
            event->ignore();
            return;
        }
        updateDropHint(event->position().toPoint());
        event->acceptProposedAction();
    }

    void dragLeaveEvent(QDragLeaveEvent* event) override
    {
        clearDropHint();
        QListWidget::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent* event) override
    {
        QString srcList, srcTask;
        if (!decodeReminderMime(event->mimeData(), srcList, srcTask))
        {
            clearDropHint();
            event->ignore();
            return;
        }
        updateDropHint(event->position().toPoint());
        QListWidgetItem* target = (m_dropRow >= 0) ? item(m_dropRow) : nullptr;
        const DropMode mode = m_dropMode;
        clearDropHint();

        if (!target)
        {
            event->ignore();
            return;
        }
        const QString kind = target->data(Qt::UserRole).toString();
        if (kind == QLatin1String("section"))
        {
            if (onDropOnSection)
            {
                onDropOnSection(srcList, srcTask, target->data(Qt::UserRole + 1).toString());
            }
            event->acceptProposedAction();
            return;
        }
        if (kind == QLatin1String("task"))
        {
            const QString dstList = target->data(Qt::UserRole + 1).toString();
            const QString dstTask = target->data(Qt::UserRole + 2).toString();
            if (mode == DropMode::OnNest)
            {
                if (onDropNestTask) onDropNestTask(srcList, srcTask, dstList, dstTask);
            }
            else if (onDropReorderTask)
            {
                onDropReorderTask(srcList, srcTask, dstList, dstTask, mode == DropMode::Below);
            }
            event->acceptProposedAction();
            return;
        }
        event->ignore();
    }

    void paintEvent(QPaintEvent* event) override
    {
        QListWidget::paintEvent(event);
        if (m_dropRow < 0 || m_dropMode == DropMode::None)
        {
            return;
        }
        QListWidgetItem* it = item(m_dropRow);
        if (!it) return;
        const QRect r = visualItemRect(it);
        if (!r.isValid()) return;

        QPainter p(viewport());
        p.setRenderHint(QPainter::Antialiasing, true);
        if (m_dropMode == DropMode::Above || m_dropMode == DropMode::Below)
        {
            const int y = (m_dropMode == DropMode::Above) ? r.top() + 1 : r.bottom() - 1;
            p.setPen(QPen(m_accent, 2.5));
            p.drawLine(r.left() + 14, y, r.right() - 14, y);
            p.setBrush(m_accent);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(r.left() + 14, y), 3.5, 3.5);
        }
        else
        {
            QColor fill = m_accent;
            fill.setAlphaF(0.14);
            p.setBrush(fill);
            p.setPen(QPen(m_accent, 1.8));
            p.drawRoundedRect(QRectF(r).adjusted(4, 2, -4, -2), 6.0, 6.0);
        }
    }

  private:
    void updateDropHint(const QPoint& pos)
    {
        QListWidgetItem* it = itemAt(pos);
        if (!it)
        {
            clearDropHint();
            return;
        }
        const QString kind = it->data(Qt::UserRole).toString();
        const int rowIdx = row(it);
        DropMode mode = DropMode::None;
        if (kind == QLatin1String("section"))
        {
            mode = DropMode::OnSection;
        }
        else if (kind == QLatin1String("task"))
        {
            const QRect r = visualItemRect(it);
            const qreal frac = (r.height() > 0) ? (qreal(pos.y() - r.top()) / r.height()) : 0.5;
            if (frac < 0.25) mode = DropMode::Above;
            else if (frac > 0.75) mode = DropMode::Below;
            else mode = DropMode::OnNest;
        }
        if (rowIdx != m_dropRow || mode != m_dropMode)
        {
            m_dropRow = rowIdx;
            m_dropMode = mode;
            viewport()->update();
        }
    }

    void clearDropHint()
    {
        if (m_dropRow != -1 || m_dropMode != DropMode::None)
        {
            m_dropRow = -1;
            m_dropMode = DropMode::None;
            viewport()->update();
        }
    }

    QColor m_accent{0x00, 0x7a, 0xff};
    int m_dropRow = -1;
    DropMode m_dropMode = DropMode::None;
};

class KanbanColumnWidget : public QFrame
{
  public:
    KanbanColumnWidget(const QString& listId, const QString& sectionId, const FinderThemeSpec& spec,
                       const QString& accentHex, QWidget* parent = nullptr)
        : QFrame(parent), m_listId(listId), m_sectionId(sectionId), m_theme(spec),
          m_accentHex(accentHex.isEmpty() ? QStringLiteral("#007aff") : accentHex)
    {
        setAttribute(Qt::WA_StyledBackground, true);
        setAcceptDrops(true);
        setFixedWidth(264);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        applyHighlight(false);
    }

    std::function<void(const QString& srcList, const QString& srcTask,
                       const QString& dstList, const QString& dstSection)>
        onDropTask;

  protected:
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kMimeReminder)))
        {
            applyHighlight(true);
            event->acceptProposedAction();
        }
        else
        {
            event->ignore();
        }
    }

    void dragMoveEvent(QDragMoveEvent* event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kMimeReminder)))
        {
            event->acceptProposedAction();
        }
        else
        {
            event->ignore();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent* event) override
    {
        applyHighlight(false);
        QFrame::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent* event) override
    {
        applyHighlight(false);
        QString srcList, srcTask;
        if (!decodeReminderMime(event->mimeData(), srcList, srcTask))
        {
            event->ignore();
            return;
        }
        if (onDropTask)
        {
            onDropTask(srcList, srcTask, m_listId, m_sectionId);
        }
        event->acceptProposedAction();
    }

  private:
    void applyHighlight(bool active)
    {
        const QColor bg = m_theme.dark ? QColor(36, 36, 40) : QColor(244, 245, 248);
        const QString border = active ? m_accentHex : finderCssColor(m_theme.divider);
        const int bw = active ? 2 : 1;
        setStyleSheet(QStringLiteral("KanbanColumnWidget { background-color: %1; border: %2px solid %3; border-radius: 10px; }")
                          .arg(finderCssColor(bg))
                          .arg(bw)
                          .arg(border));
    }

    QString m_listId;
    QString m_sectionId;
    FinderThemeSpec m_theme;
    QString m_accentHex;
};

class RemindersSidebarListWidget : public QListWidget
{
  public:
    explicit RemindersSidebarListWidget(QWidget* parent = nullptr) : QListWidget(parent)
    {
        setDragDropMode(QAbstractItemView::NoDragDrop);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
    }

    void setAccentColor(const QColor& c) { m_accent = c.isValid() ? c : QColor(0x00, 0x7a, 0xff); }

    std::function<void(const QString& srcList, const QString& srcTask, const QString& targetListId)> onDropTaskOnList;
    std::function<void(const QString& draggedListId, const QString& targetGroupId)> onDropListOnGroup;
    std::function<void(const QString& draggedListId, const QString& targetListId)> onDropListOnList;
    std::function<void(const QString& draggedListId)> onUngroupList;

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
            if (dragged->data(Qt::UserRole).toString() == QLatin1String("list"))
            {
                const QString listId = dragged->data(Qt::UserRole + 1).toString();
                if (!listId.isEmpty())
                {
                    QObject* dragParent = window() ? static_cast<QObject*>(window()) : static_cast<QObject*>(this);
                    auto* drag = new QDrag(dragParent);
                    auto* mime = new QMimeData();
                    mime->setData(QLatin1String(kMimeList), encodeListMime(listId));
                    drag->setMimeData(mime);
                    drag->exec(Qt::MoveAction);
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

    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kMimeReminder)) ||
            event->mimeData()->hasFormat(QLatin1String(kMimeList)))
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
        QListWidgetItem* it = itemAt(event->position().toPoint());
        const bool isRem = event->mimeData()->hasFormat(QLatin1String(kMimeReminder));
        const bool isList = event->mimeData()->hasFormat(QLatin1String(kMimeList));
        if (!isRem && !isList)
        {
            setHoverRow(-1);
            event->ignore();
            return;
        }
        if (isRem)
        {
            if (it && it->data(Qt::UserRole).toString() == QLatin1String("list"))
            {
                setHoverRow(row(it));
                event->acceptProposedAction();
            }
            else
            {
                setHoverRow(-1);
                event->ignore();
            }
            return;
        }
        // kMimeList: accept onto list, group, or empty space (ungroup)
        if (it && (it->data(Qt::UserRole).toString() == QLatin1String("list") ||
                   it->data(Qt::UserRole).toString() == QLatin1String("group")))
        {
            setHoverRow(row(it));
        }
        else
        {
            setHoverRow(-1);
        }
        event->acceptProposedAction();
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

        QString srcList, srcTask;
        if (decodeReminderMime(event->mimeData(), srcList, srcTask))
        {
            if (it && it->data(Qt::UserRole).toString() == QLatin1String("list"))
            {
                const QString dstList = it->data(Qt::UserRole + 1).toString();
                if (onDropTaskOnList) onDropTaskOnList(srcList, srcTask, dstList);
                event->acceptProposedAction();
                return;
            }
            event->ignore();
            return;
        }

        QString draggedList;
        if (decodeListMime(event->mimeData(), draggedList))
        {
            if (!it)
            {
                if (onUngroupList) onUngroupList(draggedList);
                event->acceptProposedAction();
                return;
            }
            const QString kind = it->data(Qt::UserRole).toString();
            const QString dstId = it->data(Qt::UserRole + 1).toString();
            if (kind == QLatin1String("group"))
            {
                if (onDropListOnGroup) onDropListOnGroup(draggedList, dstId);
                event->acceptProposedAction();
                return;
            }
            if (kind == QLatin1String("list") && dstId != draggedList)
            {
                if (onDropListOnList) onDropListOnList(draggedList, dstId);
                event->acceptProposedAction();
                return;
            }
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
    QPoint m_dragStart;
    QListWidgetItem* m_dragCandidate = nullptr;
    int m_hoverRow = -1;
};

// --- RemindersWindow implementation ---

RemindersWindow::RemindersWindow(QWidget* parent)
    : QMainWindow(parent), m_client(this), m_store(RemindersStoreUtil::loadStore()),
      m_themeEngine(this), m_theme(m_themeEngine.spec()),
      m_accentHex(m_theme.accent.isValid() ? m_theme.accent.name(QColor::HexRgb) : resolveMavernixAccentHex())
{
    setWindowTitle(QStringLiteral("Reminders"));
    setMinimumSize(780, 520);
    MavernixWindowState::restoreAndAttachWindowState(this, QStringLiteral("mavernix-reminders"),
                                                     QSize(m_store.windowWidth, m_store.windowHeight));
    m_store.windowWidth = width();
    m_store.windowHeight = height();

    setupMenuBar();
    setupUi();
    applyTheme(m_theme);
    syncMenuChecks();

    connect(&m_themeEngine, &FinderThemeEngine::themeChanged, this, &RemindersWindow::applyTheme);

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
        rebuildSidebarLists();
        rebuildTagsSection();
        updateSmartTiles();
        rebuildTasks();
        updateActionStates();
        if (m_inspectorPanel && m_inspectorPanel->isVisible() &&
            !findTask(m_inspectorListId, m_inspectorTaskId))
        {
            closeInspector();
        }
        m_alertDispatcher.checkAndNotify(m_client.tasks(), m_store);
        if (m_refreshBtn) m_refreshBtn->setVisible(m_client.hasCloudAccount());
        if (m_accountsBtn) m_accountsBtn->setVisible(false);
    });
    connect(&m_client, &RemindersClient::listCreated, this, [this](const QString& listId) {
        m_pendingSelectListId = listId;
        if (!m_hasPendingTemplate)
        {
            return;
        }
        const ListTemplate tpl = m_pendingTemplate;
        m_hasPendingTemplate = false;
        m_pendingTemplate = {};

        auto& lm = mutableListMeta(listId);
        lm.colorHex = tpl.colorHex;
        lm.iconId = tpl.iconId;
        lm.listType = tpl.listType;

        QHash<QString, QString> sectionIdsByName;
        for (const auto& item : tpl.items)
        {
            const QString sName = item.sectionName.trimmed();
            if (!sName.isEmpty() && !sectionIdsByName.contains(sName))
            {
                const QString secId = RemindersStoreUtil::newShortId();
                lm.sections.append({secId, sName, false});
                sectionIdsByName.insert(sName, secId);
            }
        }
        RemindersStoreUtil::saveStore(m_store);

        const int count = tpl.items.size();
        for (int i = 0; i < count; ++i)
        {
            const ListTemplateItem& item = tpl.items[i];
            const QString secId = sectionIdsByName.value(item.sectionName.trimmed());
            const bool flagged = item.flagged;
            const ReminderPriority prio = item.priority;
            const bool isLast = (i == count - 1);
            m_client.createTask(
                listId, item.title, item.notes, QString(), QString(), QString(),
                [this, listId, secId, flagged, prio](const QString& newTaskId) {
                    auto& tm = mutableTaskMeta(listId, newTaskId);
                    tm.sectionId = secId;
                    tm.flagged = flagged;
                    tm.priority = prio;
                    RemindersStoreUtil::saveStore(m_store);
                },
                isLast);
        }
    });
    connect(&m_client, &RemindersClient::taskMovedAcrossLists, this,
            [this](const QString& oldListId, const QString& oldTaskId,
                   const QString& newListId, const QString& newTaskId) {
                const QString oldKey = RemindersStoreUtil::taskKey(oldListId, oldTaskId);
                if (m_store.tasks.contains(oldKey))
                {
                    TaskMeta tm = m_store.tasks.take(oldKey);
                    tm.sectionId.clear();
                    m_store.tasks.insert(RemindersStoreUtil::taskKey(newListId, newTaskId), tm);
                    RemindersStoreUtil::saveStore(m_store);
                }
            });
    connect(&m_client, &RemindersClient::statusChanged, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexRgb)));
        m_statusLabel->setText(msg);
    });
    connect(&m_client, &RemindersClient::errorOccurred, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_statusLabel->setText(msg);
        if (m_refreshBtn) m_refreshBtn->setVisible(m_client.hasCloudAccount());
        if (m_accountsBtn) m_accountsBtn->setVisible(false);
    });
    connect(&m_client, &RemindersClient::loadingChanged, this, [this](bool loading) {
        m_refreshBtn->setEnabled(!loading);
        m_refreshBtn->setText(loading ? QStringLiteral("Syncing\u2026") : QStringLiteral("Refresh"));
    });

    connect(&m_refreshTimer, &QTimer::timeout, &m_client, &RemindersClient::refreshAll);
    applyRefreshInterval();

    m_alertTimer.setInterval(30 * 1000);
    connect(&m_alertTimer, &QTimer::timeout, this,
            [this]() { m_alertDispatcher.checkAndNotify(m_client.tasks(), m_store); });
    m_alertTimer.start();

    m_client.refreshAll();
}

void RemindersWindow::applyRefreshInterval()
{
    m_refreshTimer.stop();
    if (m_store.refreshIntervalMinutes > 0)
    {
        m_refreshTimer.setInterval(m_store.refreshIntervalMinutes * 60 * 1000);
        m_refreshTimer.start();
    }
}

void RemindersWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (!m_isApplyingUi && !isMaximized() && !isFullScreen())
    {
        m_store.windowWidth = width();
        m_store.windowHeight = height();
    }
}

void RemindersWindow::closeEvent(QCloseEvent* event)
{
    saveUiState();
    QMainWindow::closeEvent(event);
}

void RemindersWindow::paintEvent(QPaintEvent* event)
{
    if (!m_theme.windowTexture.isNull())
    {
        QPainter p(this);
        p.drawTiledPixmap(rect(), m_theme.windowTexture);
    }
    QMainWindow::paintEvent(event);
}

void RemindersWindow::saveUiState()
{
    if (!isMaximized() && !isFullScreen())
    {
        m_store.windowWidth = width();
        m_store.windowHeight = height();
    }
    if (m_splitter)
    {
        const auto sizes = m_splitter->sizes();
        if (!sizes.isEmpty() && sizes.first() >= 220)
        {
            m_store.sidebarWidth = sizes.first();
        }
    }
    RemindersStoreUtil::saveStore(m_store);
}

void RemindersWindow::setupMenuBar()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    AppMenuBuilder::addAppMenu(bar, this, {
        QStringLiteral("Reminders"),
        QStringLiteral("Reminders — Manage Google Tasks and Microsoft To Do lists on Mavernix."),
        m_theme.era,
        [this]() { promptPreferences(); },
        {},
        QString(),
    });

    auto* fileMenu = bar->addMenu(QStringLiteral("File"));
    auto* newRemAct = fileMenu->addAction(QStringLiteral("New Reminder"));
    newRemAct->setShortcut(QKeySequence::New);
    connect(newRemAct, &QAction::triggered, this, [this]() { m_quickAddEdit->setFocus(); });

    auto* newListAct = fileMenu->addAction(QStringLiteral("New List\u2026"));
    newListAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    connect(newListAct, &QAction::triggered, this, &RemindersWindow::promptNewList);

    auto* newGroupAct = fileMenu->addAction(QStringLiteral("New Group\u2026"));
    connect(newGroupAct, &QAction::triggered, this, &RemindersWindow::promptNewGroup);

    auto* newSmartAct = fileMenu->addAction(QStringLiteral("New Smart List\u2026"));
    connect(newSmartAct, &QAction::triggered, this, [this]() { promptNewOrEditSmartList(); });

    m_actNewSection = fileMenu->addAction(QStringLiteral("New Section\u2026"));
    connect(m_actNewSection, &QAction::triggered, this, [this]() {
        if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
        {
            promptNewSection(m_selectedListId);
        }
    });

    fileMenu->addSeparator();
    m_actSaveTemplate = fileMenu->addAction(QStringLiteral("Save List as Template\u2026"));
    connect(m_actSaveTemplate, &QAction::triggered, this, [this]() {
        if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
        {
            promptSaveListAsTemplate(m_selectedListId);
        }
    });
    auto* newFromTplAct = fileMenu->addAction(QStringLiteral("New List from Template\u2026"));
    connect(newFromTplAct, &QAction::triggered, this, &RemindersWindow::promptNewListFromTemplate);

    fileMenu->addSeparator();
    auto* refreshAct = fileMenu->addAction(QStringLiteral("Refresh"));
    refreshAct->setShortcut(QKeySequence::Refresh);
    connect(refreshAct, &QAction::triggered, &m_client, &RemindersClient::refreshAll);

    fileMenu->addSeparator();
    auto* closeAct = fileMenu->addAction(QStringLiteral("Close Window"));
    closeAct->setShortcut(QKeySequence::Close);
    connect(closeAct, &QAction::triggered, this, &QWidget::close);

    auto* editMenu = bar->addMenu(QStringLiteral("Edit"));
    m_actEditTask = editMenu->addAction(QStringLiteral("Edit Reminder\u2026"));
    m_actEditTask->setShortcut(QKeySequence(QStringLiteral("Ctrl+I")));
    connect(m_actEditTask, &QAction::triggered, this, [this]() {
        if (const auto* t = findTask(m_selectedTaskListId, m_selectedTaskId)) openEditDialog(*t);
    });

    m_actFlagTask = editMenu->addAction(QStringLiteral("Toggle Flag"));
    m_actFlagTask->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    connect(m_actFlagTask, &QAction::triggered, this, [this]() {
        if (!m_selectedTaskId.isEmpty()) toggleFlag(m_selectedTaskListId, m_selectedTaskId);
    });

    m_actCompleteTask = editMenu->addAction(QStringLiteral("Mark Completed / Incomplete"));
    m_actCompleteTask->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
    connect(m_actCompleteTask, &QAction::triggered, this, [this]() {
        if (const auto* t = findTask(m_selectedTaskListId, m_selectedTaskId))
        {
            handleTaskCompletionToggle(t->listId, t->id, !t->completed);
        }
    });

    m_actDeleteTask = editMenu->addAction(QStringLiteral("Delete Reminder"));
    m_actDeleteTask->setShortcut(QKeySequence::Delete);
    connect(m_actDeleteTask, &QAction::triggered, this, [this]() {
        if (const auto* t = findTask(m_selectedTaskListId, m_selectedTaskId))
        {
            if (askPlainQuestion(this, QStringLiteral("Delete Reminder"),
                                 QStringLiteral("Delete \u201C%1\u201D?").arg(t->title)) == QMessageBox::Yes)
            {
                m_client.deleteTask(t->listId, t->id);
            }
        }
    });

    editMenu->addSeparator();
    auto* findAct = editMenu->addAction(QStringLiteral("Find\u2026"));
    findAct->setShortcut(QKeySequence::Find);
    connect(findAct, &QAction::triggered, this, [this]() {
        m_searchEdit->setFocus();
        m_searchEdit->selectAll();
    });

    auto* viewMenu = bar->addMenu(QStringLiteral("View"));
    m_actShowSidebar = viewMenu->addAction(QStringLiteral("Show Sidebar"));
    m_actShowSidebar->setCheckable(true);
    m_actShowSidebar->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+S")));
    connect(m_actShowSidebar, &QAction::triggered, this, &RemindersWindow::toggleSidebar);

    viewMenu->addSeparator();
    auto* layoutGroup = new QActionGroup(this);
    m_actViewList = viewMenu->addAction(QStringLiteral("as List"));
    m_actViewList->setCheckable(true);
    m_actViewList->setShortcut(QKeySequence(QStringLiteral("Ctrl+1")));
    m_actViewColumns = viewMenu->addAction(QStringLiteral("as Columns"));
    m_actViewColumns->setCheckable(true);
    m_actViewColumns->setShortcut(QKeySequence(QStringLiteral("Ctrl+2")));
    layoutGroup->addAction(m_actViewList);
    layoutGroup->addAction(m_actViewColumns);
    connect(m_actViewList, &QAction::triggered, this, [this]() { setActiveLayout(ReminderViewLayout::List); });
    connect(m_actViewColumns, &QAction::triggered, this, [this]() { setActiveLayout(ReminderViewLayout::Columns); });

    viewMenu->addSeparator();
    m_actShowCompleted = viewMenu->addAction(QStringLiteral("Show Completed"));
    m_actShowCompleted->setCheckable(true);
    connect(m_actShowCompleted, &QAction::triggered, this, &RemindersWindow::toggleShowCompleted);

    auto* clearAct = viewMenu->addAction(QStringLiteral("Clear Completed\u2026"));
    connect(clearAct, &QAction::triggered, this, &RemindersWindow::clearCompletedInView);

    viewMenu->addSeparator();
    auto* tilesMenu = viewMenu->addMenu(QStringLiteral("Smart Lists"));
    auto addTileToggle = [this, tilesMenu](const QString& label, bool* flag) {
        auto* act = tilesMenu->addAction(label);
        act->setCheckable(true);
        connect(act, &QAction::toggled, this, [this, flag](bool on) {
            if (m_isApplyingUi) return;
            *flag = on;
            RemindersStoreUtil::saveStore(m_store);
            updateSmartTiles();
        });
        return act;
    };
    m_actShowTodayTile = addTileToggle(QStringLiteral("Today"), &m_store.showTodayTile);
    m_actShowScheduledTile = addTileToggle(QStringLiteral("Scheduled"), &m_store.showScheduledTile);
    m_actShowAllTile = addTileToggle(QStringLiteral("All"), &m_store.showAllTile);
    m_actShowFlaggedTile = addTileToggle(QStringLiteral("Flagged"), &m_store.showFlaggedTile);
    m_actShowCompletedTile = addTileToggle(QStringLiteral("Completed"), &m_store.showCompletedTile);

    updateActionStates();

    AppMenuBuilder::addHelpMenu(bar, this, QStringLiteral("Reminders"),
                                QStringLiteral("Use Cmd+N to add a reminder and Cmd+Shift+N to create a new list."));
}

void RemindersWindow::setupUi()
{
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    // --- Left sidebar ---
    m_sidebar = new QWidget(m_splitter);
    m_sidebar->setObjectName(QStringLiteral("remSidebarHost"));
    m_sidebar->setMinimumWidth(220);
    m_sidebar->setMaximumWidth(360);
    auto* hostOuter = new QVBoxLayout(m_sidebar);
    hostOuter->setContentsMargins(0, 0, 0, 0);
    hostOuter->setSpacing(0);
    auto* sideCard = new QFrame(m_sidebar);
    sideCard->setObjectName(QStringLiteral("remSidebarCard"));
    sideCard->setFrameShape(QFrame::NoFrame);
    hostOuter->addWidget(sideCard);
    auto* sideOuter = new QVBoxLayout(sideCard);
    sideOuter->setContentsMargins(0, 0, 0, 0);
    sideOuter->setSpacing(0);

    auto* sbTrafficRow = new QWidget(sideCard);
    sbTrafficRow->setObjectName(QStringLiteral("unifiedSidebarTrafficRow"));
    auto* sbTrLay = new QHBoxLayout(sbTrafficRow);
    sbTrLay->setContentsMargins(10, 8, 8, 2);
    sbTrLay->setSpacing(0);
    auto* remSbLights = new UnifiedChrome::TrafficLightsWidget(sbTrafficRow);
    remSbLights->setObjectName(QStringLiteral("unifiedSidebarTrafficLights"));
    sbTrLay->addWidget(remSbLights);
    sbTrLay->addStretch(1);
    sbTrafficRow->setVisible(false);
    sideOuter->addWidget(sbTrafficRow);
    new UnifiedChrome::UnifiedTitleDragFilter(sbTrafficRow, this);

    m_sidebarScroll = new QScrollArea(sideCard);
    m_sidebarScroll->setWidgetResizable(true);
    m_sidebarScroll->setFrameShape(QFrame::NoFrame);
    m_sidebarScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* sideContent = new QWidget(m_sidebarScroll);
    auto* sideLayout = new QVBoxLayout(sideContent);
    sideLayout->setContentsMargins(10, 10, 10, 8);
    sideLayout->setSpacing(8);

    // Smart Lists 2-column grid
    m_smartGrid = new QGridLayout();
    m_smartGrid->setSpacing(7);
    m_todayTile = new SmartTileButton(QStringLiteral("Today"), QStringLiteral("calendar"), QColor(0x0a, 0x84, 0xff), sideContent);
    m_scheduledTile = new SmartTileButton(QStringLiteral("Scheduled"), QStringLiteral("calendar"), QColor(0xff, 0x45, 0x3a), sideContent);
    m_allTile = new SmartTileButton(QStringLiteral("All"), QStringLiteral("inbox"), QColor(0x52, 0x52, 0x58), sideContent);
    m_flaggedTile = new SmartTileButton(QStringLiteral("Flagged"), QStringLiteral("flag"), QColor(0xff, 0x9f, 0x0a), sideContent);
    m_completedTile = new SmartTileButton(QStringLiteral("Completed"), QStringLiteral("check"), QColor(0x6e, 0x6e, 0x73), sideContent);

    connect(m_todayTile, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::Today); });
    connect(m_scheduledTile, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::Scheduled); });
    connect(m_allTile, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::All); });
    connect(m_flaggedTile, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::Flagged); });
    connect(m_completedTile, &QPushButton::clicked, this, [this]() { selectSmartFilter(SmartFilter::Completed); });
    sideLayout->addLayout(m_smartGrid);

    // Pinned lists
    m_pinnedHeading = new QLabel(QStringLiteral("PINNED"), sideContent);
    m_pinnedHeading->setVisible(false);
    sideLayout->addWidget(m_pinnedHeading);

    m_pinnedListsWidget = new RemindersSidebarListWidget(sideContent);
    m_pinnedListsWidget->setFrameShape(QFrame::NoFrame);
    m_pinnedListsWidget->setVisible(false);
    m_pinnedListsWidget->setIconSize(QSize(22, 22));
    m_pinnedListsWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    m_pinnedListsWidget->onDropTaskOnList = [this](const QString& srcList, const QString& srcTask,
                                                   const QString& dstList) {
        QTimer::singleShot(0, this, [this, srcList, srcTask, dstList]() {
            m_client.moveTaskToList(srcList, srcTask, dstList);
        });
    };
    m_pinnedListsWidget->onDropListOnGroup = [this](const QString& listId, const QString& groupId) {
        QTimer::singleShot(0, this, [this, listId, groupId]() {
            handleDropListOnGroup(listId, groupId);
        });
    };
    m_pinnedListsWidget->onDropListOnList = [this](const QString& draggedListId, const QString& targetListId) {
        QTimer::singleShot(0, this, [this, draggedListId, targetListId]() {
            handleDropListOnList(draggedListId, targetListId);
        });
    };
    m_pinnedListsWidget->onUngroupList = [this](const QString& listId) {
        QTimer::singleShot(0, this, [this, listId]() {
            handleUngroupList(listId);
        });
    };
    connect(m_pinnedListsWidget, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString kind = item->data(Qt::UserRole).toString();
        const QString id = item->data(Qt::UserRole + 1).toString();
        if (kind == QLatin1String("list")) selectCustomList(id);
    });
    connect(m_pinnedListsWidget, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_pinnedListsWidget->itemAt(pos);
        if (!item) return;
        const QString id = item->data(Qt::UserRole + 1).toString();
        for (const auto& l : m_client.lists())
        {
            if (l.id == id)
            {
                showListContextMenu(l, m_pinnedListsWidget->viewport()->mapToGlobal(pos));
                break;
            }
        }
    });
    sideLayout->addWidget(m_pinnedListsWidget);

    // My Lists + Groups + Custom Smart Lists
    m_listsHeading = new QLabel(QStringLiteral("MY LISTS"), sideContent);
    sideLayout->addWidget(m_listsHeading);

    m_listsWidget = new RemindersSidebarListWidget(sideContent);
    m_listsWidget->setFrameShape(QFrame::NoFrame);
    m_listsWidget->setIconSize(QSize(22, 22));
    m_listsWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listsWidget->setTextElideMode(Qt::ElideRight);
    m_listsWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    m_listsWidget->onDropTaskOnList = [this](const QString& srcList, const QString& srcTask,
                                             const QString& dstList) {
        QTimer::singleShot(0, this, [this, srcList, srcTask, dstList]() {
            m_client.moveTaskToList(srcList, srcTask, dstList);
        });
    };
    m_listsWidget->onDropListOnGroup = [this](const QString& listId, const QString& groupId) {
        QTimer::singleShot(0, this, [this, listId, groupId]() {
            handleDropListOnGroup(listId, groupId);
        });
    };
    m_listsWidget->onDropListOnList = [this](const QString& draggedListId, const QString& targetListId) {
        QTimer::singleShot(0, this, [this, draggedListId, targetListId]() {
            handleDropListOnList(draggedListId, targetListId);
        });
    };
    m_listsWidget->onUngroupList = [this](const QString& listId) {
        QTimer::singleShot(0, this, [this, listId]() {
            handleUngroupList(listId);
        });
    };
    connect(m_listsWidget, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString kind = item->data(Qt::UserRole).toString();
        const QString id = item->data(Qt::UserRole + 1).toString();
        if (kind == QLatin1String("list"))
        {
            selectCustomList(id);
        }
        else if (kind == QLatin1String("smart"))
        {
            selectCustomSmartList(id);
        }
        else if (kind == QLatin1String("group"))
        {
            for (auto& g : m_store.groups)
            {
                if (g.id == id)
                {
                    g.collapsed = !g.collapsed;
                    RemindersStoreUtil::saveStore(m_store);
                    rebuildSidebarLists();
                    break;
                }
            }
        }
    });
    connect(m_listsWidget, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_listsWidget->itemAt(pos);
        if (!item) return;
        const QString kind = item->data(Qt::UserRole).toString();
        const QString id = item->data(Qt::UserRole + 1).toString();
        const QPoint gp = m_listsWidget->viewport()->mapToGlobal(pos);
        if (kind == QLatin1String("list"))
        {
            for (const auto& l : m_client.lists())
            {
                if (l.id == id)
                {
                    showListContextMenu(l, gp);
                    break;
                }
            }
        }
        else if (kind == QLatin1String("group"))
        {
            for (const auto& g : m_store.groups)
            {
                if (g.id == id)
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
    sideLayout->addWidget(m_listsWidget, 1);

    // Tags browser
    m_tagsHeading = new QLabel(QStringLiteral("TAGS"), sideContent);
    sideLayout->addWidget(m_tagsHeading);
    m_tagsContainer = new QWidget(sideContent);
    m_tagsGrid = new QGridLayout(m_tagsContainer);
    m_tagsGrid->setContentsMargins(0, 0, 0, 0);
    m_tagsGrid->setSpacing(4);
    sideLayout->addWidget(m_tagsContainer);

    m_sidebarScroll->setWidget(sideContent);
    sideOuter->addWidget(m_sidebarScroll, 1);

    auto* footer = new QFrame(m_sidebar);
    auto* footLay = new QHBoxLayout(footer);
    footLay->setContentsMargins(10, 6, 10, 6);
    m_addListBtn = new QPushButton(QStringLiteral("+ Add List"), footer);
    m_addListBtn->setFlat(true);
    connect(m_addListBtn, &QPushButton::clicked, this, &RemindersWindow::promptNewList);
    footLay->addWidget(m_addListBtn);
    footLay->addStretch();
    sideOuter->addWidget(footer);

    // --- Right content pane ---
    auto* mainPane = new QWidget(m_splitter);
    mainPane->setObjectName(QStringLiteral("remMainPane"));
    auto* mainLayout = new QVBoxLayout(mainPane);
    mainLayout->setContentsMargins(0, 0, 0, 6);
    mainLayout->setSpacing(0);

    // Row 1: Toolbar
    m_toolbar = new QFrame(mainPane);
    auto* tb = new QHBoxLayout(m_toolbar);
    tb->setContentsMargins(12, 8, 12, 8);
    tb->setSpacing(6);
    auto* remLights = new UnifiedChrome::TrafficLightsWidget(m_toolbar);
    remLights->setObjectName(QStringLiteral("unifiedToolbarTrafficLights"));
    tb->addWidget(remLights);
    new UnifiedChrome::UnifiedTitleDragFilter(m_toolbar, this);

    m_sidebarToggleBtn = new QToolButton(m_toolbar);
    m_sidebarToggleBtn->setText(QStringLiteral("Sidebar"));
    m_sidebarToggleBtn->setCheckable(true);
    m_sidebarToggleBtn->setChecked(m_store.showSidebar);
    connect(m_sidebarToggleBtn, &QToolButton::clicked, this, &RemindersWindow::toggleSidebar);
    tb->addWidget(m_sidebarToggleBtn);

    m_newReminderBtn = new QPushButton(QStringLiteral("+"), m_toolbar);
    m_newReminderBtn->setObjectName(QStringLiteral("remIconBtn"));
    m_newReminderBtn->setFixedSize(28, 26);
    m_newReminderBtn->setToolTip(QStringLiteral("New Reminder (Ctrl+N)"));
    connect(m_newReminderBtn, &QPushButton::clicked, this, [this]() { m_quickAddEdit->setFocus(); });
    tb->addWidget(m_newReminderBtn);

    m_newSectionBtn = new QPushButton(QStringLiteral("+ Section"), m_toolbar);
    m_newSectionBtn->setVisible(false);
    connect(m_newSectionBtn, &QPushButton::clicked, this, [this]() {
        if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
        {
            promptNewSection(m_selectedListId);
        }
    });
    tb->addWidget(m_newSectionBtn);

    tb->addStretch();

    m_viewSegFrame = new QFrame(m_toolbar);
    auto* segLay = new QHBoxLayout(m_viewSegFrame);
    segLay->setContentsMargins(2, 2, 2, 2);
    segLay->setSpacing(2);
    m_listViewBtn = new QPushButton(QStringLiteral("List"), m_viewSegFrame);
    m_colViewBtn = new QPushButton(QStringLiteral("Columns"), m_viewSegFrame);
    connect(m_listViewBtn, &QPushButton::clicked, this, [this]() { setActiveLayout(ReminderViewLayout::List); });
    connect(m_colViewBtn, &QPushButton::clicked, this, [this]() { setActiveLayout(ReminderViewLayout::Columns); });
    segLay->addWidget(m_listViewBtn);
    segLay->addWidget(m_colViewBtn);
    tb->addWidget(m_viewSegFrame);

    m_sortCombo = new QComboBox(m_toolbar);
    m_sortCombo->addItem(QStringLiteral("Sort: Manual"), static_cast<int>(ReminderSortMode::Manual));
    m_sortCombo->addItem(QStringLiteral("Sort: Due Date"), static_cast<int>(ReminderSortMode::DueDate));
    m_sortCombo->addItem(QStringLiteral("Sort: Priority"), static_cast<int>(ReminderSortMode::Priority));
    m_sortCombo->addItem(QStringLiteral("Sort: Title"), static_cast<int>(ReminderSortMode::Title));
    connect(m_sortCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (m_isApplyingUi || idx < 0) return;
        setActiveSortMode(static_cast<ReminderSortMode>(m_sortCombo->itemData(idx).toInt()));
    });
    tb->addWidget(m_sortCombo);

    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), m_toolbar);
    m_refreshBtn->setVisible(m_client.hasCloudAccount());
    connect(m_refreshBtn, &QPushButton::clicked, &m_client, &RemindersClient::refreshAll);
    tb->addWidget(m_refreshBtn);

    m_searchEdit = new QLineEdit(m_toolbar);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumWidth(90);
    m_searchEdit->setMaximumWidth(170);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &RemindersWindow::rebuildTasks);
    tb->addWidget(m_searchEdit);

    mainLayout->addWidget(m_toolbar);

    // Row 2: Big list title + count + Completed • Clear / Show
    m_headerFrame = new QFrame(mainPane);
    auto* headCol = new QVBoxLayout(m_headerFrame);
    headCol->setContentsMargins(18, 12, 18, 8);
    headCol->setSpacing(4);

    auto* titleRow = new QHBoxLayout();
    m_headerTitle = new QLabel(QStringLiteral("Today"), m_headerFrame);
    m_headerTitle->setTextFormat(Qt::PlainText);
    titleRow->addWidget(m_headerTitle);
    titleRow->addStretch();
    m_headerCount = new QLabel(QStringLiteral("0"), m_headerFrame);
    m_headerCount->setTextFormat(Qt::PlainText);
    titleRow->addWidget(m_headerCount);
    headCol->addLayout(titleRow);

    auto* metaRow = new QHBoxLayout();
    m_completedMetaLabel = new QLabel(QStringLiteral("0 Completed"), m_headerFrame);
    m_completedMetaLabel->setTextFormat(Qt::PlainText);
    metaRow->addWidget(m_completedMetaLabel);

    m_clearCompletedBtn = new QPushButton(QStringLiteral("\u2022  Clear"), m_headerFrame);
    m_clearCompletedBtn->setFlat(true);
    connect(m_clearCompletedBtn, &QPushButton::clicked, this, &RemindersWindow::clearCompletedInView);
    metaRow->addWidget(m_clearCompletedBtn);
    metaRow->addStretch();

    m_toggleCompletedBtn = new QPushButton(QStringLiteral("Show"), m_headerFrame);
    m_toggleCompletedBtn->setFlat(true);
    connect(m_toggleCompletedBtn, &QPushButton::clicked, this, &RemindersWindow::toggleShowCompleted);
    metaRow->addWidget(m_toggleCompletedBtn);
    headCol->addLayout(metaRow);
    mainLayout->addWidget(m_headerFrame);

    // Quick-add row
    auto* addWrap = new QWidget(mainPane);
    addWrap->setObjectName(QStringLiteral("remQuickAddBar"));
    auto* addBar = new QHBoxLayout(addWrap);
    addBar->setContentsMargins(18, 6, 18, 6);
    addBar->setSpacing(8);
    m_quickAddEdit = new QLineEdit(addWrap);
    m_quickAddEdit->setPlaceholderText(QStringLiteral("Add a reminder\u2026"));
    connect(m_quickAddEdit, &QLineEdit::returnPressed, this, &RemindersWindow::submitQuickAdd);
    addBar->addWidget(m_quickAddEdit, 1);

    m_quickDueCombo = new QComboBox(addWrap);
    m_quickDueCombo->addItems({QStringLiteral("No Date"), QStringLiteral("Today"), QStringLiteral("Tomorrow"),
                               QStringLiteral("Next Week")});
    m_quickDueCombo->setCurrentIndex(1);
    addBar->addWidget(m_quickDueCombo);

    m_quickAddBtn = new QPushButton(QStringLiteral("Add"), addWrap);
    connect(m_quickAddBtn, &QPushButton::clicked, this, &RemindersWindow::submitQuickAdd);
    addBar->addWidget(m_quickAddBtn);
    mainLayout->addWidget(addWrap);

    // View stack: Page 0 = List View, Page 1 = Column (Kanban) Board
    m_viewStack = new QStackedWidget(mainPane);

    m_tasksWidget = new RemindersTaskListWidget(m_viewStack);
    m_tasksWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tasksWidget->setFrameShape(QFrame::NoFrame);
    m_tasksWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tasksWidget->onDropReorderTask = [this](const QString& srcList, const QString& srcTask,
                                              const QString& dstList, const QString& dstTask, bool after) {
        QTimer::singleShot(0, this, [this, srcList, srcTask, dstList, dstTask, after]() {
            reorderTaskRelative(srcList, srcTask, dstList, dstTask, after);
        });
    };
    m_tasksWidget->onDropNestTask = [this](const QString& srcList, const QString& srcTask,
                                           const QString& dstList, const QString& dstTask) {
        QTimer::singleShot(0, this, [this, srcList, srcTask, dstList, dstTask]() {
            nestTaskUnder(srcList, srcTask, dstList, dstTask);
        });
    };
    m_tasksWidget->onDropOnSection = [this](const QString& srcList, const QString& srcTask,
                                            const QString& sectionId) {
        QTimer::singleShot(0, this, [this, srcList, srcTask, sectionId]() {
            if (m_filter == SmartFilter::CustomList && srcList == m_selectedListId)
            {
                assignTaskSection(srcList, srcTask, sectionId);
            }
        });
    };
    connect(m_tasksWidget, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item || item->data(Qt::UserRole).toString() != QLatin1String("task")) return;
        m_selectedTaskListId = item->data(Qt::UserRole + 1).toString();
        m_selectedTaskId = item->data(Qt::UserRole + 2).toString();
        updateActionStates();
    });
    connect(m_tasksWidget, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item || item->data(Qt::UserRole).toString() != QLatin1String("task")) return;
        if (const auto* t = findTask(item->data(Qt::UserRole + 1).toString(), item->data(Qt::UserRole + 2).toString()))
        {
            openEditDialog(*t);
        }
    });
    connect(m_tasksWidget, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_tasksWidget->itemAt(pos);
        if (!item) return;
        const QString kind = item->data(Qt::UserRole).toString();
        const QPoint gp = m_tasksWidget->viewport()->mapToGlobal(pos);
        if (kind == QLatin1String("task"))
        {
            if (const auto* t = findTask(item->data(Qt::UserRole + 1).toString(), item->data(Qt::UserRole + 2).toString()))
            {
                m_selectedTaskListId = t->listId;
                m_selectedTaskId = t->id;
                updateActionStates();
                showTaskContextMenu(*t, gp);
            }
        }
        else if (kind == QLatin1String("section") && m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
        {
            const QString secId = item->data(Qt::UserRole + 1).toString();
            const bool isManual = item->data(Qt::UserRole + 2).toBool();
            if (isManual && !secId.isEmpty())
            {
                showSectionContextMenu(m_selectedListId, secId, gp);
            }
        }
    });
    m_viewStack->addWidget(m_tasksWidget);

    m_boardScroll = new QScrollArea(m_viewStack);
    m_boardScroll->setFrameShape(QFrame::NoFrame);
    m_boardScroll->setWidgetResizable(true);
    m_boardScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_boardScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_boardContainer = new QWidget(m_boardScroll);
    m_boardContainer->setObjectName(QStringLiteral("remBoardContainer"));
    m_boardLayout = new QHBoxLayout(m_boardContainer);
    m_boardLayout->setContentsMargins(16, 12, 16, 12);
    m_boardLayout->setSpacing(12);
    m_boardLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_boardScroll->setWidget(m_boardContainer);
    m_viewStack->addWidget(m_boardScroll);

    mainLayout->addWidget(m_viewStack, 1);

    m_statusLabel = new QLabel(QStringLiteral("Loading\u2026"), mainPane);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setContentsMargins(18, 4, 18, 0);
    mainLayout->addWidget(m_statusLabel);

    setupInspectorPanel();

    m_splitter->addWidget(m_sidebar);
    m_splitter->addWidget(mainPane);
    m_splitter->addWidget(m_inspectorPanel);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setStretchFactor(2, 0);
    m_splitter->setSizes({m_store.sidebarWidth, qMax(540, m_store.windowWidth - m_store.sidebarWidth), 0});
    m_sidebar->setVisible(m_store.showSidebar);

    setCentralWidget(m_splitter);
    updateSmartTiles();
}

void RemindersWindow::setupInspectorPanel()
{
    m_inspectorPanel = new QFrame(m_splitter);
    m_inspectorPanel->setMinimumWidth(280);
    m_inspectorPanel->setMaximumWidth(360);
    m_inspectorPanel->setVisible(false);

    auto* outer = new QVBoxLayout(m_inspectorPanel);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // Header
    auto* hdr = new QHBoxLayout();
    hdr->setContentsMargins(14, 10, 10, 8);
    m_inspHeaderLabel = new QLabel(QStringLiteral("Details"), m_inspectorPanel);
    m_inspHeaderLabel->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 700; background: transparent; border: none;"));
    hdr->addWidget(m_inspHeaderLabel);
    hdr->addStretch();
    auto* closeBtn = new QPushButton(QStringLiteral("\u2715"), m_inspectorPanel);
    closeBtn->setFlat(true);
    closeBtn->setFixedSize(24, 24);
    closeBtn->setToolTip(QStringLiteral("Close Inspector"));
    connect(closeBtn, &QPushButton::clicked, this, &RemindersWindow::closeInspector);
    hdr->addWidget(closeBtn);
    outer->addLayout(hdr);

    // Scrollable body
    auto* scroll = new QScrollArea(m_inspectorPanel);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));

    auto* body = new QWidget(scroll);
    body->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* col = new QVBoxLayout(body);
    col->setContentsMargins(14, 4, 14, 10);
    col->setSpacing(8);

    auto addSectionLabel = [body, col](const QString& text) {
        auto* lbl = new QLabel(text, body);
        lbl->setObjectName(QStringLiteral("inspSectionLbl"));
        col->addSpacing(4);
        col->addWidget(lbl);
    };

    m_inspTitleEdit = new QLineEdit(body);
    m_inspTitleEdit->setPlaceholderText(QStringLiteral("Reminder title"));
    col->addWidget(m_inspTitleEdit);

    m_inspNotesEdit = new QPlainTextEdit(body);
    m_inspNotesEdit->setPlaceholderText(QStringLiteral("Notes"));
    m_inspNotesEdit->setMaximumHeight(76);
    col->addWidget(m_inspNotesEdit);

    auto* urlRow = new QHBoxLayout();
    urlRow->setSpacing(6);
    m_inspUrlEdit = new QLineEdit(body);
    m_inspUrlEdit->setPlaceholderText(QStringLiteral("https://\u2026"));
    m_inspOpenUrlBtn = new QPushButton(QStringLiteral("Open"), body);
    m_inspOpenUrlBtn->setEnabled(false);
    connect(m_inspUrlEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_inspOpenUrlBtn->setEnabled(RemindersStoreUtil::isSafeReminderUrl(text));
    });
    connect(m_inspOpenUrlBtn, &QPushButton::clicked, this, [this]() {
        const QString url = m_inspUrlEdit->text().trimmed();
        if (RemindersStoreUtil::isSafeReminderUrl(url))
        {
            QDesktopServices::openUrl(QUrl(url, QUrl::StrictMode));
        }
    });
    urlRow->addWidget(m_inspUrlEdit, 1);
    urlRow->addWidget(m_inspOpenUrlBtn);
    col->addLayout(urlRow);

    addSectionLabel(QStringLiteral("DATE & TIME"));
    auto* dateForm = new QFormLayout();
    dateForm->setContentsMargins(0, 0, 0, 0);
    dateForm->setSpacing(6);

    auto* dateRow = new QHBoxLayout();
    m_inspHasDateCheck = new QCheckBox(QStringLiteral("Date"), body);
    m_inspDateEdit = new QDateEdit(body);
    m_inspDateEdit->setCalendarPopup(true);
    dateRow->addWidget(m_inspHasDateCheck);
    dateRow->addWidget(m_inspDateEdit, 1);
    col->addLayout(dateRow);

    auto* timeRow = new QHBoxLayout();
    m_inspHasTimeCheck = new QCheckBox(QStringLiteral("Time"), body);
    m_inspTimeEdit = new QTimeEdit(body);
    m_inspTimeEdit->setDisplayFormat(QStringLiteral("HH:mm"));
    timeRow->addWidget(m_inspHasTimeCheck);
    timeRow->addWidget(m_inspTimeEdit, 1);
    col->addLayout(timeRow);

    m_inspRepeatCombo = new QComboBox(body);
    m_inspRepeatCombo->addItem(QStringLiteral("Never"), static_cast<int>(ReminderRepeat::Never));
    m_inspRepeatCombo->addItem(QStringLiteral("Daily"), static_cast<int>(ReminderRepeat::Daily));
    m_inspRepeatCombo->addItem(QStringLiteral("Weekly"), static_cast<int>(ReminderRepeat::Weekly));
    m_inspRepeatCombo->addItem(QStringLiteral("Monthly"), static_cast<int>(ReminderRepeat::Monthly));
    m_inspRepeatCombo->addItem(QStringLiteral("Yearly"), static_cast<int>(ReminderRepeat::Yearly));
    dateForm->addRow(QStringLiteral("Repeat:"), m_inspRepeatCombo);

    m_inspEarlyCombo = new QComboBox(body);
    m_inspEarlyCombo->addItem(QStringLiteral("None"), -1);
    m_inspEarlyCombo->addItem(QStringLiteral("At time of reminder"), 0);
    m_inspEarlyCombo->addItem(QStringLiteral("5 minutes before"), 5);
    m_inspEarlyCombo->addItem(QStringLiteral("15 minutes before"), 15);
    m_inspEarlyCombo->addItem(QStringLiteral("30 minutes before"), 30);
    m_inspEarlyCombo->addItem(QStringLiteral("1 hour before"), 60);
    m_inspEarlyCombo->addItem(QStringLiteral("1 day before"), 1440);
    dateForm->addRow(QStringLiteral("Early:"), m_inspEarlyCombo);
    col->addLayout(dateForm);

    auto updateDateEnabled = [this]() {
        const bool hasDate = m_inspHasDateCheck->isChecked();
        const bool hasTime = hasDate && m_inspHasTimeCheck->isChecked();
        m_inspDateEdit->setEnabled(hasDate);
        m_inspHasTimeCheck->setEnabled(hasDate);
        m_inspTimeEdit->setEnabled(hasTime);
        m_inspRepeatCombo->setEnabled(hasDate);
        m_inspEarlyCombo->setEnabled(hasDate);
    };
    connect(m_inspHasDateCheck, &QCheckBox::toggled, this, updateDateEnabled);
    connect(m_inspHasTimeCheck, &QCheckBox::toggled, this, updateDateEnabled);

    addSectionLabel(QStringLiteral("ORGANIZATION"));
    auto* orgForm = new QFormLayout();
    orgForm->setContentsMargins(0, 0, 0, 0);
    orgForm->setSpacing(6);

    m_inspTagsEdit = new QLineEdit(body);
    m_inspTagsEdit->setPlaceholderText(QStringLiteral("work, urgent"));
    orgForm->addRow(QStringLiteral("Tags:"), m_inspTagsEdit);

    m_inspListCombo = new QComboBox(body);
    connect(m_inspListCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_isApplyingUi) return;
        const QString listId = m_inspListCombo->currentData().toString();
        const QString currentSec =
            (listId == m_inspectorListId) ? taskMetaFor(m_inspectorListId, m_inspectorTaskId).sectionId : QString();
        populateInspectorSections(listId, currentSec);
    });
    orgForm->addRow(QStringLiteral("List:"), m_inspListCombo);

    m_inspSectionCombo = new QComboBox(body);
    orgForm->addRow(QStringLiteral("Section:"), m_inspSectionCombo);

    m_inspPriorityCombo = new QComboBox(body);
    m_inspPriorityCombo->addItem(QStringLiteral("None"), static_cast<int>(ReminderPriority::None));
    m_inspPriorityCombo->addItem(QStringLiteral("Low (!)"), static_cast<int>(ReminderPriority::Low));
    m_inspPriorityCombo->addItem(QStringLiteral("Medium (!!)"), static_cast<int>(ReminderPriority::Medium));
    m_inspPriorityCombo->addItem(QStringLiteral("High (!!!)"), static_cast<int>(ReminderPriority::High));
    orgForm->addRow(QStringLiteral("Priority:"), m_inspPriorityCombo);
    col->addLayout(orgForm);

    m_inspFlagCheck = new QCheckBox(QStringLiteral("Flagged"), body);
    col->addWidget(m_inspFlagCheck);
    col->addStretch();

    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

    // Footer buttons
    auto* foot = new QHBoxLayout();
    foot->setContentsMargins(14, 8, 14, 10);
    m_inspDeleteBtn = new QPushButton(QStringLiteral("Delete"), m_inspectorPanel);
    m_inspDeleteBtn->setStyleSheet(QStringLiteral("color: #ff3b30;"));
    connect(m_inspDeleteBtn, &QPushButton::clicked, this, [this]() {
        const auto* t = findTask(m_inspectorListId, m_inspectorTaskId);
        if (!t) return;
        if (askPlainQuestion(this, QStringLiteral("Delete Reminder"),
                             QStringLiteral("Delete \u201C%1\u201D?").arg(t->title)) == QMessageBox::Yes)
        {
            const QString lId = t->listId;
            const QString tId = t->id;
            closeInspector();
            m_client.deleteTask(lId, tId);
        }
    });
    foot->addWidget(m_inspDeleteBtn);
    foot->addStretch();

    m_inspSaveBtn = new QPushButton(QStringLiteral("Save"), m_inspectorPanel);
    connect(m_inspSaveBtn, &QPushButton::clicked, this, &RemindersWindow::saveInspectorChanges);
    foot->addWidget(m_inspSaveBtn);
    outer->addLayout(foot);
}

void RemindersWindow::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    if (qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    UnifiedChrome::configureUnifiedSurface(this, spec);
    const bool showSbLights = spec.unifiedChrome && m_store.showSidebar && (spec.buttonSide == QLatin1String("left"));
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
                                 "QWidget#remMainPane, QWidget#remQuickAddBar { background-color: %9; }"
                                 "QWidget#remMainPane > QLabel { background: transparent; }"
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
                      .arg(isGlass ? 4 : 1)
                      .arg(finderCssColor(spec.contentBg)));

    if (auto* hostOuter = qobject_cast<QVBoxLayout*>(m_sidebar->layout()))
    {
        hostOuter->setContentsMargins(isGlass ? 8 : 0, isGlass ? 8 : 0, isGlass ? 4 : 0, isGlass ? 8 : 0);
    }
    m_sidebar->setStyleSheet(
        QStringLiteral("QWidget#remSidebarHost { background-color: %1; }"
                       "QFrame#remSidebarCard { background-color: %2; border: %3; border-radius: %4px; }"
                       "QWidget { color: %5; }")
            .arg(isGlass ? finderCssColor(spec.contentBg) : QStringLiteral("transparent"),
                 sbBg,
                 isGlass ? QStringLiteral("1px solid %1").arg(divCss) : QStringLiteral("none"))
            .arg(isGlass ? 12 : 0)
            .arg(finderCssColor(spec.sidebarText)));
    const QString sbHeadingQss =
        QStringLiteral("font-size: 11px; font-weight: 700; color: %1; padding-left: 4px; background: transparent;")
            .arg(finderCssColor(spec.sidebarMuted));
    m_pinnedHeading->setStyleSheet(sbHeadingQss);
    m_listsHeading->setStyleSheet(sbHeadingQss);
    m_tagsHeading->setStyleSheet(sbHeadingQss);

    const QString sbListQss =
        QStringLiteral("QListWidget { outline: 0; background: transparent; }"
                       "QListWidget::item { padding: 5px 8px; border-radius: %1px; color: %2; }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128,128,128,0.14); }"
                       "QListWidget::item:selected { background-color: %3; color: %4; }")
            .arg(isGlass ? 8 : 6)
            .arg(finderCssColor(spec.sidebarText), m_accentHex, finderCssColor(spec.highlightText));
    m_pinnedListsWidget->setStyleSheet(sbListQss);
    m_listsWidget->setStyleSheet(sbListQss);
    m_addListBtn->setStyleSheet(
        QStringLiteral("QPushButton { text-align: left; padding: 3px 6px; color: %1; font-weight: 500; border: none; background: transparent; }"
                       "QPushButton:hover { color: %2; }")
            .arg(finderCssColor(spec.sidebarMuted), finderCssColor(spec.sidebarText)));

    const QString tbBg = isGlass
                             ? finderCssColor(spec.contentBg)
                             : QStringLiteral("qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2)")
                                   .arg(finderCssColor(spec.toolbarTop), finderCssColor(spec.toolbarBottom));
    m_toolbar->setStyleSheet(
        QStringLiteral("QFrame { background: %1; border-bottom: %2; }"
                       "QPushButton, QToolButton { background-color: %3; color: %4; border: 1px solid %5; "
                       "border-radius: %6px; padding: 4px 10px; }"
                       "QPushButton#remIconBtn { padding: 0px; min-width: 26px; }"
                       "QPushButton:hover, QToolButton:hover { background-color: %7; }"
                       "QPushButton:checked, QToolButton:checked { background-color: %8; color: %9; border-color: %8; }")
            .arg(tbBg,
                 isGlass ? QStringLiteral("none") : QStringLiteral("1px solid %1").arg(finderCssColor(spec.toolbarBorder)),
                 finderCssColor(spec.buttonBg),
                 finderCssColor(spec.textColor),
                 finderCssColor(spec.buttonBorder))
            .arg(spec.controlRadius)
            .arg(finderCssColor(spec.buttonHover), m_accentHex, finderCssColor(spec.highlightText)));

    m_viewSegFrame->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border: 1px solid %2; border-radius: %3px; }")
            .arg(finderCssColor(spec.searchBg), finderCssColor(spec.buttonBorder))
            .arg(isGlass ? 14 : (spec.controlRadius + 1)));

    m_searchEdit->setStyleSheet(
        QStringLiteral("QLineEdit { background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px; padding: 3px 10px; }")
            .arg(finderCssColor(spec.searchBg), finderCssColor(spec.textColor),
                 finderCssColor(spec.searchBorder))
            .arg(spec.controlRadius));
    m_quickAddEdit->setStyleSheet(
        QStringLiteral("QLineEdit { background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px; padding: 4px 10px; }")
            .arg(finderCssColor(spec.searchBg), finderCssColor(spec.textColor),
                 finderCssColor(spec.searchBorder))
            .arg(spec.controlRadius));
    m_quickAddBtn->setStyleSheet(
        QStringLiteral("QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px; padding: 4px 12px; }"
                       "QPushButton:hover { background-color: %5; }")
            .arg(finderCssColor(spec.buttonBg), finderCssColor(spec.textColor),
                 finderCssColor(spec.buttonBorder))
            .arg(spec.controlRadius)
            .arg(finderCssColor(spec.buttonHover)));

    m_headerFrame->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border-bottom: %2; }")
            .arg(finderCssColor(spec.contentBg),
                 isGlass ? QStringLiteral("none") : QStringLiteral("1px solid %1").arg(divCss)));
    m_tasksWidget->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background-color: %1; }"
                       "QListWidget::item { border-bottom: 1px solid %2; padding: 1px 10px; }"
                       "QListWidget::item:selected { background-color: %3; }")
            .arg(finderCssColor(spec.contentBg),
                 finderCssColor(finderScaledAlpha(spec.divider, 0.7)),
                 finderCssColor(alphaColor(QColor(m_accentHex), spec.dark ? 0.24 : 0.12))));
    m_tasksWidget->setAccentColor(QColor(m_accentHex));
    m_pinnedListsWidget->setAccentColor(QColor(m_accentHex));
    m_listsWidget->setAccentColor(QColor(m_accentHex));

    m_boardScroll->setStyleSheet(QStringLiteral("QScrollArea { background-color: %1; border: none; }")
                                     .arg(finderCssColor(spec.contentBg)));
    m_boardContainer->setStyleSheet(QStringLiteral("QWidget#remBoardContainer { background-color: %1; }").arg(finderCssColor(spec.contentBg)));
    m_completedMetaLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; background: transparent; border: none;")
            .arg(finderCssColor(spec.mutedText)));
    m_clearCompletedBtn->setStyleSheet(
        QStringLiteral("QPushButton { color: %1; font-size: 12px; border: none; background: transparent; padding: 0 4px; }")
            .arg(m_accentHex));
    m_toggleCompletedBtn->setStyleSheet(
        QStringLiteral("QPushButton { color: %1; font-size: 12px; font-weight: 600; border: none; background: transparent; padding: 0 4px; }")
            .arg(m_accentHex));
    m_statusLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; background: transparent;").arg(finderCssColor(spec.mutedText)));

    applyFinderComboPalette(m_sortCombo, spec);
    applyFinderComboPalette(m_quickDueCombo, spec);

    const bool modern = (spec.era == FinderEra::BigSur || spec.era == FinderEra::LiquidGlass);
    if (m_actPrefs)
    {
        m_actPrefs->setText(modern ? QStringLiteral("Settings\u2026") : QStringLiteral("Preferences\u2026"));
    }

    if (m_inspectorPanel)
    {
        m_inspectorPanel->setStyleSheet(
            QStringLiteral("QFrame { background-color: %1; border-left: 1px solid %2; color: %3; }"
                           "QLabel { background: transparent; border: none; color: %3; }"
                           "QLabel#inspSectionLbl { font-size: 11px; font-weight: 700; color: %4; }"
                           "QCheckBox { background: transparent; border: none; color: %3; }"
                           "QLineEdit, QPlainTextEdit, QDateEdit, QTimeEdit { "
                           "background-color: %5; color: %3; border: 1px solid %6; "
                           "border-radius: %7px; padding: 3px 6px; }"
                           "QPushButton { background-color: %8; color: %3; border: 1px solid %6; "
                           "border-radius: %7px; padding: 4px 10px; }"
                           "QPushButton:hover { background-color: %9; }")
                .arg(finderCssColor(spec.sidebarBg),
                     divCss,
                     finderCssColor(spec.textColor),
                     finderCssColor(spec.sidebarMuted),
                     finderCssColor(spec.contentBg),
                     finderCssColor(spec.buttonBorder))
                .arg(isGlass ? 8 : qMin(spec.controlRadius, 6))
                .arg(finderCssColor(spec.buttonBg), finderCssColor(spec.buttonHover)) +
            finderComboStylesheet(spec));
        m_inspSaveBtn->setStyleSheet(
            QStringLiteral("QPushButton { background-color: %1; color: %2; border: none; "
                           "border-radius: %3px; padding: 4px 14px; font-weight: 600; }")
                .arg(m_accentHex, finderCssColor(spec.highlightText))
                .arg(isGlass ? 8 : qMin(spec.controlRadius, 6)));
        m_inspDeleteBtn->setStyleSheet(
            QStringLiteral("QPushButton { color: #ff3b30; background: transparent; border: 1px solid %1; "
                           "border-radius: %2px; padding: 4px 10px; }")
                .arg(finderCssColor(spec.buttonBorder))
                .arg(isGlass ? 8 : qMin(spec.controlRadius, 6)));
        for (QComboBox* c : {m_inspRepeatCombo, m_inspEarlyCombo, m_inspListCombo, m_inspSectionCombo,
                             m_inspPriorityCombo})
        {
            applyFinderComboPalette(c, spec);
        }
    }

    updateSmartTiles();
    rebuildSidebarLists();
    rebuildTagsSection();
    rebuildTasks();
    syncMenuChecks();
    update();
}

void RemindersWindow::syncMenuChecks()
{
    m_isApplyingUi = true;
    m_actShowSidebar->setChecked(m_store.showSidebar);
    m_sidebarToggleBtn->setChecked(m_store.showSidebar);
    const ReminderViewLayout layout = activeLayout();
    m_actViewList->setChecked(layout == ReminderViewLayout::List);
    m_actViewColumns->setChecked(layout == ReminderViewLayout::Columns);
    m_actShowCompleted->setChecked(activeShowCompleted());
    m_actShowTodayTile->setChecked(m_store.showTodayTile);
    m_actShowScheduledTile->setChecked(m_store.showScheduledTile);
    m_actShowAllTile->setChecked(m_store.showAllTile);
    m_actShowFlaggedTile->setChecked(m_store.showFlaggedTile);
    m_actShowCompletedTile->setChecked(m_store.showCompletedTile);

    const ReminderSortMode sort =
        (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
            ? listMetaFor(m_selectedListId).sortMode
            : ReminderSortMode::DueDate;
    m_sortCombo->setCurrentIndex(qMax(0, m_sortCombo->findData(static_cast<int>(sort))));

    const QString activeQss =
        QStringLiteral("QPushButton { background-color: %1; color: %2; border: none; border-radius: %3px; padding: 3px 9px; font-weight: 600; }")
            .arg(m_accentHex, m_theme.highlightText.name(QColor::HexRgb))
            .arg(m_theme.controlRadius);
    const QString inactiveQss =
        QStringLiteral("QPushButton { background: transparent; color: %1; border: none; border-radius: %2px; padding: 3px 9px; }")
            .arg(m_theme.textColor.name(QColor::HexRgb))
            .arg(m_theme.controlRadius);
    m_listViewBtn->setStyleSheet(layout == ReminderViewLayout::List ? activeQss : inactiveQss);
    m_colViewBtn->setStyleSheet(layout == ReminderViewLayout::Columns ? activeQss : inactiveQss);
    const bool isCustomList = (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty());
    const bool canHaveSections = isCustomList && listMetaFor(m_selectedListId).listType == ReminderListType::Standard;
    m_newSectionBtn->setVisible(canHaveSections);
    if (m_actNewSection) m_actNewSection->setEnabled(canHaveSections);
    if (m_actSaveTemplate) m_actSaveTemplate->setEnabled(isCustomList);
    m_viewStack->setCurrentIndex(layout == ReminderViewLayout::Columns ? 1 : 0);
    m_isApplyingUi = false;
}

ListMeta RemindersWindow::listMetaFor(const QString& listId) const
{
    return m_store.lists.value(listId);
}

ListMeta& RemindersWindow::mutableListMeta(const QString& listId)
{
    return m_store.lists[listId];
}

TaskMeta RemindersWindow::taskMetaFor(const QString& listId, const QString& taskId) const
{
    return m_store.tasks.value(RemindersStoreUtil::taskKey(listId, taskId));
}

TaskMeta& RemindersWindow::mutableTaskMeta(const QString& listId, const QString& taskId)
{
    return m_store.tasks[RemindersStoreUtil::taskKey(listId, taskId)];
}

const RemindersApiUtil::Task* RemindersWindow::findTask(const QString& listId, const QString& taskId) const
{
    for (const auto& t : m_client.tasks())
    {
        if (t.listId == listId && t.id == taskId) return &t;
    }
    return nullptr;
}

bool RemindersWindow::activeShowCompleted() const
{
    if (m_filter == SmartFilter::Completed) return true;
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        return listMetaFor(m_selectedListId).showCompleted;
    }
    return m_globalShowCompleted;
}

void RemindersWindow::selectSmartFilter(SmartFilter filter)
{
    m_filter = filter;
    {
        const QSignalBlocker b1(m_listsWidget);
        const QSignalBlocker b2(m_pinnedListsWidget);
        m_listsWidget->clearSelection();
        m_pinnedListsWidget->clearSelection();
    }
    if (filter == SmartFilter::Today) m_quickDueCombo->setCurrentIndex(1);
    else if (filter == SmartFilter::Scheduled) m_quickDueCombo->setCurrentIndex(2);
    syncMenuChecks();
    updateSmartTiles();
    rebuildTagsSection();
    rebuildTasks();
}

void RemindersWindow::selectCustomList(const QString& listId)
{
    m_selectedListId = listId;
    m_filter = SmartFilter::CustomList;
    syncMenuChecks();
    updateSmartTiles();
    rebuildSidebarLists();
    rebuildTagsSection();
    rebuildTasks();
}

void RemindersWindow::selectCustomSmartList(const QString& smartId)
{
    m_selectedSmartId = smartId;
    m_filter = SmartFilter::CustomSmartList;
    syncMenuChecks();
    updateSmartTiles();
    rebuildTagsSection();
    rebuildTasks();
}

void RemindersWindow::selectTagFilter(const QString& tag)
{
    if (tag.isEmpty())
    {
        m_filter = SmartFilter::AllTags;
        m_selectedTag.clear();
    }
    else
    {
        m_filter = SmartFilter::TagFilter;
        m_selectedTag = tag;
    }
    syncMenuChecks();
    updateSmartTiles();
    rebuildTagsSection();
    rebuildTasks();
}

void RemindersWindow::toggleSidebar()
{
    m_store.showSidebar = !m_store.showSidebar;
    m_sidebar->setVisible(m_store.showSidebar);
    const bool showSbLights = m_theme.unifiedChrome && m_store.showSidebar && (m_theme.buttonSide == QLatin1String("left"));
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
    RemindersStoreUtil::saveStore(m_store);
}

ReminderViewLayout RemindersWindow::activeLayout() const
{
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        return listMetaFor(m_selectedListId).layout;
    }
    return m_globalLayout;
}

void RemindersWindow::setActiveLayout(ReminderViewLayout layout)
{
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        mutableListMeta(m_selectedListId).layout = layout;
        RemindersStoreUtil::saveStore(m_store);
    }
    else
    {
        m_globalLayout = layout;
    }
    syncMenuChecks();
    rebuildTasks();
}

void RemindersWindow::setActiveSortMode(ReminderSortMode sort)
{
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        mutableListMeta(m_selectedListId).sortMode = sort;
        RemindersStoreUtil::saveStore(m_store);
    }
    rebuildTasks();
}

void RemindersWindow::toggleShowCompleted()
{
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        auto& lm = mutableListMeta(m_selectedListId);
        lm.showCompleted = !lm.showCompleted;
        RemindersStoreUtil::saveStore(m_store);
    }
    else
    {
        m_globalShowCompleted = !m_globalShowCompleted;
    }
    syncMenuChecks();
    rebuildTasks();
}

void RemindersWindow::clearCompletedInView()
{
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        if (QMessageBox::question(this, QStringLiteral("Clear Completed"),
                                  QStringLiteral("Remove all completed reminders from this list?")) == QMessageBox::Yes)
        {
            m_client.clearCompleted(m_selectedListId);
        }
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Clear Completed"),
                              QStringLiteral("Remove completed reminders from all lists?")) == QMessageBox::Yes)
    {
        for (const auto& l : m_client.lists())
        {
            m_client.clearCompleted(l.id);
        }
    }
}

void RemindersWindow::updateSmartTiles()
{
    int todayCount = 0;
    int scheduledCount = 0;
    int allCount = 0;
    int flaggedCount = 0;
    int completedCount = 0;
    for (const auto& t : m_client.tasks())
    {
        if (t.completed)
        {
            completedCount += 1;
        }
        else
        {
            allCount += 1;
            if (!t.dueDate.isEmpty()) scheduledCount += 1;
            if (t.overdue || t.dueLabel == QLatin1String("Today")) todayCount += 1;
            if (taskMetaFor(t.listId, t.id).flagged) flaggedCount += 1;
        }
    }

    // Re-pack visible tiles cleanly into 2 columns with no gaps.
    while (m_smartGrid->count() > 0)
    {
        m_smartGrid->takeAt(0);
    }
    struct TileEntry { SmartTileButton* btn; bool visible; int count; bool active; };
    const QVector<TileEntry> entries = {
        {m_todayTile, m_store.showTodayTile, todayCount, m_filter == SmartFilter::Today},
        {m_scheduledTile, m_store.showScheduledTile, scheduledCount, m_filter == SmartFilter::Scheduled},
        {m_allTile, m_store.showAllTile, allCount, m_filter == SmartFilter::All},
        {m_flaggedTile, m_store.showFlaggedTile, flaggedCount, m_filter == SmartFilter::Flagged},
        {m_completedTile, m_store.showCompletedTile, completedCount, m_filter == SmartFilter::Completed},
    };
    int idx = 0;
    for (const auto& e : entries)
    {
        e.btn->setVisible(e.visible);
        e.btn->setState(e.count, e.active, m_theme);
        if (e.visible)
        {
            m_smartGrid->addWidget(e.btn, idx / 2, idx % 2);
            ++idx;
        }
    }
}

void RemindersWindow::rebuildSidebarLists()
{
    const QSignalBlocker b1(m_pinnedListsWidget);
    const QSignalBlocker b2(m_listsWidget);
    m_pinnedListsWidget->clear();
    m_listsWidget->clear();

    auto countIncomplete = [this](const QString& listId) {
        int c = 0;
        for (const auto& t : m_client.tasks())
        {
            if (t.listId == listId && !t.completed) ++c;
        }
        return c;
    };

    // Pinned lists
    int pinnedCount = 0;
    for (const auto& list : m_client.lists())
    {
        const ListMeta lm = listMetaFor(list.id);
        if (!lm.pinned) continue;
        ++pinnedCount;
        auto* item = new QListWidgetItem(
            makeListBadgeIcon(lm.colorHex, lm.iconId),
            QStringLiteral("%1   (%2)").arg(list.title).arg(countIncomplete(list.id)),
            m_pinnedListsWidget);
        item->setData(Qt::UserRole, QStringLiteral("list"));
        item->setData(Qt::UserRole + 1, list.id);
        if (m_filter == SmartFilter::CustomList && m_selectedListId == list.id)
        {
            item->setSelected(true);
        }
    }
    m_pinnedHeading->setVisible(pinnedCount > 0);
    m_pinnedListsWidget->setVisible(pinnedCount > 0);
    m_pinnedListsWidget->setMaximumHeight(qMax(36, pinnedCount * 34 + 6));

    // Custom Smart Lists
    const QDate today = QDate::currentDate();
    for (const auto& sl : m_store.smartLists)
    {
        int cnt = 0;
        for (const auto& t : m_client.tasks())
        {
            if (RemindersStoreUtil::matchesCustomSmartList(t, taskMetaFor(t.listId, t.id), sl, today)) ++cnt;
        }
        auto* item = new QListWidgetItem(
            makeListBadgeIcon(sl.colorHex, sl.iconId),
            QStringLiteral("%1   (%2)").arg(sl.name).arg(cnt),
            m_listsWidget);
        item->setData(Qt::UserRole, QStringLiteral("smart"));
        item->setData(Qt::UserRole + 1, sl.id);
        if (m_filter == SmartFilter::CustomSmartList && m_selectedSmartId == sl.id)
        {
            item->setSelected(true);
        }
    }

    // Collapsible groups + child lists
    QSet<QString> groupedIds;
    for (const auto& g : m_store.groups)
    {
        auto* gItem = new QListWidgetItem(
            makeFolderBadgeIcon(m_theme.sidebarMuted),
            QStringLiteral("%1  %2").arg(g.collapsed ? QStringLiteral("\u25B8") : QStringLiteral("\u25BE"), g.name),
            m_listsWidget);
        QFont gf = gItem->font();
        gf.setBold(true);
        gItem->setFont(gf);
        gItem->setData(Qt::UserRole, QStringLiteral("group"));
        gItem->setData(Qt::UserRole + 1, g.id);

        for (const auto& list : m_client.lists())
        {
            const ListMeta lm = listMetaFor(list.id);
            if (lm.groupId != g.id) continue;
            groupedIds.insert(list.id);
            if (g.collapsed) continue;
            auto* item = new QListWidgetItem(
                makeListBadgeIcon(lm.colorHex, lm.iconId),
                QStringLiteral("    %1   (%2)").arg(list.title).arg(countIncomplete(list.id)),
                m_listsWidget);
            item->setData(Qt::UserRole, QStringLiteral("list"));
            item->setData(Qt::UserRole + 1, list.id);
            if (m_filter == SmartFilter::CustomList && m_selectedListId == list.id)
            {
                item->setSelected(true);
            }
        }
    }

    // Ungrouped lists (grouped by provider header when multiple providers exist)
    QList<RemindersApiUtil::TaskList> ungroupedLocal;
    QList<RemindersApiUtil::TaskList> ungroupedGoogle;
    QList<RemindersApiUtil::TaskList> ungroupedMs;
    for (const auto& list : m_client.lists())
    {
        if (groupedIds.contains(list.id)) continue;
        if (list.provider == RemindersApiUtil::TaskProvider::Local)
        {
            ungroupedLocal.append(list);
        }
        else if (list.provider == RemindersApiUtil::TaskProvider::Microsoft)
        {
            ungroupedMs.append(list);
        }
        else
        {
            ungroupedGoogle.append(list);
        }
    }
    const int nonEmptyGroups = (!ungroupedLocal.isEmpty() ? 1 : 0) +
                               (!ungroupedGoogle.isEmpty() ? 1 : 0) +
                               (!ungroupedMs.isEmpty() ? 1 : 0);
    const bool showProviderHeaders = nonEmptyGroups > 1 || !ungroupedLocal.isEmpty();
    auto addProviderSection = [&](const QString& header, const QList<RemindersApiUtil::TaskList>& items,
                                  const QString& providerTip) {
        if (items.isEmpty()) return;
        if (showProviderHeaders)
        {
            auto* hdr = new QListWidgetItem(header, m_listsWidget);
            QFont hf = hdr->font();
            hf.setBold(true);
            hf.setPointSize(qMax(8, hf.pointSize() - 2));
            hdr->setFont(hf);
            hdr->setForeground(m_theme.sidebarMuted);
            hdr->setFlags(Qt::NoItemFlags);
        }
        for (const auto& list : items)
        {
            const ListMeta lm = listMetaFor(list.id);
            auto* item = new QListWidgetItem(
                makeListBadgeIcon(lm.colorHex, lm.iconId),
                QStringLiteral("%1   (%2)").arg(list.title).arg(countIncomplete(list.id)),
                m_listsWidget);
            item->setData(Qt::UserRole, QStringLiteral("list"));
            item->setData(Qt::UserRole + 1, list.id);
            item->setToolTip(providerTip);
            if (m_filter == SmartFilter::CustomList && m_selectedListId == list.id)
            {
                item->setSelected(true);
            }
        }
    };
    const QString gEmail = m_client.googleEmail();
    const QString mEmail = m_client.microsoftEmail();
    addProviderSection(QStringLiteral("ON MY MAC"), ungroupedLocal, QStringLiteral("Stored locally on this computer"));
    addProviderSection(QStringLiteral("GOOGLE"), ungroupedGoogle,
                       gEmail.isEmpty() ? QStringLiteral("Google Tasks") : QStringLiteral("Google (%1)").arg(gEmail));
    addProviderSection(QStringLiteral("MICROSOFT"), ungroupedMs,
                       mEmail.isEmpty() ? QStringLiteral("Microsoft To Do") : QStringLiteral("Microsoft (%1)").arg(mEmail));
}

void RemindersWindow::rebuildTagsSection()
{
    while (QLayoutItem* item = m_tagsGrid->takeAt(0))
    {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    const QStringList tags = RemindersStoreUtil::allKnownTags(m_client.tasks());
    m_tagsHeading->setVisible(!tags.isEmpty());
    m_tagsContainer->setVisible(!tags.isEmpty());
    if (tags.isEmpty()) return;

    auto makeChip = [this](const QString& text, const QString& tagKey, bool active) {
        auto* btn = new QPushButton(text, m_tagsContainer);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(
            QStringLiteral("QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
                           "border-radius: 6px; padding: 2px 7px; font-size: 11px; font-weight: %4; }")
                .arg(active ? m_accentHex : finderCssColor(m_theme.buttonBg),
                     active ? QStringLiteral("#ffffff") : finderCssColor(m_theme.sidebarText),
                     active ? m_accentHex : finderCssColor(m_theme.buttonBorder),
                     active ? QStringLiteral("600") : QStringLiteral("400")));
        connect(btn, &QPushButton::clicked, this, [this, tagKey]() { selectTagFilter(tagKey); });
        return btn;
    };

    m_tagsGrid->addWidget(makeChip(QStringLiteral("All Tags"), QString(), m_filter == SmartFilter::AllTags), 0, 0);
    int slot = 1;
    for (const QString& tag : tags)
    {
        m_tagsGrid->addWidget(
            makeChip(QLatin1Char('#') + tag, tag, m_filter == SmartFilter::TagFilter && m_selectedTag == tag),
            slot / 2, slot % 2);
        ++slot;
    }
}

void RemindersWindow::rebuildTasks()
{
    const QString query = m_searchEdit->text().trimmed().toLower();
    QString title = QStringLiteral("Today");
    QString titleColor = m_accentHex;
    const bool showDone = activeShowCompleted();

    switch (m_filter)
    {
    case SmartFilter::Today:
        title = QStringLiteral("Today");
        titleColor = QStringLiteral("#0a84ff");
        break;
    case SmartFilter::Scheduled:
        title = QStringLiteral("Scheduled");
        titleColor = QStringLiteral("#ff453a");
        break;
    case SmartFilter::All:
        title = QStringLiteral("All");
        titleColor = m_theme.textColor.name(QColor::HexRgb);
        break;
    case SmartFilter::Flagged:
        title = QStringLiteral("Flagged");
        titleColor = QStringLiteral("#ff9f0a");
        break;
    case SmartFilter::Completed:
        title = QStringLiteral("Completed");
        titleColor = QStringLiteral("#6e6e73");
        break;
    case SmartFilter::AllTags:
        title = QStringLiteral("All Tags");
        titleColor = m_accentHex;
        break;
    case SmartFilter::TagFilter:
        title = QLatin1Char('#') + m_selectedTag;
        titleColor = m_accentHex;
        break;
    case SmartFilter::CustomSmartList:
        for (const auto& sl : m_store.smartLists)
        {
            if (sl.id == m_selectedSmartId)
            {
                title = sl.name;
                titleColor = sl.colorHex;
                break;
            }
        }
        break;
    case SmartFilter::CustomList:
        for (const auto& list : m_client.lists())
        {
            if (list.id == m_selectedListId)
            {
                title = list.title;
                titleColor = listMetaFor(list.id).colorHex;
                break;
            }
        }
        break;
    }

    const QDate today = QDate::currentDate();
    CustomSmartList activeRule;
    if (m_filter == SmartFilter::CustomSmartList)
    {
        for (const auto& sl : m_store.smartLists)
        {
            if (sl.id == m_selectedSmartId)
            {
                activeRule = sl;
                break;
            }
        }
    }

    QList<RemindersApiUtil::Task> filtered;
    int completedInScope = 0;
    for (const auto& task : m_client.tasks())
    {
        const TaskMeta meta = taskMetaFor(task.listId, task.id);
        bool inScope = false;
        switch (m_filter)
        {
        case SmartFilter::Today:
            inScope = (task.overdue || task.dueLabel == QLatin1String("Today"));
            break;
        case SmartFilter::Scheduled:
            inScope = !task.dueDate.isEmpty();
            break;
        case SmartFilter::All:
            inScope = true;
            break;
        case SmartFilter::Flagged:
            inScope = meta.flagged;
            break;
        case SmartFilter::Completed:
            inScope = task.completed;
            break;
        case SmartFilter::AllTags:
            inScope = !task.inlineTags.isEmpty();
            break;
        case SmartFilter::TagFilter:
            inScope = task.inlineTags.contains(m_selectedTag);
            break;
        case SmartFilter::CustomSmartList:
            inScope = RemindersStoreUtil::matchesCustomSmartList(task, meta, activeRule, today);
            break;
        case SmartFilter::CustomList:
            inScope = (task.listId == m_selectedListId);
            break;
        }
        if (!inScope) continue;
        if (task.completed)
        {
            ++completedInScope;
            if (!showDone && m_filter != SmartFilter::Completed) continue;
        }
        if (!query.isEmpty())
        {
            const bool textMatch = task.title.toLower().contains(query) || task.notes.toLower().contains(query) ||
                                   task.listTitle.toLower().contains(query) ||
                                   task.inlineTags.join(' ').contains(query);
            if (!textMatch) continue;
        }
        filtered.append(task);
    }

    // Sorting
    const ReminderSortMode sort = static_cast<ReminderSortMode>(m_sortCombo->currentData().toInt());
    if (sort == ReminderSortMode::DueDate)
    {
        std::sort(filtered.begin(), filtered.end(), [](const auto& a, const auto& b) {
            if (a.completed != b.completed) return !a.completed;
            if (a.dueDate.isEmpty() != b.dueDate.isEmpty()) return !a.dueDate.isEmpty();
            if (a.dueDate != b.dueDate) return a.dueDate < b.dueDate;
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });
    }
    else if (sort == ReminderSortMode::Priority)
    {
        std::sort(filtered.begin(), filtered.end(), [this](const auto& a, const auto& b) {
            if (a.completed != b.completed) return !a.completed;
            const int pa = static_cast<int>(taskMetaFor(a.listId, a.id).priority);
            const int pb = static_cast<int>(taskMetaFor(b.listId, b.id).priority);
            if (pa != pb) return pa > pb;
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });
    }
    else if (sort == ReminderSortMode::Title)
    {
        std::sort(filtered.begin(), filtered.end(), [](const auto& a, const auto& b) {
            if (a.completed != b.completed) return !a.completed;
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });
    }

    m_headerTitle->setText(title);
    m_headerTitle->setStyleSheet(QStringLiteral("font-size: 26px; font-weight: 700; color: %1; background: transparent; border: none;").arg(titleColor));
    m_headerCount->setText(QString::number(filtered.size()));
    m_headerCount->setStyleSheet(QStringLiteral("font-size: 24px; font-weight: 500; color: %1; background: transparent; border: none;").arg(m_theme.mutedText.name(QColor::HexRgb)));
    m_completedMetaLabel->setText(QStringLiteral("%1 Completed").arg(completedInScope));
    m_clearCompletedBtn->setVisible(completedInScope > 0);
    m_toggleCompletedBtn->setText(showDone ? QStringLiteral("Hide") : QStringLiteral("Show"));
    m_toggleCompletedBtn->setVisible(m_filter != SmartFilter::Completed);

    if (activeLayout() == ReminderViewLayout::Columns)
    {
        m_viewStack->setCurrentIndex(1);
        rebuildBoardView(filtered);
    }
    else
    {
        m_viewStack->setCurrentIndex(0);
        rebuildListView(filtered);
    }
}

QWidget* RemindersWindow::createTaskWidget(const RemindersApiUtil::Task& task,
                                           const QHash<QString, int>& subtaskCounts,
                                           bool showListTag,
                                           bool compactCard,
                                           QWidget* parent)
{
    const TaskMeta meta = taskMetaFor(task.listId, task.id);
    const QString tKey = RemindersStoreUtil::taskKey(task.listId, task.id);
    const int childCount = subtaskCounts.value(tKey);
    const bool isSubtask = !task.parentId.isEmpty();

    auto* row = new DraggableTaskWidget(task.listId, task.id, parent);
    if (compactCard)
    {
        const QColor cardBg = m_theme.dark ? QColor(50, 50, 55) : QColor(255, 255, 255);
        row->setStyleSheet(
            QStringLiteral("DraggableTaskWidget { background-color: %1; border: 1px solid %2; border-radius: 8px; }")
                .arg(finderCssColor(cardBg), finderCssColor(m_theme.divider)));
    }
    else
    {
        row->setStyleSheet(QStringLiteral("DraggableTaskWidget { background: transparent; border: none; }"));
    }

    const RemindersApiUtil::Task taskCopy = task;
    row->onClick = [this, taskCopy, compactCard]() {
        m_selectedTaskListId = taskCopy.listId;
        m_selectedTaskId = taskCopy.id;
        if (!compactCard && m_tasksWidget)
        {
            for (int i = 0; i < m_tasksWidget->count(); ++i)
            {
                QListWidgetItem* it = m_tasksWidget->item(i);
                if (it && it->data(Qt::UserRole).toString() == QLatin1String("task") &&
                    it->data(Qt::UserRole + 1).toString() == taskCopy.listId &&
                    it->data(Qt::UserRole + 2).toString() == taskCopy.id)
                {
                    m_tasksWidget->setCurrentItem(it);
                    break;
                }
            }
        }
        updateActionStates();
    };
    row->onDoubleClick = [this, taskCopy]() { openEditDialog(taskCopy); };
    row->onContextMenu = [this, taskCopy](const QPoint& gp) {
        m_selectedTaskListId = taskCopy.listId;
        m_selectedTaskId = taskCopy.id;
        updateActionStates();
        showTaskContextMenu(taskCopy, gp);
    };

    auto* rowLayout = new QHBoxLayout(row);
    const int leftIndent = compactCard ? (isSubtask ? 20 : 8) : (isSubtask ? 32 : 8);
    rowLayout->setContentsMargins(leftIndent, compactCard ? 6 : 7, compactCard ? 8 : 10, compactCard ? 6 : 7);
    rowLayout->setSpacing(compactCard ? 7 : 10);

    const int circ = isSubtask ? 16 : 18;
    const int circRad = circ / 2;
    auto* check = new QCheckBox(row);
    check->setChecked(task.completed);
    check->setStyleSheet(
        QStringLiteral("QCheckBox::indicator { width: %1px; height: %1px; border-radius: %2px; "
                       "border: 1.6px solid %3; background: transparent; }"
                       "QCheckBox::indicator:checked { background-color: %4; border-color: %4; }")
            .arg(circ)
            .arg(circRad)
            .arg(m_theme.mutedText.name(QColor::HexRgb), listMetaFor(task.listId).colorHex));
    const QString listId = task.listId;
    const QString taskId = task.id;
    connect(check, &QCheckBox::toggled, this,
            [this, listId, taskId](bool checked) { handleTaskCompletionToggle(listId, taskId, checked); });
    rowLayout->addWidget(check, 0, Qt::AlignTop);

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);

    const QString prio = priorityPrefix(meta.priority);
    auto* titleLabel = new QLabel(prio + task.title, row);
    titleLabel->setTextFormat(Qt::PlainText);
    titleLabel->setWordWrap(true);
    QFont tf = titleLabel->font();
    tf.setStrikeOut(task.completed);
    if (compactCard) tf.setPixelSize(12);
    titleLabel->setFont(tf);
    titleLabel->setStyleSheet(
        QStringLiteral("color: %1; background: transparent;")
            .arg(task.completed ? m_theme.mutedText.name(QColor::HexRgb) : m_theme.textColor.name(QColor::HexRgb)));
    textCol->addWidget(titleLabel);

    if (!task.notes.isEmpty())
    {
        auto* notesLabel = new QLabel(task.notes.simplified().left(compactCard ? 80 : 140), row);
        notesLabel->setTextFormat(Qt::PlainText);
        notesLabel->setWordWrap(compactCard);
        notesLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: %2px; background: transparent;")
                .arg(m_theme.mutedText.name(QColor::HexRgb))
                .arg(compactCard ? 11 : 12));
        textCol->addWidget(notesLabel);
    }

    const bool hasSafeUrl = RemindersStoreUtil::isSafeReminderUrl(meta.url);
    if (!task.dueLabel.isEmpty() || showListTag || !task.inlineTags.isEmpty() || childCount > 0 ||
        meta.repeat != ReminderRepeat::Never || hasSafeUrl)
    {
        auto* metaLine = new QHBoxLayout();
        metaLine->setContentsMargins(0, 2, 0, 0);
        metaLine->setSpacing(6);
        if (!task.dueLabel.isEmpty())
        {
            const QString dueText =
                meta.dueTime.trimmed().isEmpty()
                    ? task.dueLabel
                    : QStringLiteral("%1, %2").arg(task.dueLabel, meta.dueTime.trimmed());
            auto* dueBadge = new QLabel(dueText, row);
            dueBadge->setTextFormat(Qt::PlainText);
            dueBadge->setStyleSheet(dueBadgeStyle(task, m_accentHex, m_theme.mutedText));
            metaLine->addWidget(dueBadge);
        }
        if (meta.repeat != ReminderRepeat::Never)
        {
            QString repText;
            switch (meta.repeat)
            {
            case ReminderRepeat::Daily:
                repText = QStringLiteral("Daily");
                break;
            case ReminderRepeat::Weekly:
                repText = QStringLiteral("Weekly");
                break;
            case ReminderRepeat::Monthly:
                repText = QStringLiteral("Monthly");
                break;
            case ReminderRepeat::Yearly:
                repText = QStringLiteral("Yearly");
                break;
            default:
                break;
            }
            if (!repText.isEmpty())
            {
                auto* repLbl = new QLabel(QStringLiteral("\u21BB %1").arg(repText), row);
                repLbl->setTextFormat(Qt::PlainText);
                repLbl->setStyleSheet(
                    QStringLiteral("color: %1; font-size: 11px; background: transparent;")
                        .arg(m_theme.mutedText.name(QColor::HexRgb)));
                metaLine->addWidget(repLbl);
            }
        }
        if (hasSafeUrl)
        {
            const QString host = QUrl(meta.url.trimmed(), QUrl::StrictMode).host();
            auto* urlBtn = new QPushButton(QStringLiteral("\U0001F517 %1").arg(host), row);
            urlBtn->setFlat(true);
            urlBtn->setCursor(Qt::PointingHandCursor);
            urlBtn->setStyleSheet(
                QStringLiteral("QPushButton { color: %1; border: none; background: transparent; "
                               "font-size: 11px; padding: 0 2px; }")
                    .arg(m_accentHex));
            const QString targetUrl = meta.url.trimmed();
            connect(urlBtn, &QPushButton::clicked, this, [targetUrl]() {
                QDesktopServices::openUrl(QUrl(targetUrl, QUrl::StrictMode));
            });
            metaLine->addWidget(urlBtn);
        }
        for (const QString& tag : task.inlineTags)
        {
            auto* chip = new QLabel(QLatin1Char('#') + tag, row);
            chip->setTextFormat(Qt::PlainText);
            chip->setStyleSheet(
                QStringLiteral("color: %1; font-size: 11px; background: transparent;").arg(m_accentHex));
            metaLine->addWidget(chip);
        }
        if (showListTag)
        {
            auto* listBadge = new QLabel(task.listTitle, row);
            listBadge->setTextFormat(Qt::PlainText);
            listBadge->setStyleSheet(
                QStringLiteral("color: %1; font-size: 11px; background: transparent;")
                    .arg(m_theme.mutedText.name(QColor::HexRgb)));
            metaLine->addWidget(listBadge);
        }
        if (childCount > 0)
        {
            const bool collapsed = m_collapsedParents.contains(tKey);
            auto* subBtn = new QPushButton(
                QStringLiteral("%1 %2").arg(collapsed ? QStringLiteral("\u25B8") : QStringLiteral("\u25BE")).arg(childCount),
                row);
            subBtn->setFlat(true);
            subBtn->setCursor(Qt::PointingHandCursor);
            subBtn->setToolTip(collapsed ? QStringLiteral("Show subtasks") : QStringLiteral("Hide subtasks"));
            subBtn->setStyleSheet(
                QStringLiteral("QPushButton { color: %1; border: none; background: transparent; "
                               "font-size: 11px; padding: 0 3px; }"
                               "QPushButton:hover { color: %2; }")
                    .arg(m_theme.mutedText.name(QColor::HexRgb), m_accentHex));
            connect(subBtn, &QPushButton::clicked, this, [this, tKey]() {
                if (m_collapsedParents.contains(tKey)) m_collapsedParents.remove(tKey);
                else m_collapsedParents.insert(tKey);
                rebuildTasks();
            });
            metaLine->addWidget(subBtn);
        }
        metaLine->addStretch();
        textCol->addLayout(metaLine);
    }
    rowLayout->addLayout(textCol, 1);

    if (meta.flagged)
    {
        auto* flagLbl = new QLabel(QStringLiteral("\u2691"), row);
        flagLbl->setStyleSheet(QStringLiteral("color: #ff9500; font-size: 13px; background: transparent;"));
        rowLayout->addWidget(flagLbl, 0, Qt::AlignVCenter);
    }

    auto* infoBtn = new QPushButton(QStringLiteral("\u24D8"), row);
    infoBtn->setFixedSize(compactCard ? 22 : 26, compactCard ? 22 : 26);
    infoBtn->setFlat(true);
    infoBtn->setToolTip(QStringLiteral("Reminder info"));
    infoBtn->setStyleSheet(
        QStringLiteral("QPushButton { color: %1; border: none; background: transparent; font-size: %2px; }"
                       "QPushButton:hover { color: %3; }")
            .arg(m_theme.mutedText.name(QColor::HexRgb))
            .arg(compactCard ? 13 : 15)
            .arg(m_accentHex));
    connect(infoBtn, &QPushButton::clicked, this, [this, taskCopy]() { openEditDialog(taskCopy); });
    rowLayout->addWidget(infoBtn, 0, Qt::AlignVCenter);

    return row;
}

void RemindersWindow::rebuildListView(const QList<RemindersApiUtil::Task>& filtered)
{
    m_tasksWidget->clear();
    const bool showListTag = (m_filter != SmartFilter::CustomList);
    const QHash<QString, int> subtaskCounts = RemindersStoreUtil::countSubtasksByParent(filtered);

    QVector<TaskBucket> buckets;
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty())
    {
        buckets = RemindersStoreUtil::buildCustomListBuckets(
            filtered, listMetaFor(m_selectedListId), m_store.tasks, m_collapsedParents, false);
    }
    else if (m_filter == SmartFilter::All)
    {
        QHash<QString, QList<RemindersApiUtil::Task>> byList;
        for (const auto& t : filtered)
        {
            byList[t.listId].append(t);
        }
        for (const auto& l : m_client.lists())
        {
            if (!byList.contains(l.id)) continue;
            TaskBucket b;
            b.id = l.id;
            b.title = l.title;
            b.accentHex = listMetaFor(l.id).colorHex;
            b.tasks = RemindersStoreUtil::orderTasksWithSubtasks(byList.value(l.id), m_collapsedParents);
            buckets.append(b);
        }
    }
    else
    {
        TaskBucket flat;
        flat.tasks = RemindersStoreUtil::orderTasksWithSubtasks(filtered, m_collapsedParents);
        buckets.append(flat);
    }

    for (const auto& bucket : buckets)
    {
        if (!bucket.title.isEmpty())
        {
            auto* headerItem = new QListWidgetItem(m_tasksWidget);
            headerItem->setFlags(Qt::ItemIsEnabled);
            headerItem->setData(Qt::UserRole, QStringLiteral("section"));
            headerItem->setData(Qt::UserRole + 1, bucket.id);
            headerItem->setData(Qt::UserRole + 2, bucket.isManualSection);

            auto* hdr = new QWidget(m_tasksWidget);
            auto* hl = new QHBoxLayout(hdr);
            hl->setContentsMargins(8, 10, 10, 4);
            hl->setSpacing(6);

            const bool collapsible = bucket.isManualSection || bucket.isGroceryCategory;
            if (collapsible)
            {
                auto* tri = new QPushButton(bucket.collapsed ? QStringLiteral("\u25B8") : QStringLiteral("\u25BE"), hdr);
                tri->setFixedSize(20, 20);
                tri->setFlat(true);
                tri->setCursor(Qt::PointingHandCursor);
                tri->setStyleSheet(
                    QStringLiteral("QPushButton { color: %1; border: none; background: transparent; font-size: 13px; }")
                        .arg(m_theme.mutedText.name(QColor::HexRgb)));
                const QString listId = m_selectedListId;
                const QString secId = bucket.id;
                const bool isGrocery = bucket.isGroceryCategory;
                connect(tri, &QPushButton::clicked, this, [this, listId, secId, isGrocery]() {
                    toggleSectionCollapsed(listId, secId, isGrocery);
                });
                hl->addWidget(tri);
            }

            auto* titleLbl = new QLabel(bucket.title, hdr);
            titleLbl->setTextFormat(Qt::PlainText);
            const QString hdrColor = bucket.accentHex.isEmpty() ? m_theme.textColor.name(QColor::HexRgb) : bucket.accentHex;
            titleLbl->setStyleSheet(
                QStringLiteral("font-size: 14px; font-weight: 700; color: %1; background: transparent;").arg(hdrColor));
            hl->addWidget(titleLbl);

            auto* countLbl = new QLabel(QString::number(bucket.tasks.size()), hdr);
            countLbl->setTextFormat(Qt::PlainText);
            countLbl->setStyleSheet(
                QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                    .arg(m_theme.mutedText.name(QColor::HexRgb)));
            hl->addWidget(countLbl);
            hl->addStretch();

            if (bucket.isManualSection && !bucket.id.isEmpty())
            {
                auto* menuBtn = new QPushButton(QStringLiteral("\u2022\u2022\u2022"), hdr);
                menuBtn->setFlat(true);
                menuBtn->setFixedSize(28, 22);
                menuBtn->setCursor(Qt::PointingHandCursor);
                menuBtn->setStyleSheet(
                    QStringLiteral("QPushButton { color: %1; border: none; background: transparent; font-size: 11px; }"
                                   "QPushButton:hover { color: %2; }")
                        .arg(m_theme.mutedText.name(QColor::HexRgb), m_accentHex));
                const QString listId = m_selectedListId;
                const QString secId = bucket.id;
                connect(menuBtn, &QPushButton::clicked, this, [this, menuBtn, listId, secId]() {
                    showSectionContextMenu(listId, secId, menuBtn->mapToGlobal(QPoint(0, menuBtn->height())));
                });
                hl->addWidget(menuBtn);
            }

            headerItem->setSizeHint(hdr->sizeHint());
            m_tasksWidget->setItemWidget(headerItem, hdr);
        }

        if (bucket.collapsed)
        {
            continue;
        }

        for (const auto& task : bucket.tasks)
        {
            auto* item = new QListWidgetItem(m_tasksWidget);
            item->setData(Qt::UserRole, QStringLiteral("task"));
            item->setData(Qt::UserRole + 1, task.listId);
            item->setData(Qt::UserRole + 2, task.id);

            QWidget* row = createTaskWidget(task, subtaskCounts, showListTag, false, m_tasksWidget);
            item->setSizeHint(row->sizeHint());
            m_tasksWidget->setItemWidget(item, row);
        }

        if (bucket.isManualSection && !bucket.id.isEmpty() && m_filter == SmartFilter::CustomList)
        {
            auto* addItem = new QListWidgetItem(m_tasksWidget);
            addItem->setFlags(Qt::ItemIsEnabled);
            addItem->setData(Qt::UserRole, QStringLiteral("sectionAdd"));
            auto* addWrap = new QWidget(m_tasksWidget);
            auto* al = new QHBoxLayout(addWrap);
            al->setContentsMargins(32, 3, 12, 6);
            auto* edit = new QLineEdit(addWrap);
            edit->setPlaceholderText(QStringLiteral("+ Add to %1\u2026").arg(bucket.title));
            edit->setStyleSheet(
                QStringLiteral("QLineEdit { border: none; background: transparent; color: %1; font-size: 12px; padding: 2px 0; }"
                               "QLineEdit:focus { border-bottom: 1px solid %2; }")
                    .arg(m_theme.textColor.name(QColor::HexRgb), m_accentHex));
            const QString listId = m_selectedListId;
            const QString secId = bucket.id;
            connect(edit, &QLineEdit::returnPressed, this, [this, edit, listId, secId]() {
                const QString text = edit->text().trimmed();
                if (text.isEmpty()) return;
                edit->clear();
                quickAddToSection(listId, secId, text);
            });
            al->addWidget(edit);
            addItem->setSizeHint(addWrap->sizeHint());
            m_tasksWidget->setItemWidget(addItem, addWrap);
        }
    }
}

void RemindersWindow::rebuildBoardView(const QList<RemindersApiUtil::Task>& filtered)
{
    while (QLayoutItem* item = m_boardLayout->takeAt(0))
    {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    const QHash<QString, int> subtaskCounts = RemindersStoreUtil::countSubtasksByParent(filtered);
    struct ColumnDef
    {
        QString listId;
        TaskBucket bucket;
    };
    QVector<ColumnDef> cols;
    const bool isCustomList = (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty());
    if (isCustomList)
    {
        const auto buckets = RemindersStoreUtil::buildCustomListBuckets(
            filtered, listMetaFor(m_selectedListId), m_store.tasks, m_collapsedParents, true);
        for (const auto& b : buckets)
        {
            cols.append({m_selectedListId, b});
        }
    }
    else
    {
        QHash<QString, QList<RemindersApiUtil::Task>> byList;
        for (const auto& t : filtered)
        {
            byList[t.listId].append(t);
        }
        for (const auto& l : m_client.lists())
        {
            if (!byList.contains(l.id)) continue;
            TaskBucket b;
            b.id = QString();
            b.title = l.title;
            b.accentHex = listMetaFor(l.id).colorHex;
            b.tasks = RemindersStoreUtil::orderTasksWithSubtasks(byList.value(l.id), m_collapsedParents);
            cols.append({l.id, b});
        }
    }

    const bool showListTag = false;
    for (const auto& def : cols)
    {
        const QString colAccent = def.bucket.accentHex.isEmpty() ? m_accentHex : def.bucket.accentHex;
        auto* col = new KanbanColumnWidget(def.listId, def.bucket.isGroceryCategory ? QString() : def.bucket.id,
                                           m_theme, colAccent, m_boardContainer);
        col->onDropTask = [this, isGrocery = def.bucket.isGroceryCategory](
                              const QString& srcList, const QString& srcTask,
                              const QString& dstList, const QString& dstSection) {
            QTimer::singleShot(0, this, [this, isGrocery, srcList, srcTask, dstList, dstSection]() {
                if (srcList != dstList && !dstList.isEmpty())
                {
                    m_client.moveTaskToList(srcList, srcTask, dstList);
                    return;
                }
                if (!isGrocery && !dstList.isEmpty())
                {
                    assignTaskSection(srcList, srcTask, dstSection);
                }
            });
        };

        auto* colLay = new QVBoxLayout(col);
        colLay->setContentsMargins(10, 10, 10, 10);
        colLay->setSpacing(8);

        // Column header
        auto* hdrRow = new QHBoxLayout();
        auto* titleLbl = new QLabel(def.bucket.title, col);
        titleLbl->setTextFormat(Qt::PlainText);
        titleLbl->setStyleSheet(
            QStringLiteral("font-size: 13px; font-weight: 700; color: %1; background: transparent; border: none;")
                .arg(colAccent));
        hdrRow->addWidget(titleLbl, 1);

        auto* cntLbl = new QLabel(QString::number(def.bucket.tasks.size()), col);
        cntLbl->setTextFormat(Qt::PlainText);
        cntLbl->setStyleSheet(
            QStringLiteral("font-size: 12px; color: %1; background: transparent; border: none;")
                .arg(m_theme.mutedText.name(QColor::HexRgb)));
        hdrRow->addWidget(cntLbl);

        if (def.bucket.isManualSection && !def.bucket.id.isEmpty())
        {
            auto* menuBtn = new QPushButton(QStringLiteral("\u2022\u2022\u2022"), col);
            menuBtn->setFlat(true);
            menuBtn->setFixedSize(26, 20);
            menuBtn->setCursor(Qt::PointingHandCursor);
            menuBtn->setStyleSheet(
                QStringLiteral("QPushButton { color: %1; border: none; background: transparent; font-size: 11px; }"
                               "QPushButton:hover { color: %2; }")
                    .arg(m_theme.mutedText.name(QColor::HexRgb), colAccent));
            const QString lId = def.listId;
            const QString sId = def.bucket.id;
            connect(menuBtn, &QPushButton::clicked, this, [this, menuBtn, lId, sId]() {
                showSectionContextMenu(lId, sId, menuBtn->mapToGlobal(QPoint(0, menuBtn->height())));
            });
            hdrRow->addWidget(menuBtn);
        }
        colLay->addLayout(hdrRow);

        // Cards scroll area
        auto* scroll = new QScrollArea(col);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
        auto* cardsWrap = new QWidget(scroll);
        cardsWrap->setObjectName(QStringLiteral("remColumnCards"));
        cardsWrap->setStyleSheet(QStringLiteral("QWidget#remColumnCards { background: transparent; border: none; }"));
        auto* cardsLay = new QVBoxLayout(cardsWrap);
        cardsLay->setContentsMargins(0, 0, 2, 0);
        cardsLay->setSpacing(6);
        for (const auto& task : def.bucket.tasks)
        {
            cardsLay->addWidget(createTaskWidget(task, subtaskCounts, showListTag, true, cardsWrap));
        }
        cardsLay->addStretch();
        scroll->setWidget(cardsWrap);
        colLay->addWidget(scroll, 1);

        // Inline column quick-add
        if (!def.listId.isEmpty() && m_filter != SmartFilter::Completed)
        {
            auto* addEdit = new QLineEdit(col);
            addEdit->setPlaceholderText(QStringLiteral("Add reminder\u2026"));
            addEdit->setStyleSheet(
                QStringLiteral("QLineEdit { background-color: %1; color: %2; border: 1px solid %3; "
                               "border-radius: 6px; padding: 4px 8px; font-size: 12px; }")
                    .arg(finderCssColor(m_theme.contentBg),
                         finderCssColor(m_theme.textColor),
                         finderCssColor(m_theme.divider)));
            const QString lId = def.listId;
            const QString sId = def.bucket.isManualSection ? def.bucket.id : QString();
            connect(addEdit, &QLineEdit::returnPressed, this, [this, addEdit, lId, sId]() {
                const QString text = addEdit->text().trimmed();
                if (text.isEmpty()) return;
                addEdit->clear();
                quickAddToSection(lId, sId, text);
            });
            colLay->addWidget(addEdit);
        }

        m_boardLayout->addWidget(col);
    }

    if (isCustomList && listMetaFor(m_selectedListId).listType == ReminderListType::Standard)
    {
        auto* addSecBtn = new QPushButton(QStringLiteral("+ Add Section"), m_boardContainer);
        addSecBtn->setFixedSize(160, 40);
        addSecBtn->setCursor(Qt::PointingHandCursor);
        addSecBtn->setStyleSheet(
            QStringLiteral("QPushButton { background-color: transparent; color: %1; border: 1px dashed %2; "
                           "border-radius: 10px; font-weight: 600; }"
                           "QPushButton:hover { color: %3; border-color: %3; }")
                .arg(finderCssColor(m_theme.mutedText), finderCssColor(m_theme.divider), m_accentHex));
        const QString listId = m_selectedListId;
        connect(addSecBtn, &QPushButton::clicked, this, [this, listId]() { promptNewSection(listId); });
        m_boardLayout->addWidget(addSecBtn, 0, Qt::AlignTop);
    }

    m_boardLayout->addStretch();
}

void RemindersWindow::updateActionStates()
{
    const bool hasTask = (findTask(m_selectedTaskListId, m_selectedTaskId) != nullptr);
    m_actEditTask->setEnabled(hasTask);
    m_actFlagTask->setEnabled(hasTask);
    m_actCompleteTask->setEnabled(hasTask);
    m_actDeleteTask->setEnabled(hasTask);
}

QString RemindersWindow::activeTargetListId() const
{
    if (m_filter == SmartFilter::CustomList && !m_selectedListId.isEmpty()) return m_selectedListId;
    if (!m_store.defaultListId.isEmpty()) return m_store.defaultListId;
    if (!m_client.lists().isEmpty()) return m_client.lists().first().id;
    return QString();
}

void RemindersWindow::submitQuickAdd()
{
    const QString title = m_quickAddEdit->text().trimmed();
    const QString listId = activeTargetListId();
    if (title.isEmpty() || listId.isEmpty()) return;
    const QString dueIso = presetToIso(m_quickDueCombo->currentIndex());
    m_quickAddEdit->clear();
    m_client.createTask(listId, title, QString(), dueIso);
}

void RemindersWindow::quickAddToSection(const QString& listId, const QString& sectionId, const QString& title)
{
    const QString trimmed = title.trimmed();
    if (listId.isEmpty() || trimmed.isEmpty()) return;
    if (sectionId.isEmpty())
    {
        m_client.createTask(listId, trimmed, QString(), QString());
        return;
    }
    m_client.createTask(listId, trimmed, QString(), QString(), QString(), QString(),
                        [this, listId, sectionId](const QString& newTaskId) {
                            mutableTaskMeta(listId, newTaskId).sectionId = sectionId;
                            RemindersStoreUtil::saveStore(m_store);
                        },
                        true);
}

void RemindersWindow::toggleFlag(const QString& listId, const QString& taskId)
{
    auto& meta = mutableTaskMeta(listId, taskId);
    meta.flagged = !meta.flagged;
    RemindersStoreUtil::saveStore(m_store);
    updateSmartTiles();
    rebuildTasks();
}

void RemindersWindow::setPriority(const QString& listId, const QString& taskId, ReminderPriority priority)
{
    mutableTaskMeta(listId, taskId).priority = priority;
    RemindersStoreUtil::saveStore(m_store);
    rebuildTasks();
}

void RemindersWindow::handleTaskCompletionToggle(const QString& listId, const QString& taskId, bool completed)
{
    RemindersApiUtil::Task taskCopy;
    bool hadTask = false;
    if (const auto* t = findTask(listId, taskId))
    {
        taskCopy = *t;
        hadTask = true;
    }
    const TaskMeta metaCopy = taskMetaFor(listId, taskId);

    m_client.setTaskCompleted(listId, taskId, completed);

    if (completed && hadTask && metaCopy.repeat != ReminderRepeat::Never)
    {
        QDate baseDate = QDate::fromString(taskCopy.dueDate.left(10), QStringLiteral("yyyy-MM-dd"));
        if (!baseDate.isValid())
        {
            baseDate = QDate::currentDate();
        }
        const QDate nextDue = RemindersStoreUtil::nextRepeatDate(baseDate, metaCopy.repeat);
        if (nextDue.isValid())
        {
            m_client.createTask(
                listId, taskCopy.title, taskCopy.notes, nextDue.toString(QStringLiteral("yyyy-MM-dd")),
                taskCopy.parentId, QString(),
                [this, listId, metaCopy](const QString& newTaskId) {
                    mutableTaskMeta(listId, newTaskId) = metaCopy;
                    RemindersStoreUtil::saveStore(m_store);
                },
                true);
            m_statusLabel->setText(QStringLiteral("Scheduled next occurrence for %1.")
                                       .arg(nextDue.toString(QStringLiteral("MMM d, yyyy"))));
        }
    }
}

void RemindersWindow::openEditDialog(const RemindersApiUtil::Task& task)
{
    openInspector(task);
}

void RemindersWindow::populateInspectorSections(const QString& listId, const QString& currentSectionId)
{
    m_inspSectionCombo->clear();
    const ListMeta lm = listMetaFor(listId);
    if (lm.listType != ReminderListType::Standard || lm.sections.isEmpty())
    {
        m_inspSectionCombo->addItem(QStringLiteral("None"), QString());
        m_inspSectionCombo->setEnabled(false);
        return;
    }
    m_inspSectionCombo->addItem(QStringLiteral("Others"), QString());
    for (const auto& s : lm.sections)
    {
        m_inspSectionCombo->addItem(s.name, s.id);
    }
    m_inspSectionCombo->setEnabled(true);
    m_inspSectionCombo->setCurrentIndex(qMax(0, m_inspSectionCombo->findData(currentSectionId)));
}

void RemindersWindow::openInspector(const RemindersApiUtil::Task& task)
{
    m_inspectorListId = task.listId;
    m_inspectorTaskId = task.id;
    const TaskMeta meta = taskMetaFor(task.listId, task.id);

    m_isApplyingUi = true;
    m_inspTitleEdit->setText(task.title);
    m_inspNotesEdit->setPlainText(RemindersApiUtil::setInlineTagsInNotes(task.notes, {}));
    m_inspUrlEdit->setText(meta.url);
    m_inspOpenUrlBtn->setEnabled(RemindersStoreUtil::isSafeReminderUrl(meta.url));

    const QDate parsedDate = QDate::fromString(task.dueDate.left(10), QStringLiteral("yyyy-MM-dd"));
    const QTime parsedTime = QTime::fromString(meta.dueTime.trimmed(), QStringLiteral("HH:mm"));
    m_inspHasDateCheck->setChecked(parsedDate.isValid());
    m_inspDateEdit->setDate(parsedDate.isValid() ? parsedDate : QDate::currentDate());
    m_inspDateEdit->setEnabled(parsedDate.isValid());

    m_inspHasTimeCheck->setEnabled(parsedDate.isValid());
    m_inspHasTimeCheck->setChecked(parsedDate.isValid() && parsedTime.isValid());
    m_inspTimeEdit->setTime(parsedTime.isValid() ? parsedTime : QTime(qBound(0, m_store.defaultTodayAlertHour, 23), 0));
    m_inspTimeEdit->setEnabled(parsedDate.isValid() && parsedTime.isValid());

    m_inspRepeatCombo->setEnabled(parsedDate.isValid());
    m_inspRepeatCombo->setCurrentIndex(qMax(0, m_inspRepeatCombo->findData(static_cast<int>(meta.repeat))));

    m_inspEarlyCombo->setEnabled(parsedDate.isValid());
    m_inspEarlyCombo->setCurrentIndex(qMax(0, m_inspEarlyCombo->findData(meta.earlyReminderMinutes)));

    m_inspTagsEdit->setText(task.inlineTags.join(QStringLiteral(", ")));

    m_inspListCombo->clear();
    const bool bothProviders = m_client.isGoogleEnabled() && m_client.isMicrosoftEnabled();
    for (const auto& l : m_client.lists())
    {
        const ListMeta lm = listMetaFor(l.id);
        const QString label = bothProviders
                                  ? QStringLiteral("%1 (%2)").arg(
                                        l.title,
                                        l.provider == RemindersApiUtil::TaskProvider::Microsoft
                                            ? QStringLiteral("Microsoft")
                                            : QStringLiteral("Google"))
                                  : l.title;
        m_inspListCombo->addItem(makeListBadgeIcon(lm.colorHex, lm.iconId, 14), label, l.id);
    }
    m_inspListCombo->setCurrentIndex(qMax(0, m_inspListCombo->findData(task.listId)));
    populateInspectorSections(task.listId, meta.sectionId);

    m_inspFlagCheck->setChecked(meta.flagged);
    m_inspPriorityCombo->setCurrentIndex(qMax(0, m_inspPriorityCombo->findData(static_cast<int>(meta.priority))));
    m_isApplyingUi = false;

    for (QComboBox* c : {m_inspRepeatCombo, m_inspEarlyCombo, m_inspListCombo, m_inspSectionCombo,
                         m_inspPriorityCombo})
    {
        applyFinderComboPalette(c, m_theme);
    }

    if (!m_inspectorPanel->isVisible())
    {
        m_inspectorPanel->setVisible(true);
        const auto sizes = m_splitter->sizes();
        const int sb = sizes.size() > 0 ? sizes[0] : m_store.sidebarWidth;
        const int mainW = qMax(360, width() - sb - 300);
        m_splitter->setSizes({sb, mainW, 300});
    }
}

void RemindersWindow::closeInspector()
{
    m_inspectorListId.clear();
    m_inspectorTaskId.clear();
    if (m_inspectorPanel)
    {
        m_inspectorPanel->setVisible(false);
    }
}

void RemindersWindow::saveInspectorChanges()
{
    if (m_inspectorListId.isEmpty() || m_inspectorTaskId.isEmpty())
    {
        return;
    }
    const QString newTitle = m_inspTitleEdit->text().trimmed();
    if (newTitle.isEmpty())
    {
        QMessageBox::warning(this, QStringLiteral("Invalid Title"), QStringLiteral("Title cannot be empty."));
        return;
    }
    const QString urlText = m_inspUrlEdit->text().trimmed();
    if (!urlText.isEmpty() && !RemindersStoreUtil::isSafeReminderUrl(urlText))
    {
        QMessageBox::warning(this, QStringLiteral("Invalid URL"),
                             QStringLiteral("URL must start with http:// or https://."));
        return;
    }

    QStringList parsedTags;
    const QStringList rawParts = m_inspTagsEdit->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString& part : rawParts)
    {
        for (const QString& tok : part.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        {
            QString cleaned = tok.trimmed().toLower();
            if (cleaned.startsWith(QLatin1Char('#'))) cleaned = cleaned.mid(1);
            if (!cleaned.isEmpty() && !parsedTags.contains(cleaned)) parsedTags.append(cleaned);
        }
    }
    const QString combinedNotes =
        RemindersApiUtil::setInlineTagsInNotes(m_inspNotesEdit->toPlainText().trimmed(), parsedTags);

    const bool hasDate = m_inspHasDateCheck->isChecked();
    const bool hasTime = hasDate && m_inspHasTimeCheck->isChecked();
    const QString targetListId = m_inspListCombo->currentData().toString();

    auto& meta = mutableTaskMeta(m_inspectorListId, m_inspectorTaskId);
    meta.flagged = m_inspFlagCheck->isChecked();
    meta.priority = static_cast<ReminderPriority>(m_inspPriorityCombo->currentData().toInt());
    meta.dueTime = hasTime ? m_inspTimeEdit->time().toString(QStringLiteral("HH:mm")) : QString();
    meta.repeat = hasDate ? static_cast<ReminderRepeat>(m_inspRepeatCombo->currentData().toInt())
                          : ReminderRepeat::Never;
    meta.earlyReminderMinutes = hasDate ? m_inspEarlyCombo->currentData().toInt() : -1;
    meta.url = urlText;
    meta.sectionId = (targetListId == m_inspectorListId) ? m_inspSectionCombo->currentData().toString() : QString();
    RemindersStoreUtil::saveStore(m_store);

    const QString dueIso = hasDate ? m_inspDateEdit->date().toString(QStringLiteral("yyyy-MM-dd"))
                                   : QStringLiteral("-");
    const QString srcList = m_inspectorListId;
    const QString srcTask = m_inspectorTaskId;
    m_client.updateTask(srcList, srcTask, newTitle, combinedNotes, dueIso);

    if (!targetListId.isEmpty() && targetListId != srcList)
    {
        m_client.moveTaskToList(srcList, srcTask, targetListId);
        closeInspector();
    }
    else
    {
        updateSmartTiles();
        rebuildTasks();
    }
}

void RemindersWindow::promptPreferences()
{
    const bool modern = (m_theme.era == FinderEra::BigSur || m_theme.era == FinderEra::LiquidGlass);
    QDialog dlg(this);
    dlg.setWindowTitle(modern ? QStringLiteral("Reminders Settings") : QStringLiteral("Reminders Preferences"));
    dlg.resize(420, 340);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));

    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* defListCombo = new QComboBox(&dlg);
    defListCombo->addItem(QStringLiteral("First available list"), QString());
    for (const auto& l : m_client.lists())
    {
        const ListMeta lm = listMetaFor(l.id);
        defListCombo->addItem(makeListBadgeIcon(lm.colorHex, lm.iconId, 14), l.title, l.id);
    }
    defListCombo->setCurrentIndex(qMax(0, defListCombo->findData(m_store.defaultListId)));
    applyFinderComboPalette(defListCombo, m_theme);
    form->addRow(QStringLiteral("Default List:"), defListCombo);

    auto* alertHourCombo = new QComboBox(&dlg);
    for (int h = 6; h <= 22; ++h)
    {
        alertHourCombo->addItem(QTime(h, 0).toString(QStringLiteral("h:mm AP")), h);
    }
    alertHourCombo->setCurrentIndex(qMax(0, alertHourCombo->findData(m_store.defaultTodayAlertHour)));
    applyFinderComboPalette(alertHourCombo, m_theme);
    form->addRow(QStringLiteral("Today Notification:"), alertHourCombo);

    auto* refreshCombo = new QComboBox(&dlg);
    refreshCombo->addItem(QStringLiteral("Manually"), 0);
    refreshCombo->addItem(QStringLiteral("Every minute"), 1);
    refreshCombo->addItem(QStringLiteral("Every 5 minutes"), 5);
    refreshCombo->addItem(QStringLiteral("Every 15 minutes"), 15);
    refreshCombo->addItem(QStringLiteral("Every 30 minutes"), 30);
    refreshCombo->addItem(QStringLiteral("Every hour"), 60);
    refreshCombo->setCurrentIndex(qMax(0, refreshCombo->findData(m_store.refreshIntervalMinutes)));
    applyFinderComboPalette(refreshCombo, m_theme);
    form->addRow(QStringLiteral("Refresh Lists:"), refreshCombo);

    auto* tilesWrap = new QWidget(&dlg);
    auto* tilesCol = new QVBoxLayout(tilesWrap);
    tilesCol->setContentsMargins(0, 0, 0, 0);
    tilesCol->setSpacing(4);
    auto* chkToday = new QCheckBox(QStringLiteral("Today"), tilesWrap);
    auto* chkSched = new QCheckBox(QStringLiteral("Scheduled"), tilesWrap);
    auto* chkAll = new QCheckBox(QStringLiteral("All"), tilesWrap);
    auto* chkFlag = new QCheckBox(QStringLiteral("Flagged"), tilesWrap);
    auto* chkDone = new QCheckBox(QStringLiteral("Completed"), tilesWrap);
    chkToday->setChecked(m_store.showTodayTile);
    chkSched->setChecked(m_store.showScheduledTile);
    chkAll->setChecked(m_store.showAllTile);
    chkFlag->setChecked(m_store.showFlaggedTile);
    chkDone->setChecked(m_store.showCompletedTile);
    for (auto* c : {chkToday, chkSched, chkAll, chkFlag, chkDone}) tilesCol->addWidget(c);
    form->addRow(QStringLiteral("Smart Lists:"), tilesWrap);

    auto* acctRow = new QHBoxLayout();
    const QString email = m_client.accountEmail();
    auto* acctLbl = new QLabel(email.isEmpty() ? QStringLiteral("Not connected") : email, &dlg);
    acctLbl->setTextFormat(Qt::PlainText);
    auto* acctBtn = new QPushButton(QStringLiteral("Internet Accounts\u2026"), &dlg);
    connect(acctBtn, &QPushButton::clicked, &dlg, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });
    acctRow->addWidget(acctLbl, 1);
    acctRow->addWidget(acctBtn);
    form->addRow(QStringLiteral("Account:"), acctRow);

    lay->addLayout(form);
    lay->addStretch();

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    for (auto* b : btns->buttons()) b->setIcon(QIcon());
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted)
    {
        m_store.defaultListId = defListCombo->currentData().toString();
        m_store.defaultTodayAlertHour = alertHourCombo->currentData().toInt();
        m_store.refreshIntervalMinutes = refreshCombo->currentData().toInt();
        m_store.showTodayTile = chkToday->isChecked();
        m_store.showScheduledTile = chkSched->isChecked();
        m_store.showAllTile = chkAll->isChecked();
        m_store.showFlaggedTile = chkFlag->isChecked();
        m_store.showCompletedTile = chkDone->isChecked();
        RemindersStoreUtil::saveStore(m_store);
        applyRefreshInterval();
        updateSmartTiles();
        syncMenuChecks();
    }
}

void RemindersWindow::promptNewList()
{
    if (m_client.isGoogleEnabled() && m_client.isMicrosoftEnabled())
    {
        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("New List"));
        dlg.setStyleSheet(finderDialogStylesheet(m_theme));
        auto* lay = new QVBoxLayout(&dlg);
        auto* form = new QFormLayout;
        auto* nameEdit = new QLineEdit(&dlg);
        nameEdit->setPlaceholderText(QStringLiteral("List name"));
        form->addRow(QStringLiteral("Name:"), nameEdit);
        auto* acctCombo = new QComboBox(&dlg);
        acctCombo->addItem(QStringLiteral("Google"), static_cast<int>(RemindersApiUtil::TaskProvider::Google));
        acctCombo->addItem(QStringLiteral("Microsoft"), static_cast<int>(RemindersApiUtil::TaskProvider::Microsoft));
        if (RemindersApiUtil::isMicrosoftListId(m_selectedListId))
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
                const auto provider = static_cast<RemindersApiUtil::TaskProvider>(acctCombo->currentData().toInt());
                m_client.createList(name, provider);
            }
        }
        return;
    }

    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("New List"), QStringLiteral("List name:"), QLineEdit::Normal,
                              QString(), &ok)
            .trimmed();
    if (ok && !name.isEmpty()) m_client.createList(name);
}

void RemindersWindow::promptEditListInfo(const QString& listId)
{
    QString currentName;
    for (const auto& l : m_client.lists())
    {
        if (l.id == listId)
        {
            currentName = l.title;
            break;
        }
    }
    if (currentName.isEmpty()) return;
    ListMeta meta = listMetaFor(listId);

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("List Info"));
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* nameEdit = new QLineEdit(currentName, &dlg);
    form->addRow(QStringLiteral("Name:"), nameEdit);

    auto* colorCombo = new QComboBox(&dlg);
    for (const auto& pair : RemindersStoreUtil::listColorPalette())
    {
        colorCombo->addItem(makeListBadgeIcon(pair.second, QStringLiteral("list"), 14), pair.first, pair.second);
    }
    colorCombo->setCurrentIndex(qMax(0, colorCombo->findData(meta.colorHex)));
    applyFinderComboPalette(colorCombo, m_theme);
    form->addRow(QStringLiteral("Color:"), colorCombo);

    auto* iconCombo = new QComboBox(&dlg);
    for (const QString& iconId : RemindersStoreUtil::listIconIds())
    {
        iconCombo->addItem(makeListBadgeIcon(meta.colorHex, iconId, 16), iconId, iconId);
    }
    iconCombo->setCurrentIndex(qMax(0, iconCombo->findData(meta.iconId)));
    applyFinderComboPalette(iconCombo, m_theme);
    form->addRow(QStringLiteral("Icon:"), iconCombo);

    auto* typeCombo = new QComboBox(&dlg);
    typeCombo->addItem(QStringLiteral("Standard"), static_cast<int>(ReminderListType::Standard));
    typeCombo->addItem(QStringLiteral("Groceries"), static_cast<int>(ReminderListType::Groceries));
    typeCombo->setCurrentIndex(typeCombo->findData(static_cast<int>(meta.listType)));
    applyFinderComboPalette(typeCombo, m_theme);
    form->addRow(QStringLiteral("List Type:"), typeCombo);

    auto* groupCombo = new QComboBox(&dlg);
    groupCombo->addItem(QStringLiteral("None"), QString());
    for (const auto& g : m_store.groups) groupCombo->addItem(g.name, g.id);
    groupCombo->setCurrentIndex(qMax(0, groupCombo->findData(meta.groupId)));
    applyFinderComboPalette(groupCombo, m_theme);
    form->addRow(QStringLiteral("Group:"), groupCombo);

    lay->addLayout(form);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    for (auto* b : btns->buttons()) b->setIcon(QIcon());
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted)
    {
        auto& saved = mutableListMeta(listId);
        saved.colorHex = colorCombo->currentData().toString();
        saved.iconId = iconCombo->currentData().toString();
        saved.listType = static_cast<ReminderListType>(typeCombo->currentData().toInt());
        saved.groupId = groupCombo->currentData().toString();
        RemindersStoreUtil::saveStore(m_store);

        const QString newName = nameEdit->text().trimmed();
        if (!newName.isEmpty() && newName != currentName)
        {
            m_client.renameList(listId, newName);
        }
        rebuildSidebarLists();
        rebuildTasks();
    }
}

void RemindersWindow::promptNewGroup()
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("New Group"), QStringLiteral("Group name:"), QLineEdit::Normal,
                              QString(), &ok)
            .trimmed();
    if (ok && !name.isEmpty())
    {
        m_store.groups.append({RemindersStoreUtil::newShortId(), name, false});
        RemindersStoreUtil::saveStore(m_store);
        rebuildSidebarLists();
    }
}

void RemindersWindow::promptRenameGroup(const QString& groupId)
{
    for (auto& g : m_store.groups)
    {
        if (g.id != groupId) continue;
        bool ok = false;
        const QString name =
            QInputDialog::getText(this, QStringLiteral("Rename Group"), QStringLiteral("Group name:"),
                                  QLineEdit::Normal, g.name, &ok)
                .trimmed();
        if (ok && !name.isEmpty())
        {
            g.name = name;
            RemindersStoreUtil::saveStore(m_store);
            rebuildSidebarLists();
        }
        break;
    }
}

void RemindersWindow::deleteGroup(const QString& groupId)
{
    for (auto it = m_store.lists.begin(); it != m_store.lists.end(); ++it)
    {
        if (it.value().groupId == groupId) it.value().groupId.clear();
    }
    m_store.groups.erase(
        std::remove_if(m_store.groups.begin(), m_store.groups.end(),
                       [&groupId](const ListGroup& g) { return g.id == groupId; }),
        m_store.groups.end());
    RemindersStoreUtil::saveStore(m_store);
    rebuildSidebarLists();
}

void RemindersWindow::promptNewSection(const QString& listId)
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("New Section"), QStringLiteral("Section name:"), QLineEdit::Normal,
                              QString(), &ok)
            .trimmed();
    if (ok && !name.isEmpty())
    {
        mutableListMeta(listId).sections.append({RemindersStoreUtil::newShortId(), name, false});
        RemindersStoreUtil::saveStore(m_store);
        rebuildTasks();
    }
}

void RemindersWindow::promptRenameSection(const QString& listId, const QString& sectionId)
{
    auto& secs = mutableListMeta(listId).sections;
    for (auto& s : secs)
    {
        if (s.id != sectionId) continue;
        bool ok = false;
        const QString name =
            QInputDialog::getText(this, QStringLiteral("Rename Section"), QStringLiteral("Section name:"),
                                  QLineEdit::Normal, s.name, &ok)
                .trimmed();
        if (ok && !name.isEmpty())
        {
            s.name = name;
            RemindersStoreUtil::saveStore(m_store);
            rebuildTasks();
        }
        break;
    }
}

void RemindersWindow::moveSection(const QString& listId, const QString& sectionId, int delta)
{
    auto& secs = mutableListMeta(listId).sections;
    for (int i = 0; i < secs.size(); ++i)
    {
        if (secs[i].id != sectionId) continue;
        const int target = i + delta;
        if (target >= 0 && target < secs.size())
        {
            secs.swapItemsAt(i, target);
            RemindersStoreUtil::saveStore(m_store);
            rebuildTasks();
        }
        break;
    }
}

void RemindersWindow::deleteSection(const QString& listId, const QString& sectionId)
{
    const QString prefix = listId + QLatin1Char('|');
    for (auto it = m_store.tasks.begin(); it != m_store.tasks.end(); ++it)
    {
        if (it.key().startsWith(prefix) && it.value().sectionId == sectionId)
        {
            it.value().sectionId.clear();
        }
    }
    auto& secs = mutableListMeta(listId).sections;
    secs.erase(std::remove_if(secs.begin(), secs.end(),
                              [&sectionId](const ReminderSection& s) { return s.id == sectionId; }),
               secs.end());
    RemindersStoreUtil::saveStore(m_store);
    rebuildTasks();
}

void RemindersWindow::toggleSectionCollapsed(const QString& listId, const QString& sectionId, bool isGroceryCategory)
{
    auto& lm = mutableListMeta(listId);
    if (isGroceryCategory)
    {
        if (lm.collapsedCategories.contains(sectionId)) lm.collapsedCategories.removeAll(sectionId);
        else lm.collapsedCategories.append(sectionId);
        RemindersStoreUtil::saveStore(m_store);
        rebuildTasks();
        return;
    }
    for (auto& s : lm.sections)
    {
        if (s.id == sectionId)
        {
            s.collapsed = !s.collapsed;
            RemindersStoreUtil::saveStore(m_store);
            rebuildTasks();
            break;
        }
    }
}

void RemindersWindow::promptAddSubtask(const RemindersApiUtil::Task& parentTask)
{
    bool ok = false;
    const QString title =
        QInputDialog::getText(this, QStringLiteral("Add Subtask"), QStringLiteral("Subtask title:"),
                              QLineEdit::Normal, QString(), &ok)
            .trimmed();
    if (!ok || title.isEmpty()) return;
    const QString effectiveParent = parentTask.parentId.isEmpty() ? parentTask.id : parentTask.parentId;
    m_client.createTask(parentTask.listId, title, QString(), QString(), effectiveParent);
}

void RemindersWindow::promoteSubtask(const RemindersApiUtil::Task& task)
{
    if (task.parentId.isEmpty()) return;
    m_client.moveTask(task.listId, task.id, QString(), QString());
}

void RemindersWindow::assignTaskSection(const QString& listId, const QString& taskId, const QString& sectionId)
{
    const auto* task = findTask(listId, taskId);
    if (!task) return;
    mutableTaskMeta(listId, taskId).sectionId = sectionId;
    RemindersStoreUtil::saveStore(m_store);
    if (!task->parentId.isEmpty())
    {
        m_client.moveTask(listId, taskId, QString(), QString());
        return;
    }
    rebuildTasks();
}

void RemindersWindow::reorderTaskRelative(const QString& srcListId, const QString& srcTaskId,
                                          const QString& targetListId, const QString& targetTaskId, bool after)
{
    if (srcListId != targetListId)
    {
        m_client.moveTaskToList(srcListId, srcTaskId, targetListId);
        return;
    }
    if (srcTaskId == targetTaskId) return;

    const auto* target = findTask(targetListId, targetTaskId);
    if (!target) return;

    const QString targetParent = target->parentId;
    const QString targetSec = taskMetaFor(targetListId, targetTaskId).sectionId;

    // Collect siblings in current order, excluding the dragged task itself.
    QStringList siblingIds;
    for (const auto& t : m_client.tasks())
    {
        if (t.listId == srcListId && t.parentId == targetParent && t.id != srcTaskId)
        {
            siblingIds.append(t.id);
        }
    }
    const int idx = siblingIds.indexOf(targetTaskId);
    QString previousId;
    if (idx >= 0)
    {
        if (after) previousId = targetTaskId;
        else if (idx > 0) previousId = siblingIds[idx - 1];
    }

    auto& lm = mutableListMeta(srcListId);
    if (lm.sortMode != ReminderSortMode::Manual)
    {
        lm.sortMode = ReminderSortMode::Manual;
    }
    mutableTaskMeta(srcListId, srcTaskId).sectionId = targetSec;
    RemindersStoreUtil::saveStore(m_store);
    syncMenuChecks();
    m_client.moveTask(srcListId, srcTaskId, targetParent, previousId);
}

void RemindersWindow::nestTaskUnder(const QString& srcListId, const QString& srcTaskId,
                                    const QString& targetListId, const QString& targetTaskId)
{
    if (srcListId != targetListId || srcTaskId == targetTaskId) return;
    const auto* target = findTask(targetListId, targetTaskId);
    if (!target) return;

    const QString effectiveParent = target->parentId.isEmpty() ? target->id : target->parentId;
    if (effectiveParent == srcTaskId) return;

    // Google Tasks only allows 1 level of subtasks; avoid nesting a parent that already has children.
    for (const auto& t : m_client.tasks())
    {
        if (t.listId == srcListId && t.parentId == srcTaskId)
        {
            m_statusLabel->setText(QStringLiteral("Cannot nest a reminder that already has subtasks."));
            return;
        }
    }

    mutableTaskMeta(srcListId, srcTaskId).sectionId = taskMetaFor(targetListId, effectiveParent).sectionId;
    RemindersStoreUtil::saveStore(m_store);
    m_client.moveTask(srcListId, srcTaskId, effectiveParent, QString());
}

void RemindersWindow::handleDropListOnList(const QString& draggedListId, const QString& targetListId)
{
    if (draggedListId.isEmpty() || targetListId.isEmpty() || draggedListId == targetListId) return;
    const QString targetGroup = listMetaFor(targetListId).groupId;
    if (!targetGroup.isEmpty())
    {
        mutableListMeta(draggedListId).groupId = targetGroup;
        RemindersStoreUtil::saveStore(m_store);
        rebuildSidebarLists();
        return;
    }
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("New Group"), QStringLiteral("Group name:"), QLineEdit::Normal,
                              QString(), &ok)
            .trimmed();
    if (!ok || name.isEmpty()) return;
    const QString groupId = RemindersStoreUtil::newShortId();
    m_store.groups.append({groupId, name, false});
    mutableListMeta(targetListId).groupId = groupId;
    mutableListMeta(draggedListId).groupId = groupId;
    RemindersStoreUtil::saveStore(m_store);
    rebuildSidebarLists();
}

void RemindersWindow::handleDropListOnGroup(const QString& draggedListId, const QString& groupId)
{
    if (draggedListId.isEmpty() || groupId.isEmpty()) return;
    mutableListMeta(draggedListId).groupId = groupId;
    RemindersStoreUtil::saveStore(m_store);
    rebuildSidebarLists();
}

void RemindersWindow::handleUngroupList(const QString& draggedListId)
{
    if (draggedListId.isEmpty() || listMetaFor(draggedListId).groupId.isEmpty()) return;
    mutableListMeta(draggedListId).groupId.clear();
    RemindersStoreUtil::saveStore(m_store);
    rebuildSidebarLists();
}

void RemindersWindow::promptSaveListAsTemplate(const QString& listId)
{
    QString defaultName;
    for (const auto& l : m_client.lists())
    {
        if (l.id == listId)
        {
            defaultName = l.title;
            break;
        }
    }
    if (defaultName.isEmpty()) return;
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, QStringLiteral("Save List as Template"), QStringLiteral("Template name:"),
                              QLineEdit::Normal, defaultName, &ok)
            .trimmed();
    if (!ok || name.isEmpty()) return;

    const ListTemplate tpl =
        RemindersStoreUtil::makeListTemplate(name, listId, listMetaFor(listId), m_client.tasks(), m_store.tasks);
    m_store.templates.append(tpl);
    RemindersStoreUtil::saveStore(m_store);
    m_statusLabel->setText(QStringLiteral("Saved template \u201C%1\u201D (%2 items).").arg(tpl.name).arg(tpl.items.size()));
}

void RemindersWindow::promptNewListFromTemplate()
{
    if (m_store.templates.isEmpty())
    {
        QMessageBox::information(this, QStringLiteral("New List from Template"),
                                 QStringLiteral("No saved templates yet. Right-click a list and choose \u201CSave as Template\u2026\u201D first."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("New List from Template"));
    dlg.resize(400, 340);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));

    auto* lay = new QVBoxLayout(&dlg);
    auto* listWidget = new QListWidget(&dlg);
    auto populate = [&]() {
        listWidget->clear();
        for (const auto& tpl : m_store.templates)
        {
            auto* it = new QListWidgetItem(
                makeListBadgeIcon(tpl.colorHex, tpl.iconId, 18),
                QStringLiteral("%1   (%2 items)").arg(tpl.name).arg(tpl.items.size()),
                listWidget);
            it->setData(Qt::UserRole, tpl.id);
        }
        if (listWidget->count() > 0) listWidget->setCurrentRow(0);
    };
    populate();
    lay->addWidget(listWidget, 1);

    auto* form = new QFormLayout();
    auto* nameEdit = new QLineEdit(&dlg);
    if (!m_store.templates.isEmpty()) nameEdit->setText(m_store.templates.first().name);
    form->addRow(QStringLiteral("New List Name:"), nameEdit);
    lay->addLayout(form);

    connect(listWidget, &QListWidget::currentRowChanged, &dlg, [&](int row) {
        if (row >= 0 && row < m_store.templates.size())
        {
            nameEdit->setText(m_store.templates[row].name);
        }
    });

    auto* btnRow = new QHBoxLayout();
    auto* delTplBtn = new QPushButton(QStringLiteral("Delete Template"), &dlg);
    delTplBtn->setStyleSheet(QStringLiteral("color: #ff3b30;"));
    connect(delTplBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = listWidget->currentRow();
        if (row < 0 || row >= m_store.templates.size()) return;
        m_store.templates.removeAt(row);
        RemindersStoreUtil::saveStore(m_store);
        populate();
        if (m_store.templates.isEmpty()) dlg.reject();
    });
    btnRow->addWidget(delTplBtn);
    btnRow->addStretch();

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Cancel, &dlg);
    auto* createBtn = btns->addButton(QStringLiteral("Create List"), QDialogButtonBox::AcceptRole);
    createBtn->setDefault(true);
    for (auto* b : btns->buttons()) b->setIcon(QIcon());
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    btnRow->addWidget(btns);
    lay->addLayout(btnRow);

    if (dlg.exec() == QDialog::Accepted)
    {
        const int row = listWidget->currentRow();
        const QString newName = nameEdit->text().trimmed();
        if (row < 0 || row >= m_store.templates.size() || newName.isEmpty()) return;
        m_pendingTemplate = m_store.templates[row];
        m_hasPendingTemplate = true;
        m_client.createList(newName);
    }
}

void RemindersWindow::promptNewOrEditSmartList(const QString& smartId)
{
    int existingIdx = -1;
    CustomSmartList sl;
    if (!smartId.isEmpty())
    {
        for (int i = 0; i < m_store.smartLists.size(); ++i)
        {
            if (m_store.smartLists[i].id == smartId)
            {
                existingIdx = i;
                sl = m_store.smartLists[i];
                break;
            }
        }
    }
    if (existingIdx < 0) sl.id = RemindersStoreUtil::newShortId();

    QDialog dlg(this);
    dlg.setWindowTitle(existingIdx >= 0 ? QStringLiteral("Edit Smart List") : QStringLiteral("New Smart List"));
    dlg.setStyleSheet(finderDialogStylesheet(m_theme));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* nameEdit = new QLineEdit(sl.name, &dlg);
    form->addRow(QStringLiteral("Name:"), nameEdit);

    auto* tagEdit = new QLineEdit(sl.tagFilter, &dlg);
    tagEdit->setPlaceholderText(QStringLiteral("Optional #tag"));
    form->addRow(QStringLiteral("Tag:"), tagEdit);

    auto* flagCheck = new QCheckBox(QStringLiteral("Flagged only"), &dlg);
    flagCheck->setChecked(sl.flaggedOnly);
    form->addRow(QString(), flagCheck);

    auto* prioCombo = new QComboBox(&dlg);
    prioCombo->addItem(QStringLiteral("Any priority"), 0);
    prioCombo->addItem(QStringLiteral("Low or higher"), 1);
    prioCombo->addItem(QStringLiteral("Medium or higher"), 2);
    prioCombo->addItem(QStringLiteral("High only"), 3);
    prioCombo->setCurrentIndex(qMax(0, prioCombo->findData(sl.minPriority)));
    applyFinderComboPalette(prioCombo, m_theme);
    form->addRow(QStringLiteral("Priority:"), prioCombo);

    auto* dueCombo = new QComboBox(&dlg);
    dueCombo->addItem(QStringLiteral("Any date"), 0);
    dueCombo->addItem(QStringLiteral("Today or overdue"), 1);
    dueCombo->addItem(QStringLiteral("Next 7 days"), 2);
    dueCombo->addItem(QStringLiteral("Any scheduled"), 3);
    dueCombo->setCurrentIndex(qMax(0, dueCombo->findData(sl.dueFilter)));
    applyFinderComboPalette(dueCombo, m_theme);
    form->addRow(QStringLiteral("Due:"), dueCombo);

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
        sl.name = name;
        sl.tagFilter = tagEdit->text().trimmed();
        sl.flaggedOnly = flagCheck->isChecked();
        sl.minPriority = prioCombo->currentData().toInt();
        sl.dueFilter = dueCombo->currentData().toInt();
        if (existingIdx >= 0) m_store.smartLists[existingIdx] = sl;
        else m_store.smartLists.append(sl);
        RemindersStoreUtil::saveStore(m_store);
        rebuildSidebarLists();
        if (m_filter == SmartFilter::CustomSmartList && m_selectedSmartId == sl.id) rebuildTasks();
    }
}

void RemindersWindow::deleteCustomSmartList(const QString& smartId)
{
    m_store.smartLists.erase(
        std::remove_if(m_store.smartLists.begin(), m_store.smartLists.end(),
                       [&smartId](const CustomSmartList& s) { return s.id == smartId; }),
        m_store.smartLists.end());
    RemindersStoreUtil::saveStore(m_store);
    if (m_filter == SmartFilter::CustomSmartList && m_selectedSmartId == smartId)
    {
        selectSmartFilter(SmartFilter::Today);
    }
    rebuildSidebarLists();
}

void RemindersWindow::showTaskContextMenu(const RemindersApiUtil::Task& task, const QPoint& globalPos)
{
    const TaskMeta meta = taskMetaFor(task.listId, task.id);
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* editAct = menu.addAction(QStringLiteral("Get Info\u2026"));
    auto* toggleAct = menu.addAction(task.completed ? QStringLiteral("Mark Incomplete") : QStringLiteral("Mark Completed"));
    auto* flagAct = menu.addAction(meta.flagged ? QStringLiteral("Unflag") : QStringLiteral("Flag"));
    auto* subAct = menu.addAction(QStringLiteral("Add Subtask\u2026"));
    QAction* promoteAct = !task.parentId.isEmpty() ? menu.addAction(QStringLiteral("Promote to Top-Level")) : nullptr;

    auto* prioMenu = menu.addMenu(QStringLiteral("Priority"));
    auto* pNone = prioMenu->addAction(QStringLiteral("None"));
    auto* pLow = prioMenu->addAction(QStringLiteral("Low"));
    auto* pMed = prioMenu->addAction(QStringLiteral("Medium"));
    auto* pHigh = prioMenu->addAction(QStringLiteral("High"));

    QHash<QAction*, QString> secMap;
    const ListMeta lm = listMetaFor(task.listId);
    if (lm.listType == ReminderListType::Standard && !lm.sections.isEmpty())
    {
        auto* secMenu = menu.addMenu(QStringLiteral("Move to Section"));
        secMap.insert(secMenu->addAction(QStringLiteral("Others")), QString());
        for (const auto& s : lm.sections)
        {
            secMap.insert(secMenu->addAction(s.name), s.id);
        }
    }

    auto* moveMenu = menu.addMenu(QStringLiteral("Move to List"));
    QHash<QAction*, QString> moveMap;
    const bool bothProviders = m_client.isGoogleEnabled() && m_client.isMicrosoftEnabled();
    for (const auto& l : m_client.lists())
    {
        if (l.id == task.listId) continue;
        const QString label = bothProviders
                                  ? QStringLiteral("%1 (%2)").arg(
                                        l.title,
                                        l.provider == RemindersApiUtil::TaskProvider::Microsoft
                                            ? QStringLiteral("Microsoft")
                                            : QStringLiteral("Google"))
                                  : l.title;
        moveMap.insert(moveMenu->addAction(label), l.id);
    }
    moveMenu->setEnabled(!moveMap.isEmpty());

    menu.addSeparator();
    auto* delAct = menu.addAction(QStringLiteral("Delete"));

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == editAct) openEditDialog(task);
    else if (chosen == toggleAct) handleTaskCompletionToggle(task.listId, task.id, !task.completed);
    else if (chosen == flagAct) toggleFlag(task.listId, task.id);
    else if (chosen == subAct) promptAddSubtask(task);
    else if (promoteAct && chosen == promoteAct) promoteSubtask(task);
    else if (chosen == pNone) setPriority(task.listId, task.id, ReminderPriority::None);
    else if (chosen == pLow) setPriority(task.listId, task.id, ReminderPriority::Low);
    else if (chosen == pMed) setPriority(task.listId, task.id, ReminderPriority::Medium);
    else if (chosen == pHigh) setPriority(task.listId, task.id, ReminderPriority::High);
    else if (secMap.contains(chosen)) assignTaskSection(task.listId, task.id, secMap.value(chosen));
    else if (moveMap.contains(chosen)) m_client.moveTaskToList(task.listId, task.id, moveMap.value(chosen));
    else if (chosen == delAct)
    {
        if (askPlainQuestion(this, QStringLiteral("Delete Reminder"),
                             QStringLiteral("Delete \u201C%1\u201D?").arg(task.title)) == QMessageBox::Yes)
        {
            m_client.deleteTask(task.listId, task.id);
        }
    }
}

void RemindersWindow::showSectionContextMenu(const QString& listId, const QString& sectionId, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* addAct = menu.addAction(QStringLiteral("Add Reminder Here\u2026"));
    auto* renAct = menu.addAction(QStringLiteral("Rename Section\u2026"));
    auto* upAct = menu.addAction(QStringLiteral("Move Up / Left"));
    auto* downAct = menu.addAction(QStringLiteral("Move Down / Right"));
    menu.addSeparator();
    auto* delAct = menu.addAction(QStringLiteral("Delete Section"));

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == addAct)
    {
        bool ok = false;
        const QString title = QInputDialog::getText(this, QStringLiteral("New Reminder"), QStringLiteral("Title:"),
                                                    QLineEdit::Normal, QString(), &ok)
                                  .trimmed();
        if (ok && !title.isEmpty()) quickAddToSection(listId, sectionId, title);
    }
    else if (chosen == renAct) promptRenameSection(listId, sectionId);
    else if (chosen == upAct) moveSection(listId, sectionId, -1);
    else if (chosen == downAct) moveSection(listId, sectionId, +1);
    else if (chosen == delAct) deleteSection(listId, sectionId);
}

void RemindersWindow::showListContextMenu(const RemindersApiUtil::TaskList& list, const QPoint& globalPos)
{
    const ListMeta lm = listMetaFor(list.id);
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* infoAct = menu.addAction(QStringLiteral("Show List Info\u2026"));
    auto* pinAct = menu.addAction(lm.pinned ? QStringLiteral("Unpin List") : QStringLiteral("Pin List"));
    auto* secAct = menu.addAction(QStringLiteral("Add Section\u2026"));
    auto* tplAct = menu.addAction(QStringLiteral("Save as Template\u2026"));
    auto* clearAct = menu.addAction(QStringLiteral("Clear Completed\u2026"));
    menu.addSeparator();
    auto* delAct = menu.addAction(QStringLiteral("Delete List"));

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == infoAct) promptEditListInfo(list.id);
    else if (chosen == pinAct)
    {
        mutableListMeta(list.id).pinned = !lm.pinned;
        RemindersStoreUtil::saveStore(m_store);
        rebuildSidebarLists();
    }
    else if (chosen == secAct) promptNewSection(list.id);
    else if (chosen == tplAct) promptSaveListAsTemplate(list.id);
    else if (chosen == clearAct) m_client.clearCompleted(list.id);
    else if (chosen == delAct)
    {
        if (askPlainQuestion(this, QStringLiteral("Delete List"),
                             QStringLiteral("Delete \u201C%1\u201D and all its reminders?").arg(list.title)) == QMessageBox::Yes)
        {
            m_client.deleteList(list.id);
        }
    }
}

void RemindersWindow::showGroupContextMenu(const ListGroup& group, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* renAct = menu.addAction(QStringLiteral("Rename Group\u2026"));
    auto* delAct = menu.addAction(QStringLiteral("Delete Group"));
    QAction* chosen = menu.exec(globalPos);
    if (chosen == renAct) promptRenameGroup(group.id);
    else if (chosen == delAct) deleteGroup(group.id);
}

void RemindersWindow::showSmartListContextMenu(const CustomSmartList& sl, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* editAct = menu.addAction(QStringLiteral("Edit Smart List\u2026"));
    auto* delAct = menu.addAction(QStringLiteral("Delete Smart List"));
    QAction* chosen = menu.exec(globalPos);
    if (chosen == editAct) promptNewOrEditSmartList(sl.id);
    else if (chosen == delAct) deleteCustomSmartList(sl.id);
}
