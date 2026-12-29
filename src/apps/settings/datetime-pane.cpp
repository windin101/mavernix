#include "datetime-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>

#include "choices.hpp"
#include "clock-format.hpp"
#include "pane-parts.hpp"

DateTimePane::DateTimePane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* tabs = new QTabWidget;
    outer->addWidget(tabs);

    // --- Tab 1: Date & Time -------------------------------------------------
    auto* system_tab = new QWidget;
    auto* system_form = new QFormLayout(system_tab);
    system_form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    system_form->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    system_form->setVerticalSpacing(14);
    system_form->setContentsMargins(20, 20, 20, 20);

    current_time_label = new QLabel;
    QFont time_font = current_time_label->font();
    time_font.setBold(true);
    current_time_label->setFont(time_font);
    system_form->addRow(word("datetime_current", "Current time:"), current_time_label);

    auto_time = new QCheckBox(word("datetime_auto", "Set date and time automatically"));
    ntp_status_label = new QLabel;
    ntp_status_label->setFont(scaled_font(ntp_status_label->font(), 0.85));
    ntp_status_label->setEnabled(false);

    auto* ntp_group = new QWidget;
    auto* ntp_rows = new QVBoxLayout(ntp_group);
    ntp_rows->setContentsMargins(0, 0, 0, 0);
    ntp_rows->setSpacing(2);
    ntp_rows->addWidget(auto_time, 0, Qt::AlignLeft);
    ntp_status_label->setContentsMargins(22, 0, 0, 0);
    ntp_rows->addWidget(ntp_status_label, 0, Qt::AlignLeft);
    system_form->addRow(QString(), ntp_group);

    connect(auto_time, &QCheckBox::toggled, this, [this](bool on) {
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

    zone_filter = new QLineEdit;
    zone_filter->setPlaceholderText(word("datetime_zone_filter", "Filter time zones…"));
    zone_filter->setClearButtonEnabled(true);
    zone_filter->setMinimumWidth(260);
    connect(zone_filter, &QLineEdit::textChanged, this, &DateTimePane::filterTimeZones);
    system_form->addRow(word("datetime_timezone", "Time zone:"), zone_filter);

    zone_combo = new QComboBox;
    zone_combo->setMinimumWidth(260);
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

    auto* zone_row = new QHBoxLayout;
    zone_row->addWidget(zone_combo);
    zone_row->addWidget(set_zone_button);
    zone_row->addStretch();
    system_form->addRow(QString(), zone_row);

    problem_label = new QLabel;
    problem_label->setWordWrap(true);
    system_form->addRow(QString(), problem_label);

    tabs->addTab(system_tab, word("datetime_tab_system", "Date & Time"));

    // --- Tab 2: Clock -------------------------------------------------------
    auto* clock_tab = new QWidget;
    auto* clock_form = new QFormLayout(clock_tab);
    clock_form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    clock_form->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    clock_form->setVerticalSpacing(12);
    clock_form->setContentsMargins(20, 20, 20, 20);

    clock_preview = new QLabel;
    QFont preview_font = clock_preview->font();
    preview_font.setBold(true);
    clock_preview->setFont(preview_font);
    clock_form->addRow(word("datetime_clock_preview", "Preview:"), clock_preview);

    show_in_bar = new QCheckBox(word("datetime_show_clock", "Show date and time in menu bar"));
    connect(show_in_bar, &QCheckBox::toggled, this, [this](bool on) {
        QStringList hidden = this->choices.value(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
        hidden.removeAll(QStringLiteral("clock"));
        if (!on)
        {
            hidden.append(QStringLiteral("clock"));
        }
        this->choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), hidden);
    });
    clock_form->addRow(QString(), show_in_bar);

    use_24_hour = new QCheckBox(word("datetime_24_hour", "Use a 24-hour clock"));
    show_seconds = new QCheckBox(word("datetime_seconds", "Show the time with seconds"));
    show_day = new QCheckBox(word("datetime_day_of_week", "Show the day of the week"));
    show_date = new QCheckBox(word("datetime_date", "Show date"));

    for (QCheckBox* box : {use_24_hour, show_seconds, show_day, show_date})
    {
        connect(box, &QCheckBox::toggled, this, [this]() { writeClockFormat(); });
        clock_form->addRow(QString(), box);
    }

    tabs->addTab(clock_tab, word("datetime_tab_clock", "Clock"));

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
    current_time_label->setText(QLocale().toString(now, QLocale::LongFormat));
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
