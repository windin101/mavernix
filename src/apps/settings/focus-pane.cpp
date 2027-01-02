#include "focus-pane.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTime>
#include <QTimeEdit>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

FocusPane::FocusPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x58, 0x56, 0xd6), QStringLiteral("weather-clear-night"),
        word("focus_title", "Focus"),
        word("focus_intro", "Silence notifications with Do Not Disturb, Work, Personal, or Sleep modes."),
        nullptr, this));

    // --- Active Focus ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Active Focus")));
    auto* mode_card = new SettingsUI::SettingsCard(this);
    auto* mode_combo = new QComboBox;
    mode_combo->setMaximumWidth(220);
    mode_combo->addItem(QStringLiteral("Off"), QString());
    mode_combo->addItem(QStringLiteral("Do Not Disturb"), QStringLiteral("dnd"));
    mode_combo->addItem(QStringLiteral("Work"), QStringLiteral("work"));
    mode_combo->addItem(QStringLiteral("Personal"), QStringLiteral("personal"));
    mode_combo->addItem(QStringLiteral("Sleep"), QStringLiteral("sleep"));

    const bool dndOn = choices.value(QStringLiteral("notifications"), QStringLiteral("do_not_disturb")).toBool();
    const QString curMode = choices.value(QStringLiteral("notifications"), QStringLiteral("focus_mode")).toString();
    const QString initial = dndOn ? (curMode.isEmpty() ? QStringLiteral("dnd") : curMode) : QString();
    mode_combo->setCurrentIndex(qMax(0, mode_combo->findData(initial)));
    connect(mode_combo, &QComboBox::activated, this, [this, mode_combo]() {
        const QString val = mode_combo->currentData().toString();
        this->choices.set(QStringLiteral("notifications"), QStringLiteral("focus_mode"), val);
        this->choices.set(QStringLiteral("notifications"), QStringLiteral("do_not_disturb"), !val.isEmpty());
    });
    mode_card->addRow(QStringLiteral("Focus profile"), mode_combo);
    root->addWidget(mode_card);

    // --- Schedule ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Schedule")));
    auto* sched_card = new SettingsUI::SettingsCard(this);
    const QString fmt = QStringLiteral("HH:mm");
    const bool schedOn = choices.value(QStringLiteral("notifications"), QStringLiteral("dnd_schedule")).toBool();
    auto* sched_sw = sched_card->addToggleRow(QStringLiteral("Scheduled Focus"), schedOn);

    auto* from_edit = new QTimeEdit(QTime::fromString(
        choices.value(QStringLiteral("notifications"), QStringLiteral("dnd_from")).toString(), fmt));
    if (!from_edit->time().isValid()) from_edit->setTime(QTime(22, 0));
    from_edit->setDisplayFormat(fmt);

    auto* until_edit = new QTimeEdit(QTime::fromString(
        choices.value(QStringLiteral("notifications"), QStringLiteral("dnd_until")).toString(), fmt));
    if (!until_edit->time().isValid()) until_edit->setTime(QTime(7, 0));
    until_edit->setDisplayFormat(fmt);

    auto* hrs_host = new QWidget;
    auto* hrs_row = new QHBoxLayout(hrs_host);
    hrs_row->setContentsMargins(0, 0, 0, 0);
    hrs_row->setSpacing(6);
    hrs_row->addWidget(new QLabel(QStringLiteral("From")));
    hrs_row->addWidget(from_edit);
    hrs_row->addWidget(new QLabel(QStringLiteral("to")));
    hrs_row->addWidget(until_edit);
    auto* hrs_row_w = sched_card->addRow(QStringLiteral("Schedule hours"), hrs_host);
    hrs_row_w->setEnabled(schedOn);
    connect(sched_sw, &QAbstractButton::toggled, this, [this, hrs_row_w](bool on) {
        hrs_row_w->setEnabled(on);
        this->choices.set(QStringLiteral("notifications"), QStringLiteral("dnd_schedule"), on);
    });
    connect(from_edit, &QTimeEdit::timeChanged, this, [this, fmt](const QTime& t) {
        this->choices.set(QStringLiteral("notifications"), QStringLiteral("dnd_from"), t.toString(fmt));
    });
    connect(until_edit, &QTimeEdit::timeChanged, this, [this, fmt](const QTime& t) {
        this->choices.set(QStringLiteral("notifications"), QStringLiteral("dnd_until"), t.toString(fmt));
    });
    root->addWidget(sched_card);

    // --- Menu Bar & Alerts ---
    auto* extra_card = new SettingsUI::SettingsCard(this);
    const QStringList right = choices.value(QStringLiteral("panel"), QStringLiteral("right")).toStringList();
    const QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
    auto* show_bar = extra_card->addToggleRow(QStringLiteral("Show Focus in menu bar"),
        right.contains(QStringLiteral("focus")) && !hidden.contains(QStringLiteral("focus")));
    connect(show_bar, &QAbstractButton::toggled, this, [this](bool shown) {
        QStringList r = this->choices.value(QStringLiteral("panel"), QStringLiteral("right")).toStringList();
        QStringList h = this->choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
        h.removeAll(QStringLiteral("focus"));
        if (shown && !r.contains(QStringLiteral("focus")))
        {
            const int ci = r.indexOf(QStringLiteral("clock"));
            if (ci >= 0) r.insert(ci, QStringLiteral("focus"));
            else r.append(QStringLiteral("focus"));
            this->choices.set(QStringLiteral("panel"), QStringLiteral("right"), r);
        }
        else if (!shown)
        {
            h.append(QStringLiteral("focus"));
        }
        this->choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), h);
    });

    auto* notif_btn = new QPushButton(QStringLiteral("Notification Settings…"));
    connect(notif_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("notifications")); });
    extra_card->addRow(QStringLiteral("Notifications"), notif_btn);
    root->addWidget(extra_card);
    root->addStretch(1);
}
