#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "calendar-window.hpp"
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
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSaveFile>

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

QString sanitizeExportFileName(const QString& title, const QString& fallback)
{
    QString out;
    out.reserve(title.size());
    for (const QChar ch : title)
    {
        if (ch == QLatin1Char('/') || ch == QLatin1Char('\\') || ch.unicode() < 0x20 || ch.unicode() == 0x7f)
        {
            out.append(QLatin1Char('_'));
        }
        else
        {
            out.append(ch);
        }
    }
    out.replace(QLatin1String(".."), QStringLiteral("_"));
    out = out.simplified();
    if (out.isEmpty())
    {
        return fallback;
    }
    return out.left(80);
}

} // namespace
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimeEdit>
#include <QTimeZone>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace
{

constexpr const char* kEventDragMime = "application/x-mavernix-calendar-event";

QIcon makeDotIcon(const QString& colorHex, int size = 12)
{
    QPixmap pix(size, size);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(colorHex));
    p.drawEllipse(1, 1, size - 2, size - 2);
    return QIcon(pix);
}

QColor alphaColor(const QColor& base, double alpha)
{
    return finderScaledAlpha(base, alpha);
}

QColor pillTextColorFor(const QColor& bg)
{
    const double lum = (0.299 * bg.red() + 0.587 * bg.green() + 0.114 * bg.blue()) / 255.0;
    return lum > 0.65 ? QColor(QStringLiteral("#1d1d1f")) : QColor(QStringLiteral("#ffffff"));
}

QColor gridLineColor(const FinderThemeSpec& theme)
{
    if (theme.era == FinderEra::LiquidGlass)
    {
        return theme.dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 20);
    }
    return theme.dark ? QColor(QStringLiteral("#38383a")) : QColor(QStringLiteral("#d6d6dc"));
}

QColor cellBgColor(const FinderThemeSpec& theme, bool inMonth, bool isWeekend)
{
    if (!inMonth)
    {
        return theme.dark ? QColor(QStringLiteral("#18181a")) : QColor(QStringLiteral("#f1f1f4"));
    }
    if (isWeekend)
    {
        return theme.dark ? QColor(QStringLiteral("#222226")) : QColor(QStringLiteral("#f7f7fa"));
    }
    return theme.contentBg;
}

QString dayAgendaHeading(const QDate& date)
{
    const QDate today = QDate::currentDate();
    if (date == today)
    {
        return QStringLiteral("Today \u2014 %1").arg(date.toString(QStringLiteral("ddd, MMM d")));
    }
    if (date == today.addDays(1))
    {
        return QStringLiteral("Tomorrow \u2014 %1").arg(date.toString(QStringLiteral("ddd, MMM d")));
    }
    return date.toString(QStringLiteral("ddd, MMM d"));
}

QString shortWeekdayLabel(int qtDayOfWeek)
{
    static const QString kNames[7] = {
        QStringLiteral("Mon"), QStringLiteral("Tue"), QStringLiteral("Wed"), QStringLiteral("Thu"),
        QStringLiteral("Fri"), QStringLiteral("Sat"), QStringLiteral("Sun"),
    };
    return kNames[qBound(1, qtDayOfWeek, 7) - 1];
}

QString oneLetterWeekday(int qtDayOfWeek)
{
    static const QString kLetters[7] = {
        QStringLiteral("M"), QStringLiteral("T"), QStringLiteral("W"), QStringLiteral("T"),
        QStringLiteral("F"), QStringLiteral("S"), QStringLiteral("S"),
    };
    return kLetters[qBound(1, qtDayOfWeek, 7) - 1];
}

QString eventSummaryText(const CalendarApiUtil::CalendarEvent& ev, const QTimeZone& tz)
{
    const QString timeStr = CalendarPrefsUtil::formatEventTimeForZone(ev, tz);
    QString line = QStringLiteral("%1  %2").arg(timeStr, ev.title);
    if (!ev.location.isEmpty())
    {
        line += QStringLiteral("\n%1").arg(ev.location);
    }
    return line;
}

QString eventDisplayLabel(const CalendarApiUtil::CalendarEvent& ev, const QTimeZone& tz)
{
    if (ev.allDay)
    {
        return ev.title;
    }
    return QStringLiteral("%1 %2").arg(CalendarPrefsUtil::formatEventTimeForZone(ev, tz), ev.title);
}

QString formatHourLabel(int hour)
{
    if (hour == 0)
    {
        return QStringLiteral("12 AM");
    }
    if (hour < 12)
    {
        return QStringLiteral("%1 AM").arg(hour);
    }
    if (hour == 12)
    {
        return QStringLiteral("12 PM");
    }
    return QStringLiteral("%1 PM").arg(hour - 12);
}

QByteArray encodeEventDrag(const QString& calId, const QString& evId)
{
    return (calId + QLatin1Char('\n') + evId).toUtf8();
}

bool decodeEventDrag(const QMimeData* mime, QString& calIdOut, QString& evIdOut)
{
    if (!mime || !mime->hasFormat(QLatin1String(kEventDragMime)))
    {
        return false;
    }
    const QList<QByteArray> parts = mime->data(QLatin1String(kEventDragMime)).split('\n');
    if (parts.size() != 2)
    {
        return false;
    }
    calIdOut = QString::fromUtf8(parts[0]);
    evIdOut = QString::fromUtf8(parts[1]);
    return !calIdOut.isEmpty() && !evIdOut.isEmpty();
}

// --- Month view widgets ---

class ClickableDayCell : public QFrame
{
  public:
    ClickableDayCell(const QDate& date, const QColor& bgColor, bool selected, const QColor& selectedFill,
                     const QColor& selectedBorder, std::function<void(const QDate&)> onClick,
                     std::function<void(const QDate&)> onDoubleClick,
                     std::function<void(const QDate&, const QPoint&)> onContextMenu,
                     std::function<void(const QString&, const QString&, const QDate&)> onEventDrop,
                     QWidget* parent = nullptr)
        : QFrame(parent), m_date(date), m_bgColor(bgColor), m_selected(selected), m_selectedFill(selectedFill),
          m_selectedBorder(selectedBorder), m_onClick(std::move(onClick)), m_onDoubleClick(std::move(onDoubleClick)),
          m_onContextMenu(std::move(onContextMenu)), m_onEventDrop(std::move(onEventDrop))
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        setMinimumWidth(0);
        setMinimumHeight(88);
        setAcceptDrops(true);
        setAutoFillBackground(false);
    }

    QSize sizeHint() const override { return QSize(0, 88); }
    QSize minimumSizeHint() const override { return QSize(0, 88); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), m_bgColor);
        if (m_selected || m_dropHighlight)
        {
            QColor fill = m_selectedFill;
            if (m_dropHighlight)
            {
                fill.setAlphaF(qMin(0.45, fill.alphaF() + 0.14));
            }
            p.fillRect(rect(), fill);
            QPen pen(m_selectedBorder, m_dropHighlight ? 2.5 : 2.0);
            pen.setJoinStyle(Qt::MiterJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawRect(rect().adjusted(1, 1, -1, -1));
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_onClick)
        {
            m_onClick(m_date);
        }
        QFrame::mousePressEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_onDoubleClick)
        {
            m_onDoubleClick(m_date);
            event->accept();
            return;
        }
        QFrame::mouseDoubleClickEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent* event) override
    {
        if (m_onContextMenu)
        {
            m_onContextMenu(m_date, event->globalPos());
            event->accept();
            return;
        }
        QFrame::contextMenuEvent(event);
    }

    void dragEnterEvent(QDragEnterEvent* event) override
    {
        QString calId, evId;
        if (decodeEventDrag(event->mimeData(), calId, evId))
        {
            m_dropHighlight = true;
            update();
            event->acceptProposedAction();
            return;
        }
        event->ignore();
    }

    void dragLeaveEvent(QDragLeaveEvent*) override
    {
        if (m_dropHighlight)
        {
            m_dropHighlight = false;
            update();
        }
    }

    void dropEvent(QDropEvent* event) override
    {
        m_dropHighlight = false;
        update();
        QString calId, evId;
        if (decodeEventDrag(event->mimeData(), calId, evId) && m_onEventDrop)
        {
            m_onEventDrop(calId, evId, m_date);
            event->acceptProposedAction();
            return;
        }
        event->ignore();
    }

  private:
    QDate m_date;
    QColor m_bgColor;
    bool m_selected = false;
    bool m_dropHighlight = false;
    QColor m_selectedFill;
    QColor m_selectedBorder;
    std::function<void(const QDate&)> m_onClick;
    std::function<void(const QDate&)> m_onDoubleClick;
    std::function<void(const QDate&, const QPoint&)> m_onContextMenu;
    std::function<void(const QString&, const QString&, const QDate&)> m_onEventDrop;
};

class ElidedEventPill : public QPushButton
{
  public:
    ElidedEventPill(const CalendarApiUtil::CalendarEvent& ev, const QString& text, bool selected, bool isDark,
                    const QColor& accent, std::function<void()> onSelect, std::function<void()> onOpen,
                    std::function<void(const QPoint&)> onMenu, QWidget* parent = nullptr)
        : QPushButton(parent), m_event(ev), m_text(text), m_color(ev.color), m_selected(selected), m_isDark(isDark),
          m_accent(accent), m_onSelect(std::move(onSelect)), m_onOpen(std::move(onOpen)), m_onMenu(std::move(onMenu))
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setMinimumWidth(0);
        setFixedHeight(20);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
    }

    QSize sizeHint() const override { return QSize(0, 20); }
    QSize minimumSizeHint() const override { return QSize(0, 20); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.0, 0.5, 0.0, -0.5);
        const bool hovered = underMouse();
        const bool pressed = isDown();

        if (m_event.allDay || m_selected)
        {
            QColor bg = m_selected && !m_event.allDay ? m_accent : m_color;
            if (pressed)
            {
                bg = bg.darker(118);
            }
            else if (hovered)
            {
                bg = bg.darker(108);
            }
            QPainterPath path;
            path.addRoundedRect(r, 4.0, 4.0);
            p.fillPath(path, bg);
            if (m_selected && m_event.allDay)
            {
                p.setPen(QPen(m_isDark ? Qt::white : QColor(0, 0, 0, 140), 1.5));
                p.drawPath(path);
            }

            QFont f = font();
            f.setPixelSize(10);
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            p.setPen(pillTextColorFor(bg));

            const QRect textRect = rect().adjusted(5, 0, -5, 0);
            if (textRect.width() > 0)
            {
                p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                           p.fontMetrics().elidedText(m_text, Qt::ElideRight, textRect.width()));
            }
        }
        else
        {
            QColor bg = m_color;
            bg.setAlphaF(pressed ? 0.30 : (hovered ? 0.24 : 0.16));
            QPainterPath path;
            path.addRoundedRect(r, 3.0, 3.0);
            p.save();
            p.setClipPath(path);
            p.fillRect(r, bg);
            p.fillRect(QRectF(r.left(), r.top(), 3.0, r.height()), m_color);
            p.restore();

            QFont f = font();
            f.setPixelSize(10);
            p.setFont(f);
            p.setPen(m_isDark ? QColor(QStringLiteral("#f2f2f7")) : QColor(QStringLiteral("#1d1d1f")));

            const QRect textRect = rect().adjusted(6, 0, -4, 0);
            if (textRect.width() > 0)
            {
                p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                           p.fontMetrics().elidedText(m_text, Qt::ElideRight, textRect.width()));
            }
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            m_dragStart = event->pos();
            m_dragStarted = false;
            if (m_onSelect)
            {
                m_onSelect();
            }
        }
        QPushButton::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if ((event->buttons() & Qt::LeftButton) && m_event.writable && !m_dragStarted &&
            (event->pos() - m_dragStart).manhattanLength() >= QApplication::startDragDistance())
        {
            m_dragStarted = true;
            auto* drag = new QDrag(this);
            auto* mime = new QMimeData();
            mime->setData(QLatin1String(kEventDragMime), encodeEventDrag(m_event.calendarId, m_event.id));
            drag->setMimeData(mime);
            drag->setPixmap(grab());
            drag->exec(Qt::MoveAction);
            return;
        }
        QPushButton::mouseMoveEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_onOpen)
        {
            m_onOpen();
            event->accept();
            return;
        }
        QPushButton::mouseDoubleClickEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent* event) override
    {
        if (m_onMenu)
        {
            m_onMenu(event->globalPos());
            event->accept();
            return;
        }
        QPushButton::contextMenuEvent(event);
    }

  private:
    CalendarApiUtil::CalendarEvent m_event;
    QString m_text;
    QColor m_color;
    bool m_selected = false;
    bool m_isDark = false;
    QColor m_accent;
    QPoint m_dragStart;
    bool m_dragStarted = false;
    std::function<void()> m_onSelect;
    std::function<void()> m_onOpen;
    std::function<void(const QPoint&)> m_onMenu;
};

} // namespace

// --- Sidebar MiniMonthWidget ---

class MiniMonthWidget : public QWidget
{
  public:
    explicit MiniMonthWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(178);
        setMaximumHeight(196);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
    }

    void setData(const QDate& displayMonth, const QDate& selectedDate, int startWeekOn, bool showWeekNumbers,
                 const QSet<QDate>& daysWithEvents, const FinderThemeSpec& theme)
    {
        m_displayMonth = QDate(displayMonth.year(), displayMonth.month(), 1);
        m_selectedDate = selectedDate;
        m_startWeekOn = qBound(1, startWeekOn, 7);
        m_showWeekNumbers = showWeekNumbers;
        m_daysWithEvents = daysWithEvents;
        m_theme = theme;
        update();
    }

    std::function<void(int)> onMonthDelta;
    std::function<void(const QDate&)> onDateClicked;

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRect r = rect();
        const int headerH = 24;
        const int weekHeaderH = 18;
        const int wnColW = m_showWeekNumbers ? 20 : 0;
        const int gridTop = headerH + weekHeaderH;
        const qreal cellW = (r.width() - wnColW) / 7.0;
        const qreal cellH = (r.height() - gridTop - 2) / 6.0;

        // Month header + chevrons
        QFont hf = font();
        hf.setPixelSize(12);
        hf.setBold(true);
        p.setFont(hf);
        p.setPen(m_theme.sidebarText);
        p.drawText(QRect(24, 0, r.width() - 48, headerH), Qt::AlignCenter,
                   m_displayMonth.toString(QStringLiteral("MMMM yyyy")));

        m_prevRect = QRect(2, 2, 20, 20);
        m_nextRect = QRect(r.width() - 22, 2, 20, 20);
        p.setPen(m_theme.sidebarMuted);
        p.drawText(m_prevRect, Qt::AlignCenter, QStringLiteral("\u2039"));
        p.drawText(m_nextRect, Qt::AlignCenter, QStringLiteral("\u203A"));

        // Weekday row
        QFont wf = font();
        wf.setPixelSize(10);
        wf.setWeight(QFont::DemiBold);
        p.setFont(wf);
        p.setPen(m_theme.sidebarMuted);
        for (int c = 0; c < 7; ++c)
        {
            const int dow = ((m_startWeekOn - 1 + c) % 7) + 1;
            p.drawText(QRectF(wnColW + c * cellW, headerH, cellW, weekHeaderH), Qt::AlignCenter,
                       oneLetterWeekday(dow));
        }

        const QDate today = QDate::currentDate();
        const QDate gridStart = CalendarPrefsUtil::startOfWeekFor(m_displayMonth, m_startWeekOn);
        m_gridStart = gridStart;

        QFont df = font();
        df.setPixelSize(10);
        p.setFont(df);

        for (int row = 0; row < 6; ++row)
        {
            const qreal y = gridTop + row * cellH;
            if (m_showWeekNumbers)
            {
                p.setPen(alphaColor(m_theme.sidebarMuted, 0.7));
                p.drawText(QRectF(0, y, wnColW - 2, cellH), Qt::AlignRight | Qt::AlignVCenter,
                           QString::number(CalendarPrefsUtil::isoWeekNumber(gridStart.addDays(row * 7))));
            }
            for (int col = 0; col < 7; ++col)
            {
                const QDate d = gridStart.addDays(row * 7 + col);
                const bool inMonth = (d.month() == m_displayMonth.month());
                const bool isToday = (d == today);
                const bool isSelected = (d == m_selectedDate);
                const QRectF cell(wnColW + col * cellW, y, cellW, cellH);

                const qreal dia = qMin(cellW, cellH) - 2.0;
                const QRectF circle(cell.center().x() - dia / 2.0, cell.center().y() - dia / 2.0 - 0.5, dia, dia);

                if (isToday)
                {
                    p.setBrush(QColor(QStringLiteral("#ff3b30")));
                    p.setPen(Qt::NoPen);
                    p.drawEllipse(circle);
                    p.setPen(Qt::white);
                }
                else if (isSelected)
                {
                    p.setBrush(m_theme.accent);
                    p.setPen(Qt::NoPen);
                    p.drawEllipse(circle);
                    p.setPen(m_theme.highlightText);
                }
                else
                {
                    p.setPen(inMonth ? m_theme.sidebarText : alphaColor(m_theme.sidebarMuted, 0.55));
                }

                p.drawText(cell, Qt::AlignCenter, QString::number(d.day()));

                if (!isToday && !isSelected && m_daysWithEvents.contains(d))
                {
                    p.setBrush(inMonth ? m_theme.accent : alphaColor(m_theme.sidebarMuted, 0.5));
                    p.setPen(Qt::NoPen);
                    p.drawEllipse(QPointF(cell.center().x(), cell.bottom() - 2.5), 1.6, 1.6);
                }
            }
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        const QPoint pos = event->pos();
        if (m_prevRect.contains(pos) && onMonthDelta)
        {
            onMonthDelta(-1);
            return;
        }
        if (m_nextRect.contains(pos) && onMonthDelta)
        {
            onMonthDelta(1);
            return;
        }
        const int headerH = 24;
        const int weekHeaderH = 18;
        const int wnColW = m_showWeekNumbers ? 20 : 0;
        const int gridTop = headerH + weekHeaderH;
        if (pos.x() < wnColW || pos.y() < gridTop || !m_gridStart.isValid())
        {
            return;
        }
        const qreal cellW = (width() - wnColW) / 7.0;
        const qreal cellH = (height() - gridTop - 2) / 6.0;
        const int col = int((pos.x() - wnColW) / cellW);
        const int row = int((pos.y() - gridTop) / cellH);
        if (col >= 0 && col < 7 && row >= 0 && row < 6 && onDateClicked)
        {
            onDateClicked(m_gridStart.addDays(row * 7 + col));
        }
    }

  private:
    QDate m_displayMonth;
    QDate m_selectedDate;
    QDate m_gridStart;
    int m_startWeekOn = 1;
    bool m_showWeekNumbers = false;
    QSet<QDate> m_daysWithEvents;
    FinderThemeSpec m_theme;
    QRect m_prevRect;
    QRect m_nextRect;
};

// --- Shared Hourly Timeline Grid (Day & Week views) ---

class HourlyTimelineGrid : public QWidget
{
  public:
    explicit HourlyTimelineGrid(QWidget* parent = nullptr) : QWidget(parent)
    {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_headerBar = new QWidget(this);
        m_headerBar->setFixedHeight(32);
        root->addWidget(m_headerBar);

        m_allDayBar = new QWidget(this);
        m_allDayBar->setVisible(false);
        root->addWidget(m_allDayBar);

        m_scroll = new QScrollArea(this);
        m_scroll->setWidgetResizable(true);
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        m_canvas = new Canvas(this);
        m_scroll->setWidget(m_canvas);
        root->addWidget(m_scroll, 1);
    }

    void setData(const QVector<QDate>& dates, const QList<CalendarApiUtil::CalendarEvent>& allEvents,
                 const QDate& selectedDate, const QString& selectedCalId, const QString& selectedEvId,
                 const CalendarPrefs& prefs, const QTimeZone& tz, const FinderThemeSpec& theme)
    {
        m_dates = dates;
        m_selectedDate = selectedDate;
        m_selectedCalId = selectedCalId;
        m_selectedEvId = selectedEvId;
        m_prefs = prefs;
        m_tz = tz.isValid() ? tz : QTimeZone::systemTimeZone();
        m_theme = theme;

        m_allDayByCol.clear();
        m_timedByCol.clear();
        m_allDayByCol.resize(dates.size());
        m_timedByCol.resize(dates.size());

        int maxAllDay = 0;
        for (int c = 0; c < dates.size(); ++c)
        {
            const QDate d = dates.at(c);
            for (const auto& ev : allEvents)
            {
                if (!CalendarApiUtil::eventSpansDate(ev, d))
                {
                    continue;
                }
                if (ev.allDay)
                {
                    m_allDayByCol[c].append(ev);
                }
                else
                {
                    m_timedByCol[c].append(ev);
                }
            }
            maxAllDay = qMax(maxAllDay, static_cast<int>(m_allDayByCol[c].size()));
        }

        rebuildHeader();
        rebuildAllDay(maxAllDay);
        recomputeCanvasHeight();
        m_canvas->update();
    }

    void refreshCurrentTime()
    {
        m_canvas->update();
    }

    void scrollToHour(int hour)
    {
        const int y = qMax(0, hour * m_hourHeight - 16);
        m_scroll->verticalScrollBar()->setValue(y);
    }

    std::function<void(const QDate&)> onDateSelected;
    std::function<void(const QString&, const QString&)> onEventSelected;
    std::function<void(const CalendarApiUtil::CalendarEvent&)> onEventDoubleClicked;
    std::function<void(const CalendarApiUtil::CalendarEvent&, const QPoint&)> onEventContextMenu;
    std::function<void(const QDate&, const QTime&)> onSlotDoubleClicked;
    std::function<void(const QDate&, const QTime&, const QPoint&)> onSlotContextMenu;

  protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QWidget::resizeEvent(event);
        recomputeCanvasHeight();
    }

  private:
    static constexpr int kGutterWidth = 56;

    struct PlacedEvent
    {
        CalendarApiUtil::CalendarEvent ev;
        QRectF rect;
    };

    class Canvas : public QWidget
    {
      public:
        explicit Canvas(HourlyTimelineGrid* owner) : QWidget(owner), m_owner(owner)
        {
            setMouseTracking(true);
        }

      protected:
        void paintEvent(QPaintEvent*) override
        {
            m_owner->paintCanvas(this);
        }

        void mousePressEvent(QMouseEvent* event) override
        {
            m_owner->handleCanvasPress(event);
        }

        void mouseDoubleClickEvent(QMouseEvent* event) override
        {
            m_owner->handleCanvasDoubleClick(event);
        }

        void contextMenuEvent(QContextMenuEvent* event) override
        {
            m_owner->handleCanvasContextMenu(event);
        }

      private:
        HourlyTimelineGrid* m_owner;
    };

    void recomputeCanvasHeight()
    {
        const int vpH = m_scroll->viewport()->height();
        const int hoursShown = qBound(6, m_prefs.hoursShown, 24);
        m_hourHeight = (vpH > 120) ? qBound(36, vpH / hoursShown, 96) : 52;
        m_canvas->setMinimumHeight(m_hourHeight * 24 + 16);
    }

    void rebuildHeader()
    {
        if (QLayout* old = m_headerBar->layout())
        {
            while (QLayoutItem* item = old->takeAt(0))
            {
                if (QWidget* w = item->widget())
                {
                    w->deleteLater();
                }
                delete item;
            }
            delete old;
        }
        const QColor line = gridLineColor(m_theme);
        m_headerBar->setStyleSheet(
            QStringLiteral("background-color: %1; border-bottom: 1px solid %2;")
                .arg(m_theme.toolbarBottom.name(QColor::HexRgb), finderCssColor(line)));

        auto* row = new QHBoxLayout(m_headerBar);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);

        auto* corner = new QLabel(m_headerBar);
        corner->setFixedWidth(kGutterWidth);
        corner->setAlignment(Qt::AlignCenter);
        if (m_prefs.showWeekNumbers && !m_dates.isEmpty())
        {
            corner->setText(QStringLiteral("W%1").arg(CalendarPrefsUtil::isoWeekNumber(m_dates.first())));
            corner->setStyleSheet(
                QStringLiteral("font-size: 10px; font-weight: 600; color: %1; border: none;")
                    .arg(m_theme.mutedText.name(QColor::HexRgb)));
        }
        row->addWidget(corner);

        const QDate today = QDate::currentDate();
        for (const QDate& d : m_dates)
        {
            auto* btn = new QPushButton(d.toString(m_dates.size() == 1 ? QStringLiteral("dddd, MMMM d")
                                                                       : QStringLiteral("ddd d")),
                                        m_headerBar);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
            btn->setMinimumWidth(0);
            btn->setFlat(true);
            btn->setCursor(Qt::PointingHandCursor);
            const bool isToday = (d == today);
            const bool isSelected = (d == m_selectedDate);
            if (isToday)
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { background-color: #ff3b30; color: white; font-size: 12px; font-weight: 700; "
                    "border: none; border-radius: 6px; margin: 4px 6px; }"));
            }
            else if (isSelected)
            {
                btn->setStyleSheet(
                    QStringLiteral("QPushButton { background-color: %1; color: %2; font-size: 12px; font-weight: 700; "
                                   "border: none; border-radius: 6px; margin: 4px 6px; }")
                        .arg(alphaColor(m_theme.accent, m_theme.dark ? 0.30 : 0.14).name(QColor::HexArgb),
                             m_theme.textColor.name(QColor::HexRgb)));
            }
            else
            {
                btn->setStyleSheet(
                    QStringLiteral("QPushButton { background: transparent; color: %1; font-size: 12px; "
                                   "font-weight: 600; border: none; border-left: 1px solid %2; }")
                        .arg(m_theme.textColor.name(QColor::HexRgb), finderCssColor(line)));
            }
            connect(btn, &QPushButton::clicked, this, [this, d]() {
                if (onDateSelected)
                {
                    onDateSelected(d);
                }
            });
            row->addWidget(btn, 1);
        }
    }

    void rebuildAllDay(int maxAllDay)
    {
        if (QLayout* old = m_allDayBar->layout())
        {
            while (QLayoutItem* item = old->takeAt(0))
            {
                if (QWidget* w = item->widget())
                {
                    w->deleteLater();
                }
                delete item;
            }
            delete old;
        }
        if (maxAllDay <= 0)
        {
            m_allDayBar->setVisible(false);
            return;
        }
        m_allDayBar->setVisible(true);
        const QColor line = gridLineColor(m_theme);
        m_allDayBar->setStyleSheet(
            QStringLiteral("background-color: %1; border-bottom: 1px solid %2;")
                .arg(m_theme.contentBg.name(QColor::HexRgb), finderCssColor(line)));

        auto* row = new QHBoxLayout(m_allDayBar);
        row->setContentsMargins(0, 3, 0, 3);
        row->setSpacing(0);

        auto* gutterLbl = new QLabel(QStringLiteral("all-day"), m_allDayBar);
        gutterLbl->setFixedWidth(kGutterWidth);
        gutterLbl->setAlignment(Qt::AlignRight | Qt::AlignTop);
        gutterLbl->setStyleSheet(QStringLiteral("font-size: 10px; color: %1; padding-right: 6px; padding-top: 3px; border: none;")
                                     .arg(m_theme.mutedText.name(QColor::HexRgb)));
        row->addWidget(gutterLbl);

        for (int c = 0; c < m_dates.size(); ++c)
        {
            auto* colWidget = new QWidget(m_allDayBar);
            colWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            colWidget->setMinimumWidth(0);
            auto* colLayout = new QVBoxLayout(colWidget);
            colLayout->setContentsMargins(3, 0, 3, 0);
            colLayout->setSpacing(2);
            const auto& list = m_allDayByCol.at(c);
            const int shown = qMin(static_cast<int>(list.size()), 3);
            for (int i = 0; i < shown; ++i)
            {
                const auto ev = list.at(i);
                const bool sel = (ev.calendarId == m_selectedCalId && ev.id == m_selectedEvId);
                auto* pill = new ElidedEventPill(
                    ev, ev.title, sel, m_theme.dark, m_theme.accent,
                    [this, ev]() {
                        if (onEventSelected)
                        {
                            onEventSelected(ev.calendarId, ev.id);
                        }
                    },
                    [this, ev]() {
                        if (onEventDoubleClicked)
                        {
                            onEventDoubleClicked(ev);
                        }
                    },
                    [this, ev](const QPoint& gp) {
                        if (onEventContextMenu)
                        {
                            onEventContextMenu(ev, gp);
                        }
                    },
                    colWidget);
                pill->setToolTip(eventSummaryText(ev, m_tz));
                colLayout->addWidget(pill);
            }
            if (list.size() > 3)
            {
                auto* more = new QLabel(QStringLiteral("+%1 more").arg(list.size() - 3), colWidget);
                more->setStyleSheet(QStringLiteral("font-size: 10px; color: %1; border: none;")
                                        .arg(m_theme.mutedText.name(QColor::HexRgb)));
                colLayout->addWidget(more);
            }
            colLayout->addStretch();
            row->addWidget(colWidget, 1);
        }
    }

    QVector<PlacedEvent> layoutColumnEvents(int col, qreal colX, qreal colW) const
    {
        QVector<PlacedEvent> result;
        if (col < 0 || col >= m_dates.size())
        {
            return result;
        }
        const QDate date = m_dates.at(col);
        const auto& raw = m_timedByCol.at(col);
        if (raw.isEmpty())
        {
            return result;
        }

        struct Span
        {
            CalendarApiUtil::CalendarEvent ev;
            double startMin = 0.0;
            double endMin = 30.0;
            int lane = 0;
            int laneCount = 1;
        };

        QVector<Span> spans;
        spans.reserve(raw.size());
        for (const auto& ev : raw)
        {
            const QDateTime localStart = ev.startDateTime.toTimeZone(m_tz);
            const QDateTime localEnd = ev.endDateTime.toTimeZone(m_tz);
            double sMin = (localStart.date() < date) ? 0.0 : localStart.time().hour() * 60.0 + localStart.time().minute();
            double eMin = (localEnd.date() > date) ? 1440.0 : localEnd.time().hour() * 60.0 + localEnd.time().minute();
            if (eMin <= sMin + 15.0)
            {
                eMin = qMin(1440.0, sMin + 30.0);
            }
            spans.append({ev, sMin, eMin, 0, 1});
        }
        std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) {
            if (a.startMin != b.startMin) return a.startMin < b.startMin;
            return a.endMin > b.endMin;
        });

        // Cluster overlapping events and assign greedy lanes per cluster.
        int clusterStart = 0;
        while (clusterStart < spans.size())
        {
            double clusterEnd = spans[clusterStart].endMin;
            int clusterStop = clusterStart + 1;
            while (clusterStop < spans.size() && spans[clusterStop].startMin < clusterEnd)
            {
                clusterEnd = qMax(clusterEnd, spans[clusterStop].endMin);
                ++clusterStop;
            }
            QVector<double> laneEnds;
            for (int i = clusterStart; i < clusterStop; ++i)
            {
                int assigned = -1;
                for (int l = 0; l < laneEnds.size(); ++l)
                {
                    if (laneEnds[l] <= spans[i].startMin)
                    {
                        assigned = l;
                        laneEnds[l] = spans[i].endMin;
                        break;
                    }
                }
                if (assigned < 0)
                {
                    assigned = laneEnds.size();
                    laneEnds.append(spans[i].endMin);
                }
                spans[i].lane = assigned;
            }
            const int totalLanes = qMax(1, static_cast<int>(laneEnds.size()));
            for (int i = clusterStart; i < clusterStop; ++i)
            {
                spans[i].laneCount = totalLanes;
            }
            clusterStart = clusterStop;
        }

        const qreal usableW = qMax<qreal>(12.0, colW - 6.0);
        for (const auto& s : spans)
        {
            const qreal lw = usableW / s.laneCount;
            const qreal x = colX + 3.0 + s.lane * lw;
            const qreal y = (s.startMin / 60.0) * m_hourHeight;
            const qreal h = qMax<qreal>(18.0, ((s.endMin - s.startMin) / 60.0) * m_hourHeight - 1.0);
            result.append({s.ev, QRectF(x, y, qMax<qreal>(8.0, lw - 2.0), h)});
        }
        return result;
    }

    void paintCanvas(QWidget* canvas)
    {
        QPainter p(canvas);
        p.setRenderHint(QPainter::Antialiasing, true);

        const int w = canvas->width();
        const int h = canvas->height();
        const int colCount = qMax(1, static_cast<int>(m_dates.size()));
        const qreal colW = qreal(w - kGutterWidth) / colCount;
        const QColor line = gridLineColor(m_theme);
        const QColor offHoursBg = m_theme.dark ? QColor(QStringLiteral("#18181b")) : QColor(QStringLiteral("#f3f3f6"));

        p.fillRect(canvas->rect(), m_theme.contentBg);

        // Off-hours & column shading
        m_placed.clear();
        const QDate today = QDate::currentDate();
        for (int c = 0; c < m_dates.size(); ++c)
        {
            const qreal x = kGutterWidth + c * colW;
            const QDate d = m_dates.at(c);
            const bool isWeekend = d.dayOfWeek() >= 6;
            if (isWeekend)
            {
                p.fillRect(QRectF(x, 0, colW, h), cellBgColor(m_theme, true, true));
            }
            if (m_prefs.dayStartHour > 0)
            {
                p.fillRect(QRectF(x, 0, colW, m_prefs.dayStartHour * m_hourHeight), offHoursBg);
            }
            if (m_prefs.dayEndHour < 24)
            {
                p.fillRect(QRectF(x, m_prefs.dayEndHour * m_hourHeight, colW, (24 - m_prefs.dayEndHour) * m_hourHeight),
                           offHoursBg);
            }
            if (d == m_selectedDate && m_dates.size() > 1)
            {
                p.fillRect(QRectF(x, 0, colW, h), alphaColor(m_theme.accent, m_theme.dark ? 0.08 : 0.05));
            }
        }

        // Hour gridlines & gutter labels
        QFont gf = font();
        gf.setPixelSize(10);
        p.setFont(gf);
        const QColor halfLine = alphaColor(line, 0.45);
        for (int hr = 0; hr <= 24; ++hr)
        {
            const qreal y = hr * m_hourHeight;
            p.setPen(QPen(line, 1.0));
            p.drawLine(QPointF(kGutterWidth, y), QPointF(w, y));
            if (hr < 24)
            {
                p.setPen(QPen(halfLine, 1.0, Qt::DotLine));
                p.drawLine(QPointF(kGutterWidth, y + m_hourHeight / 2.0), QPointF(w, y + m_hourHeight / 2.0));
                if (hr > 0)
                {
                    p.setPen(m_theme.mutedText);
                    p.drawText(QRectF(0, y - 9, kGutterWidth - 8, 18), Qt::AlignRight | Qt::AlignVCenter,
                               formatHourLabel(hr));
                }
            }
        }

        // Vertical column separators
        p.setPen(QPen(line, 1.0));
        for (int c = 0; c <= m_dates.size(); ++c)
        {
            const qreal x = kGutterWidth + c * colW;
            p.drawLine(QPointF(x, 0), QPointF(x, h));
        }

        // Timed events
        for (int c = 0; c < m_dates.size(); ++c)
        {
            const qreal colX = kGutterWidth + c * colW;
            const auto placed = layoutColumnEvents(c, colX, colW);
            for (const auto& pe : placed)
            {
                m_placed.append(pe);
                const bool selected = (pe.ev.calendarId == m_selectedCalId && pe.ev.id == m_selectedEvId);
                const QColor base(pe.ev.color);
                QPainterPath path;
                path.addRoundedRect(pe.rect, 5.0, 5.0);

                if (selected)
                {
                    p.fillPath(path, m_theme.accent);
                }
                else
                {
                    QColor fill = base;
                    fill.setAlphaF(m_theme.dark ? 0.34 : 0.20);
                    p.save();
                    p.setClipPath(path);
                    p.fillRect(pe.rect, fill);
                    p.fillRect(QRectF(pe.rect.left(), pe.rect.top(), 3.5, pe.rect.height()), base);
                    p.restore();
                    p.setPen(QPen(alphaColor(base, 0.55), 0.8));
                    p.drawPath(path);
                }

                const QColor textCol = selected ? pillTextColorFor(m_theme.accent) : m_theme.textColor;
                const QRectF textArea = pe.rect.adjusted(7, 3, -5, -2);
                if (textArea.width() > 6 && textArea.height() > 10)
                {
                    QFont tf = font();
                    tf.setPixelSize(11);
                    tf.setBold(true);
                    p.setFont(tf);
                    p.setPen(textCol);
                    const QString title = p.fontMetrics().elidedText(pe.ev.title, Qt::ElideRight, int(textArea.width()));
                    p.drawText(QRectF(textArea.left(), textArea.top(), textArea.width(), 15),
                               Qt::AlignLeft | Qt::AlignVCenter, title);

                    if (textArea.height() >= 30)
                    {
                        tf.setBold(false);
                        tf.setPixelSize(10);
                        p.setFont(tf);
                        p.setPen(selected ? alphaColor(textCol, 0.9) : m_theme.mutedText);
                        const QString timeLine = CalendarPrefsUtil::formatEventTimeForZone(pe.ev, m_tz);
                        p.drawText(QRectF(textArea.left(), textArea.top() + 14, textArea.width(), 14),
                                   Qt::AlignLeft | Qt::AlignVCenter,
                                   p.fontMetrics().elidedText(timeLine, Qt::ElideRight, int(textArea.width())));
                    }
                    if (textArea.height() >= 46 && !pe.ev.location.isEmpty())
                    {
                        p.drawText(QRectF(textArea.left(), textArea.top() + 28, textArea.width(), 14),
                                   Qt::AlignLeft | Qt::AlignVCenter,
                                   p.fontMetrics().elidedText(pe.ev.location, Qt::ElideRight, int(textArea.width())));
                    }
                }
            }
        }

        // Current-time red indicator bar
        const QDateTime now = QDateTime::currentDateTime().toTimeZone(m_tz);
        if (now.date() == today || m_dates.contains(now.date()))
        {
            const int idx = m_dates.indexOf(now.date());
            if (idx >= 0)
            {
                const qreal y = (now.time().hour() + now.time().minute() / 60.0) * m_hourHeight;
                const qreal x = kGutterWidth + idx * colW;
                const QColor red(QStringLiteral("#ff3b30"));
                p.setPen(QPen(red, 2.0));
                p.drawLine(QPointF(x, y), QPointF(x + colW, y));
                p.setBrush(red);
                p.setPen(Qt::NoPen);
                p.drawEllipse(QPointF(x, y), 4.0, 4.0);
            }
        }
    }

    const PlacedEvent* hitEvent(const QPointF& pos) const
    {
        for (int i = m_placed.size() - 1; i >= 0; --i)
        {
            if (m_placed[i].rect.contains(pos))
            {
                return &m_placed[i];
            }
        }
        return nullptr;
    }

    bool hitSlot(const QPointF& pos, QDate& dateOut, QTime& timeOut) const
    {
        if (pos.x() < kGutterWidth || m_dates.isEmpty())
        {
            return false;
        }
        const qreal colW = qreal(m_canvas->width() - kGutterWidth) / m_dates.size();
        const int col = qBound(0, int((pos.x() - kGutterWidth) / colW), static_cast<int>(m_dates.size()) - 1);
        const int totalHalfHours = qBound(0, int(pos.y() / (m_hourHeight / 2.0)), 47);
        dateOut = m_dates.at(col);
        timeOut = QTime(totalHalfHours / 2, (totalHalfHours % 2) * 30);
        return true;
    }

    void handleCanvasPress(QMouseEvent* event)
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        if (const PlacedEvent* pe = hitEvent(event->position()))
        {
            if (onEventSelected)
            {
                onEventSelected(pe->ev.calendarId, pe->ev.id);
            }
            return;
        }
        QDate d;
        QTime t;
        if (hitSlot(event->position(), d, t) && onDateSelected)
        {
            onDateSelected(d);
        }
    }

    void handleCanvasDoubleClick(QMouseEvent* event)
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        if (const PlacedEvent* pe = hitEvent(event->position()))
        {
            if (onEventDoubleClicked)
            {
                onEventDoubleClicked(pe->ev);
            }
            return;
        }
        QDate d;
        QTime t;
        if (hitSlot(event->position(), d, t) && onSlotDoubleClicked)
        {
            onSlotDoubleClicked(d, t);
        }
    }

    void handleCanvasContextMenu(QContextMenuEvent* event)
    {
        if (const PlacedEvent* pe = hitEvent(event->pos()))
        {
            if (onEventContextMenu)
            {
                onEventContextMenu(pe->ev, event->globalPos());
            }
            return;
        }
        QDate d;
        QTime t;
        if (hitSlot(event->pos(), d, t) && onSlotContextMenu)
        {
            onSlotContextMenu(d, t, event->globalPos());
        }
    }

    QWidget* m_headerBar = nullptr;
    QWidget* m_allDayBar = nullptr;
    QScrollArea* m_scroll = nullptr;
    Canvas* m_canvas = nullptr;

    QVector<QDate> m_dates;
    QVector<QList<CalendarApiUtil::CalendarEvent>> m_allDayByCol;
    QVector<QList<CalendarApiUtil::CalendarEvent>> m_timedByCol;
    QVector<PlacedEvent> m_placed;

    QDate m_selectedDate;
    QString m_selectedCalId;
    QString m_selectedEvId;
    CalendarPrefs m_prefs;
    QTimeZone m_tz;
    FinderThemeSpec m_theme;
    int m_hourHeight = 52;
};

// --- Year view card widget ---

class YearMonthCard : public QFrame
{
  public:
    YearMonthCard(int year, int month, const QDate& selectedDate, int startWeekOn, bool showWeekNumbers,
                  bool showEventsHeatMap, const QHash<QDate, QStringList>& eventTitlesByDate,
                  const FinderThemeSpec& theme, std::function<void(const QDate&)> onMonthJump,
                  std::function<void(const QDate&)> onDayClick,
                  std::function<void(const QDate&)> onDayDoubleClick, QWidget* parent = nullptr)
        : QFrame(parent), m_first(year, month, 1), m_selectedDate(selectedDate), m_startWeekOn(startWeekOn),
          m_showWeekNumbers(showWeekNumbers), m_showHeatMap(showEventsHeatMap), m_titles(eventTitlesByDate),
          m_theme(theme), m_onMonthJump(std::move(onMonthJump)), m_onDayClick(std::move(onDayClick)),
          m_onDayDoubleClick(std::move(onDayDoubleClick))
    {
        setMinimumSize(185, 170);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRect r = rect();
        const int titleH = 26;
        const int wdH = 18;
        const int wnColW = m_showWeekNumbers ? 20 : 0;
        const int gridTop = titleH + wdH;
        const qreal cellW = (r.width() - wnColW - 12) / 7.0;
        const qreal cellH = (r.height() - gridTop - 6) / 6.0;
        const int leftX = 6;

        m_titleRect = QRect(leftX, 2, r.width() - 12, titleH - 2);
        QFont tf = font();
        tf.setPixelSize(13);
        tf.setBold(true);
        p.setFont(tf);
        p.setPen(QColor(QStringLiteral("#ff3b30")));
        p.drawText(m_titleRect, Qt::AlignLeft | Qt::AlignVCenter, m_first.toString(QStringLiteral("MMMM")));

        QFont wf = font();
        wf.setPixelSize(10);
        wf.setWeight(QFont::DemiBold);
        p.setFont(wf);
        p.setPen(m_theme.mutedText);
        for (int c = 0; c < 7; ++c)
        {
            const int dow = ((m_startWeekOn - 1 + c) % 7) + 1;
            p.drawText(QRectF(leftX + wnColW + c * cellW, titleH, cellW, wdH), Qt::AlignCenter,
                       oneLetterWeekday(dow));
        }

        const QDate today = QDate::currentDate();
        m_gridStart = CalendarPrefsUtil::startOfWeekFor(m_first, m_startWeekOn);
        m_gridRect = QRectF(leftX + wnColW, gridTop, cellW * 7.0, cellH * 6.0);

        QFont df = font();
        df.setPixelSize(10);
        p.setFont(df);

        for (int row = 0; row < 6; ++row)
        {
            const qreal y = gridTop + row * cellH;
            if (m_showWeekNumbers)
            {
                p.setPen(alphaColor(m_theme.mutedText, 0.7));
                p.drawText(QRectF(leftX, y, wnColW - 2, cellH), Qt::AlignRight | Qt::AlignVCenter,
                           QString::number(CalendarPrefsUtil::isoWeekNumber(m_gridStart.addDays(row * 7))));
            }
            for (int col = 0; col < 7; ++col)
            {
                const QDate d = m_gridStart.addDays(row * 7 + col);
                if (d.month() != m_first.month())
                {
                    continue;
                }
                const QRectF cell(leftX + wnColW + col * cellW, y, cellW, cellH);
                const qreal dia = qMin(cellW, cellH) - 1.5;
                const QRectF circle(cell.center().x() - dia / 2.0, cell.center().y() - dia / 2.0, dia, dia);

                const int count = m_titles.value(d).size();
                const bool isToday = (d == today);
                const bool isSelected = (d == m_selectedDate);

                if (isToday)
                {
                    p.setBrush(QColor(QStringLiteral("#ff3b30")));
                    p.setPen(Qt::NoPen);
                    p.drawEllipse(circle);
                    p.setPen(Qt::white);
                }
                else if (isSelected)
                {
                    p.setBrush(m_theme.accent);
                    p.setPen(Qt::NoPen);
                    p.drawEllipse(circle);
                    p.setPen(pillTextColorFor(m_theme.accent));
                }
                else if (m_showHeatMap && count > 0)
                {
                    const double alpha = count == 1 ? 0.18 : (count == 2 ? 0.34 : 0.52);
                    p.setBrush(alphaColor(m_theme.accent, alpha));
                    p.setPen(Qt::NoPen);
                    p.drawEllipse(circle);
                    p.setPen(m_theme.textColor);
                }
                else
                {
                    p.setPen(d.dayOfWeek() >= 6 ? m_theme.mutedText : m_theme.textColor);
                }
                p.drawText(cell, Qt::AlignCenter, QString::number(d.day()));
            }
        }
    }

    QDate dateAt(const QPoint& pos) const
    {
        if (!m_gridRect.contains(pos) || !m_gridStart.isValid())
        {
            return {};
        }
        const qreal cellW = m_gridRect.width() / 7.0;
        const qreal cellH = m_gridRect.height() / 6.0;
        const int col = int((pos.x() - m_gridRect.left()) / cellW);
        const int row = int((pos.y() - m_gridRect.top()) / cellH);
        if (col < 0 || col >= 7 || row < 0 || row >= 6)
        {
            return {};
        }
        const QDate d = m_gridStart.addDays(row * 7 + col);
        return d.month() == m_first.month() ? d : QDate();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        const QDate d = dateAt(event->pos());
        if (d.isValid() && m_showHeatMap && m_titles.contains(d))
        {
            QStringList lines = m_titles.value(d).mid(0, 5);
            if (m_titles.value(d).size() > 5)
            {
                lines.append(QStringLiteral("+%1 more").arg(m_titles.value(d).size() - 5));
            }
            setToolTip(QStringLiteral("%1\n%2").arg(d.toString(QStringLiteral("ddd, MMM d")), lines.join('\n')));
        }
        else
        {
            setToolTip(QString());
        }
        QFrame::mouseMoveEvent(event);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        if (m_titleRect.contains(event->pos()) && m_onMonthJump)
        {
            m_onMonthJump(m_first);
            return;
        }
        const QDate d = dateAt(event->pos());
        if (d.isValid() && m_onDayClick)
        {
            m_onDayClick(d);
        }
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        const QDate d = dateAt(event->pos());
        if (d.isValid() && m_onDayDoubleClick)
        {
            m_onDayDoubleClick(d);
        }
    }

  private:
    QDate m_first;
    QDate m_selectedDate;
    QDate m_gridStart;
    int m_startWeekOn = 1;
    bool m_showWeekNumbers = false;
    bool m_showHeatMap = true;
    QHash<QDate, QStringList> m_titles;
    FinderThemeSpec m_theme;
    QRect m_titleRect;
    QRectF m_gridRect;
    std::function<void(const QDate&)> m_onMonthJump;
    std::function<void(const QDate&)> m_onDayClick;
    std::function<void(const QDate&)> m_onDayDoubleClick;
};

// --- CalendarWindow implementation ---

CalendarWindow::CalendarWindow(QWidget* parent)
    : QMainWindow(parent), m_client(this), m_prefs(CalendarPrefsUtil::loadCalendarPrefs()),
      m_themeEngine(this), m_theme(m_themeEngine.spec()),
      m_accentHex(m_theme.accent.isValid() ? m_theme.accent.name(QColor::HexRgb) : resolveMavernixAccentHex()),
      m_mode(m_prefs.lastViewMode),
      m_displayMonth(QDate::currentDate().year(), QDate::currentDate().month(), 1),
      m_miniMonth(QDate::currentDate().year(), QDate::currentDate().month(), 1),
      m_selectedDate(QDate::currentDate()),
      m_hiddenCalendars(m_prefs.hiddenCalendars.cbegin(), m_prefs.hiddenCalendars.cend())
{
    setWindowTitle(QStringLiteral("Calendar"));
    setMinimumSize(860, 560);
    MavernixWindowState::restoreAndAttachWindowState(this, QStringLiteral("mavernix-calendar"),
                                                     QSize(m_prefs.windowWidth, m_prefs.windowHeight));
    m_prefs.windowWidth = width();
    m_prefs.windowHeight = height();

    setupMenuBar();
    setupUi();
    applyTheme(m_theme);

    connect(&m_themeEngine, &FinderThemeEngine::themeChanged, this, &CalendarWindow::applyTheme);

    connect(&m_client, &CalendarClient::dataChanged, this, [this]() {
        rebuildCalendarsList();
        rebuildMiniCalendar();
        rebuildAllViews();
        updateEventPopover();
        checkAlerts();
        if (m_refreshBtn) m_refreshBtn->setVisible(m_client.hasCloudAccount());
        if (m_prefsDialog)
        {
            m_prefsDialog->setAccountStatus(m_client.isConnected(), m_client.isEnabled(), m_client.accountEmail());
        }
    });
    connect(&m_client, &CalendarClient::statusChanged, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexRgb)));
        m_statusLabel->setText(msg);
    });
    connect(&m_client, &CalendarClient::errorOccurred, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_statusLabel->setText(msg);
        if (m_refreshBtn) m_refreshBtn->setVisible(m_client.hasCloudAccount());
    });
    connect(&m_client, &CalendarClient::loadingChanged, this, [this](bool loading) {
        m_refreshBtn->setEnabled(!loading);
        m_refreshBtn->setText(loading ? QStringLiteral("Syncing\u2026") : QStringLiteral("Refresh"));
    });

    connect(&m_refreshTimer, &QTimer::timeout, this, [this]() { requestVisibleRange(true); });
    applyRefreshTimer();

    m_clockTimer.setInterval(60000);
    connect(&m_clockTimer, &QTimer::timeout, this, [this]() {
        if (m_mode == CalendarViewMode::Day)
        {
            m_dayTimeline->refreshCurrentTime();
        }
        else if (m_mode == CalendarViewMode::Week)
        {
            m_weekTimeline->refreshCurrentTime();
        }
        checkAlerts();
    });
    m_clockTimer.start();

    m_stack->setCurrentIndex(static_cast<int>(m_mode));
    syncViewMenuChecks();
    updateHeaderTitle();
    updateViewButtons();
    rebuildMiniCalendar();
    rebuildAllViews();
    requestVisibleRange(true);
}

void CalendarWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (!m_isApplyingUi && !isMaximized() && !isFullScreen())
    {
        m_prefs.windowWidth = width();
        m_prefs.windowHeight = height();
    }
}

void CalendarWindow::closeEvent(QCloseEvent* event)
{
    saveUiState();
    QMainWindow::closeEvent(event);
}

void CalendarWindow::paintEvent(QPaintEvent* event)
{
    if (!m_theme.windowTexture.isNull())
    {
        QPainter p(this);
        p.drawTiledPixmap(rect(), m_theme.windowTexture);
    }
    QMainWindow::paintEvent(event);
}

void CalendarWindow::saveUiState()
{
    if (!isMaximized() && !isFullScreen())
    {
        m_prefs.windowWidth = width();
        m_prefs.windowHeight = height();
    }
    if (m_splitter)
    {
        const QList<int> sizes = m_splitter->sizes();
        if (!sizes.isEmpty() && sizes.first() >= 200)
        {
            m_prefs.sidebarWidth = sizes.first();
        }
    }
    m_prefs.lastViewMode = m_mode;
    m_prefs.hiddenCalendars = m_hiddenCalendars.values();
    CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
}

void CalendarWindow::applyRefreshTimer()
{
    if (m_prefs.refreshIntervalMinutes > 0)
    {
        m_refreshTimer.setInterval(m_prefs.refreshIntervalMinutes * 60 * 1000);
        m_refreshTimer.start();
    }
    else
    {
        m_refreshTimer.stop();
    }
}

void CalendarWindow::setupMenuBar()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    AppMenuBuilder::addAppMenu(bar, this, {
        QStringLiteral("Calendar"),
        QStringLiteral("Calendar — Manage Google and Microsoft calendars on Mavernix."),
        m_theme.era,
        [this]() { showPreferences(); },
        {},
        QString(),
    });

    auto* fileMenu = bar->addMenu(QStringLiteral("File"));
    auto* newAct = fileMenu->addAction(QStringLiteral("New Event\u2026"));
    newAct->setShortcut(QKeySequence::New);
    connect(newAct, &QAction::triggered, this, [this]() { openCreateDialog(m_selectedDate); });

    auto* refreshAct = fileMenu->addAction(QStringLiteral("Refresh Calendars"));
    refreshAct->setShortcut(QKeySequence::Refresh);
    connect(refreshAct, &QAction::triggered, this, [this]() { requestVisibleRange(true); });

    fileMenu->addSeparator();
    auto* importAct = fileMenu->addAction(QStringLiteral("Import .ics\u2026"));
    connect(importAct, &QAction::triggered, this, &CalendarWindow::importIcsFile);

    auto* exportAct = fileMenu->addAction(QStringLiteral("Export Visible Events as .ics\u2026"));
    connect(exportAct, &QAction::triggered, this, &CalendarWindow::exportVisibleEventsToIcs);

    fileMenu->addSeparator();
    auto* closeAct = fileMenu->addAction(QStringLiteral("Close Window"));
    closeAct->setShortcut(QKeySequence::Close);
    connect(closeAct, &QAction::triggered, this, &QWidget::close);

    auto* editMenu = bar->addMenu(QStringLiteral("Edit"));
    m_actEditSelected = editMenu->addAction(QStringLiteral("Edit Selected Event\u2026"));
    m_actEditSelected->setShortcut(QKeySequence(QStringLiteral("Ctrl+E")));
    connect(m_actEditSelected, &QAction::triggered, this, [this]() {
        if (const auto* ev = findEvent(m_selectedEventCalId, m_selectedEventId))
        {
            openEventDialog(*ev);
        }
    });

    m_actDuplicateSelected = editMenu->addAction(QStringLiteral("Duplicate Selected Event"));
    m_actDuplicateSelected->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    connect(m_actDuplicateSelected, &QAction::triggered, this, [this]() {
        if (const auto* ev = findEvent(m_selectedEventCalId, m_selectedEventId))
        {
            duplicateEvent(*ev);
        }
    });

    m_actDeleteSelected = editMenu->addAction(QStringLiteral("Delete Selected Event"));
    m_actDeleteSelected->setShortcut(QKeySequence::Delete);
    connect(m_actDeleteSelected, &QAction::triggered, this, [this]() {
        if (const auto* ev = findEvent(m_selectedEventCalId, m_selectedEventId))
        {
            deleteEventWithConfirm(*ev);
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
    auto* viewGroup = new QActionGroup(this);
    m_actViewDay = viewMenu->addAction(QStringLiteral("By Day"));
    m_actViewDay->setCheckable(true);
    m_actViewDay->setShortcut(QKeySequence(QStringLiteral("Ctrl+1")));
    m_actViewWeek = viewMenu->addAction(QStringLiteral("By Week"));
    m_actViewWeek->setCheckable(true);
    m_actViewWeek->setShortcut(QKeySequence(QStringLiteral("Ctrl+2")));
    m_actViewMonth = viewMenu->addAction(QStringLiteral("By Month"));
    m_actViewMonth->setCheckable(true);
    m_actViewMonth->setShortcut(QKeySequence(QStringLiteral("Ctrl+3")));
    m_actViewYear = viewMenu->addAction(QStringLiteral("By Year"));
    m_actViewYear->setCheckable(true);
    m_actViewYear->setShortcut(QKeySequence(QStringLiteral("Ctrl+4")));

    viewGroup->addAction(m_actViewDay);
    viewGroup->addAction(m_actViewWeek);
    viewGroup->addAction(m_actViewMonth);
    viewGroup->addAction(m_actViewYear);
    connect(m_actViewDay, &QAction::triggered, this, [this]() { setViewMode(CalendarViewMode::Day); });
    connect(m_actViewWeek, &QAction::triggered, this, [this]() { setViewMode(CalendarViewMode::Week); });
    connect(m_actViewMonth, &QAction::triggered, this, [this]() { setViewMode(CalendarViewMode::Month); });
    connect(m_actViewYear, &QAction::triggered, this, [this]() { setViewMode(CalendarViewMode::Year); });

    viewMenu->addSeparator();
    auto* todayAct = viewMenu->addAction(QStringLiteral("Go to Today"));
    todayAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+T")));
    connect(todayAct, &QAction::triggered, this, &CalendarWindow::goToday);

    auto* gotoAct = viewMenu->addAction(QStringLiteral("Go to Date\u2026"));
    gotoAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+T")));
    connect(gotoAct, &QAction::triggered, this, &CalendarWindow::showGoToDateDialog);

    viewMenu->addSeparator();
    m_actShowSidebar = viewMenu->addAction(QStringLiteral("Show Calendar List"));
    m_actShowSidebar->setCheckable(true);
    m_actShowSidebar->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+S")));
    connect(m_actShowSidebar, &QAction::triggered, this, &CalendarWindow::toggleSidebar);

    m_actShowWeekNumbers = viewMenu->addAction(QStringLiteral("Show Week Numbers"));
    m_actShowWeekNumbers->setCheckable(true);
    connect(m_actShowWeekNumbers, &QAction::toggled, this, [this](bool on) {
        if (m_isApplyingUi) return;
        m_prefs.showWeekNumbers = on;
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildMiniCalendar();
        rebuildAllViews();
    });

    m_actShowBirthdays = viewMenu->addAction(QStringLiteral("Show Birthdays Calendar"));
    m_actShowBirthdays->setCheckable(true);
    connect(m_actShowBirthdays, &QAction::toggled, this, [this](bool on) {
        if (m_isApplyingUi) return;
        m_prefs.showBirthdays = on;
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildCalendarsList();
        rebuildMiniCalendar();
        rebuildAllViews();
    });

    m_actShowHolidays = viewMenu->addAction(QStringLiteral("Show Holidays Calendar"));
    m_actShowHolidays->setCheckable(true);
    connect(m_actShowHolidays, &QAction::toggled, this, [this](bool on) {
        if (m_isApplyingUi) return;
        m_prefs.showHolidays = on;
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildCalendarsList();
        rebuildMiniCalendar();
        rebuildAllViews();
    });

    m_actEditSelected->setEnabled(false);
    m_actDuplicateSelected->setEnabled(false);
    m_actDeleteSelected->setEnabled(false);

    AppMenuBuilder::addHelpMenu(bar, this, QStringLiteral("Calendar"),
                                QStringLiteral("Use Cmd+N for a new event, Cmd+R to refresh, and view shortcuts to switch Day/Week/Month/Year."));
}

void CalendarWindow::setupUi()
{
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    // --- Left sidebar ---
    m_sidebar = new QWidget(m_splitter);
    m_sidebar->setObjectName(QStringLiteral("calSidebarHost"));
    m_sidebar->setMinimumWidth(200);
    m_sidebar->setMaximumWidth(360);
    auto* sideOuter = new QVBoxLayout(m_sidebar);
    sideOuter->setContentsMargins(0, 0, 0, 0);
    sideOuter->setSpacing(0);
    auto* sideCard = new QFrame(m_sidebar);
    sideCard->setObjectName(QStringLiteral("calSidebarCard"));
    sideCard->setFrameShape(QFrame::NoFrame);
    sideOuter->addWidget(sideCard);
    auto* sideLayout = new QVBoxLayout(sideCard);
    sideLayout->setContentsMargins(10, 10, 10, 10);
    sideLayout->setSpacing(6);

    auto* sbTrafficRow = new QWidget(sideCard);
    sbTrafficRow->setObjectName(QStringLiteral("unifiedSidebarTrafficRow"));
    auto* sbTrLay = new QHBoxLayout(sbTrafficRow);
    sbTrLay->setContentsMargins(0, 0, 0, 4);
    sbTrLay->setSpacing(0);
    auto* calSbLights = new UnifiedChrome::TrafficLightsWidget(sbTrafficRow);
    calSbLights->setObjectName(QStringLiteral("unifiedSidebarTrafficLights"));
    sbTrLay->addWidget(calSbLights);
    sbTrLay->addStretch(1);
    sbTrafficRow->setVisible(false);
    sideLayout->addWidget(sbTrafficRow);
    new UnifiedChrome::UnifiedTitleDragFilter(sbTrafficRow, this);

    // ON MY MAC local calendars section
    auto* localHeaderRow = new QHBoxLayout();
    localHeaderRow->setContentsMargins(0, 0, 0, 0);
    m_localGroupBtn = new QToolButton(sideCard);
    m_localGroupBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_localGroupBtn->setAutoRaise(true);
    m_localGroupBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_localGroupBtn, &QToolButton::clicked, this, [this]() {
        m_localGroupExpanded = !m_localGroupExpanded;
        m_localCalendarsList->setVisible(m_localGroupExpanded);
        m_localGroupBtn->setText(QStringLiteral("%1  ON MY MAC")
                                     .arg(m_localGroupExpanded ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8")));
    });
    auto* addLocalCalBtn = new QToolButton(sideCard);
    addLocalCalBtn->setText(QStringLiteral("+"));
    addLocalCalBtn->setAutoRaise(true);
    addLocalCalBtn->setToolTip(QStringLiteral("Add local calendar"));
    connect(addLocalCalBtn, &QToolButton::clicked, this, &CalendarWindow::showAddLocalCalendarDialog);
    localHeaderRow->addWidget(m_localGroupBtn, 1);
    localHeaderRow->addWidget(addLocalCalBtn);
    sideLayout->addLayout(localHeaderRow);

    m_localCalendarsList = new QListWidget(m_sidebar);
    m_localCalendarsList->setFrameShape(QFrame::NoFrame);
    m_localCalendarsList->setMaximumHeight(160);
    m_localCalendarsList->setSpacing(1);
    m_localCalendarsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_localCalendarsList->setTextElideMode(Qt::ElideRight);
    m_localCalendarsList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_localCalendarsList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString calId = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Checked) m_hiddenCalendars.remove(calId);
        else m_hiddenCalendars.insert(calId);
        m_prefs.hiddenCalendars = m_hiddenCalendars.values();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildMiniCalendar();
        rebuildAllViews();
    });
    connect(m_localCalendarsList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        m_prefs.selectedCalendarId = item->data(Qt::UserRole).toString();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
    });
    connect(m_localCalendarsList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_localCalendarsList->itemAt(pos);
        if (!item) return;
        const QString calId = item->data(Qt::UserRole).toString();
        QMenu menu(this);
        menu.setStyleSheet(finderMenuStylesheet(m_theme));
        auto* delAct = menu.addAction(QStringLiteral("Delete Calendar"));
        if (menu.exec(m_localCalendarsList->viewport()->mapToGlobal(pos)) == delAct)
        {
            if (askPlainQuestion(this, QStringLiteral("Delete Calendar"),
                                 QStringLiteral("Delete “%1” and all its events?").arg(item->text())) == QMessageBox::Yes)
            {
                m_client.deleteLocalCalendar(calId);
            }
        }
    });
    sideLayout->addWidget(m_localCalendarsList);

    // Event quick-inspector popover card ([apps.popover])
    m_eventPopover = new QFrame(sideCard);
    m_eventPopover->setObjectName(QStringLiteral("calendarEventPopover"));
    m_eventPopover->setVisible(false);
    auto* popLay = new QVBoxLayout(m_eventPopover);
    popLay->setContentsMargins(10, 8, 10, 8);
    popLay->setSpacing(4);
    auto* popHead = new QHBoxLayout();
    popHead->setSpacing(6);
    m_popoverDot = new QLabel(m_eventPopover);
    m_popoverDot->setFixedSize(10, 10);
    m_popoverTitle = new QLabel(m_eventPopover);
    QFont ptf = m_popoverTitle->font();
    ptf.setBold(true);
    m_popoverTitle->setFont(ptf);
    m_popoverTitle->setWordWrap(true);
    popHead->addWidget(m_popoverDot);
    popHead->addWidget(m_popoverTitle, 1);
    popLay->addLayout(popHead);
    m_popoverTime = new QLabel(m_eventPopover);
    m_popoverTime->setWordWrap(true);
    m_popoverLocation = new QLabel(m_eventPopover);
    m_popoverLocation->setWordWrap(true);
    m_popoverNotes = new QLabel(m_eventPopover);
    m_popoverNotes->setWordWrap(true);
    popLay->addWidget(m_popoverTime);
    popLay->addWidget(m_popoverLocation);
    popLay->addWidget(m_popoverNotes);
    auto* popBtns = new QHBoxLayout();
    popBtns->setSpacing(6);
    m_popoverEditBtn = new QPushButton(QStringLiteral("Edit…"), m_eventPopover);
    m_popoverDeleteBtn = new QPushButton(QStringLiteral("Delete"), m_eventPopover);
    popBtns->addWidget(m_popoverEditBtn);
    popBtns->addWidget(m_popoverDeleteBtn);
    popBtns->addStretch(1);
    popLay->addLayout(popBtns);
    connect(m_popoverEditBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* ev = findEvent(m_selectedEventCalId, m_selectedEventId))
        {
            openEventDialog(*ev);
        }
    });
    connect(m_popoverDeleteBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* ev = findEvent(m_selectedEventCalId, m_selectedEventId))
        {
            deleteEventWithConfirm(*ev);
            m_eventPopover->hide();
        }
    });
    sideLayout->addWidget(m_eventPopover);

    m_googleGroupBtn = new QToolButton(sideCard);
    m_googleGroupBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_googleGroupBtn->setAutoRaise(true);
    m_googleGroupBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_googleGroupBtn, &QToolButton::clicked, this, [this]() {
        m_googleGroupExpanded = !m_googleGroupExpanded;
        m_calendarsList->setVisible(m_googleGroupExpanded);
        m_googleGroupBtn->setText(QStringLiteral("%1  %2")
                                      .arg(m_googleGroupExpanded ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8"),
                                           m_prefs.googleDescription.toUpper()));
    });
    sideLayout->addWidget(m_googleGroupBtn);

    m_calendarsList = new QListWidget(m_sidebar);
    m_calendarsList->setFrameShape(QFrame::NoFrame);
    m_calendarsList->setMaximumHeight(200);
    m_calendarsList->setSpacing(1);
    m_calendarsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_calendarsList->setTextElideMode(Qt::ElideRight);
    m_calendarsList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_calendarsList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString calId = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Checked)
        {
            m_hiddenCalendars.remove(calId);
        }
        else
        {
            m_hiddenCalendars.insert(calId);
        }
        m_prefs.hiddenCalendars = m_hiddenCalendars.values();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildMiniCalendar();
        rebuildAllViews();
    });
    connect(m_calendarsList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        m_prefs.selectedCalendarId = item->data(Qt::UserRole).toString();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
    });
    connect(m_calendarsList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_calendarsList->itemAt(pos);
        if (!item) return;
        const QString calId = item->data(Qt::UserRole).toString();
        for (const auto& cal : m_client.calendars())
        {
            if (cal.id == calId)
            {
                showCalendarContextMenu(cal, m_calendarsList->viewport()->mapToGlobal(pos));
                break;
            }
        }
    });
    sideLayout->addWidget(m_calendarsList);

    m_msGroupBtn = new QToolButton(sideCard);
    m_msGroupBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_msGroupBtn->setAutoRaise(true);
    m_msGroupBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_msGroupBtn, &QToolButton::clicked, this, [this]() {
        m_msGroupExpanded = !m_msGroupExpanded;
        m_msCalendarsList->setVisible(m_msGroupExpanded);
        m_msGroupBtn->setText(QStringLiteral("%1  MICROSOFT")
                                  .arg(m_msGroupExpanded ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8")));
    });
    m_msGroupBtn->setVisible(false);
    sideLayout->addWidget(m_msGroupBtn);

    m_msCalendarsList = new QListWidget(m_sidebar);
    m_msCalendarsList->setFrameShape(QFrame::NoFrame);
    m_msCalendarsList->setMaximumHeight(200);
    m_msCalendarsList->setSpacing(1);
    m_msCalendarsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_msCalendarsList->setTextElideMode(Qt::ElideRight);
    m_msCalendarsList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_msCalendarsList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString calId = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Checked)
        {
            m_hiddenCalendars.remove(calId);
        }
        else
        {
            m_hiddenCalendars.insert(calId);
        }
        m_prefs.hiddenCalendars = m_hiddenCalendars.values();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildMiniCalendar();
        rebuildAllViews();
    });
    connect(m_msCalendarsList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        m_prefs.selectedCalendarId = item->data(Qt::UserRole).toString();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
    });
    connect(m_msCalendarsList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_msCalendarsList->itemAt(pos);
        if (!item) return;
        const QString calId = item->data(Qt::UserRole).toString();
        for (const auto& cal : m_client.calendars())
        {
            if (cal.id == calId)
            {
                showCalendarContextMenu(cal, m_msCalendarsList->viewport()->mapToGlobal(pos));
                break;
            }
        }
    });
    m_msCalendarsList->setVisible(false);
    sideLayout->addWidget(m_msCalendarsList);

    m_miniCalendar = new MiniMonthWidget(m_sidebar);
    m_miniCalendar->onMonthDelta = [this](int delta) {
        m_miniMonth = m_miniMonth.addMonths(delta);
        rebuildMiniCalendar();
    };
    m_miniCalendar->onDateClicked = [this](const QDate& d) { selectDate(d, true); };
    sideLayout->addWidget(m_miniCalendar);

    m_sidebarDayHeading = new QLabel(dayAgendaHeading(m_selectedDate), m_sidebar);
    m_sidebarDayHeading->setTextFormat(Qt::PlainText);
    sideLayout->addWidget(m_sidebarDayHeading);

    m_sidebarAgendaList = new QListWidget(m_sidebar);
    m_sidebarAgendaList->setFrameShape(QFrame::NoFrame);
    m_sidebarAgendaList->setWordWrap(true);
    m_sidebarAgendaList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_sidebarAgendaList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString calId = item->data(Qt::UserRole).toString();
        const QString evId = item->data(Qt::UserRole + 1).toString();
        if (!calId.isEmpty() && !evId.isEmpty())
        {
            selectEvent(calId, evId);
        }
    });
    connect(m_sidebarAgendaList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        if (const auto* ev = findEvent(item->data(Qt::UserRole).toString(), item->data(Qt::UserRole + 1).toString()))
        {
            openEventDialog(*ev);
        }
    });
    connect(m_sidebarAgendaList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = m_sidebarAgendaList->itemAt(pos);
        if (!item) return;
        if (const auto* ev = findEvent(item->data(Qt::UserRole).toString(), item->data(Qt::UserRole + 1).toString()))
        {
            selectEvent(ev->calendarId, ev->id);
            showEventContextMenu(*ev, m_sidebarAgendaList->viewport()->mapToGlobal(pos));
        }
    });
    sideLayout->addWidget(m_sidebarAgendaList, 1);

    auto* webBtn = new QPushButton(QStringLiteral("Google Calendar"), m_sidebar);
    connect(webBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://calendar.google.com")));
    });
    sideLayout->addWidget(webBtn);

    // --- Right main area ---
    auto* mainPane = new QWidget(m_splitter);
    mainPane->setObjectName(QStringLiteral("calMainPane"));
    auto* mainLayout = new QVBoxLayout(mainPane);
    mainLayout->setContentsMargins(0, 0, 0, 6);
    mainLayout->setSpacing(0);

    // Row 1: macOS-style toolbar strip (Calendars, +, centered Day/Week/Month/Year, Refresh, Search)
    m_toolbar = new QFrame(mainPane);
    auto* topBar = new QHBoxLayout(m_toolbar);
    topBar->setContentsMargins(12, 8, 12, 8);
    topBar->setSpacing(6);
    auto* calLights = new UnifiedChrome::TrafficLightsWidget(m_toolbar);
    calLights->setObjectName(QStringLiteral("unifiedToolbarTrafficLights"));
    topBar->addWidget(calLights);
    new UnifiedChrome::UnifiedTitleDragFilter(m_toolbar, this);

    m_sidebarToggleBtn = new QToolButton(m_toolbar);
    m_sidebarToggleBtn->setText(QStringLiteral("Calendars"));
    m_sidebarToggleBtn->setCheckable(true);
    m_sidebarToggleBtn->setChecked(m_prefs.showSidebar);
    connect(m_sidebarToggleBtn, &QToolButton::clicked, this, &CalendarWindow::toggleSidebar);
    topBar->addWidget(m_sidebarToggleBtn);

    m_newEventBtn = new QPushButton(QStringLiteral("+"), m_toolbar);
    m_newEventBtn->setObjectName(QStringLiteral("calIconBtn"));
    m_newEventBtn->setToolTip(QStringLiteral("New Event (Ctrl+N)"));
    m_newEventBtn->setFixedSize(28, 26);
    connect(m_newEventBtn, &QPushButton::clicked, this, [this]() { openCreateDialog(m_selectedDate); });
    topBar->addWidget(m_newEventBtn);

    topBar->addStretch();

    m_segmentedFrame = new QFrame(m_toolbar);
    auto* segLayout = new QHBoxLayout(m_segmentedFrame);
    segLayout->setContentsMargins(2, 2, 2, 2);
    segLayout->setSpacing(2);
    m_dayBtn = new QPushButton(QStringLiteral("Day"), m_segmentedFrame);
    m_weekBtn = new QPushButton(QStringLiteral("Week"), m_segmentedFrame);
    m_monthBtn = new QPushButton(QStringLiteral("Month"), m_segmentedFrame);
    m_yearBtn = new QPushButton(QStringLiteral("Year"), m_segmentedFrame);
    connect(m_dayBtn, &QPushButton::clicked, this, [this]() { setViewMode(CalendarViewMode::Day); });
    connect(m_weekBtn, &QPushButton::clicked, this, [this]() { setViewMode(CalendarViewMode::Week); });
    connect(m_monthBtn, &QPushButton::clicked, this, [this]() { setViewMode(CalendarViewMode::Month); });
    connect(m_yearBtn, &QPushButton::clicked, this, [this]() { setViewMode(CalendarViewMode::Year); });
    segLayout->addWidget(m_dayBtn);
    segLayout->addWidget(m_weekBtn);
    segLayout->addWidget(m_monthBtn);
    segLayout->addWidget(m_yearBtn);
    topBar->addWidget(m_segmentedFrame);

    topBar->addStretch();

    m_tzCombo = new QComboBox(m_toolbar);
    m_tzCombo->setMaximumWidth(150);
    populateTimeZoneCombo();
    m_tzCombo->setVisible(m_prefs.timeZoneSupport);
    connect(m_tzCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (m_isApplyingUi || idx < 0) return;
        m_prefs.displayTimeZoneId = m_tzCombo->itemData(idx).toString();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildAllViews();
    });
    topBar->addWidget(m_tzCombo);

    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), m_toolbar);
    m_refreshBtn->setVisible(m_client.hasCloudAccount());
    connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { requestVisibleRange(true); });
    topBar->addWidget(m_refreshBtn);

    m_searchEdit = new QLineEdit(m_toolbar);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumWidth(90);
    m_searchEdit->setMaximumWidth(160);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() {
        rebuildMiniCalendar();
        rebuildAllViews();
    });
    topBar->addWidget(m_searchEdit);

    mainLayout->addWidget(m_toolbar);

    // Row 2: macOS-style date header bar (period title on left, < Today > on right)
    m_subHeader = new QFrame(mainPane);
    auto* subBar = new QHBoxLayout(m_subHeader);
    subBar->setContentsMargins(14, 8, 12, 8);
    subBar->setSpacing(6);

    m_headerTitle = new QLabel(m_subHeader);
    m_headerTitle->setTextFormat(Qt::PlainText);
    m_headerTitle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_headerTitle->setMinimumWidth(0);
    subBar->addWidget(m_headerTitle, 1);

    auto* prevBtn = new QPushButton(QStringLiteral("\u2039"), m_subHeader);
    prevBtn->setObjectName(QStringLiteral("calIconBtn"));
    prevBtn->setFixedSize(28, 26);
    connect(prevBtn, &QPushButton::clicked, this, [this]() { navigatePeriod(-1); });
    subBar->addWidget(prevBtn);

    auto* todayBtn = new QPushButton(QStringLiteral("Today"), m_subHeader);
    connect(todayBtn, &QPushButton::clicked, this, &CalendarWindow::goToday);
    subBar->addWidget(todayBtn);

    auto* nextBtn = new QPushButton(QStringLiteral("\u203A"), m_subHeader);
    nextBtn->setObjectName(QStringLiteral("calIconBtn"));
    nextBtn->setFixedSize(28, 26);
    connect(nextBtn, &QPushButton::clicked, this, [this]() { navigatePeriod(1); });
    subBar->addWidget(nextBtn);

    mainLayout->addWidget(m_subHeader);

    // Stacked views: 0=Day, 1=Week, 2=Month, 3=Year
    m_stack = new QStackedWidget(mainPane);

    auto wireTimeline = [this](HourlyTimelineGrid* grid) {
        grid->onDateSelected = [this](const QDate& d) { selectDate(d, false); };
        grid->onEventSelected = [this](const QString& c, const QString& e) { selectEvent(c, e); };
        grid->onEventDoubleClicked = [this](const CalendarApiUtil::CalendarEvent& ev) { openEventDialog(ev); };
        grid->onEventContextMenu = [this](const CalendarApiUtil::CalendarEvent& ev, const QPoint& gp) {
            selectEvent(ev.calendarId, ev.id);
            showEventContextMenu(ev, gp);
        };
        grid->onSlotDoubleClicked = [this](const QDate& d, const QTime& t) { openCreateDialog(d, t); };
        grid->onSlotContextMenu = [this](const QDate& d, const QTime& t, const QPoint& gp) {
            showDayContextMenu(d, t, true, gp);
        };
    };

    m_dayTimeline = new HourlyTimelineGrid(m_stack);
    wireTimeline(m_dayTimeline);
    m_stack->addWidget(m_dayTimeline);

    m_weekTimeline = new HourlyTimelineGrid(m_stack);
    wireTimeline(m_weekTimeline);
    m_stack->addWidget(m_weekTimeline);

    m_monthScroll = new QScrollArea(m_stack);
    m_monthScroll->setWidgetResizable(true);
    m_monthScroll->setFrameShape(QFrame::NoFrame);
    m_monthScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(m_monthScroll);

    m_yearScroll = new QScrollArea(m_stack);
    m_yearScroll->setWidgetResizable(true);
    m_yearScroll->setFrameShape(QFrame::NoFrame);
    m_yearScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(m_yearScroll);

    mainLayout->addWidget(m_stack, 1);

    m_statusLabel = new QLabel(QStringLiteral("Loading calendars\u2026"), mainPane);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setContentsMargins(12, 4, 12, 0);
    mainLayout->addWidget(m_statusLabel);

    m_splitter->addWidget(m_sidebar);
    m_splitter->addWidget(mainPane);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({m_prefs.sidebarWidth, qMax(600, m_prefs.windowWidth - m_prefs.sidebarWidth)});
    m_sidebar->setVisible(m_prefs.showSidebar);

    setCentralWidget(m_splitter);
}

void CalendarWindow::populateTimeZoneCombo()
{
    const QSignalBlocker blocker(m_tzCombo);
    m_tzCombo->clear();
    const QByteArray sysId = QTimeZone::systemTimeZoneId();
    const QList<QByteArray> common = {
        sysId, "UTC", "Pacific/Auckland", "Australia/Sydney", "Asia/Tokyo", "Asia/Singapore",
        "Europe/London", "Europe/Paris", "America/New_York", "America/Chicago", "America/Denver",
        "America/Los_Angeles",
    };
    QSet<QByteArray> seen;
    for (const QByteArray& id : common)
    {
        if (id.isEmpty() || seen.contains(id)) continue;
        const QTimeZone tz(id);
        if (!tz.isValid()) continue;
        seen.insert(id);
        m_tzCombo->addItem(QString::fromUtf8(id), QString::fromUtf8(id));
    }
    const QString target = m_prefs.displayTimeZoneId.isEmpty() ? QString::fromUtf8(sysId) : m_prefs.displayTimeZoneId;
    const int idx = m_tzCombo->findData(target);
    if (idx >= 0)
    {
        m_tzCombo->setCurrentIndex(idx);
    }
}

void CalendarWindow::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    if (qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    UnifiedChrome::configureUnifiedSurface(this, spec);
    const bool showSbLights = spec.unifiedChrome && m_prefs.showSidebar && (spec.buttonSide == QLatin1String("left"));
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

    const QString menuQss = finderMenuStylesheet(spec);
    const bool isGlass = (spec.era == FinderEra::LiquidGlass);
    const QString divCss = finderCssColor(spec.divider);
    const QString sbBg = spec.windowTexture.isNull() ? finderCssColor(spec.sidebarBg) : QStringLiteral("transparent");
    const QString mainWinBg = isGlass ? finderCssColor(spec.contentBg) : finderCssColor(spec.windowBg);

    setStyleSheet(menuQss +
                  QStringLiteral("QMainWindow { background-color: %1; }"
                                 "QWidget#calMainPane { background-color: %9; }"
                                 "QWidget#calMainPane > QLabel { background: transparent; }"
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

    if (auto* sideOuter = qobject_cast<QVBoxLayout*>(m_sidebar->layout()))
    {
        if (isGlass)
        {
            sideOuter->setContentsMargins(8, 8, 4, 8);
        }
        else
        {
            sideOuter->setContentsMargins(0, 0, 0, 0);
        }
    }
    m_sidebar->setStyleSheet(
        QStringLiteral("QWidget#calSidebarHost { background-color: %1; }"
                       "QFrame#calSidebarCard { background-color: %2; border: %3; border-radius: %4px; }"
                       "QWidget { color: %5; }")
            .arg(isGlass ? finderCssColor(spec.contentBg) : QStringLiteral("transparent"),
                 sbBg,
                 isGlass ? QStringLiteral("1px solid %1").arg(divCss) : QStringLiteral("none"))
            .arg(isGlass ? 12 : 0)
            .arg(finderCssColor(spec.sidebarText)));
    const QString groupBtnQss =
        QStringLiteral("QToolButton { font-size: 11px; font-weight: 700; color: %1; text-align: left; "
                       "border: none; padding: 3px 4px; background: transparent; }")
            .arg(finderCssColor(spec.sidebarMuted));
    m_localGroupBtn->setText(QStringLiteral("%1  ON MY MAC")
                                 .arg(m_localGroupExpanded ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8")));
    m_localGroupBtn->setStyleSheet(groupBtnQss);
    m_googleGroupBtn->setText(QStringLiteral("%1  %2")
                                  .arg(m_googleGroupExpanded ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8"),
                                       m_prefs.googleDescription.toUpper()));
    m_googleGroupBtn->setStyleSheet(groupBtnQss);
    m_msGroupBtn->setText(QStringLiteral("%1  MICROSOFT")
                              .arg(m_msGroupExpanded ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8")));
    m_msGroupBtn->setStyleSheet(groupBtnQss);

    if (m_eventPopover)
    {
        const QColor pBg = spec.popoverBg.isValid() ? spec.popoverBg : spec.contentBg;
        const QColor pBorder = spec.popoverBorder.isValid() ? spec.popoverBorder : spec.divider;
        const QColor pText = spec.popoverText.isValid() ? spec.popoverText : spec.textColor;
        const QColor pMuted = spec.popoverMutedText.isValid() ? spec.popoverMutedText : spec.mutedText;
        m_eventPopover->setStyleSheet(
            QStringLiteral("QFrame#calendarEventPopover { background-color: %1; border: 1px solid %2; border-radius: %3px; } "
                           "QFrame#calendarEventPopover QLabel { color: %4; background: transparent; } "
                           "QFrame#calendarEventPopover QPushButton { padding: 2px 8px; font-size: 11px; }")
                .arg(pBg.name(QColor::HexRgb), pBorder.name(QColor::HexRgb))
                .arg(spec.popoverRadius)
                .arg(pText.name(QColor::HexRgb)));
        const QString mutedPop = QStringLiteral("color: %1; font-size: 11px;").arg(pMuted.name(QColor::HexRgb));
        m_popoverTime->setStyleSheet(mutedPop);
        m_popoverLocation->setStyleSheet(mutedPop);
        m_popoverNotes->setStyleSheet(mutedPop);
    }

    const QString listQss =
        QStringLiteral("QListWidget { outline: 0; background-color: %1; border-radius: 6px; padding: 2px; }"
                       "QListWidget::item { padding: 3px 6px; border-radius: 5px; color: %2; }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128,128,128,0.14); }"
                       "QListWidget::item:selected { background-color: %3; color: %4; }")
            .arg(QStringLiteral("transparent"), finderCssColor(spec.sidebarText),
                 m_accentHex, finderCssColor(spec.highlightText));
    m_localCalendarsList->setStyleSheet(listQss);
    m_calendarsList->setStyleSheet(listQss);
    m_msCalendarsList->setStyleSheet(listQss);
    m_sidebarAgendaList->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background-color: %1; border: 1px solid %2; border-radius: %3px; padding: 3px; }"
                       "QListWidget::item { padding: 5px 7px; border-radius: 5px; color: %4; }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128,128,128,0.12); }"
                       "QListWidget::item:selected { background-color: %5; color: %6; }")
            .arg(finderCssColor(spec.contentBg), divCss)
            .arg(isGlass ? 10 : 6)
            .arg(finderCssColor(spec.textColor),
                 m_accentHex, finderCssColor(spec.highlightText)));

    m_sidebarDayHeading->setStyleSheet(
        QStringLiteral("font-size: 12px; font-weight: 700; color: %1; margin-top: 2px; background: transparent;")
            .arg(finderCssColor(spec.sidebarText)));

    const QString tbBg = isGlass
                             ? finderCssColor(spec.contentBg)
                             : QStringLiteral("qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2)")
                                   .arg(finderCssColor(spec.toolbarTop), finderCssColor(spec.toolbarBottom));
    m_toolbar->setStyleSheet(
        QStringLiteral("QFrame { background: %1; border-bottom: %2; }"
                       "QPushButton, QToolButton { background-color: %3; color: %4; border: 1px solid %5; "
                       "border-radius: %6px; padding: 4px 10px; }"
                       "QPushButton#calIconBtn { padding: 0px; min-width: 26px; }"
                       "QPushButton:hover, QToolButton:hover { background-color: %7; }"
                       "QPushButton:checked { background-color: %8; color: %9; border-color: %8; }")
            .arg(tbBg,
                 isGlass ? QStringLiteral("none") : QStringLiteral("1px solid %1").arg(finderCssColor(spec.toolbarBorder)),
                 finderCssColor(spec.buttonBg),
                 finderCssColor(spec.textColor),
                 finderCssColor(spec.buttonBorder))
            .arg(spec.controlRadius)
            .arg(finderCssColor(spec.buttonHover),
                 m_accentHex,
                 finderCssColor(spec.highlightText)));

    m_subHeader->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border-bottom: %2; }"
                       "QPushButton { background-color: %3; color: %4; border: 1px solid %5; "
                       "border-radius: %6px; padding: 3px 10px; }"
                       "QPushButton#calIconBtn { padding: 0px; min-width: 26px; }"
                       "QPushButton:hover { background-color: %7; }")
            .arg(finderCssColor(spec.contentBg),
                 isGlass ? QStringLiteral("none") : QStringLiteral("1px solid %1").arg(divCss),
                 finderCssColor(spec.buttonBg),
                 finderCssColor(spec.textColor),
                 finderCssColor(spec.buttonBorder))
            .arg(spec.controlRadius)
            .arg(finderCssColor(spec.buttonHover)));

    m_segmentedFrame->setStyleSheet(
        QStringLiteral("QFrame { background-color: %1; border: %2; border-radius: %3px; padding: %4px; }")
            .arg(isGlass ? (spec.dark ? QStringLiteral("rgba(255,255,255,0.08)")
                                      : QStringLiteral("rgba(0,0,0,0.05)"))
                         : finderCssColor(spec.searchBg),
                 isGlass ? QStringLiteral("1px solid %1").arg(finderCssColor(spec.buttonBorder))
                         : QStringLiteral("1px solid %1").arg(finderCssColor(spec.buttonBorder)))
            .arg(isGlass ? 14 : (spec.controlRadius + 1))
            .arg(isGlass ? 2 : 0));

    m_headerTitle->setStyleSheet(
        QStringLiteral("font-size: 20px; font-weight: 700; color: %1; border: none; background: transparent;")
            .arg(finderCssColor(spec.textColor)));
    m_searchEdit->setStyleSheet(
        QStringLiteral("QLineEdit { background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px; padding: 3px 10px; }")
            .arg(finderCssColor(spec.searchBg), finderCssColor(spec.textColor),
                 finderCssColor(spec.searchBorder))
            .arg(spec.controlRadius));
    m_statusLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px;").arg(finderCssColor(spec.mutedText)));

    applyFinderComboPalette(m_tzCombo, spec);
    if (m_prefsDialog)
    {
        m_prefsDialog->applyTheme(spec);
    }
    updateViewButtons();
    rebuildMiniCalendar();
    rebuildAllViews();
    update();
}

void CalendarWindow::syncViewMenuChecks()
{
    m_isApplyingUi = true;
    m_actViewDay->setChecked(m_mode == CalendarViewMode::Day);
    m_actViewWeek->setChecked(m_mode == CalendarViewMode::Week);
    m_actViewMonth->setChecked(m_mode == CalendarViewMode::Month);
    m_actViewYear->setChecked(m_mode == CalendarViewMode::Year);
    m_actShowSidebar->setChecked(m_prefs.showSidebar);
    m_sidebarToggleBtn->setChecked(m_prefs.showSidebar);
    m_actShowWeekNumbers->setChecked(m_prefs.showWeekNumbers);
    m_actShowBirthdays->setChecked(m_prefs.showBirthdays);
    m_actShowHolidays->setChecked(m_prefs.showHolidays);
    m_isApplyingUi = false;
}

void CalendarWindow::toggleSidebar()
{
    m_prefs.showSidebar = !m_prefs.showSidebar;
    m_sidebar->setVisible(m_prefs.showSidebar);
    const bool showSbLights = m_theme.unifiedChrome && m_prefs.showSidebar && (m_theme.buttonSide == QLatin1String("left"));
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
    syncViewMenuChecks();
    CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
}

void CalendarWindow::setViewMode(CalendarViewMode mode)
{
    m_mode = mode;
    m_prefs.lastViewMode = mode;
    m_stack->setCurrentIndex(static_cast<int>(mode));
    if (mode == CalendarViewMode::Day || mode == CalendarViewMode::Week)
    {
        m_pendingScrollToWorkday = true;
    }
    syncViewMenuChecks();
    updateViewButtons();
    updateHeaderTitle();
    rebuildAllViews();
    requestVisibleRange(false);
    CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
}

void CalendarWindow::navigatePeriod(int delta)
{
    if (m_mode == CalendarViewMode::Day)
    {
        m_selectedDate = m_selectedDate.addDays(delta);
        m_displayMonth = QDate(m_selectedDate.year(), m_selectedDate.month(), 1);
    }
    else if (m_mode == CalendarViewMode::Week)
    {
        m_selectedDate = CalendarPrefsUtil::navigateWeekAnchor(m_selectedDate, delta, m_prefs.weekScrollMode);
        m_displayMonth = QDate(m_selectedDate.year(), m_selectedDate.month(), 1);
    }
    else if (m_mode == CalendarViewMode::Year)
    {
        m_displayMonth = QDate(m_displayMonth.year() + delta, m_displayMonth.month(), 1);
        m_selectedDate = QDate(m_displayMonth.year(), m_selectedDate.month(),
                               qMin(m_selectedDate.day(), m_displayMonth.daysInMonth()));
    }
    else
    {
        m_displayMonth = m_displayMonth.addMonths(delta);
        if (m_selectedDate.year() != m_displayMonth.year() || m_selectedDate.month() != m_displayMonth.month())
        {
            m_selectedDate = m_displayMonth;
        }
    }
    m_miniMonth = m_displayMonth;
    updateHeaderTitle();
    rebuildMiniCalendar();
    rebuildAllViews();
    requestVisibleRange(false);
}

void CalendarWindow::goToday()
{
    const QDate today = QDate::currentDate();
    m_displayMonth = QDate(today.year(), today.month(), 1);
    m_miniMonth = m_displayMonth;
    m_selectedDate = today;
    updateHeaderTitle();
    rebuildMiniCalendar();
    rebuildAllViews();
    requestVisibleRange(false);
}

void CalendarWindow::selectDate(const QDate& date, bool fetchIfNeeded)
{
    if (!date.isValid())
    {
        return;
    }
    m_selectedDate = date;
    m_displayMonth = QDate(date.year(), date.month(), 1);
    m_miniMonth = m_displayMonth;
    updateHeaderTitle();
    rebuildMiniCalendar();
    rebuildAllViews();
    if (fetchIfNeeded)
    {
        requestVisibleRange(false);
    }
}

void CalendarWindow::showGoToDateDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Go to Date"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* edit = new QDateEdit(m_selectedDate, &dlg);
    edit->setCalendarPopup(true);
    lay->addWidget(edit);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);
    if (dlg.exec() == QDialog::Accepted)
    {
        selectDate(edit->date(), true);
    }
}

void CalendarWindow::showPreferences()
{
    if (m_prefsDialog)
    {
        m_prefsDialog->raise();
        m_prefsDialog->activateWindow();
        return;
    }

    auto* dlg = new CalendarPrefsDialog(
        m_prefs, m_client.calendars(), m_client.isConnected(), m_client.isEnabled(), m_client.accountEmail(), m_theme,
        this);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    m_prefsDialog = dlg;

    connect(dlg, &CalendarPrefsDialog::preferencesChanged, this, &CalendarWindow::applyPreferences);
    connect(dlg, &CalendarPrefsDialog::googleCalendarEnabledToggled, this, [this](bool enabled) {
        m_client.setCalendarEnabled(enabled);
        requestVisibleRange(true);
    });
    connect(dlg, &CalendarPrefsDialog::openInternetAccountsRequested, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });

    dlg->show();
}

void CalendarWindow::applyPreferences(const CalendarPrefs& updated)
{
    m_prefs = updated;
    m_tzCombo->setVisible(m_prefs.timeZoneSupport);
    m_googleGroupBtn->setText(QStringLiteral("%1  %2")
                                  .arg(m_googleGroupExpanded ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8"),
                                       m_prefs.googleDescription.toUpper()));
    applyRefreshTimer();
    syncViewMenuChecks();
    rebuildCalendarsList();
    rebuildMiniCalendar();
    updateHeaderTitle();
    rebuildAllViews();
    checkAlerts();
}

QPair<QDate, QDate> CalendarWindow::visibleFetchRange() const
{
    if (m_mode == CalendarViewMode::Year)
    {
        return {QDate(m_displayMonth.year(), 1, 1), QDate(m_displayMonth.year(), 12, 31)};
    }
    if (m_mode == CalendarViewMode::Week || m_mode == CalendarViewMode::Day)
    {
        const QDate start = CalendarPrefsUtil::startOfWeekFor(m_selectedDate, m_prefs.startWeekOn).addDays(-7);
        return {start, start.addDays(34)};
    }
    const QDate firstOfMonth(m_displayMonth.year(), m_displayMonth.month(), 1);
    const QDate gridStart = CalendarPrefsUtil::startOfWeekFor(firstOfMonth, m_prefs.startWeekOn).addDays(-7);
    return {gridStart, gridStart.addDays(62)};
}

void CalendarWindow::requestVisibleRange(bool force)
{
    const auto range = visibleFetchRange();
    m_client.refreshRange(range.first, range.second, force);
}

QVector<CalendarApiUtil::CalendarInfo> CalendarWindow::visibleAccountCalendars() const
{
    QVector<CalendarApiUtil::CalendarInfo> out;
    for (const auto& cal : m_client.calendars())
    {
        if (!m_prefs.showBirthdays && CalendarPrefsUtil::isBirthdayCalendar(cal)) continue;
        if (!m_prefs.showHolidays && CalendarPrefsUtil::isHolidayCalendar(cal)) continue;
        out.append(cal);
    }
    return out;
}

QSet<QString> CalendarWindow::effectiveHiddenCalendars() const
{
    QSet<QString> hidden = m_hiddenCalendars;
    for (const auto& cal : m_client.calendars())
    {
        if (!m_prefs.showBirthdays && CalendarPrefsUtil::isBirthdayCalendar(cal)) hidden.insert(cal.id);
        if (!m_prefs.showHolidays && CalendarPrefsUtil::isHolidayCalendar(cal)) hidden.insert(cal.id);
    }
    return hidden;
}

QList<CalendarApiUtil::CalendarEvent> CalendarWindow::eventsForDay(const QDate& date) const
{
    return CalendarApiUtil::eventsForDate(m_client.events(), date, effectiveHiddenCalendars(), m_searchEdit->text());
}

const CalendarApiUtil::CalendarEvent* CalendarWindow::findEvent(const QString& calendarId, const QString& eventId) const
{
    if (calendarId.isEmpty() || eventId.isEmpty())
    {
        return nullptr;
    }
    for (const auto& ev : m_client.events())
    {
        if (ev.calendarId == calendarId && ev.id == eventId)
        {
            return &ev;
        }
    }
    return nullptr;
}

void CalendarWindow::selectEvent(const QString& calendarId, const QString& eventId)
{
    m_selectedEventCalId = calendarId;
    m_selectedEventId = eventId;
    const auto* ev = findEvent(calendarId, eventId);
    const bool hasEv = (ev != nullptr);
    const bool writable = hasEv && ev->writable;
    m_actEditSelected->setEnabled(hasEv);
    m_actDuplicateSelected->setEnabled(writable);
    m_actDeleteSelected->setEnabled(writable);
    updateEventPopover();
    rebuildAllViews();
}

void CalendarWindow::updateEventPopover()
{
    if (!m_eventPopover) return;
    const auto* ev = findEvent(m_selectedEventCalId, m_selectedEventId);
    if (!ev)
    {
        m_eventPopover->hide();
        return;
    }
    m_popoverDot->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 5px;").arg(ev->color));
    m_popoverTitle->setText(ev->title);
    m_popoverTime->setText(ev->allDay
                               ? QStringLiteral("%1 · All day").arg(ev->startDate.toString(QStringLiteral("ddd, MMM d")))
                               : QStringLiteral("%1 · %2").arg(ev->startDate.toString(QStringLiteral("ddd, MMM d")), ev->timeLabel));
    m_popoverLocation->setText(ev->location);
    m_popoverLocation->setVisible(!ev->location.isEmpty());
    const QString snippet = ev->description.trimmed().left(140);
    m_popoverNotes->setText(snippet);
    m_popoverNotes->setVisible(!snippet.isEmpty());
    m_popoverEditBtn->setText(ev->writable ? QStringLiteral("Edit…") : QStringLiteral("Details…"));
    m_popoverDeleteBtn->setVisible(ev->writable);
    m_eventPopover->show();
}

void CalendarWindow::showAddLocalCalendarDialog()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("New Local Calendar"),
                                               QStringLiteral("Calendar name:"), QLineEdit::Normal,
                                               QStringLiteral("Personal"), &ok);
    if (ok && !name.trimmed().isEmpty())
    {
        m_client.createLocalCalendar(name.trimmed());
    }
}

void CalendarWindow::updateHeaderTitle()
{
    if (m_mode == CalendarViewMode::Day)
    {
        m_headerTitle->setText(m_selectedDate.toString(QStringLiteral("MMMM d, yyyy")));
    }
    else if (m_mode == CalendarViewMode::Week)
    {
        const auto dates = CalendarPrefsUtil::visibleWeekDates(m_selectedDate, m_prefs.startWeekOn, m_prefs.daysPerWeek);
        const QDate start = dates.first();
        const QDate end = dates.last();
        if (start.month() == end.month())
        {
            m_headerTitle->setText(QStringLiteral("%1 %2\u2013%3, %4")
                                       .arg(start.toString(QStringLiteral("MMM")))
                                       .arg(start.day())
                                       .arg(end.day())
                                       .arg(end.year()));
        }
        else
        {
            m_headerTitle->setText(QStringLiteral("%1 \u2013 %2")
                                       .arg(start.toString(QStringLiteral("MMM d")),
                                            end.toString(QStringLiteral("MMM d, yyyy"))));
        }
    }
    else if (m_mode == CalendarViewMode::Year)
    {
        m_headerTitle->setText(QString::number(m_displayMonth.year()));
    }
    else
    {
        m_headerTitle->setText(m_displayMonth.toString(QStringLiteral("MMMM yyyy")));
    }
}

void CalendarWindow::updateViewButtons()
{
    const bool isGlass = (m_theme.era == FinderEra::LiquidGlass);
    const QString activeQss = isGlass
                                  ? QStringLiteral(
                                        "QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
                                        "border-radius: 12px; padding: 3px 12px; font-weight: 600; }")
                                        .arg(m_theme.dark ? QStringLiteral("rgba(255,255,255,0.20)")
                                                          : QStringLiteral("#ffffff"),
                                             finderCssColor(m_theme.textColor),
                                             finderCssColor(m_theme.divider))
                                  : QStringLiteral(
                                        "QPushButton { background-color: %1; color: %2; border: none; "
                                        "border-radius: %3px; padding: 3px 11px; font-weight: 600; }")
                                        .arg(m_accentHex, finderCssColor(m_theme.highlightText))
                                        .arg(m_theme.controlRadius);
    const QString inactiveQss = QStringLiteral(
                                    "QPushButton { background: transparent; color: %1; border: none; "
                                    "border-radius: %2px; padding: 3px 11px; }"
                                    "QPushButton:hover { background-color: rgba(128,128,128,0.12); }")
                                    .arg(finderCssColor(m_theme.textColor))
                                    .arg(isGlass ? 12 : m_theme.controlRadius);

    m_dayBtn->setStyleSheet(m_mode == CalendarViewMode::Day ? activeQss : inactiveQss);
    m_weekBtn->setStyleSheet(m_mode == CalendarViewMode::Week ? activeQss : inactiveQss);
    m_monthBtn->setStyleSheet(m_mode == CalendarViewMode::Month ? activeQss : inactiveQss);
    m_yearBtn->setStyleSheet(m_mode == CalendarViewMode::Year ? activeQss : inactiveQss);
}

void CalendarWindow::rebuildCalendarsList()
{
    const QSignalBlocker localBlocker(m_localCalendarsList);
    const QSignalBlocker blocker(m_calendarsList);
    const QSignalBlocker msBlocker(m_msCalendarsList);
    m_localCalendarsList->clear();
    m_calendarsList->clear();
    m_msCalendarsList->clear();

    const QString gEmail = m_client.googleEmail();
    m_googleGroupBtn->setToolTip(gEmail.isEmpty() ? m_prefs.googleDescription : gEmail);
    const QString mEmail = m_client.microsoftEmail();
    m_msGroupBtn->setToolTip(mEmail.isEmpty() ? QStringLiteral("Microsoft") : mEmail);

    int lCount = 0;
    int gCount = 0;
    int mCount = 0;
    for (const auto& cal : visibleAccountCalendars())
    {
        const bool isLocal = (cal.provider == CalendarApiUtil::CalendarProvider::Local);
        const bool isMs = (cal.provider == CalendarApiUtil::CalendarProvider::Microsoft);
        QListWidget* targetList = isLocal ? m_localCalendarsList : (isMs ? m_msCalendarsList : m_calendarsList);
        auto* item = new QListWidgetItem(makeDotIcon(cal.color, 11), cal.title, targetList);
        item->setData(Qt::UserRole, cal.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(m_hiddenCalendars.contains(cal.id) ? Qt::Unchecked : Qt::Checked);
        if (cal.id == m_prefs.defaultCalendarId)
        {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
            item->setToolTip(QStringLiteral("%1 (Default)").arg(cal.title));
        }
        if (isLocal) ++lCount;
        else if (isMs) ++mCount;
        else ++gCount;
    }

    m_localGroupBtn->setVisible(lCount > 0);
    m_localCalendarsList->setVisible(lCount > 0 && m_localGroupExpanded);
    const bool showGoogle = gCount > 0 || m_client.isGoogleEnabled();
    const bool showMs = mCount > 0 || m_client.isMicrosoftEnabled();
    m_googleGroupBtn->setVisible(showGoogle);
    m_calendarsList->setVisible(showGoogle && m_googleGroupExpanded);
    m_msGroupBtn->setVisible(showMs);
    m_msCalendarsList->setVisible(showMs && m_msGroupExpanded);
    if (m_refreshBtn) m_refreshBtn->setVisible(m_client.hasCloudAccount());
}

void CalendarWindow::rebuildMiniCalendar()
{
    QSet<QDate> withEvents;
    const QDate first(m_miniMonth.year(), m_miniMonth.month(), 1);
    const QDate start = CalendarPrefsUtil::startOfWeekFor(first, m_prefs.startWeekOn);
    for (int i = 0; i < 42; ++i)
    {
        const QDate d = start.addDays(i);
        if (!eventsForDay(d).isEmpty())
        {
            withEvents.insert(d);
        }
    }
    m_miniCalendar->setData(m_miniMonth, m_selectedDate, m_prefs.startWeekOn, m_prefs.showWeekNumbers, withEvents,
                            m_theme);
}

void CalendarWindow::rebuildAllViews()
{
    rebuildSidebarAgenda();
    switch (m_mode)
    {
    case CalendarViewMode::Day:
        rebuildDayView();
        break;
    case CalendarViewMode::Week:
        rebuildWeekView();
        break;
    case CalendarViewMode::Month:
        rebuildMonthView();
        break;
    case CalendarViewMode::Year:
        rebuildYearView();
        break;
    }
}

void CalendarWindow::rebuildSidebarAgenda()
{
    m_sidebarDayHeading->setText(dayAgendaHeading(m_selectedDate));
    m_sidebarAgendaList->clear();

    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(m_prefs);
    const auto dayEvents = eventsForDay(m_selectedDate);
    if (dayEvents.isEmpty())
    {
        auto* empty = new QListWidgetItem(QStringLiteral("No events"), m_sidebarAgendaList);
        empty->setFlags(Qt::NoItemFlags);
        return;
    }

    for (const auto& ev : dayEvents)
    {
        auto* item = new QListWidgetItem(makeDotIcon(ev.color, 10), eventSummaryText(ev, tz), m_sidebarAgendaList);
        item->setData(Qt::UserRole, ev.calendarId);
        item->setData(Qt::UserRole + 1, ev.id);
    }
}

void CalendarWindow::rebuildDayView()
{
    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(m_prefs);
    const auto hidden = effectiveHiddenCalendars();
    QList<CalendarApiUtil::CalendarEvent> filtered;
    const QString query = m_searchEdit->text().trimmed().toLower();
    for (const auto& ev : m_client.events())
    {
        if (hidden.contains(ev.calendarId)) continue;
        if (!CalendarApiUtil::eventSpansDate(ev, m_selectedDate)) continue;
        if (!query.isEmpty() && !ev.title.toLower().contains(query) && !ev.location.toLower().contains(query) &&
            !ev.description.toLower().contains(query))
        {
            continue;
        }
        filtered.append(ev);
    }
    m_dayTimeline->setData({m_selectedDate}, filtered, m_selectedDate, m_selectedEventCalId, m_selectedEventId,
                           m_prefs, tz, m_theme);
    if (m_pendingScrollToWorkday)
    {
        m_pendingScrollToWorkday = false;
        m_dayTimeline->scrollToHour(m_prefs.dayStartHour);
    }
}

void CalendarWindow::rebuildWeekView()
{
    const auto dates = CalendarPrefsUtil::visibleWeekDates(m_selectedDate, m_prefs.startWeekOn, m_prefs.daysPerWeek);
    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(m_prefs);
    const auto hidden = effectiveHiddenCalendars();
    const QString query = m_searchEdit->text().trimmed().toLower();
    QList<CalendarApiUtil::CalendarEvent> filtered;
    for (const auto& ev : m_client.events())
    {
        if (hidden.contains(ev.calendarId)) continue;
        if (!query.isEmpty() && !ev.title.toLower().contains(query) && !ev.location.toLower().contains(query) &&
            !ev.description.toLower().contains(query))
        {
            continue;
        }
        filtered.append(ev);
    }
    m_weekTimeline->setData(dates, filtered, m_selectedDate, m_selectedEventCalId, m_selectedEventId, m_prefs, tz,
                            m_theme);
    if (m_pendingScrollToWorkday)
    {
        m_pendingScrollToWorkday = false;
        m_weekTimeline->scrollToHour(m_prefs.dayStartHour);
    }
}

void CalendarWindow::rebuildMonthView()
{
    if (QWidget* old = m_monthScroll->takeWidget())
    {
        old->deleteLater();
    }

    const QColor lineColor = gridLineColor(m_theme);
    const QColor headerBg = m_theme.dark ? QColor(QStringLiteral("#252528")) : QColor(QStringLiteral("#f5f5f7"));
    const QColor selectedFill = alphaColor(m_theme.accent, m_theme.dark ? 0.22 : 0.10);
    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(m_prefs);

    auto* host = new QFrame(m_monthScroll);
    host->setObjectName(QStringLiteral("monthGridContainer"));
    host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    host->setStyleSheet(
        QStringLiteral("QFrame#monthGridContainer { background-color: %1; border: none; }")
            .arg(finderCssColor(lineColor)));

    auto* grid = new QGridLayout(host);
    grid->setContentsMargins(1, 1, 1, 1);
    grid->setSpacing(1);

    const int colOffset = m_prefs.showWeekNumbers ? 1 : 0;
    if (m_prefs.showWeekNumbers)
    {
        grid->setColumnStretch(0, 0);
        grid->setColumnMinimumWidth(0, 26);
        auto* corner = new QLabel(QStringLiteral("Wk"), host);
        corner->setFixedHeight(24);
        corner->setAlignment(Qt::AlignCenter);
        corner->setStyleSheet(
            QStringLiteral("background-color: %1; font-size: 10px; font-weight: 600; color: %2; border: none;")
                .arg(headerBg.name(QColor::HexRgb), m_theme.mutedText.name(QColor::HexRgb)));
        grid->addWidget(corner, 0, 0);
    }

    grid->setRowStretch(0, 0);
    for (int col = 0; col < 7; ++col)
    {
        grid->setColumnStretch(col + colOffset, 1);
        grid->setColumnMinimumWidth(col + colOffset, 0);
        const int dow = ((m_prefs.startWeekOn - 1 + col) % 7) + 1;
        auto* lbl = new QLabel(shortWeekdayLabel(dow), host);
        lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        lbl->setMinimumWidth(0);
        lbl->setFixedHeight(24);
        lbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        lbl->setStyleSheet(
            QStringLiteral("background-color: %1; font-size: 11px; font-weight: 600; color: %2; "
                           "padding-right: 7px; border: none;")
                .arg(headerBg.name(QColor::HexRgb), m_theme.mutedText.name(QColor::HexRgb)));
        grid->addWidget(lbl, 0, col + colOffset);
    }

    const QDate today = QDate::currentDate();
    const QDate gridStart =
        CalendarPrefsUtil::startOfWeekFor(QDate(m_displayMonth.year(), m_displayMonth.month(), 1), m_prefs.startWeekOn);

    for (int row = 0; row < 6; ++row)
    {
        grid->setRowStretch(row + 1, 1);
        if (m_prefs.showWeekNumbers)
        {
            auto* wk = new QLabel(QString::number(CalendarPrefsUtil::isoWeekNumber(gridStart.addDays(row * 7))), host);
            wk->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
            wk->setStyleSheet(
                QStringLiteral("background-color: %1; font-size: 10px; color: %2; padding-top: 6px; border: none;")
                    .arg(headerBg.name(QColor::HexRgb), m_theme.mutedText.name(QColor::HexRgb)));
            grid->addWidget(wk, row + 1, 0);
        }

        for (int col = 0; col < 7; ++col)
        {
            const QDate cellDate = gridStart.addDays(row * 7 + col);
            const bool inMonth = (cellDate.month() == m_displayMonth.month());
            const bool isWeekend = (cellDate.dayOfWeek() >= 6);
            const bool isToday = (cellDate == today);
            const bool isSelected = (cellDate == m_selectedDate);

            auto* cell = new ClickableDayCell(
                cellDate, cellBgColor(m_theme, inMonth, isWeekend), isSelected, selectedFill, m_theme.accent,
                [this](const QDate& d) { selectDate(d, false); },
                [this](const QDate& d) { openCreateDialog(d); },
                [this](const QDate& d, const QPoint& gp) { showDayContextMenu(d, QTime(9, 0), false, gp); },
                [this](const QString& c, const QString& e, const QDate& d) { rescheduleEventToDate(c, e, d); },
                host);

            auto* cellLayout = new QVBoxLayout(cell);
            cellLayout->setContentsMargins(5, 4, 5, 4);
            cellLayout->setSpacing(2);

            auto* topRow = new QHBoxLayout();
            topRow->setContentsMargins(0, 0, 0, 0);
            topRow->addStretch();
            auto* dayNum = new QLabel(QString::number(cellDate.day()), cell);
            dayNum->setAlignment(Qt::AlignCenter);
            if (isToday)
            {
                dayNum->setFixedSize(22, 22);
                dayNum->setStyleSheet(QStringLiteral(
                    "background-color: #ff3b30; color: white; border-radius: 11px; "
                    "font-size: 11px; font-weight: 700; border: none;"));
            }
            else
            {
                dayNum->setStyleSheet(
                    QStringLiteral("font-size: 12px; font-weight: %1; color: %2; border: none; background: transparent;")
                        .arg(inMonth ? QStringLiteral("600") : QStringLiteral("400"),
                             inMonth ? m_theme.textColor.name(QColor::HexRgb)
                                     : m_theme.mutedText.name(QColor::HexRgb)));
            }
            topRow->addWidget(dayNum);
            cellLayout->addLayout(topRow);

            const auto dayEvents = eventsForDay(cellDate);
            constexpr int kMaxShown = 3;
            const int shown = qMin(static_cast<int>(dayEvents.size()), kMaxShown);
            for (int i = 0; i < shown; ++i)
            {
                const auto ev = dayEvents.at(i);
                const bool sel = (ev.calendarId == m_selectedEventCalId && ev.id == m_selectedEventId);
                auto* pill = new ElidedEventPill(
                    ev, eventDisplayLabel(ev, tz), sel, m_theme.dark, m_theme.accent,
                    [this, ev]() { selectEvent(ev.calendarId, ev.id); },
                    [this, ev]() { openEventDialog(ev); },
                    [this, ev](const QPoint& gp) {
                        selectEvent(ev.calendarId, ev.id);
                        showEventContextMenu(ev, gp);
                    },
                    cell);
                pill->setToolTip(eventSummaryText(ev, tz));
                cellLayout->addWidget(pill);
            }

            if (dayEvents.size() > kMaxShown)
            {
                auto* more = new QLabel(QStringLiteral("+%1 more").arg(dayEvents.size() - kMaxShown), cell);
                more->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                more->setMinimumWidth(0);
                more->setStyleSheet(QStringLiteral("font-size: 10px; color: %1; border: none; background: transparent;")
                                        .arg(m_theme.mutedText.name(QColor::HexRgb)));
                cellLayout->addWidget(more);
            }

            cellLayout->addStretch();
            grid->addWidget(cell, row + 1, col + colOffset);
        }
    }

    m_monthScroll->setWidget(host);
}

void CalendarWindow::rebuildYearView()
{
    if (QWidget* old = m_yearScroll->takeWidget())
    {
        old->deleteLater();
    }

    const int year = m_displayMonth.year();
    QHash<QDate, QStringList> titlesByDate;
    const auto hidden = effectiveHiddenCalendars();
    const QString query = m_searchEdit->text().trimmed().toLower();
    const QDate yStart(year, 1, 1);
    const QDate yEnd(year, 12, 31);
    if (m_prefs.showEventsInYearView)
    {
        for (const auto& ev : m_client.events())
        {
            if (hidden.contains(ev.calendarId)) continue;
            if (!query.isEmpty() && !ev.title.toLower().contains(query) && !ev.location.toLower().contains(query))
            {
                continue;
            }
            const QDate s = qMax(ev.startDate, yStart);
            const QDate e = qMin(ev.endDate, yEnd);
            for (QDate d = s; d <= e && d <= s.addDays(60); d = d.addDays(1))
            {
                titlesByDate[d].append(ev.title);
            }
        }
    }

    auto* host = new QWidget(m_yearScroll);
    host->setObjectName(QStringLiteral("calYearHost"));
    host->setStyleSheet(QStringLiteral("QWidget#calYearHost { background-color: %1; }").arg(m_theme.contentBg.name(QColor::HexRgb)));
    auto* grid = new QGridLayout(host);
    grid->setContentsMargins(16, 12, 16, 16);
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(14);

    for (int m = 1; m <= 12; ++m)
    {
        auto* card = new YearMonthCard(
            year, m, m_selectedDate, m_prefs.startWeekOn, m_prefs.showWeekNumbers, m_prefs.showEventsInYearView,
            titlesByDate, m_theme,
            [this](const QDate& first) {
                m_displayMonth = first;
                m_selectedDate = first;
                setViewMode(CalendarViewMode::Month);
            },
            [this](const QDate& d) { selectDate(d, false); },
            [this](const QDate& d) {
                m_selectedDate = d;
                m_displayMonth = QDate(d.year(), d.month(), 1);
                setViewMode(CalendarViewMode::Day);
            },
            host);
        grid->addWidget(card, (m - 1) / 4, (m - 1) % 4);
    }
    for (int c = 0; c < 4; ++c)
    {
        grid->setColumnStretch(c, 1);
    }
    grid->setRowStretch(3, 1);
    m_yearScroll->setWidget(host);
}

void CalendarWindow::showEventContextMenu(const CalendarApiUtil::CalendarEvent& ev, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* editAct = menu.addAction(ev.writable ? QStringLiteral("Edit Event\u2026") : QStringLiteral("Get Info\u2026"));
    auto* dupAct = menu.addAction(QStringLiteral("Duplicate Event"));
    dupAct->setEnabled(ev.writable);
    auto* delAct = menu.addAction(QStringLiteral("Delete Event"));
    delAct->setEnabled(ev.writable);
    auto* expAct = menu.addAction(QStringLiteral("Export Event as .ics\u2026"));
    menu.addSeparator();
    auto* webAct = menu.addAction(QStringLiteral("Open in Google Calendar"));
    webAct->setEnabled(!ev.htmlLink.isEmpty() && isSafeHttpsUrl(QUrl(ev.htmlLink)));

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == editAct) openEventDialog(ev);
    else if (chosen == dupAct) duplicateEvent(ev);
    else if (chosen == delAct) deleteEventWithConfirm(ev);
    else if (chosen == expAct) exportSingleEventToIcs(ev);
    else if (chosen == webAct) openEventInBrowser(ev);
}

void CalendarWindow::showDayContextMenu(const QDate& date, const QTime& defaultTime, bool includeTime,
                                        const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    const QString label = includeTime
                              ? QStringLiteral("New Event at %1\u2026").arg(defaultTime.toString(QStringLiteral("h:mm AP")))
                              : QStringLiteral("New Event on %1\u2026").arg(date.toString(QStringLiteral("MMM d")));
    auto* newAct = menu.addAction(label);
    auto* viewDayAct = menu.addAction(QStringLiteral("View Day"));
    auto* todayAct = menu.addAction(QStringLiteral("Go to Today"));

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == newAct) openCreateDialog(date, defaultTime);
    else if (chosen == viewDayAct)
    {
        m_selectedDate = date;
        m_displayMonth = QDate(date.year(), date.month(), 1);
        setViewMode(CalendarViewMode::Day);
    }
    else if (chosen == todayAct) goToday();
}

void CalendarWindow::showCalendarContextMenu(const CalendarApiUtil::CalendarInfo& cal, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));
    auto* newAct = menu.addAction(QStringLiteral("New Event in \u201C%1\u201D\u2026").arg(cal.title));
    newAct->setEnabled(cal.writable);
    auto* onlyAct = menu.addAction(QStringLiteral("Show Only This Calendar"));
    auto* allAct = menu.addAction(QStringLiteral("Show All Calendars"));
    menu.addSeparator();
    auto* defAct = menu.addAction(QStringLiteral("Set as Default Calendar"));
    defAct->setEnabled(cal.writable);

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == newAct) openCreateDialog(m_selectedDate, QTime(9, 0), cal.id);
    else if (chosen == onlyAct)
    {
        m_hiddenCalendars.clear();
        for (const auto& other : m_client.calendars())
        {
            if (other.id != cal.id) m_hiddenCalendars.insert(other.id);
        }
        m_prefs.hiddenCalendars = m_hiddenCalendars.values();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildCalendarsList();
        rebuildMiniCalendar();
        rebuildAllViews();
    }
    else if (chosen == allAct)
    {
        m_hiddenCalendars.clear();
        m_prefs.hiddenCalendars.clear();
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildCalendarsList();
        rebuildMiniCalendar();
        rebuildAllViews();
    }
    else if (chosen == defAct)
    {
        m_prefs.defaultCalendarId = cal.id;
        CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
        rebuildCalendarsList();
    }
}

void CalendarWindow::duplicateEvent(const CalendarApiUtil::CalendarEvent& ev)
{
    if (!ev.writable) return;
    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(m_prefs);
    CalendarApiUtil::EventDraft draft;
    draft.title = ev.title + QStringLiteral(" (Copy)");
    draft.location = ev.location;
    draft.description = ev.description;
    draft.allDay = ev.allDay;
    draft.startDate = ev.startDate;
    draft.endDate = ev.endDate;
    draft.startTime = ev.allDay ? QTime() : ev.startDateTime.toTimeZone(tz).time();
    draft.endTime = ev.allDay ? QTime() : ev.endDateTime.toTimeZone(tz).time();
    draft.timeZone = tz;
    m_client.createEvent(ev.calendarId, draft);
}

void CalendarWindow::deleteEventWithConfirm(const CalendarApiUtil::CalendarEvent& ev)
{
    if (!ev.writable) return;
    if (m_prefs.askBeforeSendingChanges)
    {
        if (askPlainQuestion(this, QStringLiteral("Delete Event"),
                             QStringLiteral("Delete \u201C%1\u201D?").arg(ev.title)) != QMessageBox::Yes)
        {
            return;
        }
    }
    m_client.deleteEvent(ev.calendarId, ev.id);
}

void CalendarWindow::openEventInBrowser(const CalendarApiUtil::CalendarEvent& ev) const
{
    const QUrl u(ev.htmlLink);
    if (isSafeHttpsUrl(u))
    {
        QDesktopServices::openUrl(u);
    }
}

void CalendarWindow::rescheduleEventToDate(const QString& calendarId, const QString& eventId, const QDate& targetDate)
{
    const auto* ev = findEvent(calendarId, eventId);
    if (!ev || !ev->writable || !targetDate.isValid() || targetDate == ev->startDate)
    {
        return;
    }
    const int deltaDays = ev->startDate.daysTo(targetDate);
    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(m_prefs);
    CalendarApiUtil::EventDraft draft;
    draft.title = ev->title;
    draft.location = ev->location;
    draft.description = ev->description;
    draft.allDay = ev->allDay;
    draft.startDate = ev->startDate.addDays(deltaDays);
    draft.endDate = ev->endDate.addDays(deltaDays);
    draft.startTime = ev->allDay ? QTime() : ev->startDateTime.toTimeZone(tz).time();
    draft.endTime = ev->allDay ? QTime() : ev->endDateTime.toTimeZone(tz).time();
    draft.timeZone = tz;
    m_client.updateEvent(ev->calendarId, ev->id, draft);
}

void CalendarWindow::openCreateDialog(const QDate& date, const QTime& defaultStart, const QString& preferredCalId)
{
    openDialogInternal(nullptr, date.isValid() ? date : QDate::currentDate(), defaultStart, preferredCalId);
}

void CalendarWindow::openEventDialog(const CalendarApiUtil::CalendarEvent& ev)
{
    openDialogInternal(&ev, ev.startDate,
                       ev.allDay ? QTime(9, 0) : ev.startDateTime.toTimeZone(CalendarPrefsUtil::effectiveTimeZone(m_prefs)).time(),
                       ev.calendarId);
}

void CalendarWindow::checkAlerts()
{
    m_alertDispatcher.checkAndNotify(m_client.events(), m_client.calendars(), effectiveHiddenCalendars(), m_prefs);
}

void CalendarWindow::importIcsFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import iCalendar File"), QString(),
        QStringLiteral("iCalendar Files (*.ics);;All Files (*)"));
    if (path.isEmpty())
    {
        return;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        QMessageBox::warning(this, QStringLiteral("Import Failed"),
                             QStringLiteral("Could not open \u201C%1\u201D.").arg(path));
        return;
    }
    constexpr qint64 kMaxIcsBytes = 4 * 1024 * 1024;
    const QByteArray rawIcs = file.read(kMaxIcsBytes + 1);
    if (rawIcs.size() > kMaxIcsBytes)
    {
        QMessageBox::warning(this, QStringLiteral("Import Failed"),
                             QStringLiteral("The selected .ics file exceeds the 4 MiB limit."));
        return;
    }
    const auto drafts = CalendarApiUtil::parseIcsEvents(rawIcs);
    if (drafts.isEmpty())
    {
        QMessageBox::information(this, QStringLiteral("Import .ics"),
                                 QStringLiteral("No valid events were found in the selected file."));
        return;
    }

    QStringList calTitles;
    QStringList calIds;
    int defaultIdx = 0;
    for (const auto& cal : m_client.calendars())
    {
        if (!cal.writable) continue;
        if (cal.id == m_prefs.defaultCalendarId || (m_prefs.defaultCalendarId.isEmpty() && cal.primary))
        {
            defaultIdx = calIds.size();
        }
        calTitles.append(m_client.isGoogleEnabled() && m_client.isMicrosoftEnabled()
                             ? QStringLiteral("%1 (%2)").arg(
                                   cal.title,
                                   cal.provider == CalendarApiUtil::CalendarProvider::Microsoft
                                       ? QStringLiteral("Microsoft")
                                       : QStringLiteral("Google"))
                             : cal.title);
        calIds.append(cal.id);
    }
    if (calIds.isEmpty())
    {
        QMessageBox::warning(this, QStringLiteral("No Writable Calendar"),
                             QStringLiteral("No writable calendar is available to import into."));
        return;
    }

    QString targetCalId = calIds.at(defaultIdx);
    if (calIds.size() > 1)
    {
        bool ok = false;
        const QString picked = QInputDialog::getItem(
            this, QStringLiteral("Import .ics"),
            QStringLiteral("Import %1 event(s) into calendar:").arg(qMin(static_cast<int>(drafts.size()), 50)),
            calTitles, defaultIdx, false, &ok);
        if (!ok)
        {
            return;
        }
        const int idx = calTitles.indexOf(picked);
        if (idx >= 0)
        {
            targetCalId = calIds.at(idx);
        }
    }

    const int limit = qMin(static_cast<int>(drafts.size()), 50);
    if (askPlainQuestion(this, QStringLiteral("Confirm Import"),
                         QStringLiteral("Import %1 event(s) from this file?").arg(limit)) != QMessageBox::Yes)
    {
        return;
    }

    QPointer<CalendarWindow> self(this);
    auto batch = std::make_shared<QList<CalendarApiUtil::EventDraft>>(drafts.mid(0, limit));
    auto nextIdx = std::make_shared<int>(0);
    auto step = std::make_shared<std::function<void()>>();
    *step = [self, targetCalId, batch, nextIdx, step]() {
        if (!self)
        {
            *step = nullptr;
            return;
        }
        const int idx = *nextIdx;
        if (idx >= batch->size())
        {
            self->m_statusLabel->setText(QStringLiteral("Imported %1 event(s).").arg(batch->size()));
            *step = nullptr;
            return;
        }
        *nextIdx = idx + 1;
        const bool isLast = (idx == batch->size() - 1);
        self->m_client.createEvent(targetCalId, batch->at(idx), isLast, [self, batch, step, isLast](bool) {
            if (!self)
            {
                *step = nullptr;
                return;
            }
            if (isLast)
            {
                self->m_statusLabel->setText(QStringLiteral("Imported %1 event(s).").arg(batch->size()));
                *step = nullptr;
            }
            else
            {
                (*step)();
            }
        });
    };
    m_statusLabel->setText(QStringLiteral("Importing %1 event(s)\u2026").arg(limit));
    (*step)();
}

void CalendarWindow::exportSingleEventToIcs(const CalendarApiUtil::CalendarEvent& ev)
{
    const QString suggested = sanitizeExportFileName(ev.title, QStringLiteral("event")) + QStringLiteral(".ics");
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export Event as .ics"), suggested,
        QStringLiteral("iCalendar Files (*.ics)"));
    if (path.isEmpty())
    {
        return;
    }
    const QByteArray payload = CalendarApiUtil::exportEventToIcs(ev);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(payload) != payload.size() || !file.commit())
    {
        file.cancelWriting();
        QMessageBox::warning(this, QStringLiteral("Export Failed"),
                             QStringLiteral("Could not write \u201C%1\u201D.").arg(path));
        return;
    }
    m_statusLabel->setText(QStringLiteral("Exported event to %1").arg(path));
}

void CalendarWindow::exportVisibleEventsToIcs()
{
    const auto hidden = effectiveHiddenCalendars();
    QList<CalendarApiUtil::CalendarEvent> visible;
    const QString needle = m_searchEdit->text().trimmed().toLower();
    for (const auto& ev : m_client.events())
    {
        if (hidden.contains(ev.calendarId)) continue;
        if (!needle.isEmpty() && !ev.title.toLower().contains(needle) &&
            !ev.location.toLower().contains(needle) && !ev.description.toLower().contains(needle))
        {
            continue;
        }
        visible.append(ev);
    }
    if (visible.isEmpty())
    {
        QMessageBox::information(this, QStringLiteral("Export .ics"),
                                 QStringLiteral("There are no visible events to export."));
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export Visible Events"), QStringLiteral("calendar.ics"),
        QStringLiteral("iCalendar Files (*.ics)"));
    if (path.isEmpty())
    {
        return;
    }
    const QByteArray payload = CalendarApiUtil::exportEventsToIcs(visible);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(payload) != payload.size() || !file.commit())
    {
        file.cancelWriting();
        QMessageBox::warning(this, QStringLiteral("Export Failed"),
                             QStringLiteral("Could not write \u201C%1\u201D.").arg(path));
        return;
    }
    m_statusLabel->setText(QStringLiteral("Exported %1 event(s) to %2").arg(visible.size()).arg(path));
}

void CalendarWindow::openDialogInternal(const CalendarApiUtil::CalendarEvent* existing, const QDate& defaultDate,
                                        const QTime& defaultStart, const QString& preferredCalId)
{
    const bool isEdit = (existing != nullptr);
    const bool readOnly = isEdit && !existing->writable;
    const CalendarApiUtil::CalendarEvent existingCopy = isEdit ? *existing : CalendarApiUtil::CalendarEvent();
    const QString dialogKey = isEdit ? (existingCopy.calendarId + QLatin1Char('|') + existingCopy.id) : QString();

    if (m_prefs.openEventsInSeparateWindows && !dialogKey.isEmpty())
    {
        if (auto openDlg = m_openEventDialogs.value(dialogKey))
        {
            openDlg->raise();
            openDlg->activateWindow();
            return;
        }
    }

    const QTimeZone tz = CalendarPrefsUtil::effectiveTimeZone(m_prefs);

    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    dialog->setWindowTitle(isEdit ? (readOnly ? QStringLiteral("Event Details") : QStringLiteral("Edit Event"))
                                  : QStringLiteral("New Event"));
    dialog->resize(470, 510);
    dialog->setStyleSheet(finderDialogStylesheet(m_theme));

    if (m_prefs.openEventsInSeparateWindows && !dialogKey.isEmpty())
    {
        m_openEventDialogs.insert(dialogKey, dialog);
    }

    auto* layout = new QVBoxLayout(dialog);
    auto* form = new QFormLayout();

    auto* titleEdit = new QLineEdit(isEdit ? existingCopy.title : QString(), dialog);
    titleEdit->setPlaceholderText(QStringLiteral("Event title"));
    titleEdit->setReadOnly(readOnly);
    form->addRow(QStringLiteral("Title:"), titleEdit);

    auto* calCombo = new QComboBox(dialog);
    if (isEdit)
    {
        calCombo->addItem(makeDotIcon(existingCopy.color, 10), existingCopy.calendarTitle, existingCopy.calendarId);
        calCombo->setEnabled(false);
    }
    else
    {
        for (const auto& cal : m_client.calendars())
        {
            if (cal.writable)
            {
                const QString label = (m_client.isGoogleEnabled() && m_client.isMicrosoftEnabled())
                                          ? QStringLiteral("%1 (%2)").arg(
                                                cal.title,
                                                cal.provider == CalendarApiUtil::CalendarProvider::Microsoft
                                                    ? QStringLiteral("Microsoft")
                                                    : QStringLiteral("Google"))
                                          : cal.title;
                calCombo->addItem(makeDotIcon(cal.color, 10), label, cal.id);
            }
        }
        const QString targetCal = !preferredCalId.isEmpty() ? preferredCalId
                                  : (!m_prefs.defaultCalendarId.isEmpty() ? m_prefs.defaultCalendarId
                                                                          : m_prefs.selectedCalendarId);
        const int idx = calCombo->findData(targetCal);
        if (idx >= 0)
        {
            calCombo->setCurrentIndex(idx);
        }
    }
    form->addRow(QStringLiteral("Calendar:"), calCombo);

    auto* allDayCheck = new QCheckBox(QStringLiteral("All-day event"), dialog);
    allDayCheck->setChecked(isEdit ? existingCopy.allDay : false);
    allDayCheck->setEnabled(!readOnly);
    form->addRow(QString(), allDayCheck);

    const QDate initialStartDate = isEdit ? existingCopy.startDate : defaultDate;
    const QDate initialEndDate = isEdit ? existingCopy.endDate : defaultDate;
    const QTime initialStartTime =
        (isEdit && !existingCopy.allDay && existingCopy.startDateTime.isValid())
            ? existingCopy.startDateTime.toTimeZone(tz).time()
            : (defaultStart.isValid() ? defaultStart : QTime(9, 0));
    const QTime initialEndTime =
        (isEdit && !existingCopy.allDay && existingCopy.endDateTime.isValid())
            ? existingCopy.endDateTime.toTimeZone(tz).time()
            : initialStartTime.addSecs(3600);

    auto* startRow = new QHBoxLayout();
    auto* startDateEdit = new QDateEdit(initialStartDate, dialog);
    startDateEdit->setCalendarPopup(true);
    startDateEdit->setEnabled(!readOnly);
    auto* startTimeEdit = new QTimeEdit(initialStartTime, dialog);
    startTimeEdit->setEnabled(!readOnly && !allDayCheck->isChecked());
    startRow->addWidget(startDateEdit);
    startRow->addWidget(startTimeEdit);
    form->addRow(QStringLiteral("Starts:"), startRow);

    auto* endRow = new QHBoxLayout();
    auto* endDateEdit = new QDateEdit(initialEndDate, dialog);
    endDateEdit->setCalendarPopup(true);
    endDateEdit->setEnabled(!readOnly);
    auto* endTimeEdit = new QTimeEdit(initialEndTime, dialog);
    endTimeEdit->setEnabled(!readOnly && !allDayCheck->isChecked());
    endRow->addWidget(endDateEdit);
    endRow->addWidget(endTimeEdit);
    form->addRow(QStringLiteral("Ends:"), endRow);

    connect(allDayCheck, &QCheckBox::toggled, dialog, [readOnly, startTimeEdit, endTimeEdit](bool checked) {
        startTimeEdit->setEnabled(!readOnly && !checked);
        endTimeEdit->setEnabled(!readOnly && !checked);
    });

    // Time zone selector (visible when time zone support is enabled)
    auto* tzCombo = new QComboBox(dialog);
    const QByteArray sysId = QTimeZone::systemTimeZoneId();
    const QList<QByteArray> commonZones = {
        sysId, "UTC", "Pacific/Auckland", "Australia/Sydney", "Asia/Tokyo", "Asia/Singapore",
        "Europe/London", "Europe/Paris", "America/New_York", "America/Chicago", "America/Denver",
        "America/Los_Angeles",
    };
    QSet<QByteArray> seenTz;
    for (const QByteArray& z : commonZones)
    {
        if (z.isEmpty() || seenTz.contains(z) || !QTimeZone(z).isValid()) continue;
        seenTz.insert(z);
        tzCombo->addItem(QString::fromUtf8(z), QString::fromUtf8(z));
    }
    if (isEdit && !existingCopy.timeZoneId.isEmpty() && !seenTz.contains(existingCopy.timeZoneId.toUtf8()) &&
        QTimeZone(existingCopy.timeZoneId.toUtf8()).isValid())
    {
        tzCombo->addItem(existingCopy.timeZoneId, existingCopy.timeZoneId);
    }
    const QString initialTzId = (isEdit && !existingCopy.timeZoneId.isEmpty())
                                    ? existingCopy.timeZoneId
                                    : QString::fromUtf8(tz.id());
    if (const int tzIdx = tzCombo->findData(initialTzId); tzIdx >= 0)
    {
        tzCombo->setCurrentIndex(tzIdx);
    }
    tzCombo->setEnabled(!readOnly);
    tzCombo->setVisible(m_prefs.timeZoneSupport);
    auto* tzLabel = new QLabel(QStringLiteral("Time Zone:"), dialog);
    tzLabel->setVisible(m_prefs.timeZoneSupport);
    form->addRow(tzLabel, tzCombo);

    // Repeat (RRULE)
    auto* repeatCombo = new QComboBox(dialog);
    repeatCombo->addItem(QStringLiteral("None"), QString());
    repeatCombo->addItem(QStringLiteral("Every Day"), QStringLiteral("RRULE:FREQ=DAILY"));
    repeatCombo->addItem(QStringLiteral("Every Week"), QStringLiteral("RRULE:FREQ=WEEKLY"));
    repeatCombo->addItem(QStringLiteral("Every Month"), QStringLiteral("RRULE:FREQ=MONTHLY"));
    repeatCombo->addItem(QStringLiteral("Every Year"), QStringLiteral("RRULE:FREQ=YEARLY"));
    if (isEdit && !existingCopy.recurrence.isEmpty())
    {
        const QString firstRule = existingCopy.recurrence.first().toUpper();
        for (int i = 1; i < repeatCombo->count(); ++i)
        {
            if (firstRule.startsWith(repeatCombo->itemData(i).toString()))
            {
                repeatCombo->setCurrentIndex(i);
                break;
            }
        }
    }
    const bool isRecurringInstance = isEdit && !existingCopy.recurringEventId.isEmpty();
    repeatCombo->setEnabled(!readOnly && !isRecurringInstance);
    form->addRow(QStringLiteral("Repeat:"), repeatCombo);
    if (isRecurringInstance)
    {
        auto* recHint = new QLabel(QStringLiteral("Part of a recurring series"), dialog);
        recHint->setTextFormat(Qt::PlainText);
        recHint->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;")
                                   .arg(m_theme.mutedText.name(QColor::HexRgb)));
        form->addRow(QString(), recHint);
    }

    // Alert (reminders.overrides)
    auto* alertCombo = new QComboBox(dialog);
    alertCombo->addItem(QStringLiteral("Default"), -2);
    alertCombo->addItem(QStringLiteral("None"), -1);
    alertCombo->addItem(QStringLiteral("At time of event"), 0);
    alertCombo->addItem(QStringLiteral("5 minutes before"), 5);
    alertCombo->addItem(QStringLiteral("10 minutes before"), 10);
    alertCombo->addItem(QStringLiteral("15 minutes before"), 15);
    alertCombo->addItem(QStringLiteral("30 minutes before"), 30);
    alertCombo->addItem(QStringLiteral("1 hour before"), 60);
    alertCombo->addItem(QStringLiteral("2 hours before"), 120);
    alertCombo->addItem(QStringLiteral("1 day before"), 1440);
    alertCombo->addItem(QStringLiteral("2 days before"), 2880);
    if (isEdit && !existingCopy.useDefaultReminders)
    {
        if (existingCopy.reminderMinutes.isEmpty())
        {
            alertCombo->setCurrentIndex(alertCombo->findData(-1));
        }
        else
        {
            const int mins = existingCopy.reminderMinutes.first();
            const int aIdx = alertCombo->findData(mins);
            if (aIdx >= 0)
            {
                alertCombo->setCurrentIndex(aIdx);
            }
            else
            {
                alertCombo->addItem(QStringLiteral("%1 minutes before").arg(mins), mins);
                alertCombo->setCurrentIndex(alertCombo->count() - 1);
            }
        }
    }
    alertCombo->setEnabled(!readOnly);
    form->addRow(QStringLiteral("Alert:"), alertCombo);

    auto* locationEdit = new QLineEdit(isEdit ? existingCopy.location : QString(), dialog);
    locationEdit->setPlaceholderText(QStringLiteral("Location or meeting link"));
    locationEdit->setReadOnly(readOnly);
    form->addRow(QStringLiteral("Location:"), locationEdit);

    auto* notesEdit = new QPlainTextEdit(isEdit ? existingCopy.description : QString(), dialog);
    notesEdit->setMaximumHeight(90);
    notesEdit->setReadOnly(readOnly);
    form->addRow(QStringLiteral("Notes:"), notesEdit);

    layout->addLayout(form);

    // Attendees (read-only display)
    if (isEdit && !existingCopy.attendees.isEmpty())
    {
        auto* attLabel = new QLabel(QStringLiteral("Attendees (%1):").arg(existingCopy.attendees.size()), dialog);
        attLabel->setTextFormat(Qt::PlainText);
        layout->addWidget(attLabel);
        auto* attList = new QListWidget(dialog);
        attList->setMaximumHeight(82);
        for (const auto& att : existingCopy.attendees)
        {
            QString statusMark = QStringLiteral("\u2022");
            if (att.responseStatus == QLatin1String("accepted")) statusMark = QStringLiteral("\u2713");
            else if (att.responseStatus == QLatin1String("declined")) statusMark = QStringLiteral("\u2717");
            else if (att.responseStatus == QLatin1String("tentative")) statusMark = QStringLiteral("?");
            const QString who = att.displayName.isEmpty() ? att.email : QStringLiteral("%1 <%2>").arg(att.displayName, att.email);
            auto* item = new QListWidgetItem(QStringLiteral("%1  %2").arg(statusMark, who), attList);
            item->setFlags(Qt::ItemIsEnabled);
        }
        layout->addWidget(attList);
    }

    if (readOnly)
    {
        auto* roLabel = new QLabel(QStringLiteral("Read-only calendar"), dialog);
        roLabel->setTextFormat(Qt::PlainText);
        roLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexRgb)));
        layout->addWidget(roLabel);
    }

    auto* btnRow = new QHBoxLayout();
    if (isEdit && !readOnly)
    {
        auto* deleteBtn = new QPushButton(QStringLiteral("Delete"), dialog);
        deleteBtn->setStyleSheet(QStringLiteral("color: #ff3b30;"));
        connect(deleteBtn, &QPushButton::clicked, dialog, [dialog, this, existingCopy]() {
            if (!m_prefs.askBeforeSendingChanges ||
                askPlainQuestion(dialog, QStringLiteral("Delete Event"),
                                 QStringLiteral("Delete \u201C%1\u201D?").arg(existingCopy.title)) == QMessageBox::Yes)
            {
                m_client.deleteEvent(existingCopy.calendarId, existingCopy.id);
                dialog->close();
            }
        });
        btnRow->addWidget(deleteBtn);
    }

    if (isEdit)
    {
        auto* expBtn = new QPushButton(QStringLiteral("Export .ics\u2026"), dialog);
        connect(expBtn, &QPushButton::clicked, dialog, [this, existingCopy]() {
            exportSingleEventToIcs(existingCopy);
        });
        btnRow->addWidget(expBtn);
    }

    if (isEdit && !existingCopy.htmlLink.isEmpty() && isSafeHttpsUrl(QUrl(existingCopy.htmlLink)))
    {
        auto* openBtn = new QPushButton(QStringLiteral("Open in Google"), dialog);
        connect(openBtn, &QPushButton::clicked, dialog, [this, existingCopy]() { openEventInBrowser(existingCopy); });
        btnRow->addWidget(openBtn);
    }
    btnRow->addStretch();

    if (readOnly)
    {
        auto* closeBtns = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        connect(closeBtns, &QDialogButtonBox::rejected, dialog, &QDialog::close);
        btnRow->addWidget(closeBtns);
        layout->addLayout(btnRow);
        // Apply opaque dropdown palettes to all Event Editor combos.
        for (QComboBox* c : {calCombo, tzCombo, repeatCombo, alertCombo})
        {
            applyFinderComboPalette(c, m_theme);
        }
        if (m_prefs.openEventsInSeparateWindows) dialog->show();
        else dialog->exec();
        return;
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    connect(buttons, &QDialogButtonBox::accepted, dialog,
            [this, dialog, isEdit, existingCopy, calCombo, titleEdit, locationEdit, notesEdit,
             allDayCheck, startDateEdit, endDateEdit, startTimeEdit, endTimeEdit, tzCombo,
             repeatCombo, alertCombo, isRecurringInstance, tz]() {
                const QString calId = isEdit ? existingCopy.calendarId : calCombo->currentData().toString();
                if (calId.isEmpty())
                {
                    QMessageBox::warning(dialog, QStringLiteral("No Calendar"),
                                         QStringLiteral("No writable Google Calendar is available."));
                    return;
                }
                if (isEdit && m_prefs.askBeforeSendingChanges && !existingCopy.attendees.isEmpty())
                {
                    if (QMessageBox::question(
                            dialog, QStringLiteral("Send Updates?"),
                            QStringLiteral("Save changes to \u201C%1\u201D with %2 attendee(s)?")
                                .arg(existingCopy.title)
                                .arg(existingCopy.attendees.size())) != QMessageBox::Yes)
                    {
                        return;
                    }
                }

                CalendarApiUtil::EventDraft draft;
                draft.title = titleEdit->text();
                draft.location = locationEdit->text();
                draft.description = notesEdit->toPlainText();
                draft.allDay = allDayCheck->isChecked();
                draft.startDate = startDateEdit->date();
                draft.endDate = endDateEdit->date();
                draft.startTime = startTimeEdit->time();
                draft.endTime = endTimeEdit->time();
                draft.timeZone = m_prefs.timeZoneSupport
                                     ? QTimeZone(tzCombo->currentData().toString().toUtf8())
                                     : tz;
                if (!isRecurringInstance)
                {
                    draft.recurrenceRule = repeatCombo->currentData().toString();
                }

                draft.includeRemindersField = true;
                const int alertChoice = alertCombo->currentData().toInt();
                if (alertChoice == -2)
                {
                    bool isBday = false;
                    for (const auto& c : m_client.calendars())
                    {
                        if (c.id == calId)
                        {
                            isBday = CalendarPrefsUtil::isBirthdayCalendar(c);
                            break;
                        }
                    }
                    const int defMin = isBday ? m_prefs.defaultBirthdayAlertMinutes
                                              : (draft.allDay ? m_prefs.defaultAllDayAlertMinutes
                                                              : m_prefs.defaultEventAlertMinutes);
                    if (!isEdit && !m_prefs.alertsLocalOnly && defMin >= 0)
                    {
                        draft.useDefaultReminders = false;
                        draft.reminderMinutes = {defMin};
                    }
                    else
                    {
                        draft.useDefaultReminders = true;
                    }
                }
                else if (alertChoice == -1)
                {
                    draft.useDefaultReminders = false;
                    draft.reminderMinutes.clear();
                }
                else
                {
                    draft.useDefaultReminders = false;
                    draft.reminderMinutes = {alertChoice};
                }

                if (isEdit)
                {
                    m_client.updateEvent(calId, existingCopy.id, draft);
                }
                else
                {
                    m_client.createEvent(calId, draft);
                }
                dialog->close();
            });
    btnRow->addWidget(buttons);
    layout->addLayout(btnRow);

    // Apply opaque dropdown palettes to all Event Editor combos.
    for (QComboBox* c : {calCombo, tzCombo, repeatCombo, alertCombo})
    {
        applyFinderComboPalette(c, m_theme);
    }

    if (m_prefs.openEventsInSeparateWindows)
    {
        dialog->show();
    }
    else
    {
        dialog->exec();
    }
}
