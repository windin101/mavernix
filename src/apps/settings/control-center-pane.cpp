#include "control-center-pane.hpp"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{
bool isBoolTrue(const Choices& choices, const QString& table, const QString& key, bool fallback)
{
    const QVariant v = choices.value(table, key);
    return v.isValid() ? v.toBool() : fallback;
}
} // namespace

ControlCenterPane::ControlCenterPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x58, 0x56, 0xd6), QStringLiteral("preferences-system"),
        word("control_center_title", "Control Center"),
        word("control_center_intro", "Choose which modules appear in Control Center and the menu bar."),
        nullptr, this));

    // --- Control Center Modules ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Control Center Modules")));
    auto* cc_card = new SettingsUI::SettingsCard(this);
    const struct ModDef
    {
        const char* id;
        const char* label;
    } ccMods[] = {
        {"display", "Display Brightness"},
        {"keyboard_brightness", "Keyboard Brightness"},
        {"sound", "Sound"},
        {"now_playing", "Now Playing"},
        {"quick_pills", "Bottom Quick Pills"},
    };
    const QStringList initialHidden =
        choices.value(QStringLiteral("control_center"), QStringLiteral("hidden_modules")).toStringList();
    for (const ModDef& m : ccMods)
    {
        const QString modId = QLatin1String(m.id);
        auto* sw = cc_card->addToggleRow(QLatin1String(m.label), !initialHidden.contains(modId));
        connect(sw, &QAbstractButton::toggled, this, [this, modId](bool shown) {
            QStringList next =
                this->choices.value(QStringLiteral("control_center"), QStringLiteral("hidden_modules")).toStringList();
            next.removeAll(modId);
            if (!shown)
            {
                next.append(modId);
            }
            this->choices.set(QStringLiteral("control_center"), QStringLiteral("hidden_modules"), next);
        });
    }
    root->addWidget(cc_card);

    // --- Menu Bar Modules ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Menu Bar Modules")));
    auto* mb_card = new SettingsUI::SettingsCard(this);
    const struct BarDef
    {
        const char* id;
        const char* label;
    } barMods[] = {
        {"network", "Wi-Fi"},
        {"bluetooth", "Bluetooth"},
        {"volume", "Sound"},
        {"battery", "Battery"},
        {"focus", "Focus"},
        {"now_playing", "Now Playing"},
        {"input_sources", "Input Sources"},
        {"search", "Spotlight"},
        {"control_center", "Control Center"},
        {"notifications", "Notification Center"},
    };
    const QStringList panelRight = choices.value(QStringLiteral("panel"), QStringLiteral("right")).toStringList();
    const QStringList panelHidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
    for (const BarDef& b : barMods)
    {
        const QString id = QLatin1String(b.id);
        const bool isShown = panelRight.contains(id) && !panelHidden.contains(id);
        auto* sw = mb_card->addToggleRow(QLatin1String(b.label), isShown);
        connect(sw, &QAbstractButton::toggled, this, [this, id](bool shown) {
            QStringList right = this->choices.value(QStringLiteral("panel"), QStringLiteral("right")).toStringList();
            QStringList hidden = this->choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
            hidden.removeAll(id);
            if (shown)
            {
                if (!right.contains(id))
                {
                    const int clockIdx = right.indexOf(QStringLiteral("clock"));
                    if (clockIdx >= 0)
                    {
                        right.insert(clockIdx, id);
                    }
                    else
                    {
                        right.append(id);
                    }
                    this->choices.set(QStringLiteral("panel"), QStringLiteral("right"), right);
                }
            }
            else
            {
                hidden.append(id);
            }
            this->choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), hidden);
        });
    }
    root->addWidget(mb_card);

    // --- Menu Bar Behavior ---
    root->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Menu Bar")));
    auto* bar_card = new SettingsUI::SettingsCard(this);

    auto* autohide = new QComboBox;
    autohide->setMaximumWidth(220);
    autohide->addItem(QStringLiteral("Never"), QStringLiteral("never"));
    autohide->addItem(QStringLiteral("In Full Screen Only"), QStringLiteral("fullscreen"));
    autohide->addItem(QStringLiteral("Always"), QStringLiteral("always"));
    const QString curAh = choices.value(QStringLiteral("panel"), QStringLiteral("auto_hide")).toString();
    autohide->setCurrentIndex(qMax(0, autohide->findData(curAh.isEmpty() ? QStringLiteral("never") : curAh)));
    connect(autohide, &QComboBox::activated, this, [this, autohide]() {
        this->choices.set(QStringLiteral("panel"), QStringLiteral("auto_hide"), autohide->currentData().toString());
    });
    bar_card->addRow(QStringLiteral("Automatically hide and show the menu bar"), autohide);

    auto* translucent = bar_card->addToggleRow(QStringLiteral("Translucent menu bar"),
        isBoolTrue(choices, QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"), false));
    connect(translucent, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"), on);
    });

    auto* blur_bar = bar_card->addToggleRow(QStringLiteral("Blur menu bar"),
        isBoolTrue(choices, QStringLiteral("blur"), QStringLiteral("menu_bar"), false));
    connect(blur_bar, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("blur"), QStringLiteral("menu_bar"), on);
    });

    auto* clock_nc = bar_card->addToggleRow(QStringLiteral("Click clock to open Notification Center"),
        isBoolTrue(choices, QStringLiteral("panel"), QStringLiteral("clock_opens_notifications"), false));
    connect(clock_nc, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("panel"), QStringLiteral("clock_opens_notifications"), on);
    });

    auto* clock_btn = new QPushButton(QStringLiteral("Clock Options…"));
    connect(clock_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("datetime")); });
    bar_card->addRow(QStringLiteral("Date & Time"), clock_btn);

    root->addWidget(bar_card);
    root->addStretch(1);
}
