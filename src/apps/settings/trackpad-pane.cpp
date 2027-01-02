#include "trackpad-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QProcess>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

// Rewrites the compositor's settings from the config and the user's choices
// (on the path from src/session/start-desktop); the compositor follows at once.
static const QString reconfigure_command = QStringLiteral("mavernix-reconfigure");

namespace
{
QComboBox* makeGestureCombo(Choices& choices, QWidget* owner, const QString& key)
{
    auto* combo = new QComboBox;
    combo->setMaximumWidth(210);
    combo->addItem(QStringLiteral("Off"), QStringLiteral("none"));
    combo->addItem(QStringLiteral("Mission Control"), QStringLiteral("window_overview"));
    combo->addItem(QStringLiteral("App Exposé"), QStringLiteral("app_expose"));
    combo->addItem(QStringLiteral("Show Desktop"), QStringLiteral("show_desktop"));
    combo->addItem(QStringLiteral("App Grid / Launchpad"), QStringLiteral("app_grid"));
    const QString cur = choices.value(QStringLiteral("gestures"), key).toString();
    combo->setCurrentIndex(qMax(0, combo->findData(cur.isEmpty() ? QStringLiteral("none") : cur)));
    QObject::connect(combo, &QComboBox::activated, owner, [&choices, combo, key]() {
        choices.set(QStringLiteral("gestures"), key, combo->currentData().toString());
        QProcess::startDetached(reconfigure_command, {});
    });
    return combo;
}
} // namespace

TrackpadPane::TrackpadPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(12);

    rows->addWidget(SettingsUI::makeHeroBanner(QColor(0x63, 0x63, 0x66), QStringLiteral("input-touchpad"),
        word("trackpad_title", "Trackpad"),
        word("trackpad_intro", "Configure tap to click, secondary click, tracking speed, scrolling, and gestures."),
        nullptr, this));

    auto* seg = new SettingsUI::SegmentedControl(this);
    seg->addSegment(word("trackpad_point_heading", "Point & Click"));
    seg->addSegment(word("trackpad_scroll_zoom", "Scroll & Zoom"));
    seg->addSegment(word("trackpad_more_gestures", "More Gestures"));
    rows->addWidget(seg);

    auto* stack = new QStackedWidget(this);
    rows->addWidget(stack);

    // --- Tab 0: Point & Click -----------------------------------------------
    auto* point_page = new QWidget;
    auto* point_layout = new QVBoxLayout(point_page);
    point_layout->setContentsMargins(0, 0, 0, 0);
    point_layout->setSpacing(12);
    auto* point_card = new SettingsUI::SettingsCard(point_page);

    auto* tap = point_card->addToggleRow(word("trackpad_tap", "Tap to click"),
        choices.value(QStringLiteral("input"), QStringLiteral("tap_to_click")).toBool(),
        word("trackpad_tap_note", ""));
    connect(tap, &QAbstractButton::toggled, this, [this](bool on) { change(QStringLiteral("tap_to_click"), on); });

    auto* secondary = new QComboBox;
    secondary->addItem(word("trackpad_secondary_two_fingers", "Click with two fingers"), QStringLiteral("two_fingers"));
    secondary->addItem(word("trackpad_secondary_corner", "Click in the lower right corner"), QStringLiteral("corner"));
    secondary->setCurrentIndex(qMax(
        0, secondary->findData(choices.value(QStringLiteral("input"), QStringLiteral("secondary_click")).toString())));
    connect(secondary, &QComboBox::activated, this, [this, secondary](int index) {
        this->choices.set(QStringLiteral("input"), QStringLiteral("secondary_click"), secondary->itemData(index));
        QProcess::startDetached(reconfigure_command, {});
    });
    point_card->addRow(word("trackpad_secondary", "Secondary click"), secondary);

    auto* speed = new QSlider(Qt::Horizontal);
    speed->setRange(-5, 5);
    speed->setPageStep(1);
    speed->setTickPosition(QSlider::TicksBelow);
    speed->setTickInterval(1);
    speed->setFixedWidth(200);
    speed->setValue(qRound(choices.value(QStringLiteral("input"), QStringLiteral("touchpad_speed")).toDouble() * 5));
    auto* write_later = new QTimer(this);
    write_later->setSingleShot(true);
    write_later->setInterval(500);
    const auto write_speed = [this, speed, write_later]() {
        write_later->stop();
        this->choices.set(QStringLiteral("input"), QStringLiteral("touchpad_speed"), speed->value() / 5.0);
        QProcess::startDetached(reconfigure_command, {});
    };
    connect(write_later, &QTimer::timeout, this, write_speed);
    connect(speed, &QSlider::sliderReleased, this, write_speed);
    connect(speed, &QSlider::valueChanged, this, [speed, write_later]() {
        if (!speed->isSliderDown())
        {
            write_later->start();
        }
    });
    point_card->addRow(word("trackpad_speed", "Tracking speed"),
        with_end_words(speed, word("trackpad_speed_slow", "Slow"), word("trackpad_speed_fast", "Fast")));

    const QVariant accelerated = choices.value(QStringLiteral("input"), QStringLiteral("touchpad_acceleration"));
    auto* acceleration = point_card->addToggleRow(word("trackpad_acceleration", "Pointer acceleration"),
        !accelerated.isValid() || accelerated.toBool());
    connect(acceleration, &QAbstractButton::toggled, this,
        [this](bool on) { change(QStringLiteral("touchpad_acceleration"), on); });
    point_layout->addWidget(point_card);
    point_layout->addStretch(1);
    stack->addWidget(point_page);

    // --- Tab 1: Scroll & Zoom -----------------------------------------------
    auto* scroll_page = new QWidget;
    auto* scroll_layout = new QVBoxLayout(scroll_page);
    scroll_layout->setContentsMargins(0, 0, 0, 0);
    scroll_layout->setSpacing(12);
    auto* scroll_card = new SettingsUI::SettingsCard(scroll_page);
    auto* natural = scroll_card->addToggleRow(word("trackpad_natural_scroll", "Natural scrolling"),
        choices.value(QStringLiteral("input"), QStringLiteral("natural_scroll")).toBool(),
        word("trackpad_natural_scroll_note", ""));
    connect(natural, &QAbstractButton::toggled, this, [this](bool on) { change(QStringLiteral("natural_scroll"), on); });
    scroll_card->addRow(QStringLiteral("Pinch in (4 fingers)"),
        makeGestureCombo(this->choices, this, QStringLiteral("pinch_in_4")));
    scroll_card->addRow(QStringLiteral("Pinch out (4 fingers)"),
        makeGestureCombo(this->choices, this, QStringLiteral("pinch_out_4")));
    scroll_layout->addWidget(scroll_card);
    scroll_layout->addStretch(1);
    stack->addWidget(scroll_page);

    // --- Tab 2: More Gestures -----------------------------------------------
    auto* gest_page = new QWidget;
    auto* gest_layout = new QVBoxLayout(gest_page);
    gest_layout->setContentsMargins(0, 0, 0, 0);
    gest_layout->setSpacing(12);
    auto* gest_card = new SettingsUI::SettingsCard(gest_page);

    auto* swipe_desktops = new QComboBox;
    swipe_desktops->setMaximumWidth(210);
    swipe_desktops->addItem(QStringLiteral("Off"), 0);
    swipe_desktops->addItem(QStringLiteral("Three fingers"), 3);
    swipe_desktops->addItem(QStringLiteral("Four fingers"), 4);
    const int sf = choices.value(QStringLiteral("desktops"), QStringLiteral("swipe_fingers")).toInt();
    swipe_desktops->setCurrentIndex(qMax(0, swipe_desktops->findData(sf)));
    connect(swipe_desktops, &QComboBox::activated, this, [this, swipe_desktops]() {
        this->choices.set(QStringLiteral("desktops"), QStringLiteral("swipe_fingers"), swipe_desktops->currentData().toInt());
        QProcess::startDetached(reconfigure_command, {});
    });
    gest_card->addRow(QStringLiteral("Swipe between desktops"), swipe_desktops);
    gest_card->addRow(QStringLiteral("Swipe up (3 fingers)"),
        makeGestureCombo(this->choices, this, QStringLiteral("swipe_up_3")));
    gest_card->addRow(QStringLiteral("Swipe down (3 fingers)"),
        makeGestureCombo(this->choices, this, QStringLiteral("swipe_down_3")));
    gest_card->addRow(QStringLiteral("Swipe up (4 fingers)"),
        makeGestureCombo(this->choices, this, QStringLiteral("swipe_up_4")));
    gest_card->addRow(QStringLiteral("Swipe down (4 fingers)"),
        makeGestureCombo(this->choices, this, QStringLiteral("swipe_down_4")));
    gest_layout->addWidget(gest_card);
    gest_layout->addStretch(1);
    stack->addWidget(gest_page);

    const auto syncPolicy = [stack](int index) {
        stack->setCurrentIndex(index);
        for (int i = 0; i < stack->count(); ++i)
        {
            stack->widget(i)->setSizePolicy(
                QSizePolicy::Preferred, i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        }
        stack->updateGeometry();
    };
    connect(seg, &SettingsUI::SegmentedControl::currentChanged, this, syncPolicy);
    syncPolicy(0);
}

void TrackpadPane::change(const QString& key, bool on)
{
    choices.set(QStringLiteral("input"), key, on);
    QProcess::startDetached(reconfigure_command, {});
}
