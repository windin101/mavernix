#include "calendar-window.hpp"
#include "google-token.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimeEdit>
#include <QTimeZone>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace
{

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

bool isDarkPalette(const QWidget* w)
{
    return w != nullptr && w->palette().color(QPalette::Window).lightness() < 128;
}

QString mutedTextHex(bool isDark)
{
    return isDark ? QStringLiteral("#98989d") : QStringLiteral("#636366");
}

QColor gridLineColor(bool isDark)
{
    return isDark ? QColor(QStringLiteral("#38383a")) : QColor(QStringLiteral("#d1d1d6"));
}

QColor cellBgColor(bool inMonth, bool isWeekend, bool isDark)
{
    if (!inMonth)
    {
        return isDark ? QColor(QStringLiteral("#18181a")) : QColor(QStringLiteral("#f2f2f4"));
    }
    if (isWeekend)
    {
        return isDark ? QColor(QStringLiteral("#232326")) : QColor(QStringLiteral("#f7f7f9"));
    }
    return isDark ? QColor(QStringLiteral("#1e1e20")) : QColor(QStringLiteral("#ffffff"));
}

QColor alphaColor(const QString& colorHex, double alpha)
{
    QColor c(colorHex);
    c.setAlphaF(qBound(0.0, alpha, 1.0));
    return c;
}

QString pillTextColorFor(const QString& bgHex)
{
    const QColor c(bgHex);
    const double lum = (0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue()) / 255.0;
    return lum > 0.65 ? QStringLiteral("#1d1d1f") : QStringLiteral("#ffffff");
}

QString viewButtonStyle(const QString& accentHex, bool active)
{
    if (active)
    {
        return QStringLiteral(
                   "QPushButton { background-color: %1; color: white; border: none; border-radius: 6px; "
                   "padding: 5px 12px; font-weight: 600; }")
            .arg(accentHex);
    }
    return QStringLiteral(
        "QPushButton { background-color: palette(base); border: 1px solid palette(midlight); border-radius: 6px; "
        "padding: 5px 12px; color: palette(text); }");
}

QDate mondayOfWeek(const QDate& d)
{
    return d.addDays(-(d.dayOfWeek() - 1));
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

QString eventSummaryText(const CalendarApiUtil::CalendarEvent& ev)
{
    QString line = QStringLiteral("%1  %2").arg(ev.timeLabel, ev.title);
    if (!ev.location.isEmpty())
    {
        line += QStringLiteral("\n%1").arg(ev.location);
    }
    return line;
}

class ClickableDayCell : public QFrame
{
  public:
    ClickableDayCell(const QDate& date, const QColor& bgColor, bool selected, const QColor& selectedFill,
                     const QColor& selectedBorder, std::function<void(const QDate&)> onClick,
                     std::function<void(const QDate&)> onDoubleClick, QWidget* parent = nullptr)
        : QFrame(parent), m_date(date), m_bgColor(bgColor), m_selected(selected), m_selectedFill(selectedFill),
          m_selectedBorder(selectedBorder), m_onClick(std::move(onClick)), m_onDoubleClick(std::move(onDoubleClick))
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        setMinimumWidth(0);
        setMinimumHeight(86);
        setAutoFillBackground(false);
    }

    QSize sizeHint() const override { return QSize(0, 86); }
    QSize minimumSizeHint() const override { return QSize(0, 86); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), m_bgColor);
        if (m_selected)
        {
            p.fillRect(rect(), m_selectedFill);
            QPen pen(m_selectedBorder, 2.0);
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

  private:
    QDate m_date;
    QColor m_bgColor;
    bool m_selected = false;
    QColor m_selectedFill;
    QColor m_selectedBorder;
    std::function<void(const QDate&)> m_onClick;
    std::function<void(const QDate&)> m_onDoubleClick;
};

class WeekDayColumn : public QFrame
{
  public:
    WeekDayColumn(const QColor& bgColor, bool selected, const QColor& selectedFill, const QColor& selectedBorder,
                  QWidget* parent = nullptr)
        : QFrame(parent), m_bgColor(bgColor), m_selected(selected), m_selectedFill(selectedFill),
          m_selectedBorder(selectedBorder)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        setMinimumWidth(0);
    }

    QSize sizeHint() const override { return QSize(0, 200); }
    QSize minimumSizeHint() const override { return QSize(0, 0); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), m_bgColor);
        if (m_selected)
        {
            p.fillRect(rect(), m_selectedFill);
            QPen pen(m_selectedBorder, 2.0);
            pen.setJoinStyle(Qt::MiterJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawRect(rect().adjusted(1, 1, -1, -1));
        }
    }

  private:
    QColor m_bgColor;
    bool m_selected = false;
    QColor m_selectedFill;
    QColor m_selectedBorder;
};

class ElidedEventPill : public QPushButton
{
  public:
    ElidedEventPill(const QString& text, const QString& colorHex, bool allDay, bool isDark, QWidget* parent = nullptr)
        : QPushButton(parent), m_text(text), m_color(colorHex), m_allDay(allDay), m_isDark(isDark)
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

        if (m_allDay)
        {
            QColor bg = m_color;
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

            QFont f = font();
            f.setPixelSize(10);
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            p.setPen(QColor(pillTextColorFor(m_color.name())));

            const QRect textRect = rect().adjusted(5, 0, -5, 0);
            if (textRect.width() > 0)
            {
                const QString elided = p.fontMetrics().elidedText(m_text, Qt::ElideRight, textRect.width());
                p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);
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
            f.setWeight(QFont::Normal);
            p.setFont(f);
            p.setPen(m_isDark ? QColor(QStringLiteral("#f2f2f7")) : QColor(QStringLiteral("#1d1d1f")));

            const QRect textRect = rect().adjusted(6, 0, -4, 0);
            if (textRect.width() > 0)
            {
                const QString elided = p.fontMetrics().elidedText(m_text, Qt::ElideRight, textRect.width());
                p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);
            }
        }
    }

  private:
    QString m_text;
    QColor m_color;
    bool m_allDay = false;
    bool m_isDark = false;
};

class ElidedEventCard : public QPushButton
{
  public:
    ElidedEventCard(const QStringList& lines, const QString& colorHex, bool allDay, bool isDark,
                    QWidget* parent = nullptr)
        : QPushButton(parent), m_lines(lines), m_color(colorHex), m_allDay(allDay), m_isDark(isDark)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setMinimumWidth(0);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setFixedHeight(cardHeight());
    }

    QSize sizeHint() const override { return QSize(0, cardHeight()); }
    QSize minimumSizeHint() const override { return QSize(0, 34); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.0, 0.5, 0.0, -0.5);
        const bool hovered = underMouse();
        const bool pressed = isDown();

        QPainterPath path;
        path.addRoundedRect(r, 6.0, 6.0);
        if (m_allDay)
        {
            QColor bg = m_color;
            if (pressed)
            {
                bg = bg.darker(118);
            }
            else if (hovered)
            {
                bg = bg.darker(108);
            }
            p.fillPath(path, bg);
        }
        else
        {
            QColor bg = m_color;
            bg.setAlphaF(pressed ? 0.30 : (hovered ? 0.24 : 0.16));
            p.save();
            p.setClipPath(path);
            p.fillRect(r, bg);
            p.fillRect(QRectF(r.left(), r.top(), 4.0, r.height()), m_color);
            p.restore();
        }

        const QColor fg = m_allDay ? QColor(pillTextColorFor(m_color.name()))
                                   : (m_isDark ? QColor(QStringLiteral("#f2f2f7")) : QColor(QStringLiteral("#1d1d1f")));
        const int leftPad = m_allDay ? 7 : 9;
        const int rightPad = 6;
        const int availW = qMax(0, width() - leftPad - rightPad);
        const int lineH = lineHeightPx();
        int y = 6;

        for (int i = 0; i < m_lines.size(); ++i)
        {
            QFont f = font();
            f.setPixelSize(11);
            f.setWeight(i == 0 && m_allDay ? QFont::DemiBold : (i == 1 ? QFont::Medium : QFont::Normal));
            p.setFont(f);
            p.setPen(fg);
            const QString elided = p.fontMetrics().elidedText(m_lines.at(i), Qt::ElideRight, availW);
            p.drawText(QRect(leftPad, y, availW, lineH), Qt::AlignLeft | Qt::AlignVCenter, elided);
            y += lineH + 2;
        }
    }

  private:
    int lineHeightPx() const
    {
        QFont f = font();
        f.setPixelSize(11);
        return qMax(14, QFontMetrics(f).height());
    }

    int cardHeight() const
    {
        const int count = qMax(1, static_cast<int>(m_lines.size()));
        return qMax(34, 12 + count * lineHeightPx() + (count - 1) * 2);
    }

    QStringList m_lines;
    QColor m_color;
    bool m_allDay = false;
    bool m_isDark = false;
};

} // namespace

CalendarWindow::CalendarWindow(QWidget* parent)
    : QMainWindow(parent), m_client(this), m_accentHex(resolveMavernixAccentHex()),
      m_displayMonth(QDate::currentDate().year(), QDate::currentDate().month(), 1),
      m_selectedDate(QDate::currentDate())
{
    setWindowTitle(QStringLiteral("Calendar"));
    resize(1060, 680);
    setMinimumSize(820, 540);

    setupUi();

    connect(&m_client, &CalendarClient::dataChanged, this, [this]() {
        rebuildCalendarsList();
        rebuildAllViews();
        m_accountsBtn->setVisible(!m_client.isEnabled());
    });
    connect(&m_client, &CalendarClient::statusChanged, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(mutedTextHex(isDarkPalette(this))));
        m_statusLabel->setText(msg);
    });
    connect(&m_client, &CalendarClient::errorOccurred, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_statusLabel->setText(msg);
        m_accountsBtn->setVisible(!m_client.isEnabled());
    });
    connect(&m_client, &CalendarClient::loadingChanged, this, [this](bool loading) {
        m_refreshBtn->setEnabled(!loading);
        m_refreshBtn->setText(loading ? QStringLiteral("Syncing…") : QStringLiteral("Refresh"));
    });

    updateHeaderTitle();
    updateViewButtons();
    rebuildAllViews();
    requestVisibleRange(true);
}

void CalendarWindow::setupUi()
{
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // --- Left sidebar ---
    auto* sidebar = new QWidget(splitter);
    sidebar->setMinimumWidth(220);
    sidebar->setMaximumWidth(280);
    auto* sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(12, 12, 12, 12);
    sideLayout->setSpacing(10);

    const QString mutedHex = mutedTextHex(isDarkPalette(this));
    auto* calHeading = new QLabel(QStringLiteral("CALENDARS"), sidebar);
    calHeading->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; color: %1;").arg(mutedHex));
    sideLayout->addWidget(calHeading);

    m_calendarsList = new QListWidget(sidebar);
    m_calendarsList->setFrameShape(QFrame::NoFrame);
    m_calendarsList->setMaximumHeight(240);
    m_calendarsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_calendarsList->setTextElideMode(Qt::ElideRight);
    m_calendarsList->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background: transparent; }"
                       "QListWidget::item { padding: 5px 8px; border-radius: 6px; color: palette(text); }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128, 128, 128, 0.12); }"
                       "QListWidget::item:selected { background-color: %1; color: white; }")
            .arg(m_accentHex));
    connect(m_calendarsList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!item)
        {
            return;
        }
        const QString calId = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Checked)
        {
            m_hiddenCalendars.remove(calId);
        }
        else
        {
            m_hiddenCalendars.insert(calId);
        }
        rebuildAllViews();
    });
    sideLayout->addWidget(m_calendarsList);

    m_sidebarDayHeading = new QLabel(dayAgendaHeading(m_selectedDate), sidebar);
    m_sidebarDayHeading->setStyleSheet(
        QStringLiteral("font-size: 12px; font-weight: 700; color: palette(text); margin-top: 6px;"));
    sideLayout->addWidget(m_sidebarDayHeading);

    m_sidebarAgendaList = new QListWidget(sidebar);
    m_sidebarAgendaList->setFrameShape(QFrame::NoFrame);
    m_sidebarAgendaList->setWordWrap(true);
    m_sidebarAgendaList->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background-color: palette(base); border-radius: 8px; padding: 4px; }"
                       "QListWidget::item { padding: 6px 8px; border-radius: 6px; color: palette(text); }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128, 128, 128, 0.12); }"
                       "QListWidget::item:selected { background-color: %1; color: white; }")
            .arg(m_accentHex));
    connect(m_sidebarAgendaList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item)
        {
            return;
        }
        const QString calId = item->data(Qt::UserRole).toString();
        const QString evId = item->data(Qt::UserRole + 1).toString();
        for (const auto& ev : m_client.events())
        {
            if (ev.calendarId == calId && ev.id == evId)
            {
                openEventDialog(ev);
                break;
            }
        }
    });
    sideLayout->addWidget(m_sidebarAgendaList, 1);

    auto* webBtn = new QPushButton(QStringLiteral("Google Calendar"), sidebar);
    connect(webBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://calendar.google.com")));
    });
    sideLayout->addWidget(webBtn);

    // --- Right main area ---
    auto* mainPane = new QWidget(splitter);
    auto* mainLayout = new QVBoxLayout(mainPane);
    mainLayout->setContentsMargins(16, 12, 16, 10);
    mainLayout->setSpacing(10);

    // Top bar
    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(6);

    m_headerTitle = new QLabel(mainPane);
    m_headerTitle->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700;"));
    m_headerTitle->setMinimumWidth(140);
    topBar->addWidget(m_headerTitle);

    auto* prevBtn = new QPushButton(QStringLiteral("\u2039"), mainPane);
    prevBtn->setFixedWidth(30);
    connect(prevBtn, &QPushButton::clicked, this, [this]() { navigatePeriod(-1); });
    topBar->addWidget(prevBtn);

    auto* todayBtn = new QPushButton(QStringLiteral("Today"), mainPane);
    connect(todayBtn, &QPushButton::clicked, this, &CalendarWindow::goToday);
    topBar->addWidget(todayBtn);

    auto* nextBtn = new QPushButton(QStringLiteral("\u203A"), mainPane);
    nextBtn->setFixedWidth(30);
    connect(nextBtn, &QPushButton::clicked, this, [this]() { navigatePeriod(1); });
    topBar->addWidget(nextBtn);

    topBar->addSpacing(8);

    m_monthBtn = new QPushButton(QStringLiteral("Month"), mainPane);
    m_weekBtn = new QPushButton(QStringLiteral("Week"), mainPane);
    m_agendaBtn = new QPushButton(QStringLiteral("Agenda"), mainPane);
    connect(m_monthBtn, &QPushButton::clicked, this, [this]() { setViewMode(ViewMode::Month); });
    connect(m_weekBtn, &QPushButton::clicked, this, [this]() { setViewMode(ViewMode::Week); });
    connect(m_agendaBtn, &QPushButton::clicked, this, [this]() { setViewMode(ViewMode::Agenda); });
    topBar->addWidget(m_monthBtn);
    topBar->addWidget(m_weekBtn);
    topBar->addWidget(m_agendaBtn);

    topBar->addStretch();

    m_searchEdit = new QLineEdit(mainPane);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search events"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumWidth(120);
    m_searchEdit->setMaximumWidth(180);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &CalendarWindow::rebuildAllViews);
    topBar->addWidget(m_searchEdit);

    m_accountsBtn = new QPushButton(QStringLiteral("Open Internet Accounts…"), mainPane);
    m_accountsBtn->setVisible(false);
    connect(m_accountsBtn, &QPushButton::clicked, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });
    topBar->addWidget(m_accountsBtn);

    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), mainPane);
    connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { requestVisibleRange(true); });
    topBar->addWidget(m_refreshBtn);

    auto* newEventBtn = new QPushButton(QStringLiteral("+ New Event"), mainPane);
    connect(newEventBtn, &QPushButton::clicked, this, [this]() { openCreateDialog(m_selectedDate); });
    topBar->addWidget(newEventBtn);

    mainLayout->addLayout(topBar);

    // Stacked views
    m_stack = new QStackedWidget(mainPane);

    // Page 0: Month
    m_monthScroll = new QScrollArea(m_stack);
    m_monthScroll->setWidgetResizable(true);
    m_monthScroll->setFrameShape(QFrame::NoFrame);
    m_monthScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(m_monthScroll);

    // Page 1: Week
    m_weekScroll = new QScrollArea(m_stack);
    m_weekScroll->setWidgetResizable(true);
    m_weekScroll->setFrameShape(QFrame::NoFrame);
    m_weekScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(m_weekScroll);

    // Page 2: Agenda
    m_agendaList = new QListWidget(m_stack);
    m_agendaList->setFrameShape(QFrame::NoFrame);
    m_agendaList->setWordWrap(true);
    m_agendaList->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background-color: palette(base); border-radius: 10px; padding: 6px; }"
                       "QListWidget::item { padding: 8px 10px; border-radius: 6px; color: palette(text); }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128, 128, 128, 0.12); }"
                       "QListWidget::item:selected { background-color: %1; color: white; }")
            .arg(m_accentHex));
    connect(m_agendaList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item)
        {
            return;
        }
        const QString calId = item->data(Qt::UserRole).toString();
        const QString evId = item->data(Qt::UserRole + 1).toString();
        if (calId.isEmpty() || evId.isEmpty())
        {
            return;
        }
        for (const auto& ev : m_client.events())
        {
            if (ev.calendarId == calId && ev.id == evId)
            {
                openEventDialog(ev);
                break;
            }
        }
    });
    m_stack->addWidget(m_agendaList);

    mainLayout->addWidget(m_stack, 1);

    m_statusLabel = new QLabel(QStringLiteral("Loading calendars…"), mainPane);
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(mutedHex));
    mainLayout->addWidget(m_statusLabel);

    splitter->addWidget(sidebar);
    splitter->addWidget(mainPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({235, 825});

    setCentralWidget(splitter);
}

void CalendarWindow::setViewMode(ViewMode mode)
{
    m_mode = mode;
    m_stack->setCurrentIndex(static_cast<int>(mode));
    updateViewButtons();
    updateHeaderTitle();
    rebuildAllViews();
    requestVisibleRange(false);
}

void CalendarWindow::navigatePeriod(int delta)
{
    if (m_mode == ViewMode::Week)
    {
        m_selectedDate = m_selectedDate.addDays(delta * 7);
        m_displayMonth = QDate(m_selectedDate.year(), m_selectedDate.month(), 1);
    }
    else
    {
        m_displayMonth = m_displayMonth.addMonths(delta);
        if (m_selectedDate.year() != m_displayMonth.year() || m_selectedDate.month() != m_displayMonth.month())
        {
            m_selectedDate = m_displayMonth;
        }
    }
    updateHeaderTitle();
    rebuildAllViews();
    requestVisibleRange(false);
}

void CalendarWindow::goToday()
{
    const QDate today = QDate::currentDate();
    m_displayMonth = QDate(today.year(), today.month(), 1);
    m_selectedDate = today;
    updateHeaderTitle();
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
    updateHeaderTitle();
    rebuildAllViews();
    if (fetchIfNeeded)
    {
        requestVisibleRange(false);
    }
}

QPair<QDate, QDate> CalendarWindow::visibleFetchRange() const
{
    if (m_mode == ViewMode::Week)
    {
        const QDate start = mondayOfWeek(m_selectedDate).addDays(-7);
        return {start, start.addDays(34)};
    }
    const QDate firstOfMonth(m_displayMonth.year(), m_displayMonth.month(), 1);
    const QDate gridStart = mondayOfWeek(firstOfMonth).addDays(-7);
    const QDate gridEnd = gridStart.addDays(62);
    return {gridStart, gridEnd};
}

void CalendarWindow::requestVisibleRange(bool force)
{
    const auto range = visibleFetchRange();
    m_client.refreshRange(range.first, range.second, force);
}

void CalendarWindow::updateHeaderTitle()
{
    if (m_mode == ViewMode::Week)
    {
        const QDate start = mondayOfWeek(m_selectedDate);
        const QDate end = start.addDays(6);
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
    else
    {
        m_headerTitle->setText(m_displayMonth.toString(QStringLiteral("MMMM yyyy")));
    }
}

void CalendarWindow::updateViewButtons()
{
    m_monthBtn->setStyleSheet(viewButtonStyle(m_accentHex, m_mode == ViewMode::Month));
    m_weekBtn->setStyleSheet(viewButtonStyle(m_accentHex, m_mode == ViewMode::Week));
    m_agendaBtn->setStyleSheet(viewButtonStyle(m_accentHex, m_mode == ViewMode::Agenda));
}

void CalendarWindow::rebuildCalendarsList()
{
    const QSignalBlocker blocker(m_calendarsList);
    m_calendarsList->clear();
    for (const auto& cal : m_client.calendars())
    {
        auto* item = new QListWidgetItem(makeDotIcon(cal.color, 12), cal.title, m_calendarsList);
        item->setData(Qt::UserRole, cal.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(m_hiddenCalendars.contains(cal.id) ? Qt::Unchecked : Qt::Checked);
    }
}

void CalendarWindow::rebuildAllViews()
{
    rebuildSidebarAgenda();
    if (m_mode == ViewMode::Month)
    {
        rebuildMonthView();
    }
    else if (m_mode == ViewMode::Week)
    {
        rebuildWeekView();
    }
    else
    {
        rebuildAgendaView();
    }
}

void CalendarWindow::rebuildSidebarAgenda()
{
    m_sidebarDayHeading->setText(dayAgendaHeading(m_selectedDate));
    m_sidebarAgendaList->clear();

    const auto dayEvents =
        CalendarApiUtil::eventsForDate(m_client.events(), m_selectedDate, m_hiddenCalendars, m_searchEdit->text());
    if (dayEvents.isEmpty())
    {
        auto* empty = new QListWidgetItem(QStringLiteral("No events"), m_sidebarAgendaList);
        empty->setFlags(Qt::NoItemFlags);
        return;
    }

    for (const auto& ev : dayEvents)
    {
        auto* item = new QListWidgetItem(makeDotIcon(ev.color, 10), eventSummaryText(ev), m_sidebarAgendaList);
        item->setData(Qt::UserRole, ev.calendarId);
        item->setData(Qt::UserRole + 1, ev.id);
    }
}

void CalendarWindow::rebuildMonthView()
{
    if (QWidget* old = m_monthScroll->takeWidget())
    {
        old->deleteLater();
    }

    const bool isDark = isDarkPalette(this);
    const QString mutedHex = mutedTextHex(isDark);
    const QColor lineColor = gridLineColor(isDark);
    const QColor headerBg = isDark ? QColor(QStringLiteral("#252528")) : QColor(QStringLiteral("#f5f5f7"));
    const QColor selectedFill = alphaColor(m_accentHex, isDark ? 0.22 : 0.10);
    const QColor selectedBorder(m_accentHex);

    auto* host = new QFrame(m_monthScroll);
    host->setObjectName(QStringLiteral("monthGridContainer"));
    host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    host->setStyleSheet(
        QStringLiteral("QFrame#monthGridContainer { background-color: %1; border: none; }").arg(lineColor.name()));

    auto* grid = new QGridLayout(host);
    grid->setContentsMargins(1, 1, 1, 1);
    grid->setSpacing(1);

    // Row 0: Weekday headers inside the same 7-column grid so alignment is exact.
    grid->setRowStretch(0, 0);
    const QStringList dayNames = {QStringLiteral("Mon"), QStringLiteral("Tue"), QStringLiteral("Wed"),
                                  QStringLiteral("Thu"), QStringLiteral("Fri"), QStringLiteral("Sat"),
                                  QStringLiteral("Sun")};
    for (int col = 0; col < 7; ++col)
    {
        grid->setColumnStretch(col, 1);
        grid->setColumnMinimumWidth(col, 0);
        auto* lbl = new QLabel(dayNames.at(col), host);
        lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        lbl->setMinimumWidth(0);
        lbl->setFixedHeight(24);
        lbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        lbl->setStyleSheet(
            QStringLiteral("background-color: %1; font-size: 11px; font-weight: 600; color: %2; "
                           "padding-right: 7px; border: none;")
                .arg(headerBg.name(), mutedHex));
        grid->addWidget(lbl, 0, col);
    }

    const QDate today = QDate::currentDate();
    const QDate gridStart = mondayOfWeek(QDate(m_displayMonth.year(), m_displayMonth.month(), 1));
    const QString query = m_searchEdit->text();

    for (int row = 0; row < 6; ++row)
    {
        grid->setRowStretch(row + 1, 1);
        for (int col = 0; col < 7; ++col)
        {
            const QDate cellDate = gridStart.addDays(row * 7 + col);
            const bool inMonth = (cellDate.month() == m_displayMonth.month());
            const bool isWeekend = (col >= 5);
            const bool isToday = (cellDate == today);
            const bool isSelected = (cellDate == m_selectedDate);

            auto* cell = new ClickableDayCell(
                cellDate, cellBgColor(inMonth, isWeekend, isDark), isSelected, selectedFill, selectedBorder,
                [this](const QDate& d) { selectDate(d, false); },
                [this](const QDate& d) { openCreateDialog(d); },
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
                             inMonth ? (isDark ? QStringLiteral("#f2f2f7") : QStringLiteral("#1d1d1f")) : mutedHex));
            }
            topRow->addWidget(dayNum);
            cellLayout->addLayout(topRow);

            const auto dayEvents =
                CalendarApiUtil::eventsForDate(m_client.events(), cellDate, m_hiddenCalendars, query);
            constexpr int kMaxShown = 3;
            const int shown = qMin(dayEvents.size(), kMaxShown);
            for (int i = 0; i < shown; ++i)
            {
                const auto& ev = dayEvents.at(i);
                const QString pillLabel =
                    ev.allDay ? ev.title : QStringLiteral("%1 %2").arg(ev.timeLabel, ev.title);
                auto* pill = new ElidedEventPill(pillLabel, ev.color, ev.allDay, isDark, cell);
                pill->setToolTip(eventSummaryText(ev));
                const auto evCopy = ev;
                connect(pill, &QPushButton::clicked, this, [this, evCopy]() { openEventDialog(evCopy); });
                cellLayout->addWidget(pill);
            }

            if (dayEvents.size() > kMaxShown)
            {
                auto* more = new QLabel(QStringLiteral("+%1 more").arg(dayEvents.size() - kMaxShown), cell);
                more->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                more->setMinimumWidth(0);
                more->setStyleSheet(
                    QStringLiteral("font-size: 10px; color: %1; border: none; background: transparent;").arg(mutedHex));
                cellLayout->addWidget(more);
            }

            cellLayout->addStretch();
            grid->addWidget(cell, row + 1, col);
        }
    }

    m_monthScroll->setWidget(host);
}

void CalendarWindow::rebuildWeekView()
{
    if (QWidget* old = m_weekScroll->takeWidget())
    {
        old->deleteLater();
    }

    const bool isDark = isDarkPalette(this);
    const QString mutedHex = mutedTextHex(isDark);
    const QColor lineColor = gridLineColor(isDark);
    const QColor selectedFill = alphaColor(m_accentHex, isDark ? 0.22 : 0.10);
    const QColor selectedBorder(m_accentHex);

    auto* host = new QFrame(m_weekScroll);
    host->setObjectName(QStringLiteral("weekGridContainer"));
    host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    host->setStyleSheet(
        QStringLiteral("QFrame#weekGridContainer { background-color: %1; border: none; }").arg(lineColor.name()));

    auto* grid = new QGridLayout(host);
    grid->setContentsMargins(1, 1, 1, 1);
    grid->setSpacing(1);

    const QDate start = mondayOfWeek(m_selectedDate);
    const QDate today = QDate::currentDate();
    const QString query = m_searchEdit->text();

    for (int d = 0; d < 7; ++d)
    {
        grid->setColumnStretch(d, 1);
        grid->setColumnMinimumWidth(d, 0);

        const QDate date = start.addDays(d);
        const bool isWeekend = (d >= 5);
        const bool isToday = (date == today);
        const bool isSelected = (date == m_selectedDate);

        auto* colFrame =
            new WeekDayColumn(cellBgColor(true, isWeekend, isDark), isSelected, selectedFill, selectedBorder, host);

        auto* colLayout = new QVBoxLayout(colFrame);
        colLayout->setContentsMargins(6, 6, 6, 6);
        colLayout->setSpacing(6);

        auto* headRow = new QHBoxLayout();
        headRow->setContentsMargins(0, 0, 0, 0);
        auto* dayLabel = new QLabel(date.toString(QStringLiteral("ddd d")), colFrame);
        dayLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        dayLabel->setMinimumWidth(0);
        if (isToday)
        {
            dayLabel->setStyleSheet(QStringLiteral(
                "background-color: #ff3b30; color: white; border-radius: 8px; padding: 2px 7px; "
                "font-size: 12px; font-weight: 700; border: none;"));
        }
        else
        {
            dayLabel->setStyleSheet(
                QStringLiteral("font-size: 12px; font-weight: 700; color: %1; border: none; background: transparent;")
                    .arg(isDark ? QStringLiteral("#f2f2f7") : QStringLiteral("#1d1d1f")));
        }
        headRow->addWidget(dayLabel, 1);

        auto* addBtn = new QPushButton(QStringLiteral("+"), colFrame);
        addBtn->setFixedSize(22, 22);
        addBtn->setToolTip(QStringLiteral("New event on %1").arg(date.toString(QStringLiteral("MMM d"))));
        connect(addBtn, &QPushButton::clicked, this, [this, date]() { openCreateDialog(date); });
        headRow->addWidget(addBtn);
        colLayout->addLayout(headRow);

        const auto dayEvents =
            CalendarApiUtil::eventsForDate(m_client.events(), date, m_hiddenCalendars, query);
        if (dayEvents.isEmpty())
        {
            auto* none = new QLabel(QStringLiteral("No events"), colFrame);
            none->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            none->setMinimumWidth(0);
            none->setStyleSheet(
                QStringLiteral("font-size: 11px; color: %1; border: none; background: transparent;").arg(mutedHex));
            colLayout->addWidget(none);
        }
        else
        {
            for (const auto& ev : dayEvents)
            {
                QStringList lines;
                if (ev.allDay)
                {
                    lines.append(ev.title);
                }
                else
                {
                    lines.append(ev.timeLabel);
                    lines.append(ev.title);
                }
                if (!ev.location.isEmpty())
                {
                    lines.append(ev.location);
                }
                auto* card = new ElidedEventCard(lines, ev.color, ev.allDay, isDark, colFrame);
                card->setToolTip(eventSummaryText(ev));
                const auto evCopy = ev;
                connect(card, &QPushButton::clicked, this, [this, evCopy]() { openEventDialog(evCopy); });
                colLayout->addWidget(card);
            }
        }
        colLayout->addStretch();
        grid->addWidget(colFrame, 0, d);
    }

    m_weekScroll->setWidget(host);
}

void CalendarWindow::rebuildAgendaView()
{
    m_agendaList->clear();
    const QDate start = m_displayMonth;
    const QDate end = start.addMonths(1).addDays(-1);
    const QString query = m_searchEdit->text();

    bool any = false;
    for (QDate d = start; d <= end; d = d.addDays(1))
    {
        const auto dayEvents =
            CalendarApiUtil::eventsForDate(m_client.events(), d, m_hiddenCalendars, query);
        if (dayEvents.isEmpty())
        {
            continue;
        }
        any = true;
        auto* heading = new QListWidgetItem(dayAgendaHeading(d), m_agendaList);
        heading->setFlags(Qt::NoItemFlags);
        QFont hf = heading->font();
        hf.setBold(true);
        heading->setFont(hf);

        for (const auto& ev : dayEvents)
        {
            QString text = QStringLiteral("%1   %2").arg(ev.timeLabel, ev.title);
            if (!ev.location.isEmpty())
            {
                text += QStringLiteral("  \u00B7  %1").arg(ev.location);
            }
            text += QStringLiteral("  (%1)").arg(ev.calendarTitle);
            auto* item = new QListWidgetItem(makeDotIcon(ev.color, 10), text, m_agendaList);
            item->setData(Qt::UserRole, ev.calendarId);
            item->setData(Qt::UserRole + 1, ev.id);
        }
    }

    if (!any)
    {
        auto* empty = new QListWidgetItem(QStringLiteral("No events in this month."), m_agendaList);
        empty->setFlags(Qt::NoItemFlags);
    }
}

void CalendarWindow::openCreateDialog(const QDate& date)
{
    openDialogInternal(nullptr, date.isValid() ? date : QDate::currentDate());
}

void CalendarWindow::openEventDialog(const CalendarApiUtil::CalendarEvent& ev)
{
    openDialogInternal(&ev, ev.startDate);
}

void CalendarWindow::openDialogInternal(const CalendarApiUtil::CalendarEvent* existing, const QDate& defaultDate)
{
    const bool isEdit = (existing != nullptr);
    const bool readOnly = isEdit && !existing->writable;

    QDialog dialog(this);
    dialog.setWindowTitle(isEdit ? (readOnly ? QStringLiteral("Event Details") : QStringLiteral("Edit Event"))
                                 : QStringLiteral("New Event"));
    dialog.resize(450, 390);

    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout();

    auto* titleEdit = new QLineEdit(isEdit ? existing->title : QString(), &dialog);
    titleEdit->setPlaceholderText(QStringLiteral("Event title"));
    titleEdit->setReadOnly(readOnly);
    form->addRow(QStringLiteral("Title:"), titleEdit);

    auto* calCombo = new QComboBox(&dialog);
    if (isEdit)
    {
        calCombo->addItem(makeDotIcon(existing->color, 10), existing->calendarTitle, existing->calendarId);
        calCombo->setEnabled(false);
    }
    else
    {
        for (const auto& cal : m_client.calendars())
        {
            if (cal.writable)
            {
                calCombo->addItem(makeDotIcon(cal.color, 10), cal.title, cal.id);
            }
        }
    }
    form->addRow(QStringLiteral("Calendar:"), calCombo);

    auto* allDayCheck = new QCheckBox(QStringLiteral("All-day event"), &dialog);
    allDayCheck->setChecked(isEdit ? existing->allDay : false);
    allDayCheck->setEnabled(!readOnly);
    form->addRow(QString(), allDayCheck);

    const QDate initialStartDate = isEdit ? existing->startDate : defaultDate;
    const QDate initialEndDate = isEdit ? existing->endDate : defaultDate;
    const QTime initialStartTime =
        (isEdit && !existing->allDay && existing->startDateTime.isValid()) ? existing->startDateTime.time()
                                                                           : QTime(9, 0);
    const QTime initialEndTime =
        (isEdit && !existing->allDay && existing->endDateTime.isValid()) ? existing->endDateTime.time()
                                                                         : QTime(10, 0);

    auto* startRow = new QHBoxLayout();
    auto* startDateEdit = new QDateEdit(initialStartDate, &dialog);
    startDateEdit->setCalendarPopup(true);
    startDateEdit->setEnabled(!readOnly);
    auto* startTimeEdit = new QTimeEdit(initialStartTime, &dialog);
    startTimeEdit->setEnabled(!readOnly && !allDayCheck->isChecked());
    startRow->addWidget(startDateEdit);
    startRow->addWidget(startTimeEdit);
    form->addRow(QStringLiteral("Starts:"), startRow);

    auto* endRow = new QHBoxLayout();
    auto* endDateEdit = new QDateEdit(initialEndDate, &dialog);
    endDateEdit->setCalendarPopup(true);
    endDateEdit->setEnabled(!readOnly);
    auto* endTimeEdit = new QTimeEdit(initialEndTime, &dialog);
    endTimeEdit->setEnabled(!readOnly && !allDayCheck->isChecked());
    endRow->addWidget(endDateEdit);
    endRow->addWidget(endTimeEdit);
    form->addRow(QStringLiteral("Ends:"), endRow);

    connect(allDayCheck, &QCheckBox::toggled, &dialog, [readOnly, startTimeEdit, endTimeEdit](bool checked) {
        startTimeEdit->setEnabled(!readOnly && !checked);
        endTimeEdit->setEnabled(!readOnly && !checked);
    });

    auto* locationEdit = new QLineEdit(isEdit ? existing->location : QString(), &dialog);
    locationEdit->setPlaceholderText(QStringLiteral("Location or meeting link"));
    locationEdit->setReadOnly(readOnly);
    form->addRow(QStringLiteral("Location:"), locationEdit);

    auto* notesEdit = new QPlainTextEdit(isEdit ? existing->description : QString(), &dialog);
    notesEdit->setMaximumHeight(100);
    notesEdit->setReadOnly(readOnly);
    form->addRow(QStringLiteral("Notes:"), notesEdit);

    layout->addLayout(form);

    if (readOnly)
    {
        auto* roLabel = new QLabel(QStringLiteral("Read-only calendar"), &dialog);
        roLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
        layout->addWidget(roLabel);
    }

    auto* btnRow = new QHBoxLayout();
    if (isEdit && !readOnly)
    {
        auto* deleteBtn = new QPushButton(QStringLiteral("Delete"), &dialog);
        deleteBtn->setStyleSheet(QStringLiteral("color: #ff3b30;"));
        connect(deleteBtn, &QPushButton::clicked, &dialog, [&dialog, this, existing]() {
            if (QMessageBox::question(&dialog, QStringLiteral("Delete Event"),
                                      QStringLiteral("Delete \"%1\"?").arg(existing->title)) == QMessageBox::Yes)
            {
                m_client.deleteEvent(existing->calendarId, existing->id);
                dialog.reject();
            }
        });
        btnRow->addWidget(deleteBtn);
    }

    if (isEdit && !existing->htmlLink.isEmpty())
    {
        auto* openBtn = new QPushButton(QStringLiteral("Open in Google Calendar"), &dialog);
        const QString link = existing->htmlLink;
        connect(openBtn, &QPushButton::clicked, &dialog, [link]() {
            const QUrl u(link);
            if (isSafeHttpUrl(u))
            {
                QDesktopServices::openUrl(u);
            }
        });
        btnRow->addWidget(openBtn);
    }
    btnRow->addStretch();

    if (readOnly)
    {
        auto* closeBtns = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        connect(closeBtns, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        btnRow->addWidget(closeBtns);
        layout->addLayout(btnRow);
        dialog.exec();
        return;
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    btnRow->addWidget(buttons);
    layout->addLayout(btnRow);

    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const QString calId = isEdit ? existing->calendarId : calCombo->currentData().toString();
    if (calId.isEmpty())
    {
        QMessageBox::warning(this, QStringLiteral("No Calendar"),
                             QStringLiteral("No writable Google Calendar is available."));
        return;
    }

    const QByteArray payload = CalendarApiUtil::buildEventPayload(
        titleEdit->text(), locationEdit->text(), notesEdit->toPlainText(), allDayCheck->isChecked(),
        startDateEdit->date(), endDateEdit->date(), startTimeEdit->time(), endTimeEdit->time(),
        QTimeZone::systemTimeZone());

    if (isEdit)
    {
        m_client.updateEvent(calId, existing->id, payload);
    }
    else
    {
        m_client.createEvent(calId, payload);
    }
}
