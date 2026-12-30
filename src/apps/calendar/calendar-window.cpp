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

QString softTintRgba(const QString& colorHex, double alpha)
{
    const QColor c(colorHex);
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(alpha, 0, 'f', 2);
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
    ClickableDayCell(const QDate& date, std::function<void(const QDate&)> onClick,
                     std::function<void(const QDate&)> onDoubleClick, QWidget* parent = nullptr)
        : QFrame(parent), m_date(date), m_onClick(std::move(onClick)), m_onDoubleClick(std::move(onDoubleClick))
    {
    }

  protected:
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
    std::function<void(const QDate&)> m_onClick;
    std::function<void(const QDate&)> m_onDoubleClick;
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
        m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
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

    auto* calHeading = new QLabel(QStringLiteral("CALENDARS"), sidebar);
    calHeading->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; color: palette(mid);"));
    sideLayout->addWidget(calHeading);

    m_calendarsList = new QListWidget(sidebar);
    m_calendarsList->setFrameShape(QFrame::NoFrame);
    m_calendarsList->setMaximumHeight(220);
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
    m_headerTitle->setMinimumWidth(165);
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
    m_stack->addWidget(m_monthScroll);

    // Page 1: Week
    m_weekScroll = new QScrollArea(m_stack);
    m_weekScroll->setWidgetResizable(true);
    m_weekScroll->setFrameShape(QFrame::NoFrame);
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
    m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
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

    auto* host = new QWidget(m_monthScroll);
    auto* outer = new QVBoxLayout(host);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(4);

    // Weekday headers
    auto* headerGrid = new QGridLayout();
    headerGrid->setContentsMargins(0, 0, 0, 0);
    headerGrid->setSpacing(4);
    const QStringList dayNames = {QStringLiteral("Mon"), QStringLiteral("Tue"), QStringLiteral("Wed"),
                                  QStringLiteral("Thu"), QStringLiteral("Fri"), QStringLiteral("Sat"),
                                  QStringLiteral("Sun")};
    for (int col = 0; col < 7; ++col)
    {
        auto* lbl = new QLabel(dayNames.at(col), host);
        lbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        lbl->setStyleSheet(
            QStringLiteral("font-size: 11px; font-weight: 600; color: palette(mid); padding-right: 6px;"));
        headerGrid->addWidget(lbl, 0, col);
        headerGrid->setColumnStretch(col, 1);
    }
    outer->addLayout(headerGrid);

    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(4);

    const QDate today = QDate::currentDate();
    const QDate gridStart = mondayOfWeek(QDate(m_displayMonth.year(), m_displayMonth.month(), 1));
    const QString query = m_searchEdit->text();

    for (int row = 0; row < 6; ++row)
    {
        grid->setRowStretch(row, 1);
        for (int col = 0; col < 7; ++col)
        {
            grid->setColumnStretch(col, 1);
            const QDate cellDate = gridStart.addDays(row * 7 + col);
            const bool inMonth = (cellDate.month() == m_displayMonth.month());
            const bool isToday = (cellDate == today);
            const bool isSelected = (cellDate == m_selectedDate);

            auto* cell = new ClickableDayCell(
                cellDate,
                [this](const QDate& d) { selectDate(d, false); },
                [this](const QDate& d) { openCreateDialog(d); },
                host);
            cell->setMinimumHeight(86);

            const QString borderCss = isSelected
                                          ? QStringLiteral("2px solid %1").arg(m_accentHex)
                                          : QStringLiteral("1px solid rgba(128, 128, 128, 0.20)");
            const QString bgCss = isSelected
                                      ? softTintRgba(m_accentHex, 0.08)
                                      : (inMonth ? QStringLiteral("palette(base)")
                                                 : QStringLiteral("rgba(128, 128, 128, 0.06)"));
            cell->setStyleSheet(
                QStringLiteral("ClickableDayCell { background-color: %1; border: %2; border-radius: 6px; }")
                    .arg(bgCss, borderCss));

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
                             inMonth ? QStringLiteral("palette(text)") : QStringLiteral("palette(mid)")));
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
                auto* pill = new QPushButton(pillLabel, cell);
                pill->setCursor(Qt::PointingHandCursor);
                pill->setMaximumHeight(20);
                pill->setToolTip(eventSummaryText(ev));
                if (ev.allDay)
                {
                    pill->setStyleSheet(
                        QStringLiteral("QPushButton { background-color: %1; color: %2; border: none; "
                                       "border-radius: 4px; padding: 1px 5px; font-size: 10px; font-weight: 600; "
                                       "text-align: left; }")
                            .arg(ev.color, pillTextColorFor(ev.color)));
                }
                else
                {
                    pill->setStyleSheet(
                        QStringLiteral("QPushButton { background-color: %1; color: palette(text); border: none; "
                                       "border-left: 3px solid %2; border-radius: 3px; padding: 1px 4px; "
                                       "font-size: 10px; text-align: left; }")
                            .arg(softTintRgba(ev.color, 0.16), ev.color));
                }
                const auto evCopy = ev;
                connect(pill, &QPushButton::clicked, this, [this, evCopy]() { openEventDialog(evCopy); });
                cellLayout->addWidget(pill);
            }

            if (dayEvents.size() > kMaxShown)
            {
                auto* more = new QLabel(QStringLiteral("+%1 more").arg(dayEvents.size() - kMaxShown), cell);
                more->setStyleSheet(
                    QStringLiteral("font-size: 10px; color: palette(mid); border: none; background: transparent;"));
                cellLayout->addWidget(more);
            }

            cellLayout->addStretch();
            grid->addWidget(cell, row, col);
        }
    }

    outer->addLayout(grid, 1);
    m_monthScroll->setWidget(host);
}

void CalendarWindow::rebuildWeekView()
{
    if (QWidget* old = m_weekScroll->takeWidget())
    {
        old->deleteLater();
    }

    auto* host = new QWidget(m_weekScroll);
    auto* rowLayout = new QHBoxLayout(host);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(6);

    const QDate start = mondayOfWeek(m_selectedDate);
    const QDate today = QDate::currentDate();
    const QString query = m_searchEdit->text();

    for (int d = 0; d < 7; ++d)
    {
        const QDate date = start.addDays(d);
        const bool isToday = (date == today);
        const bool isSelected = (date == m_selectedDate);

        auto* colFrame = new QFrame(host);
        colFrame->setMinimumWidth(110);
        const QString borderCss = isSelected
                                      ? QStringLiteral("2px solid %1").arg(m_accentHex)
                                      : QStringLiteral("1px solid rgba(128, 128, 128, 0.20)");
        colFrame->setStyleSheet(
            QStringLiteral("QFrame { background-color: palette(base); border: %1; border-radius: 8px; }")
                .arg(borderCss));

        auto* colLayout = new QVBoxLayout(colFrame);
        colLayout->setContentsMargins(6, 6, 6, 6);
        colLayout->setSpacing(6);

        auto* headRow = new QHBoxLayout();
        auto* dayLabel = new QLabel(date.toString(QStringLiteral("ddd d")), colFrame);
        if (isToday)
        {
            dayLabel->setStyleSheet(QStringLiteral(
                "background-color: #ff3b30; color: white; border-radius: 8px; padding: 2px 7px; "
                "font-size: 12px; font-weight: 700; border: none;"));
        }
        else
        {
            dayLabel->setStyleSheet(QStringLiteral(
                "font-size: 12px; font-weight: 700; color: palette(text); border: none; background: transparent;"));
        }
        headRow->addWidget(dayLabel);
        headRow->addStretch();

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
            none->setStyleSheet(
                QStringLiteral("font-size: 11px; color: palette(mid); border: none; background: transparent;"));
            colLayout->addWidget(none);
        }
        else
        {
            for (const auto& ev : dayEvents)
            {
                auto* card = new QPushButton(colFrame);
                card->setCursor(Qt::PointingHandCursor);
                QString text = ev.allDay ? ev.title : QStringLiteral("%1\n%2").arg(ev.timeLabel, ev.title);
                if (!ev.location.isEmpty())
                {
                    text += QStringLiteral("\n%1").arg(ev.location);
                }
                card->setText(text);
                card->setStyleSheet(
                    QStringLiteral("QPushButton { background-color: %1; color: palette(text); border: none; "
                                   "border-left: 4px solid %2; border-radius: 6px; padding: 6px; "
                                   "font-size: 11px; text-align: left; }")
                        .arg(softTintRgba(ev.color, 0.16), ev.color));
                const auto evCopy = ev;
                connect(card, &QPushButton::clicked, this, [this, evCopy]() { openEventDialog(evCopy); });
                colLayout->addWidget(card);
            }
        }
        colLayout->addStretch();
        rowLayout->addWidget(colFrame, 1);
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
