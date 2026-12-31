#include "calendar-prefs-dialog.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

namespace
{

constexpr const char* kMavernixCalendarDesktop = "mavernix-calendar.desktop";

QIcon makeDotIcon(const QString& colorHex, int size = 11)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(colorHex));
    p.drawEllipse(1, 1, size - 2, size - 2);
    return QIcon(pm);
}

QIcon makeGoogleBadgeIcon(int size = 24)
{
    QIcon icon;
    for (int scale : {1, 2})
    {
        QPixmap pm(size * scale, size * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(0, 0, 0, 35), 1.0));
        p.setBrush(QColor(255, 255, 255));
        p.drawRoundedRect(QRectF(1, 1, size - 2, size - 2), 5.0, 5.0);
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(size - 9);
        p.setFont(f);
        p.setPen(QColor(0x42, 0x85, 0xf4));
        p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, QStringLiteral("G"));
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon makeCalendarPrefsTabIcon(int tabIndex, bool dark)
{
    QIcon icon;
    for (int scale : {1, 2})
    {
        QPixmap pm(28 * scale, 28 * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor outline = dark ? QColor(200, 202, 208) : QColor(115, 118, 126);

        if (tabIndex == 0)
        {
            // Light-switch plate (General)
            QLinearGradient plate(0, 2, 0, 26);
            plate.setColorAt(0.0, dark ? QColor(88, 90, 96) : QColor(250, 250, 252));
            plate.setColorAt(1.0, dark ? QColor(62, 64, 70) : QColor(218, 220, 226));
            p.setPen(QPen(outline, 1.2));
            p.setBrush(plate);
            p.drawRoundedRect(QRectF(5, 2.5, 18, 23), 2.5, 2.5);
            p.setBrush(outline);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(14, 5.5), 1.1, 1.1);
            p.drawEllipse(QPointF(14, 22.5), 1.1, 1.1);
            p.setPen(QPen(outline, 1.0));
            p.setBrush(dark ? QColor(120, 122, 130) : QColor(235, 236, 240));
            p.drawRect(QRectF(11.5, 9.5, 5, 9));
            p.setBrush(dark ? QColor(168, 170, 178) : QColor(195, 198, 206));
            p.drawRect(QRectF(12.2, 10.2, 3.6, 4.2));
        }
        else if (tabIndex == 1)
        {
            // Blue @ badge (Accounts)
            QLinearGradient grad(0, 3, 0, 25);
            grad.setColorAt(0.0, QColor(84, 172, 255));
            grad.setColorAt(1.0, QColor(18, 108, 224));
            p.setPen(QPen(QColor(14, 82, 174), 1.1));
            p.setBrush(grad);
            p.drawEllipse(QRectF(3, 3, 22, 22));
            QFont f = p.font();
            f.setBold(true);
            f.setPixelSize(14);
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(QRectF(3, 2, 22, 22), Qt::AlignCenter, QStringLiteral("@"));
        }
        else if (tabIndex == 2)
        {
            // Amber megaphone (Alerts)
            QLinearGradient cone(6, 6, 23, 20);
            cone.setColorAt(0.0, QColor(255, 214, 92));
            cone.setColorAt(1.0, QColor(235, 152, 24));
            p.setPen(QPen(QColor(172, 104, 12), 1.1));
            p.setBrush(cone);
            QPainterPath path;
            path.moveTo(6, 12.5);
            path.lineTo(22.5, 5.5);
            path.lineTo(22.5, 20.5);
            path.lineTo(6, 16.5);
            path.closeSubpath();
            p.drawPath(path);
            p.setBrush(dark ? QColor(150, 154, 164) : QColor(180, 184, 194));
            p.setPen(QPen(outline, 1.0));
            p.drawRoundedRect(QRectF(8.5, 16.5, 4.0, 6.0), 1.5, 1.5);
            p.drawEllipse(QRectF(4.0, 11.8, 3.2, 5.4));
        }
        else
        {
            // Gear (Advanced)
            p.translate(14, 14);
            QPainterPath gear;
            constexpr int teeth = 8;
            for (int i = 0; i < teeth * 2; ++i)
            {
                const double angle = i * M_PI / teeth;
                const double r = (i % 2 == 0) ? 11.2 : 8.2;
                const QPointF pt(std::cos(angle) * r, std::sin(angle) * r);
                if (i == 0) gear.moveTo(pt);
                else gear.lineTo(pt);
            }
            gear.closeSubpath();
            QLinearGradient gFill(0, -11, 0, 11);
            gFill.setColorAt(0.0, dark ? QColor(180, 182, 190) : QColor(190, 194, 202));
            gFill.setColorAt(1.0, dark ? QColor(120, 122, 130) : QColor(132, 136, 146));
            p.setPen(QPen(outline, 1.0));
            p.setBrush(gFill);
            p.drawPath(gear);
            p.setBrush(dark ? QColor(42, 42, 46) : QColor(232, 232, 236));
            p.drawEllipse(QPointF(0, 0), 4.0, 4.0);
        }
        icon.addPixmap(pm);
    }
    return icon;
}

QFrame* makeSeparator(QWidget* parent)
{
    auto* line = new QFrame(parent);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    return line;
}

QString formatHourOption(int hour)
{
    if (hour == 0 || hour == 24)
    {
        return QStringLiteral("12:00 AM");
    }
    if (hour < 12)
    {
        return QStringLiteral("%1:00 AM").arg(hour);
    }
    if (hour == 12)
    {
        return QStringLiteral("12:00 PM");
    }
    return QStringLiteral("%1:00 PM").arg(hour - 12);
}

QString queryDefaultCalendarHandler()
{
    QProcess proc;
    proc.start(QStringLiteral("xdg-mime"), {QStringLiteral("query"), QStringLiteral("default"),
                                            QStringLiteral("text/calendar")});
    if (!proc.waitForFinished(2000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
    {
        return {};
    }
    return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

void setDefaultCalendarHandler(const QString& desktopId)
{
    if (desktopId.isEmpty() || desktopId.contains(QLatin1Char('/')))
    {
        return;
    }
    QProcess::startDetached(QStringLiteral("xdg-mime"),
                            {QStringLiteral("default"), desktopId, QStringLiteral("text/calendar")});
}

} // namespace

CalendarPrefsDialog::CalendarPrefsDialog(const CalendarPrefs& prefs,
                                         const QList<CalendarApiUtil::CalendarInfo>& calendars,
                                         bool googleConnected,
                                         bool googleCalendarEnabled,
                                         const QString& googleEmail,
                                         const FinderThemeSpec& theme,
                                         QWidget* parent)
    : QDialog(parent), m_prefs(prefs), m_calendars(calendars), m_googleConnected(googleConnected),
      m_googleCalendarEnabled(googleCalendarEnabled), m_googleEmail(googleEmail), m_theme(theme)
{
    setFixedSize(560, 440);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_tabStrip = new QWidget(this);
    auto* tabRow = new QHBoxLayout(m_tabStrip);
    tabRow->setContentsMargins(14, 8, 14, 6);
    tabRow->setSpacing(6);

    const QStringList titles = {
        QStringLiteral("General"),
        QStringLiteral("Accounts"),
        QStringLiteral("Alerts"),
        QStringLiteral("Advanced"),
    };
    for (int i = 0; i < titles.size(); ++i)
    {
        auto* btn = new QToolButton(m_tabStrip);
        btn->setText(titles.at(i));
        btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        btn->setIconSize(QSize(28, 28));
        btn->setCheckable(true);
        btn->setAutoExclusive(true);
        btn->setMinimumWidth(68);
        connect(btn, &QToolButton::clicked, this, [this, i]() {
            m_stack->setCurrentIndex(i);
            updateWindowTitleForTab(i);
        });
        tabRow->addWidget(btn);
        m_tabButtons.append(btn);
    }
    tabRow->addStretch();
    root->addWidget(m_tabStrip);

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(buildGeneralTab());
    m_stack->addWidget(buildAccountsTab());
    m_stack->addWidget(buildAlertsTab());
    m_stack->addWidget(buildAdvancedTab());
    root->addWidget(m_stack, 1);

    m_tabButtons.first()->setChecked(true);
    updateWindowTitleForTab(0);
    loadValues();
    applyTheme(m_theme);
}

void CalendarPrefsDialog::setAccountStatus(bool googleConnected, bool googleCalendarEnabled, const QString& googleEmail)
{
    m_googleConnected = googleConnected;
    m_googleCalendarEnabled = googleCalendarEnabled;
    m_googleEmail = googleEmail;
    m_loading = true;
    m_accountEnableCheck->setEnabled(m_googleConnected);
    m_accountEnableCheck->setChecked(m_googleConnected && m_googleCalendarEnabled);
    m_userNameLabel->setText(m_googleEmail.isEmpty() ? QStringLiteral("Not connected") : m_googleEmail);
    m_loading = false;
}

void CalendarPrefsDialog::updateWindowTitleForTab(int index)
{
    static const QStringList kTitles = {
        QStringLiteral("General"),
        QStringLiteral("Accounts"),
        QStringLiteral("Alerts"),
        QStringLiteral("Advanced"),
    };
    if (index >= 0 && index < kTitles.size())
    {
        setWindowTitle(kTitles.at(index));
    }
}

void CalendarPrefsDialog::rebuildTabIcons()
{
    for (int i = 0; i < m_tabButtons.size(); ++i)
    {
        m_tabButtons[i]->setIcon(makeCalendarPrefsTabIcon(i, m_theme.dark));
    }
}

QWidget* CalendarPrefsDialog::buildGeneralTab()
{
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(36, 18, 36, 18);
    lay->setSpacing(10);

    auto* topForm = new QFormLayout();
    topForm->setLabelAlignment(Qt::AlignRight);
    topForm->setHorizontalSpacing(10);
    topForm->setVerticalSpacing(8);

    m_defaultAppCombo = new QComboBox(page);
    m_defaultAppCombo->addItem(QStringLiteral("Calendar (Mavernix)"), QLatin1String(kMavernixCalendarDesktop));
    const QString currentHandler = queryDefaultCalendarHandler();
    if (!currentHandler.isEmpty() && currentHandler != QLatin1String(kMavernixCalendarDesktop))
    {
        m_defaultAppCombo->addItem(currentHandler, currentHandler);
    }
    m_allCombos.append(m_defaultAppCombo);
    connect(m_defaultAppCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (m_loading || idx < 0) return;
        setDefaultCalendarHandler(m_defaultAppCombo->itemData(idx).toString());
    });
    topForm->addRow(QStringLiteral("Default calendar app:"), m_defaultAppCombo);

    m_daysPerWeekCombo = new QComboBox(page);
    m_daysPerWeekCombo->addItem(QStringLiteral("7"), 7);
    m_daysPerWeekCombo->addItem(QStringLiteral("5"), 5);
    m_allCombos.append(m_daysPerWeekCombo);
    connect(m_daysPerWeekCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.daysPerWeek = m_daysPerWeekCombo->currentData().toInt();
        saveAndEmit();
    });
    topForm->addRow(QStringLiteral("Days per week:"), m_daysPerWeekCombo);

    m_startWeekOnCombo = new QComboBox(page);
    m_startWeekOnCombo->addItem(QStringLiteral("Sunday"), 7);
    m_startWeekOnCombo->addItem(QStringLiteral("Monday"), 1);
    m_startWeekOnCombo->addItem(QStringLiteral("Tuesday"), 2);
    m_startWeekOnCombo->addItem(QStringLiteral("Wednesday"), 3);
    m_startWeekOnCombo->addItem(QStringLiteral("Thursday"), 4);
    m_startWeekOnCombo->addItem(QStringLiteral("Friday"), 5);
    m_startWeekOnCombo->addItem(QStringLiteral("Saturday"), 6);
    m_allCombos.append(m_startWeekOnCombo);
    connect(m_startWeekOnCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.startWeekOn = m_startWeekOnCombo->currentData().toInt();
        saveAndEmit();
    });
    topForm->addRow(QStringLiteral("Start week on:"), m_startWeekOnCombo);

    m_scrollModeCombo = new QComboBox(page);
    m_scrollModeCombo->addItem(QStringLiteral("Week"), static_cast<int>(WeekScrollMode::Week));
    m_scrollModeCombo->addItem(QStringLiteral("Day"), static_cast<int>(WeekScrollMode::Day));
    m_scrollModeCombo->addItem(QStringLiteral("Week, stop on today"), static_cast<int>(WeekScrollMode::WeekStopToday));
    m_allCombos.append(m_scrollModeCombo);
    connect(m_scrollModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.weekScrollMode = static_cast<WeekScrollMode>(m_scrollModeCombo->currentData().toInt());
        saveAndEmit();
    });
    topForm->addRow(QStringLiteral("Scroll in week view by:"), m_scrollModeCombo);
    lay->addLayout(topForm);

    lay->addWidget(makeSeparator(page));

    auto* hoursForm = new QFormLayout();
    hoursForm->setLabelAlignment(Qt::AlignRight);
    hoursForm->setHorizontalSpacing(10);
    hoursForm->setVerticalSpacing(8);

    m_dayStartCombo = new QComboBox(page);
    for (int h = 0; h <= 22; ++h) m_dayStartCombo->addItem(formatHourOption(h), h);
    m_allCombos.append(m_dayStartCombo);
    connect(m_dayStartCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.dayStartHour = m_dayStartCombo->currentData().toInt();
        if (m_prefs.dayEndHour <= m_prefs.dayStartHour)
        {
            m_prefs.dayEndHour = qMin(24, m_prefs.dayStartHour + 1);
            m_loading = true;
            m_dayEndCombo->setCurrentIndex(m_dayEndCombo->findData(m_prefs.dayEndHour));
            m_loading = false;
        }
        saveAndEmit();
    });
    hoursForm->addRow(QStringLiteral("Day starts at:"), m_dayStartCombo);

    m_dayEndCombo = new QComboBox(page);
    for (int h = 1; h <= 24; ++h) m_dayEndCombo->addItem(formatHourOption(h), h);
    m_allCombos.append(m_dayEndCombo);
    connect(m_dayEndCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.dayEndHour = m_dayEndCombo->currentData().toInt();
        if (m_prefs.dayStartHour >= m_prefs.dayEndHour)
        {
            m_prefs.dayStartHour = qMax(0, m_prefs.dayEndHour - 1);
            m_loading = true;
            m_dayStartCombo->setCurrentIndex(m_dayStartCombo->findData(m_prefs.dayStartHour));
            m_loading = false;
        }
        saveAndEmit();
    });
    hoursForm->addRow(QStringLiteral("Day ends at:"), m_dayEndCombo);

    auto* showRow = new QHBoxLayout();
    m_hoursShownCombo = new QComboBox(page);
    for (int h = 6; h <= 24; ++h) m_hoursShownCombo->addItem(QString::number(h), h);
    m_hoursShownCombo->setMaximumWidth(72);
    m_allCombos.append(m_hoursShownCombo);
    connect(m_hoursShownCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.hoursShown = m_hoursShownCombo->currentData().toInt();
        saveAndEmit();
    });
    showRow->addWidget(m_hoursShownCombo);
    showRow->addWidget(new QLabel(QStringLiteral("hours at a time"), page));
    showRow->addStretch();
    hoursForm->addRow(QStringLiteral("Show:"), showRow);
    lay->addLayout(hoursForm);

    lay->addWidget(makeSeparator(page));

    auto* defForm = new QFormLayout();
    defForm->setLabelAlignment(Qt::AlignRight);
    defForm->setHorizontalSpacing(10);
    m_defaultCalCombo = new QComboBox(page);
    m_defaultCalCombo->addItem(QStringLiteral("Selected calendar"), QString());
    for (const auto& cal : m_calendars)
    {
        if (cal.writable)
        {
            m_defaultCalCombo->addItem(makeDotIcon(cal.color), cal.title, cal.id);
        }
    }
    m_allCombos.append(m_defaultCalCombo);
    connect(m_defaultCalCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.defaultCalendarId = m_defaultCalCombo->currentData().toString();
        saveAndEmit();
    });
    defForm->addRow(QStringLiteral("Default Calendar:"), m_defaultCalCombo);
    lay->addLayout(defForm);

    lay->addWidget(makeSeparator(page));

    m_showBirthdaysCheck = new QCheckBox(QStringLiteral("Show Birthdays calendar"), page);
    connect(m_showBirthdaysCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showBirthdays = on;
        saveAndEmit();
    });
    lay->addWidget(m_showBirthdaysCheck);

    m_showHolidaysCheck = new QCheckBox(QStringLiteral("Show Holidays calendar"), page);
    connect(m_showHolidaysCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showHolidays = on;
        saveAndEmit();
    });
    lay->addWidget(m_showHolidaysCheck);
    lay->addStretch();
    return page;
}

QWidget* CalendarPrefsDialog::buildAccountsTab()
{
    auto* page = new QWidget(this);
    auto* row = new QHBoxLayout(page);
    row->setContentsMargins(20, 18, 20, 18);
    row->setSpacing(14);

    // Left accounts list
    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(4);
    m_accountsList = new QListWidget(page);
    m_accountsList->setFixedWidth(168);
    m_accountsList->setIconSize(QSize(24, 24));
    auto* googleItem = new QListWidgetItem(
        makeGoogleBadgeIcon(24),
        QStringLiteral("%1\nGoogle Calendar").arg(m_prefs.googleDescription),
        m_accountsList);
    m_accountsList->setCurrentItem(googleItem);
    leftCol->addWidget(m_accountsList, 1);

    auto* addManageRow = new QHBoxLayout();
    auto* addBtn = new QPushButton(QStringLiteral("+"), page);
    addBtn->setFixedWidth(30);
    addBtn->setToolTip(QStringLiteral("Add or manage accounts in Internet Accounts"));
    connect(addBtn, &QPushButton::clicked, this, &CalendarPrefsDialog::openInternetAccountsRequested);
    auto* manageBtn = new QPushButton(QStringLiteral("Manage\u2026"), page);
    connect(manageBtn, &QPushButton::clicked, this, &CalendarPrefsDialog::openInternetAccountsRequested);
    addManageRow->addWidget(addBtn);
    addManageRow->addWidget(manageBtn, 1);
    leftCol->addLayout(addManageRow);
    row->addLayout(leftCol);

    // Right account details card
    auto* card = new QFrame(page);
    card->setObjectName(QStringLiteral("calPrefsCard"));
    auto* cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(18, 16, 18, 16);
    cardLay->setSpacing(10);

    m_accountEnableCheck = new QCheckBox(QStringLiteral("Enable this account"), card);
    connect(m_accountEnableCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_googleCalendarEnabled = on;
        emit googleCalendarEnabledToggled(on);
    });
    cardLay->addWidget(m_accountEnableCheck);

    auto* form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(10);

    m_accountDescEdit = new QLineEdit(card);
    connect(m_accountDescEdit, &QLineEdit::editingFinished, this, [this]() {
        if (m_loading) return;
        const QString val = m_accountDescEdit->text().trimmed();
        m_prefs.googleDescription = val.isEmpty() ? QStringLiteral("Google") : val;
        syncAccountDescriptionLabels();
        saveAndEmit();
    });
    form->addRow(QStringLiteral("Description:"), m_accountDescEdit);

    m_userNameLabel = new QLabel(card);
    m_userNameLabel->setTextFormat(Qt::PlainText);
    form->addRow(QStringLiteral("User Name:"), m_userNameLabel);

    m_refreshCombo = new QComboBox(card);
    m_refreshCombo->addItem(QStringLiteral("Manually"), 0);
    m_refreshCombo->addItem(QStringLiteral("Every minute"), 1);
    m_refreshCombo->addItem(QStringLiteral("Every 5 minutes"), 5);
    m_refreshCombo->addItem(QStringLiteral("Every 15 minutes"), 15);
    m_refreshCombo->addItem(QStringLiteral("Every 30 minutes"), 30);
    m_refreshCombo->addItem(QStringLiteral("Every hour"), 60);
    m_allCombos.append(m_refreshCombo);
    connect(m_refreshCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.refreshIntervalMinutes = m_refreshCombo->currentData().toInt();
        saveAndEmit();
    });
    form->addRow(QStringLiteral("Refresh Calendars:"), m_refreshCombo);
    cardLay->addLayout(form);

    cardLay->addStretch();

    auto* note = new QLabel(
        QStringLiteral("Currently supports Google Calendar. Microsoft and other providers can be added later."),
        card);
    note->setWordWrap(true);
    note->setTextFormat(Qt::PlainText);
    note->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(m_theme.mutedText.name(QColor::HexRgb)));
    cardLay->addWidget(note);

    auto* openBtn = new QPushButton(QStringLiteral("Open Internet Accounts\u2026"), card);
    connect(openBtn, &QPushButton::clicked, this, &CalendarPrefsDialog::openInternetAccountsRequested);
    cardLay->addWidget(openBtn, 0, Qt::AlignRight);

    row->addWidget(card, 1);
    return page;
}

QWidget* CalendarPrefsDialog::buildAlertsTab()
{
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(36, 18, 36, 18);
    lay->setSpacing(12);

    auto* acctRow = new QHBoxLayout();
    acctRow->addStretch();
    acctRow->addWidget(new QLabel(QStringLiteral("Account:"), page));
    m_alertsAccountCombo = new QComboBox(page);
    m_alertsAccountCombo->setMinimumWidth(180);
    m_alertsAccountCombo->addItem(m_prefs.googleDescription);
    m_allCombos.append(m_alertsAccountCombo);
    acctRow->addWidget(m_alertsAccountCombo);
    acctRow->addStretch();
    lay->addLayout(acctRow);

    auto* card = new QFrame(page);
    card->setObjectName(QStringLiteral("calPrefsCard"));
    auto* cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(20, 16, 20, 16);
    cardLay->setSpacing(10);

    auto* form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);

    m_eventAlertCombo = new QComboBox(card);
    m_eventAlertCombo->addItem(QStringLiteral("None"), -1);
    m_eventAlertCombo->addItem(QStringLiteral("At time of event"), 0);
    m_eventAlertCombo->addItem(QStringLiteral("5 minutes before"), 5);
    m_eventAlertCombo->addItem(QStringLiteral("10 minutes before"), 10);
    m_eventAlertCombo->addItem(QStringLiteral("15 minutes before"), 15);
    m_eventAlertCombo->addItem(QStringLiteral("30 minutes before"), 30);
    m_eventAlertCombo->addItem(QStringLiteral("1 hour before"), 60);
    m_eventAlertCombo->addItem(QStringLiteral("2 hours before"), 120);
    m_eventAlertCombo->addItem(QStringLiteral("1 day before"), 1440);
    m_eventAlertCombo->addItem(QStringLiteral("2 days before"), 2880);
    m_allCombos.append(m_eventAlertCombo);
    connect(m_eventAlertCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.defaultEventAlertMinutes = m_eventAlertCombo->currentData().toInt();
        saveAndEmit();
    });
    form->addRow(QStringLiteral("Events:"), m_eventAlertCombo);

    auto populateAllDayAlertCombo = [this](QComboBox* combo) {
        combo->addItem(QStringLiteral("None"), -1);
        combo->addItem(QStringLiteral("On day of event (9 AM)"), 0);
        combo->addItem(QStringLiteral("1 day before (9 AM)"), 1440);
        combo->addItem(QStringLiteral("2 days before (9 AM)"), 2880);
        combo->addItem(QStringLiteral("1 week before (9 AM)"), 10080);
        m_allCombos.append(combo);
    };

    m_allDayAlertCombo = new QComboBox(card);
    populateAllDayAlertCombo(m_allDayAlertCombo);
    connect(m_allDayAlertCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.defaultAllDayAlertMinutes = m_allDayAlertCombo->currentData().toInt();
        saveAndEmit();
    });
    form->addRow(QStringLiteral("All Day Events:"), m_allDayAlertCombo);

    m_birthdayAlertCombo = new QComboBox(card);
    populateAllDayAlertCombo(m_birthdayAlertCombo);
    connect(m_birthdayAlertCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) return;
        m_prefs.defaultBirthdayAlertMinutes = m_birthdayAlertCombo->currentData().toInt();
        saveAndEmit();
    });
    form->addRow(QStringLiteral("Birthdays:"), m_birthdayAlertCombo);
    cardLay->addLayout(form);

    m_alertsLocalOnlyCheck = new QCheckBox(QStringLiteral("Use these default alerts on only this computer"), card);
    connect(m_alertsLocalOnlyCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.alertsLocalOnly = on;
        saveAndEmit();
    });
    cardLay->addWidget(m_alertsLocalOnlyCheck, 0, Qt::AlignCenter);
    lay->addWidget(card);

    m_notifySharedCheck = new QCheckBox(QStringLiteral("Show shared calendar messages in Notification Center"), page);
    connect(m_notifySharedCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.notifySharedMessages = on;
        saveAndEmit();
    });
    lay->addWidget(m_notifySharedCheck);

    m_notifyInvitesCheck = new QCheckBox(QStringLiteral("Show invitation messages in Notification Center"), page);
    connect(m_notifyInvitesCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.notifyInvitations = on;
        saveAndEmit();
    });
    lay->addWidget(m_notifyInvitesCheck);
    lay->addStretch();
    return page;
}

QWidget* CalendarPrefsDialog::buildAdvancedTab()
{
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(42, 24, 42, 24);
    lay->setSpacing(12);

    m_tzSupportCheck = new QCheckBox(QStringLiteral("Turn on time zone support"), page);
    connect(m_tzSupportCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.timeZoneSupport = on;
        saveAndEmit();
    });
    lay->addWidget(m_tzSupportCheck);
    lay->addWidget(makeSeparator(page));

    m_yearEventsCheck = new QCheckBox(QStringLiteral("Show events in year view"), page);
    connect(m_yearEventsCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showEventsInYearView = on;
        saveAndEmit();
    });
    lay->addWidget(m_yearEventsCheck);

    m_weekNumbersCheck = new QCheckBox(QStringLiteral("Show week numbers"), page);
    connect(m_weekNumbersCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showWeekNumbers = on;
        saveAndEmit();
    });
    lay->addWidget(m_weekNumbersCheck);
    lay->addWidget(makeSeparator(page));

    m_separateWindowsCheck = new QCheckBox(QStringLiteral("Open events in separate windows"), page);
    connect(m_separateWindowsCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.openEventsInSeparateWindows = on;
        saveAndEmit();
    });
    lay->addWidget(m_separateWindowsCheck);

    m_askChangesCheck = new QCheckBox(QStringLiteral("Ask before sending changes to events"), page);
    connect(m_askChangesCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.askBeforeSendingChanges = on;
        saveAndEmit();
    });
    lay->addWidget(m_askChangesCheck);
    lay->addStretch();
    return page;
}

void CalendarPrefsDialog::syncAccountDescriptionLabels()
{
    if (m_accountsList && m_accountsList->count() > 0)
    {
        m_accountsList->item(0)->setText(QStringLiteral("%1\nGoogle Calendar").arg(m_prefs.googleDescription));
    }
    if (m_alertsAccountCombo && m_alertsAccountCombo->count() > 0)
    {
        m_alertsAccountCombo->setItemText(0, m_prefs.googleDescription);
    }
}

void CalendarPrefsDialog::loadValues()
{
    m_loading = true;

    const QString handler = queryDefaultCalendarHandler();
    const int appIdx = m_defaultAppCombo->findData(handler.isEmpty() ? QLatin1String(kMavernixCalendarDesktop) : handler);
    if (appIdx >= 0) m_defaultAppCombo->setCurrentIndex(appIdx);

    m_daysPerWeekCombo->setCurrentIndex(qMax(0, m_daysPerWeekCombo->findData(m_prefs.daysPerWeek)));
    m_startWeekOnCombo->setCurrentIndex(qMax(0, m_startWeekOnCombo->findData(m_prefs.startWeekOn)));
    m_scrollModeCombo->setCurrentIndex(qMax(0, m_scrollModeCombo->findData(static_cast<int>(m_prefs.weekScrollMode))));
    m_dayStartCombo->setCurrentIndex(qMax(0, m_dayStartCombo->findData(m_prefs.dayStartHour)));
    m_dayEndCombo->setCurrentIndex(qMax(0, m_dayEndCombo->findData(m_prefs.dayEndHour)));
    m_hoursShownCombo->setCurrentIndex(qMax(0, m_hoursShownCombo->findData(m_prefs.hoursShown)));
    m_defaultCalCombo->setCurrentIndex(qMax(0, m_defaultCalCombo->findData(m_prefs.defaultCalendarId)));
    m_showBirthdaysCheck->setChecked(m_prefs.showBirthdays);
    m_showHolidaysCheck->setChecked(m_prefs.showHolidays);

    m_accountEnableCheck->setEnabled(m_googleConnected);
    m_accountEnableCheck->setChecked(m_googleConnected && m_googleCalendarEnabled);
    m_accountDescEdit->setText(m_prefs.googleDescription);
    m_userNameLabel->setText(m_googleEmail.isEmpty() ? QStringLiteral("Not connected") : m_googleEmail);
    m_refreshCombo->setCurrentIndex(qMax(0, m_refreshCombo->findData(m_prefs.refreshIntervalMinutes)));
    syncAccountDescriptionLabels();

    m_eventAlertCombo->setCurrentIndex(qMax(0, m_eventAlertCombo->findData(m_prefs.defaultEventAlertMinutes)));
    m_allDayAlertCombo->setCurrentIndex(qMax(0, m_allDayAlertCombo->findData(m_prefs.defaultAllDayAlertMinutes)));
    m_birthdayAlertCombo->setCurrentIndex(qMax(0, m_birthdayAlertCombo->findData(m_prefs.defaultBirthdayAlertMinutes)));
    m_alertsLocalOnlyCheck->setChecked(m_prefs.alertsLocalOnly);
    m_notifySharedCheck->setChecked(m_prefs.notifySharedMessages);
    m_notifyInvitesCheck->setChecked(m_prefs.notifyInvitations);

    m_tzSupportCheck->setChecked(m_prefs.timeZoneSupport);
    m_yearEventsCheck->setChecked(m_prefs.showEventsInYearView);
    m_weekNumbersCheck->setChecked(m_prefs.showWeekNumbers);
    m_separateWindowsCheck->setChecked(m_prefs.openEventsInSeparateWindows);
    m_askChangesCheck->setChecked(m_prefs.askBeforeSendingChanges);

    m_loading = false;
}

void CalendarPrefsDialog::saveAndEmit()
{
    CalendarPrefsUtil::saveCalendarPrefs(m_prefs);
    emit preferencesChanged(m_prefs);
}

void CalendarPrefsDialog::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    rebuildTabIcons();

    const QColor opaqueMenuBg = spec.menuBg.isValid()
                                    ? QColor(spec.menuBg.red(), spec.menuBg.green(), spec.menuBg.blue(), 255)
                                    : (spec.dark ? QColor(38, 38, 42) : QColor(246, 246, 248));
    const QColor opaqueMenuText = spec.menuText.isValid()
                                      ? QColor(spec.menuText.red(), spec.menuText.green(), spec.menuText.blue(), 255)
                                      : (spec.dark ? QColor(235, 235, 240) : QColor(20, 20, 24));
    const QColor menuBorder = spec.menuBorder.isValid() ? spec.menuBorder : spec.divider;
    const QColor opaqueHiBg = spec.menuHighlightBg.isValid()
                                  ? QColor(spec.menuHighlightBg.red(), spec.menuHighlightBg.green(), spec.menuHighlightBg.blue(), 255)
                                  : (spec.accent.isValid() ? QColor(spec.accent.red(), spec.accent.green(), spec.accent.blue(), 255)
                                                           : (spec.dark ? QColor(10, 132, 255) : QColor(0, 122, 255)));
    const QColor opaqueHiText = spec.menuHighlightText.isValid()
                                    ? QColor(spec.menuHighlightText.red(), spec.menuHighlightText.green(), spec.menuHighlightText.blue(), 255)
                                    : QColor(255, 255, 255);

    setStyleSheet(QStringLiteral(
                      "QDialog { background: %1; color: %2; } "
                      "QCheckBox, QLabel { color: %2; background: transparent; } "
                      "QLineEdit { background: %3; color: %2; border: 1px solid %4; border-radius: %5px; padding: 3px 6px; } "
                      "QListWidget { background: %3; color: %2; border: 1px solid %4; border-radius: %5px; outline: none; } "
                      "QListWidget::item { padding: 6px; border-radius: 4px; } "
                      "QListWidget::item:selected { background: %10; color: %11; } "
                      "QFrame#calPrefsCard { background: %12; border: 1px solid %4; border-radius: 7px; } "
                      "QPushButton { background: %6; color: %2; border: 1px solid %7; border-radius: %5px; padding: 4px 10px; } "
                      "QPushButton:hover { background: %8; } "
                      "QComboBox { combobox-popup: 0; background: %6; color: %2; border: 1px solid %7; "
                      "border-radius: %5px; padding: 3px 8px; } "
                      "QComboBox QAbstractItemView { background-color: %9; color: %13; border: 1px solid %14; "
                      "border-radius: %15px; padding: 3px; outline: none; "
                      "selection-background-color: %10; selection-color: %11; } "
                      "QComboBox QAbstractItemView::item { background-color: %9; color: %13; "
                      "border-radius: 4px; padding: 4px 8px; min-height: 20px; } "
                      "QComboBox QAbstractItemView::item:selected, "
                      "QComboBox QAbstractItemView::item:hover { background-color: %10; color: %11; }")
                      .arg(spec.windowBg.name(QColor::HexArgb),
                           spec.textColor.name(QColor::HexArgb),
                           spec.contentBg.name(QColor::HexArgb),
                           spec.divider.name(QColor::HexArgb))
                      .arg(qMin(spec.controlRadius, 6))
                      .arg(spec.buttonBg.name(QColor::HexArgb),
                           spec.buttonBorder.name(QColor::HexArgb),
                           spec.buttonHover.name(QColor::HexArgb),
                           opaqueMenuBg.name(QColor::HexRgb),
                           opaqueHiBg.name(QColor::HexRgb),
                           opaqueHiText.name(QColor::HexRgb),
                           spec.altRowBg.name(QColor::HexArgb),
                           opaqueMenuText.name(QColor::HexRgb),
                           menuBorder.name(QColor::HexArgb))
                      .arg(spec.menuRadius));

    for (QComboBox* combo : m_allCombos)
    {
        if (combo && combo->view())
        {
            QPalette vp = combo->view()->palette();
            vp.setColor(QPalette::Base, opaqueMenuBg);
            vp.setColor(QPalette::Window, opaqueMenuBg);
            vp.setColor(QPalette::Text, opaqueMenuText);
            vp.setColor(QPalette::WindowText, opaqueMenuText);
            vp.setColor(QPalette::Highlight, opaqueHiBg);
            vp.setColor(QPalette::HighlightedText, opaqueHiText);
            combo->view()->setPalette(vp);
            combo->view()->setAutoFillBackground(true);
        }
    }

    m_tabStrip->setStyleSheet(QStringLiteral(
                                  "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2); "
                                  "border-bottom: 1px solid %3;")
                                  .arg(spec.toolbarTop.name(QColor::HexArgb),
                                       spec.toolbarBottom.name(QColor::HexArgb),
                                       spec.divider.name(QColor::HexArgb)));
    const QString tabBtnCss = QStringLiteral(
                                  "QToolButton { background: transparent; color: %1; border: none; "
                                  "border-radius: 6px; padding: 4px; font-size: 11px; } "
                                  "QToolButton:checked { background: %2; color: %3; } "
                                  "QToolButton:hover:!checked { background: %4; }")
                                  .arg(spec.textColor.name(QColor::HexArgb),
                                       spec.buttonActive.name(QColor::HexArgb),
                                       spec.darkActiveViewSegment ? QStringLiteral("#ffffff") : spec.textColor.name(QColor::HexArgb),
                                       spec.buttonHover.name(QColor::HexArgb));
    for (QToolButton* b : m_tabButtons)
    {
        b->setStyleSheet(tabBtnCss);
    }
}
