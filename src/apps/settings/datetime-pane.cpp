#include "datetime-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRadialGradient>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>

#include "choices.hpp"
#include "clock-format.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

// Painted macOS-style analog clock face for the Date & Time tab.
class AnalogClockWidget : public QWidget
{
  public:
    explicit AnalogClockWidget(int size = 116, QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedSize(size, size);
    }

    void setTime(const QTime& t)
    {
        current = t;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const int side = qMin(width(), height());
        p.translate(width() / 2.0, height() / 2.0);
        p.scale(side / 116.0, side / 116.0);

        // Metallic outer bezel.
        QLinearGradient bezel(0, -56, 0, 56);
        bezel.setColorAt(0.0, QColor(0xe5, 0xe5, 0xea));
        bezel.setColorAt(0.5, QColor(0xb0, 0xb0, 0xb6));
        bezel.setColorAt(1.0, QColor(0x8e, 0x8e, 0x93));
        p.setPen(QPen(QColor(0, 0, 0, 70), 1.0));
        p.setBrush(bezel);
        p.drawEllipse(QPointF(0, 0), 54.0, 54.0);

        // Light clock face.
        QRadialGradient face(0, -14, 52);
        face.setColorAt(0.0, QColor(0xff, 0xff, 0xff));
        face.setColorAt(1.0, QColor(0xf2, 0xf2, 0xf5));
        p.setPen(QPen(QColor(0, 0, 0, 55), 0.8));
        p.setBrush(face);
        p.drawEllipse(QPointF(0, 0), 48.0, 48.0);

        // 12 hour tick marks.
        for (int i = 0; i < 12; i++)
        {
            p.save();
            p.rotate(i * 30.0);
            const bool cardinal = (i % 3 == 0);
            p.setPen(QPen(cardinal ? QColor(0x1c, 0x1c, 0x1e) : QColor(0x63, 0x63, 0x66),
                cardinal ? 2.4 : 1.4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(0, cardinal ? -42.5 : -43.0), QPointF(0, -37.0));
            p.restore();
        }

        const QTime t = current.isValid() ? current : QTime::currentTime();

        // Hour hand.
        p.save();
        p.rotate(30.0 * (t.hour() % 12 + t.minute() / 60.0));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x1c, 0x1c, 0x1e));
        p.drawRoundedRect(QRectF(-2.2, -26.0, 4.4, 30.0), 2.2, 2.2);
        p.restore();

        // Minute hand.
        p.save();
        p.rotate(6.0 * (t.minute() + t.second() / 60.0));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x1c, 0x1c, 0x1e));
        p.drawRoundedRect(QRectF(-1.6, -36.5, 3.2, 41.5), 1.6, 1.6);
        p.restore();

        // Second hand.
        p.save();
        p.rotate(6.0 * t.second());
        p.setPen(QPen(QColor(0xd7, 0x00, 0x15), 1.3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(0, 9.0), QPointF(0, -40.0));
        p.restore();

        // Center cap.
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x1c, 0x1c, 0x1e));
        p.drawEllipse(QPointF(0, 0), 3.4, 3.4);
        p.setBrush(QColor(0xd7, 0x00, 0x15));
        p.drawEllipse(QPointF(0, 0), 1.7, 1.7);
    }

  private:
    QTime current;
};

DateTimePane::DateTimePane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(12);

    outer->addWidget(SettingsUI::makeHeroBanner(QColor(0xff, 0x95, 0x00), QStringLiteral("preferences-system-time"),
        word("datetime_title", "Date & Time"),
        word("datetime_intro", "Configure automatic network time sync, time zone, and menu bar clock format."),
        nullptr, this));

    auto* seg = new SettingsUI::SegmentedControl(this);
    seg->addSegment(word("datetime_tab_system", "Date & Time"));
    seg->addSegment(word("datetime_tab_clock", "Clock"));
    outer->addWidget(seg);

    auto* stack = new QStackedWidget(this);
    outer->addWidget(stack);

    // --- Page 0: Date & Time ------------------------------------------------
    auto* system_page = new QWidget;
    auto* system_layout = new QVBoxLayout(system_page);
    system_layout->setContentsMargins(0, 0, 0, 0);
    system_layout->setSpacing(12);

    auto* clock_card = new SettingsUI::SettingsCard(system_page);
    auto* clock_host = new QWidget;
    auto* clock_row = new QHBoxLayout(clock_host);
    clock_row->setContentsMargins(0, 0, 0, 0);
    clock_row->setSpacing(20);

    auto* clock_col = new QVBoxLayout;
    clock_col->setSpacing(6);
    analog_clock = new AnalogClockWidget(104);
    clock_col->addWidget(analog_clock, 0, Qt::AlignHCenter);
    current_time_label = new QLabel;
    current_time_label->setWordWrap(true);
    current_time_label->setAlignment(Qt::AlignCenter);
    current_time_label->setMaximumWidth(150);
    QFont time_font = current_time_label->font();
    time_font.setBold(true);
    time_font = scaled_font(time_font, small_words_scale);
    current_time_label->setFont(time_font);
    clock_col->addWidget(current_time_label, 0, Qt::AlignHCenter);
    clock_row->addLayout(clock_col);

    auto* ntp_col = new QVBoxLayout;
    ntp_col->setSpacing(6);
    ntp_col->addStretch();
    auto* ntp_header = new QHBoxLayout;
    auto* ntp_title = new QLabel(word("datetime_auto", "Set date and time automatically"));
    QFont ntf = ntp_title->font();
    ntf.setBold(true);
    ntp_title->setFont(ntf);
    ntp_header->addWidget(ntp_title);
    ntp_header->addStretch();
    auto_time = new SettingsUI::ToggleSwitch(false);
    ntp_header->addWidget(auto_time);
    ntp_col->addLayout(ntp_header);

    ntp_status_label = new QLabel;
    ntp_status_label->setWordWrap(true);
    ntp_status_label->setFont(scaled_font(ntp_status_label->font(), small_words_scale));
    ntp_status_label->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    ntp_col->addWidget(ntp_status_label);
    ntp_col->addStretch();
    clock_row->addLayout(ntp_col, 1);

    clock_card->addCustomWidget(clock_host, 18, 16);
    system_layout->addWidget(clock_card);

    connect(auto_time, &QAbstractButton::toggled, this, [this](bool on) {
        problem_label->clear();
        auto_time->setEnabled(false);
        auto* proc = new QProcess(this);
        connect(proc, &QProcess::finished, this, [this, proc, on](int exitCode, QProcess::ExitStatus status) {
            proc->deleteLater();
            if (status != QProcess::NormalExit || exitCode != 0)
            {
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                problem_label->setText(err.isEmpty() ? QStringLiteral("Could not change automatic time setting.") : err);
                const QSignalBlocker blocker(auto_time);
                auto_time->setChecked(!on);
            }
            readSystemState();
        });
        proc->start(QStringLiteral("timedatectl"), {QStringLiteral("set-ntp"), on ? QStringLiteral("true") : QStringLiteral("false")});
    });

    system_layout->addWidget(SettingsUI::makeSectionHeading(word("datetime_timezone", "Time Zone")));
    auto* zone_card = new SettingsUI::SettingsCard(system_page);

    zone_filter = new QLineEdit;
    zone_filter->setPlaceholderText(word("datetime_zone_filter", "Filter time zones…"));
    zone_filter->setClearButtonEnabled(true);
    zone_filter->setFixedWidth(250);
    connect(zone_filter, &QLineEdit::textChanged, this, &DateTimePane::filterTimeZones);
    zone_card->addRow(word("datetime_zone_filter_label", "Search"), zone_filter);

    zone_combo = new QComboBox;
    zone_combo->setMinimumWidth(210);
    connect(zone_combo, &QComboBox::currentTextChanged, this, [this]() { updateSetZoneButton(); });

    set_zone_button = new QPushButton(word("datetime_set_zone", "Set Time Zone"));
    set_zone_button->setEnabled(false);
    connect(set_zone_button, &QPushButton::clicked, this, [this]() {
        const QString tz = zone_combo->currentText().trimmed();
        if (tz.isEmpty() || tz == system_timezone)
        {
            return;
        }
        problem_label->clear();
        set_zone_button->setEnabled(false);
        auto* proc = new QProcess(this);
        connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
            proc->deleteLater();
            if (status != QProcess::NormalExit || exitCode != 0)
            {
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                problem_label->setText(err.isEmpty() ? QStringLiteral("Could not change time zone.") : err);
            }
            readSystemState();
        });
        proc->start(QStringLiteral("timedatectl"), {QStringLiteral("set-timezone"), tz});
    });

    auto* zone_host = new QWidget;
    auto* zone_row = new QHBoxLayout(zone_host);
    zone_row->setContentsMargins(0, 0, 0, 0);
    zone_row->setSpacing(8);
    zone_row->addWidget(zone_combo);
    zone_row->addWidget(set_zone_button);
    zone_card->addRow(word("datetime_timezone", "Time zone"), zone_host);

    problem_label = new QLabel;
    problem_label->setWordWrap(true);
    problem_label->setFont(scaled_font(problem_label->font(), small_words_scale));
    system_layout->addWidget(zone_card);
    system_layout->addWidget(problem_label);
    stack->addWidget(system_page);

    // --- Page 1: Clock ------------------------------------------------------
    auto* clock_page = new QWidget;
    auto* clock_tab_layout = new QVBoxLayout(clock_page);
    clock_tab_layout->setContentsMargins(0, 0, 0, 0);
    clock_tab_layout->setSpacing(12);

    const bool isDark = SettingsUI::isDarkPalette(palette());
    auto* preview_card = new SettingsUI::SettingsCard(clock_page);
    auto* bar_strip = new QFrame;
    bar_strip->setFixedHeight(32);
    bar_strip->setStyleSheet(
        isDark ? QStringLiteral("QFrame { background: rgba(44,44,46,230); border: 1px solid rgba(255,255,255,34); border-radius: 6px; }")
               : QStringLiteral("QFrame { background: rgba(255,255,255,230); border: 1px solid rgba(0,0,0,28); border-radius: 6px; }"));
    auto* bar_layout = new QHBoxLayout(bar_strip);
    bar_layout->setContentsMargins(12, 0, 12, 0);
    bar_layout->setSpacing(10);

    auto* apple_dot = new QLabel(QStringLiteral("Menu Bar Preview"));
    apple_dot->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;")
                                 .arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    apple_dot->setFont(scaled_font(apple_dot->font(), small_words_scale));
    bar_layout->addWidget(apple_dot);
    bar_layout->addStretch();

    clock_preview = new QLabel;
    clock_preview->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;")
                                     .arg(SettingsUI::cssRgba(palette().color(QPalette::Text))));
    QFont preview_font = clock_preview->font();
    preview_font.setBold(true);
    clock_preview->setFont(preview_font);
    bar_layout->addWidget(clock_preview);

    preview_card->addCustomWidget(bar_strip, 14, 14);
    clock_tab_layout->addWidget(preview_card);

    auto* fmt_card = new SettingsUI::SettingsCard(clock_page);
    show_in_bar = fmt_card->addToggleRow(word("datetime_show_clock", "Show date and time in menu bar"), true);
    connect(show_in_bar, &QAbstractButton::toggled, this, [this](bool on) {
        QStringList hidden = this->choices.value(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
        hidden.removeAll(QStringLiteral("clock"));
        if (!on)
        {
            hidden.append(QStringLiteral("clock"));
        }
        this->choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), hidden);
    });

    use_24_hour = fmt_card->addToggleRow(word("datetime_24_hour", "Use a 24-hour clock"), false);
    show_seconds = fmt_card->addToggleRow(word("datetime_seconds", "Show the time with seconds"), false);
    show_day = fmt_card->addToggleRow(word("datetime_day_of_week", "Show the day of the week"), false);
    show_date = fmt_card->addToggleRow(word("datetime_date", "Show date"), false);

    for (SettingsUI::ToggleSwitch* sw : {use_24_hour, show_seconds, show_day, show_date})
    {
        connect(sw, &QAbstractButton::toggled, this, [this]() { writeClockFormat(); });
    }
    clock_tab_layout->addWidget(fmt_card);
    stack->addWidget(clock_page);

    const auto syncStackPolicy = [stack](int index) {
        stack->setCurrentIndex(index);
        for (int i = 0; i < stack->count(); ++i)
        {
            stack->widget(i)->setSizePolicy(
                QSizePolicy::Preferred, i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        }
        stack->updateGeometry();
    };
    connect(seg, &SettingsUI::SegmentedControl::currentChanged, this, syncStackPolicy);
    syncStackPolicy(0);

    loadTimeZones();
    readSystemState();
    updateClockFromChoices();
    updateLiveLabels();

    tick = new QTimer(this);
    tick->setInterval(1000);
    connect(tick, &QTimer::timeout, this, &DateTimePane::updateLiveLabels);
    tick->start();

    const QString choices_file = choices.userChoicesFile();
    watcher = new QFileSystemWatcher(this);
    watcher->addPath(QFileInfo(choices_file).absolutePath());
    auto follow = [this, choices_file]() {
        if (QFileInfo::exists(choices_file) && !watcher->files().contains(choices_file))
        {
            watcher->addPath(choices_file);
        }
        updateClockFromChoices();
    };
    follow();
    connect(watcher, &QFileSystemWatcher::fileChanged, this, follow);
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, follow);
}

void DateTimePane::readSystemState()
{
    QProcess proc;
    proc.start(QStringLiteral("timedatectl"), {QStringLiteral("show")});
    if (!proc.waitForFinished(3000) || proc.exitCode() != 0)
    {
        const QSignalBlocker blocker(auto_time);
        auto_time->setEnabled(false);
        ntp_status_label->setText(QStringLiteral("Automatic time sync is unavailable."));
        updateSetZoneButton();
        return;
    }

    QString can_ntp;
    QString ntp;
    QString synced;
    QString tz;
    for (const QString& line : QString::fromUtf8(proc.readAllStandardOutput()).split(QLatin1Char('\n')))
    {
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq < 0)
        {
            continue;
        }
        const QString key = line.left(eq);
        const QString val = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Timezone"))
        {
            tz = val;
        }
        else if (key == QLatin1String("CanNTP"))
        {
            can_ntp = val;
        }
        else if (key == QLatin1String("NTP"))
        {
            ntp = val;
        }
        else if (key == QLatin1String("NTPSynchronized"))
        {
            synced = val;
        }
    }

    system_timezone = tz;
    const QSignalBlocker auto_blocker(auto_time);
    const bool available = (can_ntp == QLatin1String("yes"));
    auto_time->setEnabled(available);
    auto_time->setChecked(ntp == QLatin1String("yes"));
    if (!available)
    {
        ntp_status_label->setText(QStringLiteral("Automatic time sync is unavailable."));
    }
    else if (synced == QLatin1String("yes"))
    {
        ntp_status_label->setText(QStringLiteral("Synchronized via NTP"));
    }
    else
    {
        ntp_status_label->setText(QStringLiteral("Not synchronized"));
    }

    if (!system_timezone.isEmpty())
    {
        const QSignalBlocker combo_blocker(zone_combo);
        const int idx = zone_combo->findText(system_timezone);
        if (idx >= 0)
        {
            zone_combo->setCurrentIndex(idx);
        }
    }
    updateSetZoneButton();
}

void DateTimePane::loadTimeZones()
{
    all_timezones.clear();
    QProcess proc;
    proc.start(QStringLiteral("timedatectl"), {QStringLiteral("list-timezones")});
    if (proc.waitForFinished(3000) && proc.exitCode() == 0)
    {
        for (const QString& line : QString::fromUtf8(proc.readAllStandardOutput()).split(QLatin1Char('\n')))
        {
            const QString trimmed = line.trimmed();
            if (!trimmed.isEmpty())
            {
                all_timezones.append(trimmed);
            }
        }
    }
    if (all_timezones.isEmpty())
    {
        for (const QByteArray& id : QTimeZone::availableTimeZoneIds())
        {
            all_timezones.append(QString::fromUtf8(id));
        }
    }
    filterTimeZones(QString());
}

void DateTimePane::filterTimeZones(const QString& text)
{
    const QString previous = zone_combo->currentText();
    const QString filter = text.trimmed();

    const QSignalBlocker blocker(zone_combo);
    zone_combo->clear();
    for (const QString& tz : all_timezones)
    {
        if (filter.isEmpty() || tz.contains(filter, Qt::CaseInsensitive))
        {
            zone_combo->addItem(tz);
        }
    }

    const int prev_idx = zone_combo->findText(previous);
    if (prev_idx >= 0)
    {
        zone_combo->setCurrentIndex(prev_idx);
    }
    else
    {
        const int sys_idx = zone_combo->findText(system_timezone);
        if (sys_idx >= 0)
        {
            zone_combo->setCurrentIndex(sys_idx);
        }
    }
    updateSetZoneButton();
}

void DateTimePane::updateSetZoneButton()
{
    const QString chosen = zone_combo->currentText().trimmed();
    set_zone_button->setEnabled(!chosen.isEmpty() && chosen != system_timezone);
}

void DateTimePane::updateLiveLabels()
{
    const QDateTime now = QDateTime::currentDateTime();
    if (analog_clock != nullptr)
    {
        analog_clock->setTime(now.time());
    }
    current_time_label->setText(QLocale().toString(now, QLocale::ShortFormat));
    clock_preview->setText(now.toString(clock_format.isEmpty() ? QStringLiteral("HH:mm") : clock_format));
}

void DateTimePane::updateClockFromChoices()
{
    const QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
    {
        const QSignalBlocker blocker(show_in_bar);
        show_in_bar->setChecked(!hidden.contains(QStringLiteral("clock")));
    }

    const QVariant fmt_val = choices.current(QStringLiteral("panel"), QStringLiteral("clock_format"));
    clock_format = fmt_val.isValid() ? fmt_val.toString() : QStringLiteral("HH:mm");
    const ClockFormatOptions opts = parse_clock_format(clock_format);

    const QSignalBlocker b24(use_24_hour);
    const QSignalBlocker bsec(show_seconds);
    const QSignalBlocker bday(show_day);
    const QSignalBlocker bdate(show_date);
    use_24_hour->setChecked(opts.use24Hour);
    show_seconds->setChecked(opts.showSeconds);
    show_day->setChecked(opts.showDayOfWeek);
    show_date->setChecked(opts.showDate);

    updateLiveLabels();
}

void DateTimePane::writeClockFormat()
{
    const ClockFormatOptions opts{
        use_24_hour->isChecked(),
        show_seconds->isChecked(),
        show_day->isChecked(),
        show_date->isChecked(),
    };
    clock_format = build_clock_format(opts);
    choices.set(QStringLiteral("panel"), QStringLiteral("clock_format"), clock_format);
    updateLiveLabels();
}
