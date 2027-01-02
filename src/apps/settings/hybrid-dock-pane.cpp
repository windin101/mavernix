#include "hybrid-dock-pane.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{

enum SubRoles
{
    RoleKind = Qt::UserRole,
    RoleModuleIndex = Qt::UserRole + 1,
    RoleTitle = Qt::UserRole + 2,
    RoleSubtitle = Qt::UserRole + 3,
    RoleIconName = Qt::UserRole + 4,
};

constexpr int kSubDock = 0;
constexpr int kSubHeader = 1;
constexpr int kSubModule = 2;

class SubSidebarDelegate : public QStyledItemDelegate
{
  public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const int kind = index.data(RoleKind).toInt();
        if (kind == kSubHeader)
        {
            return QSize(option.rect.width(), 26);
        }
        if (kind == kSubDock)
        {
            return QSize(option.rect.width(), 38);
        }
        return QSize(option.rect.width(), 44);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setRenderHint(QPainter::SmoothPixmapTransform);

        const int kind = index.data(RoleKind).toInt();
        const QRect r = option.rect;
        const bool selected = (option.state & QStyle::State_Selected) && kind != kSubHeader;
        const bool dark = SettingsUI::isDarkPalette(option.palette);

        if (kind == kSubHeader)
        {
            QFont f = SettingsUI::adjustedFont(option.font, -2);
            f.setBold(true);
            painter->setFont(f);
            painter->setPen(SettingsUI::mutedTextColor(option.palette));
            painter->drawText(r.adjusted(12, 8, -8, -2), Qt::AlignLeft | Qt::AlignBottom, index.data(RoleTitle).toString());
            painter->restore();
            return;
        }

        const QRect pill = r.adjusted(6, 2, -6, -2);
        if (selected)
        {
            const QColor hi = option.palette.color(QPalette::Highlight);
            painter->setPen(Qt::NoPen);
            painter->setBrush(hi);
            painter->drawRoundedRect(pill, 6, 6);
        }
        else if (option.state & QStyle::State_MouseOver)
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(dark ? QColor(255, 255, 255, 16) : QColor(0, 0, 0, 12));
            painter->drawRoundedRect(pill, 6, 6);
        }

        const QString iconName = index.data(RoleIconName).toString();
        const QIcon ic = QIcon::fromTheme(iconName, QIcon::fromTheme(QStringLiteral("preferences-system")));
        const int icSize = 24;
        const int icY = pill.center().y() - icSize / 2;
        const QPixmap pm = ic.pixmap(QSize(icSize * 2, icSize * 2), painter->device()->devicePixelRatioF());
        painter->drawPixmap(QRect(pill.left() + 8, icY, icSize, icSize), pm);

        const int textX = pill.left() + 40;
        const int textW = pill.right() - textX - 6;
        const QString title = index.data(RoleTitle).toString();
        const QString sub = index.data(RoleSubtitle).toString();

        const QColor titleCol = selected ? option.palette.color(QPalette::HighlightedText) : option.palette.color(QPalette::Text);
        QColor subCol = selected ? option.palette.color(QPalette::HighlightedText) : SettingsUI::mutedTextColor(option.palette);
        if (selected)
        {
            subCol.setAlpha(210);
        }

        if (sub.isEmpty())
        {
            QFont f = option.font;
            f.setBold(selected);
            painter->setFont(f);
            painter->setPen(titleCol);
            painter->drawText(QRect(textX, pill.top(), textW, pill.height()), Qt::AlignLeft | Qt::AlignVCenter, title);
        }
        else
        {
            QFont tf = option.font;
            tf.setBold(false);
            painter->setFont(tf);
            painter->setPen(titleCol);
            painter->drawText(QRect(textX, pill.top() + 3, textW, pill.height() / 2), Qt::AlignLeft | Qt::AlignBottom, title);

            QFont sf = SettingsUI::adjustedFont(option.font, -2);
            painter->setFont(sf);
            painter->setPen(subCol);
            const QString elided = QFontMetrics(sf).elidedText(sub, Qt::ElideRight, textW);
            painter->drawText(QRect(textX, pill.center().y() + 1, textW, pill.height() / 2 - 2),
                Qt::AlignLeft | Qt::AlignTop, elided);
        }

        painter->restore();
    }
};

} // namespace

// Top schematic menu bar showing active status icons, highlighting the selected module.
class MenuBarPreview : public QWidget
{
  public:
    explicit MenuBarPreview(QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(32);
    }

    void setState(const QString& selectedKey, const QStringList& shownKeys, const QColor& accentColor)
    {
        selected_key = selectedKey;
        shown_keys = shownKeys;
        accent = accentColor;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool dark = SettingsUI::isDarkPalette(palette());

        // Soft translucent menu bar strip
        p.fillRect(rect(), dark ? QColor(0x3a, 0x3a, 0x3e) : QColor(0xe5, 0xe5, 0xea));
        p.fillRect(0, height() - 1, width(), 1, SettingsUI::dividerColor(palette()));

        struct BarSlot
        {
            const char* key;
            const char* glyph;
            int width;
        };
        static const BarSlot slots_order[] = {
            {"tray", "•••", 28},
            {"battery", "▮", 24},
            {"focus", "☾", 22},
            {"now_playing", "♫", 22},
            {"input_sources", "US", 24},
            {"network", "Wi", 26},
            {"bluetooth", "B", 22},
            {"volume", "♪", 22},
            {"search", "⌕", 22},
            {"control_center", "⊞", 26},
            {"clock", "Wed 10:35", 66},
            {"notifications", "≡", 22},
        };

        int x = width() - 12;
        QFont f = SettingsUI::adjustedFont(font(), -2);
        f.setBold(true);
        p.setFont(f);

        for (int i = int(sizeof(slots_order) / sizeof(slots_order[0])) - 1; i >= 0; --i)
        {
            const BarSlot& s = slots_order[i];
            const QString key = QLatin1String(s.key);
            const bool isSelected = (key == selected_key);
            const bool isShown = shown_keys.contains(key);
            if (!isShown && !isSelected)
            {
                continue;
            }
            const QRect pill(x - s.width, 5, s.width, height() - 10);
            if (isSelected && isShown)
            {
                p.setPen(Qt::NoPen);
                p.setBrush(accent);
                p.drawRoundedRect(pill, 5, 5);
                p.setPen(Qt::white);
            }
            else if (isSelected)
            {
                p.setPen(QPen(accent, 1.5, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(pill, 5, 5);
                p.setPen(SettingsUI::mutedTextColor(palette()));
            }
            else
            {
                p.setPen(dark ? QColor(255, 255, 255, 200) : QColor(30, 30, 35, 210));
            }
            p.drawText(pill, Qt::AlignCenter, QString::fromUtf8(s.glyph));
            x -= s.width + 4;
        }
    }

  private:
    QString selected_key;
    QStringList shown_keys;
    QColor accent = QColor(0x00, 0x7a, 0xff);
};

// Right-side Control Center schematic preview (matches Big Sur / Monterey wireframe).
class ControlCenterPreview : public QWidget
{
  public:
    explicit ControlCenterPreview(QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedSize(204, 232);
    }

    void setSelected(const QString& key, const QColor& accentColor)
    {
        selected_key = key;
        accent = accentColor;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool dark = SettingsUI::isDarkPalette(palette());

        const QColor shellBg = dark ? QColor(0x2c, 0x2c, 0x30) : QColor(0xed, 0xed, 0xf2);
        const QColor tileBg = dark ? QColor(0x3a, 0x3a, 0x40) : QColor(0xff, 0xff, 0xff);
        const QColor ghost = dark ? QColor(255, 255, 255, 42) : QColor(0, 0, 0, 28);
        const QColor track = dark ? QColor(255, 255, 255, 26) : QColor(0, 0, 0, 20);

        // Outer Control Center sheet
        p.setPen(QPen(SettingsUI::cardBorderColor(palette()), 1));
        p.setBrush(shellBg);
        p.drawRoundedRect(QRectF(1, 1, width() - 2, height() - 2), 14, 14);

        const auto highlightIf = [&](const QRectF& r, const QString& key, qreal radius) {
            if (selected_key == key)
            {
                p.setPen(QPen(accent, 2.2));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(r, radius, radius);
            }
        };

        // Top-left connectivity card (Wi-Fi + Bluetooth)
        const QRectF conn(12, 12, 86, 86);
        p.setPen(Qt::NoPen);
        p.setBrush(tileBg);
        p.drawRoundedRect(conn, 11, 11);

        const auto drawMiniRow = [&](qreal y, bool active, const QString& key) {
            const QColor col = active ? accent : ghost;
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawEllipse(QPointF(conn.left() + 18, y), 10, 10);
            p.setBrush(ghost);
            p.drawRoundedRect(QRectF(conn.left() + 34, y - 5, 38, 5), 2.5, 2.5);
            p.drawRoundedRect(QRectF(conn.left() + 34, y + 2, 24, 3.5), 1.75, 1.75);
            highlightIf(QRectF(conn.left() + 3, y - 14, conn.width() - 6, 28), key, 8);
        };
        drawMiniRow(conn.top() + 26, selected_key == QLatin1String("network"), QStringLiteral("network"));
        drawMiniRow(conn.top() + 60, selected_key == QLatin1String("bluetooth"), QStringLiteral("bluetooth"));

        // Top-right Notifications / Focus tile
        const QRectF focus(106, 12, 86, 42);
        p.setPen(Qt::NoPen);
        p.setBrush(tileBg);
        p.drawRoundedRect(focus, 11, 11);
        p.setBrush(selected_key == QLatin1String("notifications") ? accent : ghost);
        p.drawEllipse(QPointF(focus.left() + 18, focus.center().y()), 9, 9);
        p.setBrush(ghost);
        p.drawRoundedRect(QRectF(focus.left() + 33, focus.center().y() - 4, 40, 5), 2.5, 2.5);
        p.drawRoundedRect(QRectF(focus.left() + 33, focus.center().y() + 3, 24, 3.5), 1.75, 1.75);
        highlightIf(focus, QStringLiteral("notifications"), 11);

        // Two small squares beneath Focus
        const QRectF sq1(106, 62, 40, 36);
        const QRectF sq2(152, 62, 40, 36);
        p.setPen(Qt::NoPen);
        p.setBrush(tileBg);
        p.drawRoundedRect(sq1, 9, 9);
        p.drawRoundedRect(sq2, 9, 9);
        p.setBrush(ghost);
        p.drawEllipse(QPointF(sq1.center().x(), sq1.center().y() - 3), 6, 6);
        p.drawRoundedRect(QRectF(sq1.left() + 8, sq1.bottom() - 10, 24, 4), 2, 2);
        p.drawEllipse(QPointF(sq2.center().x(), sq2.center().y() - 3), 6, 6);
        p.drawRoundedRect(QRectF(sq2.left() + 8, sq2.bottom() - 10, 24, 4), 2, 2);

        // Display slider bar
        const QRectF disp(12, 108, 180, 34);
        p.setPen(Qt::NoPen);
        p.setBrush(tileBg);
        p.drawRoundedRect(disp, 10, 10);
        p.setBrush(track);
        p.drawRoundedRect(QRectF(disp.left() + 10, disp.top() + 16, 160, 9), 4.5, 4.5);
        p.setBrush(ghost);
        p.drawRoundedRect(QRectF(disp.left() + 10, disp.top() + 16, 106, 9), 4.5, 4.5);
        p.drawRoundedRect(QRectF(disp.left() + 10, disp.top() + 7, 38, 4.5), 2.25, 2.25);

        // Sound slider bar
        const QRectF snd(12, 150, 180, 34);
        p.setPen(Qt::NoPen);
        p.setBrush(tileBg);
        p.drawRoundedRect(snd, 10, 10);
        p.setBrush(track);
        p.drawRoundedRect(QRectF(snd.left() + 10, snd.top() + 16, 160, 9), 4.5, 4.5);
        p.setBrush(selected_key == QLatin1String("volume") ? accent : ghost);
        p.drawRoundedRect(QRectF(snd.left() + 10, snd.top() + 16, 96, 9), 4.5, 4.5);
        p.setBrush(ghost);
        p.drawRoundedRect(QRectF(snd.left() + 10, snd.top() + 7, 32, 4.5), 2.25, 2.25);
        highlightIf(snd, QStringLiteral("volume"), 10);

        // Bottom Battery / Clock / Control Center row
        const QRectF bot(12, 192, 180, 28);
        p.setPen(Qt::NoPen);
        p.setBrush(tileBg);
        p.drawRoundedRect(bot, 9, 9);
        p.setBrush(selected_key == QLatin1String("battery") ? QColor(0x34, 0xc7, 0x59) : ghost);
        p.drawRoundedRect(QRectF(bot.left() + 10, bot.top() + 8, 22, 12), 3, 3);
        p.setBrush(ghost);
        p.drawRoundedRect(QRectF(bot.left() + 40, bot.top() + 11, 56, 6), 3, 3);
        if (selected_key == QLatin1String("battery") || selected_key == QLatin1String("control_center") ||
            selected_key == QLatin1String("clock") || selected_key == QLatin1String("search") ||
            selected_key == QLatin1String("tray"))
        {
            highlightIf(bot, selected_key, 9);
        }
    }

  private:
    QString selected_key;
    QColor accent = QColor(0x00, 0x7a, 0xff);
};

HybridDockPane::HybridDockPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    modules = {
        {QStringLiteral("network"), QStringLiteral("Wi-Fi"), QStringLiteral("preferences-system-network"),
            QStringLiteral("Control Center"),
            QStringLiteral("Wi-Fi is always available in Control Center. Choose whether to show it in the menu bar."),
            QStringLiteral("network"), QStringLiteral("Network Preferences…"), true},
        {QStringLiteral("bluetooth"), QStringLiteral("Bluetooth"), QStringLiteral("preferences-system-bluetooth"),
            QStringLiteral("Control Center"),
            QStringLiteral("Bluetooth controls are available in Control Center. Choose whether to show the icon in the menu bar."),
            QStringLiteral("bluetooth"), QStringLiteral("Bluetooth Preferences…"), true},
        {QStringLiteral("volume"), QStringLiteral("Sound"), QStringLiteral("preferences-desktop-sound"),
            QStringLiteral("Control Center"),
            QStringLiteral("Sound volume is always available in Control Center. Choose whether to show it in the menu bar."),
            QStringLiteral("sound"), QStringLiteral("Sound Preferences…"), true},
        {QStringLiteral("notifications"), QStringLiteral("Notifications"),
            QStringLiteral("preferences-system-notifications"), QStringLiteral("Control Center"),
            QStringLiteral("Control Center shows Do Not Disturb status. Choose whether to show Notification Center in the menu bar."),
            QStringLiteral("notifications"), QStringLiteral("Notifications Preferences…"), true},
        {QStringLiteral("battery"), QStringLiteral("Battery"),
            QStringLiteral("preferences-system-power-management"), QStringLiteral("Other Modules"),
            QStringLiteral("Show battery charge status in the menu bar."),
            QStringLiteral("energy"), QStringLiteral("Battery Preferences…"), true},
        {QStringLiteral("focus"), QStringLiteral("Focus"),
            QStringLiteral("notifications-disabled"), QStringLiteral("Control Center"),
            QStringLiteral("Show the active Focus mode selector in the menu bar."),
            QStringLiteral("notifications"), QStringLiteral("Focus Preferences…"), true},
        {QStringLiteral("now_playing"), QStringLiteral("Now Playing"),
            QStringLiteral("multimedia-player"), QStringLiteral("Control Center"),
            QStringLiteral("Show media playback controls in the menu bar while media is active."),
            QString(), QString(), true},
        {QStringLiteral("input_sources"), QStringLiteral("Input Sources"),
            QStringLiteral("input-keyboard"), QStringLiteral("Other Modules"),
            QStringLiteral("Show keyboard layout switcher in the menu bar."),
            QStringLiteral("keyboard"), QStringLiteral("Keyboard Preferences…"), true},
        {QStringLiteral("control_center"), QStringLiteral("Control Center"),
            QStringLiteral("preferences-system"), QStringLiteral("Other Modules"),
            QStringLiteral("Show the Control Center toggle in the menu bar for quick access to Wi-Fi, sound, and brightness."),
            QString(), QString(), true},
        {QStringLiteral("clock"), QStringLiteral("Clock"), QStringLiteral("preferences-system-time"),
            QStringLiteral("Menu Bar Only"),
            QStringLiteral("Show the current day and time on the right side of the menu bar."),
            QStringLiteral("datetime"), QStringLiteral("Date & Time Preferences…"), false},
        {QStringLiteral("search"), QStringLiteral("Spotlight"), QStringLiteral("system-search"),
            QStringLiteral("Menu Bar Only"),
            QStringLiteral("Show the Spotlight magnifying glass in the menu bar."),
            QStringLiteral("search"), QStringLiteral("Spotlight Preferences…"), false},
        {QStringLiteral("tray"), QStringLiteral("System Tray"), QStringLiteral("applications-other"),
            QStringLiteral("Menu Bar Only"),
            QStringLiteral("Show background application status icons in the menu bar."),
            QString(), QString(), false},
    };

    auto* split = new QHBoxLayout(this);
    split->setContentsMargins(0, 0, 0, 0);
    split->setSpacing(0);

    // Left sub-sidebar (210 px)
    sidebar_list = new QListWidget(this);
    sidebar_list->setFixedWidth(210);
    sidebar_list->setFrameShape(QFrame::NoFrame);
    sidebar_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebar_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    sidebar_list->setItemDelegate(new SubSidebarDelegate(sidebar_list));
    sidebar_list->setStyleSheet(
        QStringLiteral("QListWidget { background: %1; border: none; outline: 0; padding: 6px 0; }")
            .arg(SettingsUI::cssRgba(SettingsUI::sidebarColor(palette()))) +
        SettingsUI::modernScrollBarStyleSheet(palette()));
    connect(sidebar_list, &QListWidget::currentRowChanged, this, &HybridDockPane::selectRow);
    split->addWidget(sidebar_list);

    auto* vline = new QFrame(this);
    vline->setFrameShape(QFrame::VLine);
    vline->setFixedWidth(1);
    vline->setStyleSheet(QStringLiteral("QFrame { background-color: %1; border: none; }")
                             .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
    split->addWidget(vline);

    detail_stack = new QStackedWidget(this);
    detail_stack->setAutoFillBackground(false);
    auto* dock_page = new QWidget;
    auto* mod_page = new QWidget;
    buildDockPage(dock_page);
    buildModulePage(mod_page);
    detail_stack->addWidget(dock_page);
    detail_stack->addWidget(mod_page);
    split->addWidget(detail_stack, 1);

    populateSidebar();
    sidebar_list->setCurrentRow(0);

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
    connect(watcher, &QFileSystemWatcher::fileChanged, this, follow);
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, follow);
}

void HybridDockPane::buildDockPage(QWidget* page)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto* scroll = new QScrollArea(page);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    auto* body = new QWidget;
    body->setAutoFillBackground(false);
    auto* root = new QVBoxLayout(body);
    root->setContentsMargins(20, 16, 20, 18);
    root->setSpacing(12);

    const QVariantMap dock_looks = choices.themeTable(QStringLiteral("dock"));
    const int smallest = dock_looks.value(QStringLiteral("smallest_icon_size"), 16).toInt();
    const int largest = dock_looks.value(QStringLiteral("largest_icon_size"), 128).toInt();

    // Size & Magnification side-by-side
    root->addWidget(SettingsUI::makeSectionHeading(word("dock_section", "Dock")));
    auto* sliders_card = new SettingsUI::SettingsCard(body);
    auto* sliders_host = new QWidget;
    auto* sliders_row = new QHBoxLayout(sliders_host);
    sliders_row->setContentsMargins(0, 0, 0, 0);
    sliders_row->setSpacing(18);

    auto* size_col = new QVBoxLayout;
    size_col->setSpacing(6);
    auto* size_title = new QLabel(word("dock_size", "Size"));
    QFont stf = size_title->font();
    stf.setBold(true);
    size_title->setFont(stf);
    size_col->addWidget(size_title);
    size = new QSlider(Qt::Horizontal);
    size->setRange(smallest, largest);
    size->setValue(currentIconSize());
    connect(size, &QSlider::valueChanged, this,
        [this](int value) { this->choices.set(QStringLiteral("dock"), QStringLiteral("icon_size"), value); });
    size_col->addWidget(with_end_words(size, word("dock_size_small", "Small"), word("dock_size_large", "Large")));
    size_col->addStretch();
    sliders_row->addLayout(size_col, 1);

    auto* mag_col = new QVBoxLayout;
    mag_col->setSpacing(6);
    auto* mag_hdr = new QHBoxLayout;
    auto* mag_title = new QLabel(word("dock_magnification", "Magnification"));
    QFont mtf = mag_title->font();
    mtf.setBold(true);
    mag_title->setFont(mtf);
    mag_hdr->addWidget(mag_title);
    mag_hdr->addStretch();
    magnification = new SettingsUI::ToggleSwitch(
        choices.value(QStringLiteral("dock"), QStringLiteral("magnification")).toBool());
    mag_hdr->addWidget(magnification);
    mag_col->addLayout(mag_hdr);

    magnified_size = new QSlider(Qt::Horizontal);
    magnified_size->setRange(smallest, largest);
    const QVariant chosen_largest = choices.value(QStringLiteral("dock"), QStringLiteral("largest_icon_size"));
    magnified_size->setValue(chosen_largest.isValid() ? chosen_largest.toInt() : largest);
    magnified_size->setEnabled(magnification->isChecked());
    connect(magnified_size, &QSlider::valueChanged, this,
        [this](int value) { this->choices.set(QStringLiteral("dock"), QStringLiteral("largest_icon_size"), value); });
    connect(magnification, &QAbstractButton::toggled, this, [this](bool on) {
        magnified_size->setEnabled(on);
        this->choices.set(QStringLiteral("dock"), QStringLiteral("magnification"), on);
    });
    mag_col->addWidget(
        with_end_words(magnified_size, word("dock_magnification_min", "Min"), word("dock_magnification_max", "Max")));
    mag_col->addStretch();
    sliders_row->addLayout(mag_col, 1);
    sliders_card->addCustomWidget(sliders_host, 14, 12);
    root->addWidget(sliders_card);

    // Dock Behavior card
    auto* behavior_card = new SettingsUI::SettingsCard(body);
    hides = behavior_card->addToggleRow(
        word("dock_autohide", "Automatically hide and show the Dock"),
        choices.value(QStringLiteral("dock"), QStringLiteral("autohide")).toBool());
    connect(hides, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("autohide"), on); });

    auto* panel_autohide = new QComboBox;
    panel_autohide->setMinimumWidth(190);
    panel_autohide->addItem(word("panel_autohide_never", "Never"), QStringLiteral("never"));
    panel_autohide->addItem(word("panel_autohide_fullscreen", "In Full Screen Only"), QStringLiteral("fullscreen"));
    panel_autohide->addItem(word("panel_autohide_always", "Always"), QStringLiteral("always"));
    const QString saved_ah = choices.value(QStringLiteral("panel"), QStringLiteral("auto_hide")).toString();
    panel_autohide->setCurrentIndex(qMax(0, panel_autohide->findData(saved_ah.isEmpty() ? QStringLiteral("never") : saved_ah)));
    connect(panel_autohide, &QComboBox::activated, this, [this, panel_autohide](int index) {
        this->choices.set(QStringLiteral("panel"), QStringLiteral("auto_hide"), panel_autohide->itemData(index).toString());
    });
    behavior_card->addRow(word("panel_autohide_label", "Automatically hide and show the menu bar"), panel_autohide);

    minimize_into_icon = behavior_card->addToggleRow(
        word("dock_minimize_into_app_icon", "Minimize windows into application icon"),
        choices.value(QStringLiteral("dock"), QStringLiteral("minimize_into_app_icon")).toBool());
    connect(minimize_into_icon, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("minimize_into_app_icon"), on); });

    click_minimizes = behavior_card->addToggleRow(
        word("dock_click_minimizes", "Click front icon to minimize window"),
        choices.value(QStringLiteral("dock"), QStringLiteral("click_minimizes")).toBool());
    connect(click_minimizes, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("click_minimizes"), on); });

    const QVariant badges_val = choices.value(QStringLiteral("dock"), QStringLiteral("show_badges"));
    show_badges = behavior_card->addToggleRow(
        word("dock_show_badges", "Show notification badges on Dock icons"),
        !badges_val.isValid() || badges_val.toBool());
    connect(show_badges, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("show_badges"), on); });
    root->addWidget(behavior_card);

    // Glass & Blur card
    auto* glass_card = new SettingsUI::SettingsCard(body);
    reflections = glass_card->addToggleRow(
        word("dock_window_reflections", "Reflect windows in the Dock's glass"),
        choices.value(QStringLiteral("dock"), QStringLiteral("window_reflections")).toBool());
    connect(reflections, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("dock"), QStringLiteral("window_reflections"), on); });

    const QVariant chosen_reflection =
        choices.value(QStringLiteral("dock"), QStringLiteral("window_reflection_opacity"));
    reflection_strength = stops_slider({0.15, 0.25, 0.35, 0.45, 0.55, 0.65, 0.75},
        chosen_reflection.isValid() ? chosen_reflection.toDouble() : 0.35, [this](double value) {
            this->choices.set(QStringLiteral("dock"), QStringLiteral("window_reflection_opacity"), value);
        });
    reflection_row = glass_card->addRow(
        word("dock_reflection_strength", "Reflection strength"),
        with_end_words(reflection_strength, word("dock_reflection_faint", "Faint"), word("dock_reflection_strong", "Strong")));
    reflection_row->setEnabled(reflections->isChecked());
    connect(reflections, &QAbstractButton::toggled, reflection_row, &QWidget::setEnabled);

    const bool panel_can_blur = choices.value(QStringLiteral("blur"), QStringLiteral("panel")).toBool();
    const bool dock_can_blur = choices.value(QStringLiteral("blur"), QStringLiteral("dock")).toBool();

    dock_blur = glass_card->addToggleRow(
        word("dock_blur", "Blur behind the Dock"),
        choices.value(QStringLiteral("blur"), QStringLiteral("dock_shelf")).toBool());
    connect(dock_blur, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("blur"), QStringLiteral("dock_shelf"), on); });
    glass_card->setRowVisible(static_cast<QWidget*>(dock_blur->parentWidget()), dock_can_blur);

    menu_bar_blur = glass_card->addToggleRow(
        word("menu_bar_blur", "Blur menu bar"),
        choices.value(QStringLiteral("blur"), QStringLiteral("menu_bar")).toBool());
    connect(menu_bar_blur, &QAbstractButton::toggled, this,
        [this](bool on) { this->choices.set(QStringLiteral("blur"), QStringLiteral("menu_bar"), on); });
    glass_card->setRowVisible(static_cast<QWidget*>(menu_bar_blur->parentWidget()), panel_can_blur);

    const QVariant chosen_blur = choices.value(QStringLiteral("blur"), QStringLiteral("offset"));
    const double blur_reach =
        chosen_blur.isValid()
            ? chosen_blur.toDouble()
            : choices.themeTable(QStringLiteral("blur")).value(QStringLiteral("offset"), 1.7).toDouble();
    blur_amount = stops_slider({0.5, 1.0, 1.7, 2.5, 3.5, 5.0, 7.0}, blur_reach,
        [this](double value) { this->choices.set(QStringLiteral("blur"), QStringLiteral("offset"), value); });
    blur_row = glass_card->addRow(
        word("blur_amount", "Blur intensity"),
        with_end_words(blur_amount, word("blur_light", "Light"), word("blur_strong", "Strong")));
    const auto sync_blur = [this]() {
        blur_row->setEnabled(dock_blur->isChecked() || menu_bar_blur->isChecked());
    };
    sync_blur();
    connect(dock_blur, &QAbstractButton::toggled, blur_row, sync_blur);
    connect(menu_bar_blur, &QAbstractButton::toggled, blur_row, sync_blur);
    glass_card->setRowVisible(blur_row, panel_can_blur || dock_can_blur);
    root->addWidget(glass_card);

    root->addStretch();
    scroll->setWidget(body);
    outer->addWidget(scroll);
}

void HybridDockPane::buildModulePage(QWidget* page)
{
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    bar_preview = new MenuBarPreview(page);
    root->addWidget(bar_preview);

    auto* body = new QHBoxLayout;
    body->setContentsMargins(24, 24, 24, 24);
    body->setSpacing(20);

    auto* left = new QVBoxLayout;
    left->setSpacing(10);

    mod_title = new QLabel(page);
    QFont tf = SettingsUI::adjustedFont(mod_title->font(), 3);
    tf.setBold(true);
    mod_title->setFont(tf);
    left->addWidget(mod_title);

    mod_desc = new QLabel(page);
    mod_desc->setWordWrap(true);
    mod_desc->setStyleSheet(QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    left->addWidget(mod_desc);

    left->addSpacing(8);
    mod_show_check = new QCheckBox(QStringLiteral("Show in Menu Bar"), page);
    connect(mod_show_check, &QCheckBox::toggled, this, [this](bool on) {
        if (!active_module_key.isEmpty())
        {
            setModuleShown(active_module_key, on);
        }
    });
    left->addWidget(mod_show_check);

    left->addSpacing(12);
    mod_open_btn = new QPushButton(page);
    mod_open_btn->setVisible(false);
    connect(mod_open_btn, &QPushButton::clicked, this, [this]() {
        if (!mod_target_pane.isEmpty())
        {
            emit openPaneRequested(mod_target_pane);
        }
    });
    left->addWidget(mod_open_btn, 0, Qt::AlignLeft);
    left->addStretch();

    body->addLayout(left, 1);

    cc_preview = new ControlCenterPreview(page);
    body->addWidget(cc_preview, 0, Qt::AlignTop | Qt::AlignRight);

    root->addLayout(body, 1);
}

void HybridDockPane::populateSidebar()
{
    const int prevRow = sidebar_list->currentRow();
    const QSignalBlocker blocker(sidebar_list);
    sidebar_list->clear();

    auto* dock_item = new QListWidgetItem(sidebar_list);
    dock_item->setData(RoleKind, kSubDock);
    dock_item->setData(RoleTitle, QStringLiteral("Dock & Menu Bar"));
    dock_item->setData(RoleSubtitle, QString());
    dock_item->setData(RoleIconName, QStringLiteral("preferences-dock"));

    QString lastGroup;
    for (int i = 0; i < modules.size(); ++i)
    {
        const ModuleDef& mod = modules[i];
        if (mod.group != lastGroup)
        {
            auto* hdr = new QListWidgetItem(sidebar_list);
            hdr->setFlags(Qt::NoItemFlags);
            hdr->setData(RoleKind, kSubHeader);
            hdr->setData(RoleTitle, mod.group);
            lastGroup = mod.group;
        }
        const bool shown = isModuleShown(mod.key);
        QString sub;
        if (mod.inControlCenter)
        {
            sub = shown ? QStringLiteral("Menu Bar & Control Center") : QStringLiteral("Control Center Only");
        }
        else
        {
            sub = shown ? QStringLiteral("Shown in Menu Bar") : QStringLiteral("Hidden");
        }
        auto* item = new QListWidgetItem(sidebar_list);
        item->setData(RoleKind, kSubModule);
        item->setData(RoleModuleIndex, i);
        item->setData(RoleTitle, mod.title);
        item->setData(RoleSubtitle, sub);
        item->setData(RoleIconName, mod.icon);
    }

    if (prevRow >= 0 && prevRow < sidebar_list->count())
    {
        sidebar_list->setCurrentRow(prevRow);
    }
}

void HybridDockPane::selectRow(int row)
{
    if (row < 0 || row >= sidebar_list->count())
    {
        return;
    }
    const QListWidgetItem* item = sidebar_list->item(row);
    const int kind = item->data(RoleKind).toInt();
    if (kind == kSubDock)
    {
        active_module_key.clear();
        detail_stack->setCurrentIndex(0);
    }
    else if (kind == kSubModule)
    {
        const int idx = item->data(RoleModuleIndex).toInt();
        if (idx >= 0 && idx < modules.size())
        {
            active_module_key = modules[idx].key;
            updateModuleView(modules[idx]);
            detail_stack->setCurrentIndex(1);
        }
    }
}

void HybridDockPane::updateModuleView(const ModuleDef& mod)
{
    mod_title->setText(mod.title);
    mod_desc->setText(mod.description);
    {
        const QSignalBlocker blocker(mod_show_check);
        mod_show_check->setChecked(isModuleShown(mod.key));
    }
    mod_target_pane = mod.targetPane;
    mod_open_btn->setVisible(!mod.targetPane.isEmpty());
    if (!mod.targetPane.isEmpty())
    {
        mod_open_btn->setText(mod.openLabel);
    }

    QStringList shownKeys;
    for (const ModuleDef& m : modules)
    {
        if (isModuleShown(m.key))
        {
            shownKeys.append(m.key);
        }
    }
    const QColor accent = palette().color(QPalette::Highlight);
    bar_preview->setState(mod.key, shownKeys, accent);
    cc_preview->setSelected(mod.key, accent);
}

void HybridDockPane::showCurrent()
{
    const QSignalBlocker b1(size);
    const QSignalBlocker b2(magnification);
    const QSignalBlocker b3(magnified_size);
    const QSignalBlocker b4(hides);
    const QSignalBlocker b5(click_minimizes);
    const QSignalBlocker b6(minimize_into_icon);
    const QSignalBlocker b7(show_badges);
    const QSignalBlocker b8(reflections);
    const QSignalBlocker b9(dock_blur);
    const QSignalBlocker b10(menu_bar_blur);

    size->setValue(currentIconSize());
    magnification->setChecked(choices.value(QStringLiteral("dock"), QStringLiteral("magnification")).toBool());
    magnified_size->setEnabled(magnification->isChecked());
    const QVariant chosen_largest = choices.value(QStringLiteral("dock"), QStringLiteral("largest_icon_size"));
    if (chosen_largest.isValid())
    {
        magnified_size->setValue(chosen_largest.toInt());
    }
    hides->setChecked(choices.value(QStringLiteral("dock"), QStringLiteral("autohide")).toBool());
    click_minimizes->setChecked(choices.value(QStringLiteral("dock"), QStringLiteral("click_minimizes")).toBool());
    minimize_into_icon->setChecked(
        choices.value(QStringLiteral("dock"), QStringLiteral("minimize_into_app_icon")).toBool());
    const QVariant badges_val = choices.value(QStringLiteral("dock"), QStringLiteral("show_badges"));
    show_badges->setChecked(!badges_val.isValid() || badges_val.toBool());
    reflections->setChecked(choices.value(QStringLiteral("dock"), QStringLiteral("window_reflections")).toBool());
    reflection_row->setEnabled(reflections->isChecked());
    dock_blur->setChecked(choices.value(QStringLiteral("blur"), QStringLiteral("dock_shelf")).toBool());
    menu_bar_blur->setChecked(choices.value(QStringLiteral("blur"), QStringLiteral("menu_bar")).toBool());
    blur_row->setEnabled(dock_blur->isChecked() || menu_bar_blur->isChecked());

    populateSidebar();
    if (!active_module_key.isEmpty())
    {
        for (const ModuleDef& mod : modules)
        {
            if (mod.key == active_module_key)
            {
                updateModuleView(mod);
                break;
            }
        }
    }
}

QStringList HybridDockPane::effectivePanelDefaults() const
{
    QStringList defaults = choices.configTable(QStringLiteral("panel")).value(QStringLiteral("right")).toStringList();
    if (!defaults.contains(QStringLiteral("control_center")))
    {
        const int clock_idx = defaults.indexOf(QStringLiteral("clock"));
        if (clock_idx >= 0)
        {
            defaults.insert(clock_idx, QStringLiteral("control_center"));
        }
        else
        {
            defaults.append(QStringLiteral("control_center"));
        }
    }
    return defaults;
}

bool HybridDockPane::isModuleShown(const QString& key) const
{
    const QStringList defaults = effectivePanelDefaults();
    const QVariant chosen_val = choices.current(QStringLiteral("panel"), QStringLiteral("right"));
    const QStringList active = chosen_val.isValid() ? chosen_val.toStringList() : defaults;
    const QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();
    return active.contains(key) && !hidden.contains(key);
}

void HybridDockPane::setModuleShown(const QString& key, bool shown)
{
    const QStringList defaults = effectivePanelDefaults();
    const QVariant chosen_val = choices.current(QStringLiteral("panel"), QStringLiteral("right"));
    QStringList active = chosen_val.isValid() ? chosen_val.toStringList() : defaults;
    QStringList hidden = choices.current(QStringLiteral("panel"), QStringLiteral("hidden")).toStringList();

    if (shown)
    {
        hidden.removeAll(key);
        if (!active.contains(key))
        {
            active.append(key);
        }
    }
    else
    {
        if (defaults.contains(key))
        {
            if (!hidden.contains(key))
            {
                hidden.append(key);
            }
        }
        else
        {
            active.removeAll(key);
            hidden.removeAll(key);
        }
    }

    choices.set(QStringLiteral("panel"), QStringLiteral("hidden"), hidden);
    if (chosen_val.isValid() || active != defaults)
    {
        choices.set(QStringLiteral("panel"), QStringLiteral("right"), active);
    }

    populateSidebar();
    for (const ModuleDef& mod : modules)
    {
        if (mod.key == key)
        {
            updateModuleView(mod);
            break;
        }
    }
}

int HybridDockPane::currentIconSize() const
{
    const QVariant chosen = choices.current(QStringLiteral("dock"), QStringLiteral("icon_size"));
    if (chosen.isValid())
    {
        return chosen.toInt();
    }
    const QVariantMap looks = choices.themeTable(QStringLiteral("dock"));
    const int screen_height = QGuiApplication::primaryScreen()->size().height();
    if (looks.contains(QStringLiteral("compact_icon_size")) &&
        screen_height <= looks.value(QStringLiteral("compact_up_to_height")).toInt())
    {
        return looks.value(QStringLiteral("compact_icon_size")).toInt();
    }
    return looks.value(QStringLiteral("icon_size")).toInt();
}
