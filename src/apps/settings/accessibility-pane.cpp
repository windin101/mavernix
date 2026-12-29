#include "accessibility-pane.hpp"

#include <QCheckBox>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QListWidget>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"

static bool boolChoiceOr(const Choices& choices, const QString& table, const QString& key, bool fallback)
{
    const QVariant v = choices.value(table, key);
    return v.isValid() ? v.toBool() : fallback;
}

static bool currentBoolOr(const Choices& choices, const QString& table, const QString& key, bool fallback)
{
    const QVariant v = choices.current(table, key);
    return v.isValid() ? v.toBool() : fallback;
}

static int nearestStopIndex(const QList<double>& stops, double current)
{
    int nearest = 0;
    for (int i = 1; i < stops.size(); i++)
    {
        if (qAbs(stops[i] - current) < qAbs(stops[nearest] - current))
        {
            nearest = i;
        }
    }
    return nearest;
}

static const QList<double> cursor_stops = {16, 20, 24, 32, 40, 48, 64};
static const QList<double> repeat_delay_stops = {200, 300, 400, 500, 600, 800, 1000};
static const QList<double> repeat_rate_stops = {10, 15, 20, 25, 30, 40, 50};

AccessibilityPane::AccessibilityPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    const int sidebar_width = 175;
    const int box_width = intro_width_px - sidebar_width - list_to_box_px;
    const int pane_height = 330;

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(list_to_box_px);

    auto* sidebar = new QListWidget;
    sidebar->setFixedSize(sidebar_width, pane_height);
    sidebar->setIconSize(QSize(20, 20));
    sidebar->addItem(new QListWidgetItem(
        QIcon::fromTheme(QStringLiteral("preferences-desktop-display")),
        word("access_cat_display", "Display & Pointer")));
    sidebar->addItem(new QListWidgetItem(
        QIcon::fromTheme(QStringLiteral("preferences-desktop-sound")),
        word("access_cat_audio", "Audio & Alerts")));
    sidebar->addItem(new QListWidgetItem(
        QIcon::fromTheme(QStringLiteral("input-keyboard")),
        word("access_cat_keyboard", "Keyboard")));
    row->addWidget(sidebar);

    auto* box = new QFrame;
    box->setFrameShape(QFrame::StyledPanel);
    box->setFixedSize(box_width, pane_height);
    auto* box_layout = new QVBoxLayout(box);
    box_layout->setContentsMargins(box_margin_px, box_margin_px, box_margin_px, box_margin_px);

    auto* pages = new QStackedWidget;
    box_layout->addWidget(pages);
    row->addWidget(box);

    // --- Page 0: Display & Pointer ------------------------------------------
    auto* display_page = new QWidget;
    auto* display_form = new QFormLayout(display_page);
    display_form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    display_form->setVerticalSpacing(14);

    const QVariant cur_cursor = choices.value(QStringLiteral("input"), QStringLiteral("cursor_size"));
    const double cursor_val = cur_cursor.isValid()
                                  ? cur_cursor.toDouble()
                                  : choices.themeTable(QStringLiteral("cursors")).value(QStringLiteral("size"), 24).toDouble();
    cursor_slider = stops_slider(cursor_stops, cursor_val, [this](double v) {
        this->choices.set(QStringLiteral("input"), QStringLiteral("cursor_size"), qRound(v));
    });
    display_form->addRow(word("access_cursor_size", "Cursor size:"),
        with_end_words(cursor_slider, word("access_cursor_normal", "Normal"), word("access_cursor_large", "Large")));

    shake_box = new QCheckBox(word("access_shake", "Shake mouse pointer to locate"));
    shake_box->setChecked(boolChoiceOr(choices, QStringLiteral("input"), QStringLiteral("shake_to_find"), false));
    connect(shake_box, &QCheckBox::toggled, this, [this](bool on) {
        shake_slider->setEnabled(on);
        this->choices.set(QStringLiteral("input"), QStringLiteral("shake_to_find"), on);
    });
    display_form->addRow(QString(), shake_box);

    const QVariant sens_val = choices.value(QStringLiteral("input"), QStringLiteral("shake_sensitivity"));
    shake_slider = stops_slider({1, 2, 3, 4, 5}, sens_val.isValid() ? sens_val.toDouble() : 3, [this](double v) {
        this->choices.set(QStringLiteral("input"), QStringLiteral("shake_sensitivity"), qRound(v));
    });
    shake_slider->setEnabled(shake_box->isChecked());
    display_form->addRow(word("access_shake_sens", "Sensitivity:"),
        with_end_words(shake_slider, QStringLiteral("Little"), QStringLiteral("Lots")));

    const bool any_trans = boolChoiceOr(choices, QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"), false) ||
                           boolChoiceOr(choices, QStringLiteral("blur"), QStringLiteral("menu_bar"), false) ||
                           boolChoiceOr(choices, QStringLiteral("blur"), QStringLiteral("dock_shelf"), false);
    reduce_transparency = new QCheckBox(word("access_reduce_transparency", "Reduce transparency"));
    reduce_transparency->setChecked(!any_trans);
    connect(reduce_transparency, &QCheckBox::toggled, this, [this](bool reduce) {
        this->choices.set(QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"), !reduce);
        this->choices.set(QStringLiteral("blur"), QStringLiteral("menu_bar"), !reduce);
        this->choices.set(QStringLiteral("blur"), QStringLiteral("dock_shelf"), !reduce);
    });
    display_form->addRow(QString(),
        with_note(reduce_transparency,
            word("access_reduce_transparency_note", "Disables menu bar translucency and Dock blur.")));

    reduce_motion = new QCheckBox(word("access_reduce_motion", "Reduce motion"));
    reduce_motion->setChecked(boolChoiceOr(choices, QStringLiteral("window"), QStringLiteral("reduce_motion"), false));
    connect(reduce_motion, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("window"), QStringLiteral("reduce_motion"), on); });
    display_form->addRow(QString(),
        with_note(reduce_motion,
            word("access_reduce_motion_note", "Turns off window open, close, minimize, and resize animations.")));

    pages->addWidget(display_page);

    // --- Page 1: Audio & Alerts ---------------------------------------------
    auto* audio_page = new QWidget;
    auto* audio_form = new QFormLayout(audio_page);
    audio_form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    audio_form->setVerticalSpacing(14);

    flash_box = new QCheckBox(word("access_flash", "Flash the screen when taking a screenshot"));
    flash_box->setChecked(boolChoiceOr(choices, QStringLiteral("screenshot"), QStringLiteral("flash"), false));
    connect(flash_box, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("screenshot"), QStringLiteral("flash"), on); });
    audio_form->addRow(QString(), flash_box);

    ui_sounds_box = new QCheckBox(word("access_ui_sounds", "Play user interface sound effects"));
    ui_sounds_box->setChecked(boolChoiceOr(choices, QStringLiteral("sounds"), QStringLiteral("enabled"), true));
    connect(ui_sounds_box, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("sounds"), QStringLiteral("enabled"), on); });
    audio_form->addRow(QString(), ui_sounds_box);

    volume_feedback_box = new QCheckBox(word("access_volume_feedback", "Play feedback when volume is changed"));
    volume_feedback_box->setChecked(boolChoiceOr(choices, QStringLiteral("sounds"), QStringLiteral("volume_feedback"), true));
    connect(volume_feedback_box, &QCheckBox::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("sounds"), QStringLiteral("volume_feedback"), on); });
    audio_form->addRow(QString(), volume_feedback_box);

    pages->addWidget(audio_page);

    // --- Page 2: Keyboard ---------------------------------------------------
    auto* kb_page = new QWidget;
    auto* kb_form = new QFormLayout(kb_page);
    kb_form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    kb_form->setVerticalSpacing(16);

    const QVariant delay_val = choices.value(QStringLiteral("input"), QStringLiteral("key_repeat_delay_ms"));
    repeat_delay_slider = stops_slider(repeat_delay_stops, delay_val.isValid() ? delay_val.toDouble() : 400,
        [this](double v) {
            this->choices.set(QStringLiteral("input"), QStringLiteral("key_repeat_delay_ms"), qRound(v));
        });
    kb_form->addRow(word("access_repeat_delay", "Delay until repeat:"),
        with_end_words(repeat_delay_slider, QStringLiteral("Short"), QStringLiteral("Long")));

    const QVariant rate_val = choices.value(QStringLiteral("input"), QStringLiteral("key_repeat_per_second"));
    repeat_rate_slider = stops_slider(repeat_rate_stops, rate_val.isValid() ? rate_val.toDouble() : 25,
        [this](double v) {
            this->choices.set(QStringLiteral("input"), QStringLiteral("key_repeat_per_second"), qRound(v));
        });
    kb_form->addRow(word("access_repeat_rate", "Key repeat speed:"),
        with_end_words(repeat_rate_slider, QStringLiteral("Slow"), QStringLiteral("Fast")));

    pages->addWidget(kb_page);

    connect(sidebar, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
    sidebar->setCurrentRow(0);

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

void AccessibilityPane::showCurrent()
{
    const QSignalBlocker cb(cursor_slider);
    const QSignalBlocker sb(shake_box);
    const QSignalBlocker ss(shake_slider);
    const QSignalBlocker rt(reduce_transparency);
    const QSignalBlocker rm(reduce_motion);
    const QSignalBlocker fb(flash_box);
    const QSignalBlocker us(ui_sounds_box);
    const QSignalBlocker vf(volume_feedback_box);
    const QSignalBlocker rd(repeat_delay_slider);
    const QSignalBlocker rr(repeat_rate_slider);

    const QVariant cur_cursor = choices.current(QStringLiteral("input"), QStringLiteral("cursor_size"));
    const double cursor_val = cur_cursor.isValid()
                                  ? cur_cursor.toDouble()
                                  : choices.themeTable(QStringLiteral("cursors")).value(QStringLiteral("size"), 24).toDouble();
    cursor_slider->setValue(nearestStopIndex(cursor_stops, cursor_val));

    const bool shake_on = currentBoolOr(choices, QStringLiteral("input"), QStringLiteral("shake_to_find"), false);
    shake_box->setChecked(shake_on);
    shake_slider->setEnabled(shake_on);

    const bool any_trans = currentBoolOr(choices, QStringLiteral("panel"), QStringLiteral("translucent_menu_bar"), false) ||
                           currentBoolOr(choices, QStringLiteral("blur"), QStringLiteral("menu_bar"), false) ||
                           currentBoolOr(choices, QStringLiteral("blur"), QStringLiteral("dock_shelf"), false);
    reduce_transparency->setChecked(!any_trans);
    reduce_motion->setChecked(currentBoolOr(choices, QStringLiteral("window"), QStringLiteral("reduce_motion"), false));

    flash_box->setChecked(currentBoolOr(choices, QStringLiteral("screenshot"), QStringLiteral("flash"), false));
    ui_sounds_box->setChecked(currentBoolOr(choices, QStringLiteral("sounds"), QStringLiteral("enabled"), true));
    volume_feedback_box->setChecked(
        currentBoolOr(choices, QStringLiteral("sounds"), QStringLiteral("volume_feedback"), true));

    const QVariant delay_val = choices.current(QStringLiteral("input"), QStringLiteral("key_repeat_delay_ms"));
    repeat_delay_slider->setValue(nearestStopIndex(repeat_delay_stops, delay_val.isValid() ? delay_val.toDouble() : 400));
    const QVariant rate_val = choices.current(QStringLiteral("input"), QStringLiteral("key_repeat_per_second"));
    repeat_rate_slider->setValue(nearestStopIndex(repeat_rate_stops, rate_val.isValid() ? rate_val.toDouble() : 25));
}
