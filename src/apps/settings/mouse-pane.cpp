#include "mouse-pane.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QRadioButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <iterator>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

// Rewrites the compositor's settings from the config and the user's choices
// (on the path from src/session/start-desktop); the compositor follows at once.
static const QString reconfigure_command = QStringLiteral("mavernix-reconfigure");

// The compositor's pointer speed runs from -1 to 1; the slider has this many
// stops to each side of the middle.
static const int speed_steps = 5;
// The wheel's speed is a factor; 1 is unchanged.
static const double scroll_stops[] = {0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 2.5, 3.0};
static const int scroll_stop_count = int(std::size(scroll_stops));
static const int slider_width_px = 200;
// Each write rewrites the compositor's config, so holding an arrow key on
// a slider writes once it is let go.
static const int write_delay_ms = 500;

static int nearest_scroll_stop(double factor)
{
    int nearest = 0;
    for (int stop = 1; stop < scroll_stop_count; stop++)
    {
        if (std::abs(scroll_stops[stop] - factor) < std::abs(scroll_stops[nearest] - factor))
        {
            nearest = stop;
        }
    }
    return nearest;
}

MousePane::MousePane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };
    slow_word = word("mouse_speed_slow", "Slow");
    fast_word = word("mouse_speed_fast", "Fast");
    const QString table = QStringLiteral("input");

    write_later = new QTimer(this);
    write_later->setSingleShot(true);
    write_later->setInterval(write_delay_ms);
    connect(write_later, &QTimer::timeout, this, &MousePane::writeSliders);

    setFixedWidth(intro_width_px);
    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(12);

    rows->addWidget(SettingsUI::makeHeroBanner(QColor(0x63, 0x63, 0x66), QStringLiteral("input-mouse"),
        word("mouse_title", "Mouse"),
        word("mouse_intro", "Adjust pointer tracking, scroll direction and speed, and button behavior."), nullptr,
        this));

    // --- Section: Tracking & Scrolling --------------------------------------
    rows->addWidget(SettingsUI::makeSectionHeading(word("mouse_tracking_heading", "Tracking & Scrolling")));
    auto* tracking_card = new SettingsUI::SettingsCard(this);

    const QVariant chosen_scroll = choices.value(table, QStringLiteral("mouse_scroll_speed"));
    auto* speed_row = speedSlider(speed, 2 * speed_steps + 1,
        speed_steps + qRound(choices.value(table, QStringLiteral("mouse_speed")).toDouble() * speed_steps));
    auto* scrolling_row = speedSlider(
        scrolling, scroll_stop_count, nearest_scroll_stop(chosen_scroll.isValid() ? chosen_scroll.toDouble() : 1.0));
    tracking_card->addRow(word("mouse_speed", "Tracking speed"), speed_row);
    tracking_card->addRow(word("mouse_scroll_speed", "Scrolling speed"), scrolling_row);

    auto* natural = tracking_card->addToggleRow(word("mouse_natural_scroll", "Natural scrolling"),
        choices.value(table, QStringLiteral("mouse_natural_scroll")).toBool(),
        word("mouse_natural_scroll_note", "The page moves the way you turn the wheel, as on a touchscreen."));
    connect(natural, &QAbstractButton::toggled, this,
        [this](bool on) { change(QStringLiteral("mouse_natural_scroll"), on); });

    const QVariant accelerated = choices.value(table, QStringLiteral("mouse_acceleration"));
    auto* acceleration = tracking_card->addToggleRow(word("mouse_acceleration", "Pointer acceleration"),
        !accelerated.isValid() || accelerated.toBool(),
        word("mouse_acceleration_note",
            "Faster movements move the pointer further, so you can cross the screen quickly."));
    connect(acceleration, &QAbstractButton::toggled, this,
        [this](bool on) { change(QStringLiteral("mouse_acceleration"), on); });
    rows->addWidget(tracking_card);

    // --- Section: Buttons & Pointer -----------------------------------------
    rows->addWidget(SettingsUI::makeSectionHeading(word("mouse_buttons_heading", "Buttons & Pointer")));
    auto* buttons_card = new SettingsUI::SettingsCard(this);

    auto* primary_seg = new SettingsUI::SegmentedControl;
    primary_seg->setFixedWidth(180);
    primary_seg->addSegment(word("mouse_primary_left", "Left"));
    primary_seg->addSegment(word("mouse_primary_right", "Right"));
    primary_seg->setCurrentIndex(choices.value(table, QStringLiteral("left_handed")).toBool() ? 1 : 0);
    connect(primary_seg, &SettingsUI::SegmentedControl::currentChanged, this,
        [this](int idx) { change(QStringLiteral("left_handed"), idx == 1); });
    buttons_card->addRow(word("mouse_primary", "Primary mouse button"), primary_seg);

    const QVariant pastes = choices.value(table, QStringLiteral("middle_click_paste"));
    auto* middle_paste = buttons_card->addToggleRow(
        word("mouse_middle_click_paste", "Middle-click paste"), !pastes.isValid() || pastes.toBool(),
        word("mouse_middle_click_paste_note",
            "A middle click pastes the last selected text, after you log in again."));
    connect(middle_paste, &QAbstractButton::toggled, this,
        [this](bool on) { change(QStringLiteral("middle_click_paste"), on); });

    auto* shake = buttons_card->addToggleRow(word("mouse_shake_to_find", "Shake pointer to locate"),
        choices.value(table, QStringLiteral("shake_to_find")).toBool(),
        word("mouse_shake_to_find_note",
            "Shaking the mouse quickly makes the pointer grow for a moment, so you can spot it."));
    connect(shake, &QAbstractButton::toggled, this,
        [this](bool on) { change(QStringLiteral("shake_to_find"), on); });

    const QVariant chosen_shake = choices.value(table, QStringLiteral("shake_sensitivity"));
    auto* shake_needed = stops_slider({1, 2, 3, 4, 5}, chosen_shake.isValid() ? chosen_shake.toDouble() : 3,
        [this](double value) { change(QStringLiteral("shake_sensitivity"), qRound(value)); });
    auto* shake_ctrl =
        with_end_words(shake_needed, word("mouse_shake_little", "Little"), word("mouse_shake_lots", "Lots"));
    auto* shake_row = buttons_card->addRow(word("mouse_shake_needed", "Shake sensitivity"), shake_ctrl);
    shake_row->setEnabled(shake->isChecked());
    connect(shake, &QAbstractButton::toggled, shake_row, &QWidget::setEnabled);
    rows->addWidget(buttons_card);
}

QWidget* MousePane::speedSlider(QSlider*& slider, int stops, int at)
{
    slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, stops - 1);
    slider->setPageStep(1);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setTickInterval(1);
    slider->setFixedWidth(slider_width_px);
    slider->setValue(at);
    // Dragged: written on release. Moved with the keys: once they rest.
    QSlider* const moved = slider;
    connect(slider, &QSlider::valueChanged, this, [this, moved]() {
        if (!moved->isSliderDown())
        {
            write_later->start();
        }
    });
    connect(slider, &QSlider::sliderReleased, this, &MousePane::writeSliders);
    return with_end_words(slider, slow_word, fast_word);
}

void MousePane::writeSliders()
{
    write_later->stop();
    choices.set(
        QStringLiteral("input"), QStringLiteral("mouse_speed"), double(speed->value() - speed_steps) / speed_steps);
    change(QStringLiteral("mouse_scroll_speed"), scroll_stops[scrolling->value()]);
}

void MousePane::change(const QString& key, const QVariant& value)
{
    choices.set(QStringLiteral("input"), key, value);
    QProcess::startDetached(reconfigure_command, {});
}
