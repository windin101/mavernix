#include "trackpad-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QSlider>
#include <QTimer>
#include <QProcess>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

// Rewrites the compositor's settings from the config and the user's choices
// (on the path from src/session/start-desktop); the compositor follows at once.
static const QString reconfigure_command = QStringLiteral("mavernix-reconfigure");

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
        word("trackpad_intro", "Configure tap to click, secondary click, tracking speed, and scrolling."), nullptr,
        this));

    // --- Section: Point & Click ---------------------------------------------
    rows->addWidget(SettingsUI::makeSectionHeading(word("trackpad_point_heading", "Point & Click")));
    auto* point_card = new SettingsUI::SettingsCard(this);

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
    rows->addWidget(point_card);

    // --- Section: Scroll ----------------------------------------------------
    rows->addWidget(SettingsUI::makeSectionHeading(word("trackpad_scroll_heading", "Scroll")));
    auto* scroll_card = new SettingsUI::SettingsCard(this);
    auto* natural = scroll_card->addToggleRow(word("trackpad_natural_scroll", "Natural scrolling"),
        choices.value(QStringLiteral("input"), QStringLiteral("natural_scroll")).toBool(),
        word("trackpad_natural_scroll_note", ""));
    connect(natural, &QAbstractButton::toggled, this, [this](bool on) { change(QStringLiteral("natural_scroll"), on); });
    rows->addWidget(scroll_card);
}

void TrackpadPane::change(const QString& key, bool on)
{
    choices.set(QStringLiteral("input"), key, on);
    QProcess::startDetached(reconfigure_command, {});
}
