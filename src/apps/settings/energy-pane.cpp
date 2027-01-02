#include "energy-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

// In minutes; "never" comes after them.
static const int stop_minutes[] = {1, 3, 5, 10, 15, 20, 25, 30, 45, 60, 75, 90, 105, 120, 180};
static const int seconds_per_minute = 60;
static const int minutes_per_hour = 60;
// Wide enough that neighbouring stops are easy to tell apart, narrow
// enough that the longer label and the longest time fit beside it.
static const int slider_width_px = 260;
// How long after the last step made with the keys the times are written.
// Each write of [idle] makes the session rewrite the compositor's config,
// so holding an arrow key must not write at every stop.
static const int write_delay_ms = 500;
EnergyPane::EnergyPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [this](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    write_later = new QTimer(this);
    write_later->setSingleShot(true);
    write_later->setInterval(write_delay_ms);
    connect(write_later, &QTimer::timeout, this, &EnergyPane::write);

    for (const int minutes : stop_minutes)
    {
        stops.append(minutes * seconds_per_minute);
    }
    stops.append(0);

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x34, 0xc7, 0x59),
        QStringLiteral("preferences-system-power-management"), word("energy_title", "Energy Saver"),
        word("energy_intro", "Control when the display turns off, when your computer sleeps, and screen locking."),
        nullptr, this));

    // --- Section: Idle & Lock -----------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("energy_idle_heading", "Idle & Lock")));
    idle_card = new SettingsUI::SettingsCard(this);

    QWidget* screen_off_ctrl = timeSlider(QStringLiteral("screen_off_after_seconds"), screen_off);
    QWidget* sleep_ctrl = timeSlider(QStringLiteral("sleep_after_seconds"), sleep);
    idle_card->addRow(word("energy_screen_off", "Switch screen off after"), screen_off_ctrl);
    idle_card->addRow(word("energy_sleep", "Put computer to sleep after"), sleep_ctrl);

    const bool initial_lock = choices.value(QStringLiteral("idle"), QStringLiteral("lock_before_sleep")).toBool() ||
                              choices.value(QStringLiteral("idle"), QStringLiteral("lock_after_seconds")).toInt() > 0;
    locks = idle_card->addToggleRow(
        word("energy_lock", "Lock screen when off and before sleep"), initial_lock, word("energy_lock_note", ""));

    // The screen switches off no later than the computer sleeps: moving one
    // slider past the other takes the other along. "Never" is the last stop.
    connect(sleep, &QSlider::valueChanged, this, [this](int stop) {
        if (screen_off->value() > stop)
        {
            screen_off->setValue(stop);
        }
    });
    connect(screen_off, &QSlider::valueChanged, this, [this](int stop) {
        if (sleep->value() < stop)
        {
            sleep->setValue(stop);
        }
    });
    if (screen_off->value() > sleep->value())
    {
        screen_off->setValue(sleep->value());
    }
    connect(locks, &QAbstractButton::toggled, this, [this]() { write(); });

    lock_note = new QLabel;
    lock_note->setWordWrap(true);
    lock_note->setFont(scaled_font(lock_note->font(), small_words_scale));
    lock_note->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    lock_note_row = idle_card->addCustomWidget(lock_note, 16, 10);

    connect(screen_off, &QSlider::valueChanged, this, &EnergyPane::showLockNote);
    connect(sleep, &QSlider::valueChanged, this, &EnergyPane::showLockNote);
    connect(locks, &QAbstractButton::toggled, this, &EnergyPane::showLockNote);
    showLockNote();
    root->addWidget(idle_card);

    // --- Section: Lid Action (shown only when UPower reports a lid) ---------
    auto* lid_heading = SettingsUI::makeSectionHeading(word("energy_lid_heading", "Lid Action"));
    auto* lid_card = new SettingsUI::SettingsCard(this);

    auto* lid = new QComboBox;
    lid->addItem(word("energy_lid_sleep", "Sleep"), QStringLiteral("sleep"));
    lid->addItem(word("energy_lid_lock", "Lock the screen"), QStringLiteral("lock"));
    lid->addItem(word("energy_lid_nothing", "Do nothing"), QStringLiteral("nothing"));
    const QString chosen = choices.value(QStringLiteral("power"), QStringLiteral("lid_closed")).toString();
    lid->setCurrentIndex(qMax(0, lid->findData(chosen)));
    connect(lid, &QComboBox::activated, this, [this, lid]() {
        this->choices.set(QStringLiteral("power"), QStringLiteral("lid_closed"), lid->currentData());
    });
    lid_card->addRow(word("energy_lid", "When the lid is closed"), lid);

    auto* lid_off = lid_card->addToggleRow(
        word("energy_lid_screen_off",
            "Turn off the built-in screen while the lid is closed and another screen is connected"),
        choices.value(QStringLiteral("power"), QStringLiteral("lid_turns_off_screen")).toBool());
    connect(lid_off, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("power"), QStringLiteral("lid_turns_off_screen"), on);
    });

    lid_heading->setVisible(false);
    lid_card->setVisible(false);
    root->addWidget(lid_heading);
    root->addWidget(lid_card);

    // --- Section: Screen Saver & Lock Screen --------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("energy_screensaver_heading", "Screen Saver & Lock Screen")));
    auto* ss_card = new SettingsUI::SettingsCard(this);

    auto* ss_after = new QComboBox;
    const QList<QPair<QString, int>> ss_stops = {
        {QStringLiteral("Never"), 0},
        {QStringLiteral("1 minute"), 60},
        {QStringLiteral("2 minutes"), 120},
        {QStringLiteral("5 minutes"), 300},
        {QStringLiteral("10 minutes"), 600},
        {QStringLiteral("15 minutes"), 900},
        {QStringLiteral("20 minutes"), 1200},
        {QStringLiteral("30 minutes"), 1800},
    };
    for (const auto& pair : ss_stops)
    {
        ss_after->addItem(pair.first, pair.second);
    }
    const int cur_ss = choices.value(QStringLiteral("idle"), QStringLiteral("screensaver_after_seconds")).toInt();
    const int ss_idx = ss_after->findData(cur_ss);
    ss_after->setCurrentIndex(ss_idx >= 0 ? ss_idx : 0);
    connect(ss_after, &QComboBox::activated, this, [this, ss_after]() {
        this->choices.set(QStringLiteral("idle"), QStringLiteral("screensaver_after_seconds"), ss_after->currentData());
    });
    ss_card->addRow(word("energy_screensaver_after", "Start Screen Saver after"), ss_after);

    auto* ss_style = new QComboBox;
    ss_style->addItem(QStringLiteral("Luminous Ribbons"), QStringLiteral("ribbons"));
    ss_style->addItem(QStringLiteral("Minimal Clock"), QStringLiteral("clock"));
    ss_style->addItem(QStringLiteral("Photo Slideshow"), QStringLiteral("slideshow"));
    const QString cur_style = choices.value(QStringLiteral("idle"), QStringLiteral("screensaver_style")).toString();
    const int style_idx = ss_style->findData(cur_style);
    ss_style->setCurrentIndex(style_idx >= 0 ? style_idx : 0);
    connect(ss_style, &QComboBox::activated, this, [this, ss_style]() {
        this->choices.set(QStringLiteral("idle"), QStringLiteral("screensaver_style"), ss_style->currentData());
    });
    auto* ss_preview_btn = new QPushButton(QStringLiteral("Preview"));
    connect(ss_preview_btn, &QPushButton::clicked, this, []() {
        QString shell_dir = QStringLiteral(MAVERNIX_SHELL_DIR);
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/share/mavernix/shell");
        }
        if (!QFileInfo::exists(shell_dir))
        {
            shell_dir = QStringLiteral("/usr/local/share/mavernix/shell");
        }
        QProcess::startDetached(QStringLiteral("qs"),
            {QStringLiteral("-p"), shell_dir, QStringLiteral("ipc"), QStringLiteral("call"),
             QStringLiteral("shell"), QStringLiteral("run"), QStringLiteral("screensaver")});
    });
    auto* style_host = new QWidget;
    auto* style_row = new QHBoxLayout(style_host);
    style_row->setContentsMargins(0, 0, 0, 0);
    style_row->setSpacing(8);
    style_row->addWidget(ss_style);
    style_row->addWidget(ss_preview_btn);
    ss_card->addRow(word("energy_screensaver_style", "Screen Saver style"), style_host);

    auto* lock_layout = new QComboBox;
    lock_layout->addItem(QStringLiteral("Theme Default"), QString());
    lock_layout->addItem(QStringLiteral("Modern Top Clock"), QStringLiteral("top_clock"));
    lock_layout->addItem(QStringLiteral("Classic Center Card"), QStringLiteral("center_card"));
    const QVariant cur_lock = choices.current(QStringLiteral("lock"), QStringLiteral("layout"));
    const int lock_idx = lock_layout->findData(cur_lock.isValid() ? cur_lock.toString() : QString());
    lock_layout->setCurrentIndex(lock_idx >= 0 ? lock_idx : 0);
    connect(lock_layout, &QComboBox::activated, this, [this, lock_layout]() {
        const QString val = lock_layout->currentData().toString();
        if (val.isEmpty())
        {
            const QList<Choices::Key> keys = {{QStringLiteral("lock"), QStringLiteral("layout")}};
            this->choices.remove(keys);
        }
        else
        {
            this->choices.set(QStringLiteral("lock"), QStringLiteral("layout"), val);
        }
    });
    ss_card->addRow(word("energy_lock_layout", "Lock Screen layout"), lock_layout);

    root->addWidget(ss_card);

    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UPower"),
        QStringLiteral("/org/freedesktop/UPower"), QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    ask << QStringLiteral("org.freedesktop.UPower") << QStringLiteral("LidIsPresent");
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [lid_heading, lid_card](QDBusPendingCallWatcher* finished) {
        const QDBusPendingReply<QDBusVariant> reply = *finished;
        finished->deleteLater();
        const bool has_lid = !reply.isError() && reply.value().variant().toBool();
        lid_heading->setVisible(has_lid);
        lid_card->setVisible(has_lid);
    });
}

QWidget* EnergyPane::timeSlider(const QString& key, QSlider*& slider)
{
    const int chosen_seconds = choices.value(QStringLiteral("idle"), key).toInt();

    // The nearest stop: the config may name a time between two.
    int nearest = stops.size() - 1;
    if (chosen_seconds > 0)
    {
        nearest = 0;
        for (int stop = 0; stop < stops.size() - 1; stop++)
        {
            if (qAbs(stops[stop] - chosen_seconds) < qAbs(stops[nearest] - chosen_seconds))
            {
                nearest = stop;
            }
        }
    }

    slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, stops.size() - 1);
    slider->setPageStep(1);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setTickInterval(1);
    slider->setFixedWidth(slider_width_px);
    slider->setValue(nearest);
    auto* time = new QLabel(written(stops[nearest]));
    time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // As wide as the longest time, so the form does not shift as it changes.
    int widest_px = 0;
    for (const int seconds : stops)
    {
        widest_px = qMax(widest_px, time->fontMetrics().horizontalAdvance(written(seconds)));
    }
    time->setMinimumWidth(widest_px);

    // While the slider is dragged only the time beside it follows; the
    // times are written when it is let go.
    connect(slider, &QSlider::valueChanged, this, [this, time](int stop) {
        time->setText(written(stops[stop]));
        // Either slider: the other one moves along while one is dragged.
        if (!screen_off->isSliderDown() && !sleep->isSliderDown())
        {
            write_later->start();
        }
    });
    connect(slider, &QSlider::sliderReleased, this, [this]() {
        write_later->stop();
        write();
    });

    auto* host = new QWidget;
    auto* row = new QHBoxLayout(host);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addWidget(slider);
    row->addWidget(time);
    return host;
}

EnergyPane::~EnergyPane()
{
    // A step made just before the window closed.
    if (write_later->isActive())
    {
        write();
    }
}

void EnergyPane::write()
{
    const int screen_off_seconds = stops[screen_off->value()];
    choices.set(QStringLiteral("idle"), QStringLiteral("sleep_after_seconds"), stops[sleep->value()]);
    choices.set(QStringLiteral("idle"), QStringLiteral("screen_off_after_seconds"), screen_off_seconds);
    choices.set(
        QStringLiteral("idle"), QStringLiteral("lock_after_seconds"), locks->isChecked() ? screen_off_seconds : 0);
    choices.set(QStringLiteral("idle"), QStringLiteral("lock_before_sleep"), locks->isChecked());
}

QString EnergyPane::written(int seconds) const
{
    const auto word = [this](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    if (seconds <= 0)
    {
        return word("energy_never", "Never");
    }

    const int minutes = seconds / seconds_per_minute;
    const int hours = minutes / minutes_per_hour;
    const int minutes_left = minutes % minutes_per_hour;

    QStringList parts;
    if (hours == 1)
    {
        parts << word("energy_hour", "%1 hour").arg(hours);
    }
    else if (hours > 1)
    {
        parts << word("energy_hours", "%1 hours").arg(hours);
    }
    if (minutes_left == 1)
    {
        parts << word("energy_minute", "%1 minute").arg(minutes_left);
    }
    else if (minutes_left > 1)
    {
        parts << word("energy_minutes", "%1 minutes").arg(minutes_left);
    }

    return parts.join(QLatin1Char(' '));
}

void EnergyPane::showLockNote()
{
    // "Never" is the last stop of both sliders.
    const int never = stops.size() - 1;
    const bool never_idle = screen_off->value() == never && sleep->value() == never;
    const QString warning =
        words
            .value(QStringLiteral("energy_lock_never"),
                QStringLiteral(
                    "The screen never switches off and the computer never sleeps, so it won't lock by itself. "
                    "Lock it any time from the menu bar."))
            .toString();
    lock_note->setText(warning);
    if (idle_card != nullptr && lock_note_row != nullptr)
    {
        idle_card->setRowVisible(lock_note_row, locks->isChecked() && never_idle);
    }
}
