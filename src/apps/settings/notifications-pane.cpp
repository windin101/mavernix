#include "notifications-pane.hpp"

#include <QCheckBox>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QSet>
#include <QSignalBlocker>
#include <QTimeEdit>

#include "choices.hpp"
#include "installed-applications.hpp"
#include "pane-parts.hpp"

static QIcon appIcon(const QString& icon)
{
    if (icon.startsWith(QLatin1Char('/')))
    {
        return QIcon(icon);
    }
    return QIcon::fromTheme(icon, QIcon::fromTheme(QStringLiteral("application-x-executable")));
}

static bool boolChoice(const Choices& choices, const QString& table, const QString& key, bool fallback)
{
    const QVariant v = choices.value(table, key);
    return v.isValid() ? v.toBool() : fallback;
}

static bool currentBoolChoice(const Choices& choices, const QString& table, const QString& key, bool fallback)
{
    const QVariant v = choices.current(table, key);
    return v.isValid() ? v.toBool() : fallback;
}

NotificationsPane::NotificationsPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    const QString table = QStringLiteral("notifications");
    const QString time_format = QStringLiteral("HH:mm");

    auto* form = new QFormLayout(this);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    form->setVerticalSpacing(14);

    // Do Not Disturb (manual toggle + optional overnight schedule).
    dnd_enabled = new QCheckBox(word("notifications_dnd", "Turn on Do Not Disturb"));
    dnd_enabled->setChecked(boolChoice(choices, table, QStringLiteral("do_not_disturb"), false));
    connect(dnd_enabled, &QCheckBox::toggled, this,
        [this, table](bool on) { this->choices.set(table, QStringLiteral("do_not_disturb"), on); });
    form->addRow(word("notifications_dnd_label", "Do Not Disturb:"),
        with_note(dnd_enabled,
            word("notifications_dnd_note",
                "Banners and alert sounds are silenced; notifications still appear in Notification Center.")));

    dnd_schedule = new QCheckBox(word("notifications_dnd_schedule", "Scheduled"));
    const auto timeBox = [&](const char* key, const char* fallback) {
        const QVariant raw = choices.value(table, QLatin1String(key));
        const QString text = raw.isValid() ? raw.toString() : QString::fromUtf8(fallback);
        auto* box = new QTimeEdit(QTime::fromString(text, time_format));
        box->setDisplayFormat(time_format);
        if (!box->time().isValid())
        {
            box->setTime(QTime::fromString(QString::fromUtf8(fallback), time_format));
        }
        return box;
    };
    dnd_from = timeBox("dnd_from", "22:00");
    dnd_until = timeBox("dnd_until", "07:00");

    auto* schedule_row = new QHBoxLayout;
    schedule_row->setSpacing(6);
    schedule_row->addWidget(dnd_schedule);
    schedule_row->addWidget(new QLabel(word("notifications_dnd_from", "from")));
    schedule_row->addWidget(dnd_from);
    schedule_row->addWidget(new QLabel(word("notifications_dnd_until", "until")));
    schedule_row->addWidget(dnd_until);
    schedule_row->addStretch();

    const bool scheduled = boolChoice(choices, table, QStringLiteral("dnd_schedule"), false);
    dnd_schedule->setChecked(scheduled);
    dnd_from->setEnabled(scheduled);
    dnd_until->setEnabled(scheduled);

    connect(dnd_schedule, &QCheckBox::toggled, this, [this, table, time_format](bool on) {
        dnd_from->setEnabled(on);
        dnd_until->setEnabled(on);
        if (on)
        {
            this->choices.set(table, QStringLiteral("dnd_from"), dnd_from->time().toString(time_format));
            this->choices.set(table, QStringLiteral("dnd_until"), dnd_until->time().toString(time_format));
        }
        this->choices.set(table, QStringLiteral("dnd_schedule"), on);
    });
    connect(dnd_from, &QTimeEdit::timeChanged, this, [this, table, time_format](const QTime& time) {
        this->choices.set(table, QStringLiteral("dnd_from"), time.toString(time_format));
    });
    connect(dnd_until, &QTimeEdit::timeChanged, this, [this, table, time_format](const QTime& time) {
        this->choices.set(table, QStringLiteral("dnd_until"), time.toString(time_format));
    });
    form->addRow(QString(), schedule_row);

    // Banners & Sounds.
    const QVariant chosen_seconds = choices.value(table, QStringLiteral("banner_seconds"));
    auto* banner_time = stops_slider(
        {2, 3, 4, 5, 7, 10, 15, 20}, chosen_seconds.isValid() ? chosen_seconds.toDouble() : 5, [this, table](double v) {
        this->choices.set(table, QStringLiteral("banner_seconds"), qRound(v));
    });
    form->addRow(word("banner_time", "Notification banners stay:"),
        with_end_words(banner_time, word("banner_time_short", "Briefly"), word("banner_time_long", "Long")));

    play_sound = new QCheckBox(word("notifications_sound", "Play sound for notifications"));
    play_sound->setChecked(boolChoice(choices, table, QStringLiteral("sound"), true));
    connect(play_sound, &QCheckBox::toggled, this,
        [this, table](bool on) { this->choices.set(table, QStringLiteral("sound"), on); });
    form->addRow(QString(), play_sound);

    // Muted Applications list.
    muted_list = new QListWidget;
    muted_list->setFixedSize(320, 160);
    muted_list->setUniformItemSizes(true);

    const QStringList muted = choices.value(table, QStringLiteral("muted_apps")).toStringList();
    QSet<QString> muted_set(muted.begin(), muted.end());
    QSet<QString> added_names;

    for (const InstalledApplication& app : installed_applications())
    {
        if (added_names.contains(app.name))
        {
            continue;
        }
        added_names.insert(app.name);
        auto* item = new QListWidgetItem(appIcon(app.icon), app.name, muted_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(muted_set.contains(app.name) ? Qt::Checked : Qt::Unchecked);
    }
    for (const QString& name : muted)
    {
        if (!added_names.contains(name))
        {
            added_names.insert(name);
            auto* item = new QListWidgetItem(
                QIcon::fromTheme(QStringLiteral("application-x-executable")), name, muted_list);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
        }
    }

    connect(muted_list, &QListWidget::itemChanged, this, [this, table](QListWidgetItem*) {
        QStringList next_muted;
        for (int i = 0; i < muted_list->count(); i++)
        {
            QListWidgetItem* item = muted_list->item(i);
            if (item->checkState() == Qt::Checked)
            {
                next_muted.append(item->text());
            }
        }
        next_muted.sort(Qt::CaseInsensitive);
        this->choices.set(table, QStringLiteral("muted_apps"), next_muted);
    });
    form->addRow(word("notifications_muted_apps", "Muted applications:"), muted_list);

    // Watch the user choices file so DND toggles in the top bar or
    // Notification Center reflect immediately.
    const QString choices_file = choices.userChoicesFile();
    watcher = new QFileSystemWatcher(this);
    watcher->addPath(QFileInfo(choices_file).absolutePath());
    auto follow = [this, choices_file]() {
        if (QFileInfo::exists(choices_file) && !watcher->files().contains(choices_file))
        {
            watcher->addPath(choices_file);
        }
        showCurrent();
    };
    follow();
    connect(watcher, &QFileSystemWatcher::fileChanged, this, follow);
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, follow);
}

void NotificationsPane::showCurrent()
{
    const QSignalBlocker dnd_blocker(dnd_enabled);
    const QSignalBlocker sched_blocker(dnd_schedule);
    const QSignalBlocker from_blocker(dnd_from);
    const QSignalBlocker until_blocker(dnd_until);
    const QSignalBlocker sound_blocker(play_sound);
    const QSignalBlocker list_blocker(muted_list);

    const QString table = QStringLiteral("notifications");
    const QString time_format = QStringLiteral("HH:mm");

    dnd_enabled->setChecked(currentBoolChoice(choices, table, QStringLiteral("do_not_disturb"), false));
    const bool scheduled = currentBoolChoice(choices, table, QStringLiteral("dnd_schedule"), false);
    dnd_schedule->setChecked(scheduled);
    dnd_from->setEnabled(scheduled);
    dnd_until->setEnabled(scheduled);

    const QVariant from_val = choices.current(table, QStringLiteral("dnd_from"));
    if (from_val.isValid())
    {
        const QTime t = QTime::fromString(from_val.toString(), time_format);
        if (t.isValid())
        {
            dnd_from->setTime(t);
        }
    }
    const QVariant until_val = choices.current(table, QStringLiteral("dnd_until"));
    if (until_val.isValid())
    {
        const QTime t = QTime::fromString(until_val.toString(), time_format);
        if (t.isValid())
        {
            dnd_until->setTime(t);
        }
    }

    play_sound->setChecked(currentBoolChoice(choices, table, QStringLiteral("sound"), true));

    const QVariant muted_val = choices.current(table, QStringLiteral("muted_apps"));
    const QStringList muted = muted_val.isValid() ? muted_val.toStringList() : QStringList();
    QSet<QString> muted_set(muted.begin(), muted.end());
    for (int i = 0; i < muted_list->count(); i++)
    {
        QListWidgetItem* item = muted_list->item(i);
        item->setCheckState(muted_set.contains(item->text()) ? Qt::Checked : Qt::Unchecked);
    }
}
