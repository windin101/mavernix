#include "desktops-pane.hpp"

#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

static QString strip_colon(QString s)
{
    if (s.endsWith(QLatin1Char(':')))
    {
        s.chop(1);
    }
    return s;
}

// How long a window is held at the screen's side before it goes to the
// next desktop, when the config names no time.
static const int usual_edge_wait_ms = 900;
// The compositor's word for "never".
static const int never = -1;

namespace
{

struct CornerAction
{
    const char* id;
    const char* label;
};

const CornerAction kCornerActions[] = {
    {"none", "—"},
    {"window_overview", "Window Overview"},
    {"app_expose", "Application Windows"},
    {"app_grid", "App Grid"},
    {"notification_list", "Notification Center"},
    {"search", "Spotlight Search"},
    {"quick_note", "Quick Note"},
    {"screensaver", "Start Screen Saver"},
    {"screenshot_toolbar", "Screenshot Utility"},
    {"lock", "Lock Screen"},
};

const char* const kCornerKeys[] = {"top_left", "top_right", "bottom_left", "bottom_right"};

QString hotCornerSummary(const Choices& choices)
{
    int active = 0;
    for (const char* key : kCornerKeys)
    {
        const QString val = choices.value(QStringLiteral("hot_corners"), QLatin1String(key)).toString();
        if (!val.isEmpty() && val != QLatin1String("none"))
        {
            active++;
        }
    }
    if (active == 0)
    {
        return QStringLiteral("None set");
    }
    return active == 1 ? QStringLiteral("1 active") : QStringLiteral("%1 active").arg(active);
}

class ScreenPreviewWidget : public QWidget
{
  public:
    explicit ScreenPreviewWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedSize(240, 148);
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF bezel(6.0, 4.0, width() - 12.0, height() - 8.0);
        p.setPen(QPen(QColor(0, 0, 0, 80), 1.0));
        p.setBrush(QColor(0x22, 0x22, 0x26));
        p.drawRoundedRect(bezel, 10.0, 10.0);

        const QRectF screen = bezel.adjusted(7.0, 7.0, -7.0, -7.0);
        QPainterPath clip;
        clip.addRoundedRect(screen, 4.0, 4.0);
        p.save();
        p.setClipPath(clip);

        // Mojave-inspired gradient desktop.
        QLinearGradient wall(screen.topLeft(), screen.bottomRight());
        wall.setColorAt(0.0, QColor(0x28, 0x4c, 0x7c));
        wall.setColorAt(0.55, QColor(0x6c, 0x5c, 0x8e));
        wall.setColorAt(1.0, QColor(0xd2, 0x88, 0x6b));
        p.fillRect(screen, wall);

        // Top menu bar strip.
        p.fillRect(QRectF(screen.left(), screen.top(), screen.width(), 10.0), QColor(255, 255, 255, 200));

        // Bottom Dock pill.
        const QRectF dock(screen.center().x() - 42.0, screen.bottom() - 14.0, 84.0, 10.0);
        p.setPen(QPen(QColor(255, 255, 255, 110), 0.75));
        p.setBrush(QColor(255, 255, 255, 130));
        p.drawRoundedRect(dock, 3.0, 3.0);

        // Corner indicator dots.
        const QPointF corners[4] = {
            QPointF(screen.left() + 6.0, screen.top() + 16.0),
            QPointF(screen.right() - 6.0, screen.top() + 16.0),
            QPointF(screen.left() + 6.0, screen.bottom() - 6.0),
            QPointF(screen.right() - 6.0, screen.bottom() - 6.0),
        };
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 190));
        for (const QPointF& pt : corners)
        {
            p.drawEllipse(pt, 2.5, 2.5);
        }

        p.restore();
    }
};

} // namespace

DesktopsPane::DesktopsPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };
    const QString table = QStringLiteral("desktops");
    setFixedWidth(intro_width_px);

    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(14);

    rows->addWidget(SettingsUI::makeHeroBanner(QColor(0x5a, 0xc8, 0xfa), QStringLiteral("preferences-desktop-virtual"),
        word("desktops_title", "Mission Control"),
        word("desktops_intro", "Configure virtual desktops, trackpad gestures, window overview, and hot corners.")));

    rows->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Spaces & Gestures")));
    auto* spaces_card = new SettingsUI::SettingsCard;

    // How many desktops. (The overview of all windows changes the same
    // number; whichever was used last holds.)
    auto* count = new QSpinBox;
    count->setMinimumWidth(90);
    const int most = choices.value(table, QStringLiteral("most")).toInt();
    count->setRange(1, most > 0 ? most : 16);
    count->setValue(qMax(1, choices.value(table, QStringLiteral("count")).toInt()));
    connect(count, &QSpinBox::valueChanged, this,
        [this, table](int value) { this->choices.set(table, QStringLiteral("count"), value); });
    spaces_card->addRow(strip_colon(word("desktops_count", "Desktops:")), count);

    auto* swipe = new QComboBox;
    swipe->setMinimumWidth(180);
    const struct
    {
        int fingers;
        const char* word_key;
        const char* fallback;
    } swipe_choices[] = {
        {0, "desktops_swipe_off", "Off"},
        {3, "desktops_swipe_three", "Three fingers"},
        {4, "desktops_swipe_four", "Four fingers"},
    };
    const int chosen_fingers = choices.value(table, QStringLiteral("swipe_fingers")).toInt();
    for (const auto& choice : swipe_choices)
    {
        swipe->addItem(word(choice.word_key, choice.fallback), choice.fingers);
        if (chosen_fingers == choice.fingers)
        {
            swipe->setCurrentIndex(swipe->count() - 1);
        }
    }
    connect(swipe, &QComboBox::activated, this, [this, table, swipe](int index) {
        this->choices.set(table, QStringLiteral("swipe_fingers"), swipe->itemData(index).toInt());
    });
    spaces_card->addRow(strip_colon(word("desktops_swipe", "Swipe between desktops:")), swipe);

    // Whether a window held at the screen's side goes to the next desktop.
    // Switched on again it waits as long as it did before, or the usual time.
    const QVariant wait_now = choices.value(table, QStringLiteral("drag_to_edge_ms"));
    const int wait_when_on = wait_now.toInt() > 0 ? wait_now.toInt() : usual_edge_wait_ms;
    auto* edge = spaces_card->addToggleRow(
        word("desktops_drag_to_edge", "A window held at the screen's side goes to the next desktop"),
        wait_now.isValid() && wait_now.toInt() > 0);
    connect(edge, &SettingsUI::ToggleSwitch::toggled, this, [this, table, wait_when_on](bool on) {
        this->choices.set(table, QStringLiteral("drag_to_edge_ms"), on ? wait_when_on : never);
    });

    const QVariant show_icons = choices.value(QStringLiteral("window_overview"), QStringLiteral("show_group_icons"));
    auto* group_icons = spaces_card->addToggleRow(
        word("desktops_show_group_icons", "Show application icons under windows"),
        !show_icons.isValid() || show_icons.toBool(),
        word("desktops_show_group_icons_note", "When turned off, window names appear when you point at a window."));
    connect(group_icons, &SettingsUI::ToggleSwitch::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("window_overview"), QStringLiteral("show_group_icons"), on);
    });
    rows->addWidget(spaces_card);

    rows->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Hot Corners")));
    auto* corners_card = new SettingsUI::SettingsCard;

    // Hot Corners button opening the visual "Active Screen Corners" dialog.
    auto* corners_btn = new QPushButton(word("desktops_hot_corners_btn", "Hot Corners…"));
    auto* corners_summary = new QLabel(hotCornerSummary(choices));
    corners_summary->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));

    connect(corners_btn, &QPushButton::clicked, this, [this, corners_summary]() {
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("Active Screen Corners"));
        dialog.setModal(true);

        auto* root = new QVBoxLayout(&dialog);
        root->setContentsMargins(20, 18, 20, 16);
        root->setSpacing(14);

        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(14);
        grid->setVerticalSpacing(10);

        const struct
        {
            const char* key;
            int row;
            int col;
            Qt::Alignment align;
        } corner_defs[] = {
            {"top_left", 0, 0, Qt::AlignRight | Qt::AlignBottom},
            {"top_right", 0, 2, Qt::AlignLeft | Qt::AlignBottom},
            {"bottom_left", 2, 0, Qt::AlignRight | Qt::AlignTop},
            {"bottom_right", 2, 2, Qt::AlignLeft | Qt::AlignTop},
        };

        for (const auto& def : corner_defs)
        {
            auto* combo = new QComboBox;
            combo->setMinimumWidth(155);
            const QString current = this->choices.value(QStringLiteral("hot_corners"), QLatin1String(def.key)).toString();
            for (const auto& act : kCornerActions)
            {
                const QString id = QLatin1String(act.id);
                combo->addItem(QLatin1String(act.label), id);
                if (current == id)
                {
                    combo->setCurrentIndex(combo->count() - 1);
                }
            }
            connect(combo, &QComboBox::activated, &dialog,
                [this, combo, corners_summary, key = QLatin1String(def.key)](int index) {
                this->choices.set(QStringLiteral("hot_corners"), key, combo->itemData(index).toString());
                corners_summary->setText(hotCornerSummary(this->choices));
            });
            grid->addWidget(combo, def.row, def.col, def.align);
        }

        grid->addWidget(new ScreenPreviewWidget, 1, 1, Qt::AlignCenter);
        root->addLayout(grid);

        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        auto* done_btn = new QPushButton(QStringLiteral("Done"));
        done_btn->setDefault(true);
        connect(done_btn, &QPushButton::clicked, &dialog, &QDialog::accept);
        buttons->addWidget(done_btn);
        root->addLayout(buttons);

        dialog.exec();
        corners_summary->setText(hotCornerSummary(this->choices));
    });

    auto* corners_wrap = new QWidget;
    auto* corners_row = new QHBoxLayout(corners_wrap);
    corners_row->setContentsMargins(0, 0, 0, 0);
    corners_row->setSpacing(10);
    corners_row->addWidget(corners_summary);
    corners_row->addWidget(corners_btn);
    corners_card->addRow(strip_colon(word("desktops_hot_corners", "Hot Corners:")), corners_wrap,
        QStringLiteral("Trigger Mission Control, Spotlight, or Lock Screen from screen corners."));
    rows->addWidget(corners_card);
    rows->addStretch(1);
}
