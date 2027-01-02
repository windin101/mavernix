#include "settings-window.hpp"

#include <QApplication>
#include <QHBoxLayout>
#include <QCloseEvent>
#include <QIcon>
#include <QLineEdit>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <pwd.h>
#include <unistd.h>

#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "about-pane.hpp"
#include "accessibility-pane.hpp"
#include "accounts-pane.hpp"
#include "battery-pane.hpp"
#include "control-center-pane.hpp"
#include "focus-pane.hpp"
#include "general-pane.hpp"
#include "lock-screen-pane.hpp"
#include "privacy-pane.hpp"
#include "screen-time-pane.hpp"
#include "pkg-backend.hpp"
#include "updates-pane.hpp"
#include "bluetooth-pane.hpp"
#include "choices.hpp"
#include "datetime-pane.hpp"
#include "desktop-pane.hpp"
#include "desktops-pane.hpp"
#include "defaults-pane.hpp"
#include "dock-pane.hpp"
#include "hybrid-dock-pane.hpp"
#include "input-sources-pane.hpp"
#include "keyboard-pane.hpp"
#include "notifications-pane.hpp"
#include "printers-pane.hpp"
#include "search-pane.hpp"
#include "sound-pane.hpp"
#include "startup-pane.hpp"
#include "display-pane.hpp"
#include "energy-pane.hpp"
#include "overview.hpp"
#include "pane-parts.hpp"
#include "pane-resets.hpp"
#include "settings-controls.hpp"
#include "settings-sidebar.hpp"
#include "extensions-pane.hpp"
#include "theme-pane.hpp"
#include "icons-pane.hpp"
#include "mouse-pane.hpp"
#include "network-pane.hpp"
#include "trackpad-pane.hpp"
#include "toolkits-pane.hpp"
#include "users-pane.hpp"
#include "windows-pane.hpp"

// A small magnifying glass in one colour, for the search field: icon themes'
// own are often large and coloured.
static QIcon magnifyingGlass(const QColor& colour)
{
    const int side = 16;
    QIcon icon;
    // At single and double density, so it stays sharp on either.
    for (const int scale : {1, 2})
    {
        QPixmap glass(side * scale, side * scale);
        glass.setDevicePixelRatio(scale);
        glass.fill(Qt::transparent);
        QPainter painter(&glass);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(colour, 1.5, Qt::SolidLine, Qt::RoundCap));
        // The lens, upper left, and the handle down to the lower right.
        painter.drawEllipse(QRectF(3.5, 3.5, 7, 7));
        painter.drawLine(QPointF(9.5, 9.5), QPointF(12.5, 12.5));
        painter.end();
        icon.addPixmap(glass);
    }
    return icon;
}

// Crisp left/right chevron icon for the joined navigation capsule.
static QIcon chevronIcon(bool left, const QColor& colour)
{
    const int side = 16;
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(side * scale, side * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter painter(&pm);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(colour, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (left)
        {
            painter.drawLine(QPointF(10.0, 3.5), QPointF(5.5, 8.0));
            painter.drawLine(QPointF(5.5, 8.0), QPointF(10.0, 12.5));
        }
        else
        {
            painter.drawLine(QPointF(6.0, 3.5), QPointF(10.5, 8.0));
            painter.drawLine(QPointF(10.5, 8.0), QPointF(6.0, 12.5));
        }
        painter.end();
        icon.addPixmap(pm);
    }
    return icon;
}

// Crisp 3x4 (12-dot) "Show All" grid icon for Big Sur / Monterey header bar.
static QIcon gridIcon(const QColor& colour)
{
    const int side = 16;
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(side * scale, side * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter painter(&pm);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colour);
        const qreal dot = 2.4;
        const qreal gap = 1.6;
        const qreal totalW = 4 * dot + 3 * gap;
        const qreal totalH = 3 * dot + 2 * gap;
        const qreal ox = (side - totalW) / 2.0;
        const qreal oy = (side - totalH) / 2.0;
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 4; ++c)
            {
                painter.drawRoundedRect(QRectF(ox + c * (dot + gap), oy + r * (dot + gap), dot, dot), 0.7, 0.7);
            }
        }
        painter.end();
        icon.addPixmap(pm);
    }
    return icon;
}

static QPixmap circularAvatar(const QPixmap& source, int size, const QString& initials, const QColor& bgColor)
{
    QPixmap out(size * 2, size * 2);
    out.setDevicePixelRatio(2.0);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, size, size));
    p.setClipPath(clip);
    if (!source.isNull())
    {
        const QPixmap scaled =
            source.scaled(size * 2, size * 2, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int sx = (scaled.width() - size * 2) / 2;
        const int sy = (scaled.height() - size * 2) / 2;
        p.drawPixmap(QRectF(0, 0, size, size), scaled, QRectF(sx, sy, size * 2, size * 2));
    }
    else
    {
        p.fillRect(QRectF(0, 0, size, size), bgColor);
        QFont f = p.font();
        f.setPixelSize(size * 42 / 100);
        f.setBold(true);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, initials);
    }
    p.setClipping(false);
    p.setPen(QPen(QColor(0, 0, 0, 28), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(0.5, 0.5, size - 1.0, size - 1.0));
    p.end();
    return out;
}

// Clickable user profile row for the Big Sur / Monterey hybrid banner.
class HybridProfileButton : public QFrame
{
  public:
    HybridProfileButton(std::function<void()> onClick, QWidget* parent = nullptr)
        : QFrame(parent), on_click(std::move(onClick))
    {
        setAttribute(Qt::WA_Hover, true);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(74);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setStyleSheet(QStringLiteral(
            "HybridProfileButton { background: transparent; border: none; border-radius: 10px; }"
            "HybridProfileButton:hover { background: rgba(128, 128, 128, 24); }"));
    }

  protected:
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->pos()) && on_click)
        {
            on_click();
        }
        QFrame::mouseReleaseEvent(event);
    }

  private:
    std::function<void()> on_click;
};

static QWidget* makeFeaturedCell(const QString& iconName, const QString& label, const std::function<void()>& onClick)
{
    auto* btn = new QPushButton;
    btn->setFlat(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFixedSize(72, 74);
    btn->setStyleSheet(QStringLiteral(
        "QPushButton { border: none; border-radius: 8px; background: transparent; padding: 0; }"
        "QPushButton:hover { background: rgba(128, 128, 128, 28); }"));
    auto* col = new QVBoxLayout(btn);
    col->setContentsMargins(2, 6, 2, 4);
    col->setSpacing(3);
    auto* icLbl = new QLabel(btn);
    icLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    icLbl->setAlignment(Qt::AlignCenter);
    const QIcon ic = QIcon::fromTheme(iconName, QIcon::fromTheme(QStringLiteral("preferences-system")));
    icLbl->setPixmap(ic.pixmap(QSize(40, 40)));
    col->addWidget(icLbl);
    auto* txLbl = new QLabel(label, btn);
    txLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    txLbl->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    QFont f = txLbl->font();
    f.setPixelSize(10);
    txLbl->setFont(f);
    col->addWidget(txLbl);
    QObject::connect(btn, &QPushButton::clicked, btn, onClick);
    return btn;
}

// Each known pane's theme icon, and the title used when the config gives none.
struct KnownPane
{
    const char* name;
    const char* icon;
    const char* title;
    // Other words people search for, space-separated; the config's
    // [settings.words] NAME_keywords replaces them.
    const char* keywords;
};
static const KnownPane known_panes[] = {
    {"general", "preferences-system", "General",
        "general about hostname computer name storage updates login items extensions language region sharing ssh smb"},
    {"control_center", "preferences-system", "Control Center",
        "control center menu bar modules clock autohide translucent blur notification center"},
    {"battery", "battery", "Battery",
        "battery power mode low power balanced performance health charging energy"},
    {"lock_screen", "system-lock-screen", "Lock Screen",
        "lock screen screensaver screen saver timeout password top clock center card"},
    {"focus", "weather-clear-night", "Focus",
        "focus do not disturb dnd work personal sleep schedule quiet"},
    {"screen_time", "preferences-system-time", "Screen Time",
        "screen time usage chart daily apps history limits"},
    {"privacy", "security-high", "Privacy & Security",
        "privacy security encryption luks filevault firewall ufw flatpak permissions sandbox"},
    {"about", "help-about", "About",
        "about this pc mac computer hardware cpu gpu ram memory disk storage displays kernel os version bios motherboard system report info"},
    {"updates", "system-software-update", "Software Update",
        "software update upgrade pacman pamac flatpak aur firmware kernel packages"},
    {"dock", "preferences-dock", "Dock & Menu Bar",
        "taskbar launcher magnification hide autohide size menu bar status icons"},
    {"notifications", "preferences-system-notifications", "Notifications",
        "alerts banners do not disturb dnd quiet silent mute sound schedule"},
    {"search", "system-search", "Search",
        "spotlight find files folders privacy exclude index web"},
    {"datetime", "preferences-system-time", "Date & Time",
        "clock time date timezone zone ntp calendar 24 hour seconds menu bar"},
    {"users", "system-users", "Users & Groups",
        "account user profile picture avatar face name password admin login items"},
    {"accounts", "preferences-online-accounts", "Internet Accounts",
        "google drive cloud icloud calendar tasks contacts mail account sync"},
    {"printers", "printer", "Printers & Scanners",
        "print printer scanner cups queue fax paper default"},
    {"accessibility", "preferences-desktop-accessibility", "Accessibility",
        "cursor pointer size shake reduce motion transparency blur flash keyboard repeat"},
    {"icons", "applications-other", "App Icons & Names", "application program icon picture change name rename"},
    {"theme", "preferences-desktop-theme", "Theme",
        "look appearance dark light colours colors style night day schedule"},
    {"desktop", "preferences-desktop-wallpaper", "Desktop", "wallpaper background picture image name icons files"},
    {"sound", "preferences-desktop-sound", "Sound",
        "volume audio speaker headphones microphone input output alert beep"},
    {"trackpad", "input-touchpad", "Touchpad", "touchpad tap click scroll natural gestures"},
    {"mouse", "input-mouse", "Mouse", "pointer cursor speed acceleration scroll wheel left handed button"},
    {"energy", "preferences-system-power-management", "Energy",
        "power battery sleep suspend screen off lock lid saver"},
    {"display", "preferences-desktop-display", "Display",
        "screen monitor resolution refresh rate scale size brightness arrange"},
    {"desktops", "preferences-desktop-virtual", "Desktops", "workspaces spaces virtual mission control"},
    {"windows", "preferences-system-windows", "Windows", "snap tile title bar buttons double click drag move resize"},
    {"extensions", "preferences-plugin", "Extensions", "plugins add-ons addons"},
    {"toolkits", "preferences-system", "App Style", "gtk qt kde programs apps look theme icons icon theme"},
    {"network", "preferences-system-network", "Network",
        "wifi wi-fi wlan wireless internet ethernet cable lan ip router password"},
    {"bluetooth", "preferences-system-bluetooth", "Bluetooth", "pair headphones keyboard mouse speaker devices"},
    {"keyboard", "input-keyboard", "Keyboard", "shortcuts keys hotkeys layout language input sources typing repeat"},
    {"defaults", "applications-other", "Default Apps", "default programs browser mail open with"},
    {"startup", "preferences-system-startup", "Startup", "login autostart start programs items"},
};

SettingsWindow::SettingsWindow(Choices& choices) : choices(choices)
{
    const QVariantMap wishes = choices.configTable(QStringLiteral("settings"));
    words = wishes.value(QStringLiteral("words")).toMap();
    program_name = wishes.value(QStringLiteral("name"), QStringLiteral("Settings")).toString();
    const QString layout_kind = wishes.value(QStringLiteral("layout")).toString();
    sidebar_mode = (layout_kind == QLatin1String("sidebar"));
    hybrid_mode = (layout_kind == QLatin1String("hybrid"));

    const QVariantMap settings_theme = choices.themeTable(QStringLiteral("settings"));
    SettingsUI::applyThemeTokens(
        settings_theme.value(QStringLiteral("sidebar")).toMap(),
        settings_theme.value(QStringLiteral("card")).toMap());

    page_motion = choices.themeTable(QStringLiteral("animation")).value(QStringLiteral("settings_page")).toMap();
    resizing = new QVariantAnimation(this);
    resizing->setEasingCurve(QEasingCurve::InOutQuad);
    connect(resizing, &QVariantAnimation::valueChanged, this,
        [this](const QVariant& height) { setFixedHeight(height.toInt()); });

    if (!sidebar_mode && !hybrid_mode)
    {
        auto* tool_bar = addToolBar(QStringLiteral("navigation"));
        tool_bar->setMovable(false);
        tool_bar->setContextMenuPolicy(Qt::PreventContextMenu);

        // Room between the window's sides and the controls at its ends, as on a
        // Mac (the style adds a little of its own).
        const auto add_end_room = [tool_bar]() {
            const int end_room_px = 6;
            auto* room = new QWidget;
            room->setFixedWidth(end_room_px);
            tool_bar->addWidget(room);
        };
        add_end_room();

        header_traffic_lights = new UnifiedChrome::TrafficLightsWidget(tool_bar);
        tool_bar->addWidget(header_traffic_lights);
        header_drag_filters.append(new UnifiedChrome::UnifiedTitleDragFilter(tool_bar, this));

        back_button = new QToolButton;
        back_button->setArrowType(Qt::LeftArrow);
        forward_button = new QToolButton;
        forward_button->setArrowType(Qt::RightArrow);
        connect(back_button, &QToolButton::clicked, this, [this]() { stepInHistory(-1); });
        connect(forward_button, &QToolButton::clicked, this, [this]() { stepInHistory(1); });
        tool_bar->addWidget(back_button);
        tool_bar->addWidget(forward_button);

        // A gap between the pair and "Show All", so that a style which joins
        // neighbouring tool buttons into one control joins only the pair.
        const int gap_between_buttons_px = 8;
        auto* gap = new QWidget;
        gap->setFixedWidth(gap_between_buttons_px);
        tool_bar->addWidget(gap);

        // A tool button: themes draw tool bar buttons differently
        // (`[controls.tool_button]`).
        auto* show_all = new QToolButton;
        show_all->setText(words.value(QStringLiteral("show_all"), QStringLiteral("Show all")).toString());
        show_all->setAutoRaise(false);
        show_all->setFocusPolicy(Qt::TabFocus);
        connect(show_all, &QToolButton::clicked, this, &SettingsWindow::showOverview);
        tool_bar->addWidget(show_all);

        auto* spring = new QWidget;
        spring->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        tool_bar->addWidget(spring);

        // Round at the ends with a magnifying glass, as a search field in a
        // Mac's tool bar is, in the colours the style gives any text field.
        search = new QLineEdit;
        search->setPlaceholderText(words.value(QStringLiteral("search"), QStringLiteral("Search")).toString());
        search->setClearButtonEnabled(true);
        search->addAction(
            magnifyingGlass(search->palette().color(QPalette::PlaceholderText)), QLineEdit::LeadingPosition);
        const int search_width = 164;
        const int search_height = 22;
        search->setFixedSize(search_width, search_height);
        search->setStyleSheet(QStringLiteral("QLineEdit { background: palette(base); color: palette(text);"
                                             " border: 1px solid palette(mid); border-radius: %1px; padding: 0 2px; }"
                                             "QLineEdit:focus { border-color: palette(highlight); }")
                .arg(search_height / 2));
        tool_bar->addWidget(search);
        add_end_room();
    }

    pages = new QStackedWidget;
    if (!sidebar_mode && !hybrid_mode)
    {
        setCentralWidget(pages);
    }

    // [settings] groups, else one group of [settings] panes, else all known.
    QList<QStringList> wanted_groups;
    for (const QVariant& group : wishes.value(QStringLiteral("groups")).toList())
    {
        wanted_groups.append(group.toStringList());
    }
    if (wanted_groups.isEmpty())
    {
        QStringList wanted = wishes.value(QStringLiteral("panes")).toStringList();
        if (wanted.isEmpty())
        {
            for (const KnownPane& pane : known_panes)
            {
                wanted << QLatin1String(pane.name);
            }
        }
        wanted_groups.append(wanted);
    }

    // Ensure "updates" is always present even when running against an older
    // session shell.json or custom [settings] groups list that omits it.
    bool has_updates = false;
    for (const QStringList& group : wanted_groups)
    {
        if (group.contains(QStringLiteral("updates")))
        {
            has_updates = true;
            break;
        }
    }
    if (!has_updates && !wanted_groups.isEmpty())
    {
        bool inserted = false;
        for (QStringList& group : wanted_groups)
        {
            const qsizetype about_idx = group.indexOf(QStringLiteral("about"));
            if (about_idx >= 0)
            {
                group.insert(about_idx + 1, QStringLiteral("updates"));
                inserted = true;
                break;
            }
        }
        if (!inserted)
        {
            wanted_groups.last().append(QStringLiteral("updates"));
        }
    }

    QList<QList<Overview::Entry>> groups;
    if (!sidebar_mode)
    {
        pages->addWidget(new QWidget);
    }
    for (const QStringList& wanted : wanted_groups)
    {
        QList<Overview::Entry> group;
        for (const QString& name : wanted)
        {
            QWidget* pane = makePane(name);
            if (pane == nullptr)
            {
                std::fprintf(stderr,
                    "mavernix-settings: the config asks for a pane \"%s\", "
                    "which this program does not have; known: about, updates, theme, desktop, dock, icons, sound, "
                    "trackpad, mouse, "
                    "energy, "
                    "display, desktops, windows, toolkits, extensions, network, bluetooth, keyboard, defaults, "
                    "notifications, search, datetime, users, printers, accessibility\n",
                    qPrintable(name));
                continue;
            }

            const KnownPane* known = nullptr;
            for (const KnownPane& candidate : known_panes)
            {
                if (name == QLatin1String(candidate.name))
                {
                    known = &candidate;
                }
            }
            const QString title = words.value(name + QStringLiteral("_title"), QLatin1String(known->title)).toString();

            auto* page = new QWidget;
            page->setObjectName(QStringLiteral("settingsPage"));
            auto* page_rows = new QVBoxLayout(page);
            if (hybrid_mode && name == QLatin1String("dock"))
            {
                page_rows->setContentsMargins(0, 0, 0, 0);
                page_rows->setSpacing(0);
                page_rows->addWidget(pane, 1);
            }
            else if (hybrid_mode)
            {
                page_rows->setContentsMargins(0, 0, 0, 0);
                page_rows->setSpacing(0);
                auto* pane_scroll = new QScrollArea(page);
                pane_scroll->setFrameShape(QFrame::NoFrame);
                pane_scroll->setWidgetResizable(true);
                pane_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                pane_scroll->viewport()->setAutoFillBackground(false);
                auto* inner = new QWidget;
                inner->setAutoFillBackground(false);
                auto* inner_rows = new QVBoxLayout(inner);
                inner_rows->setContentsMargins(24, 16, 24, 18);
                inner_rows->addWidget(pane, 0, Qt::AlignHCenter | Qt::AlignTop);
                inner_rows->addStretch();
                if (!pane_choices(name).isEmpty())
                {
                    auto* restore = new QPushButton(word("restore_defaults", "Restore Defaults…"));
                    connect(restore, &QPushButton::clicked, this, [this, name]() { restoreDefaults(name); });
                    inner_rows->addWidget(restore, 0, Qt::AlignRight);
                }
                pane_scroll->setWidget(inner);
                pane_scrolls.insert(name, pane_scroll);
                page_rows->addWidget(pane_scroll, 1);
            }
            else
            {
                if (sidebar_mode)
                {
                    page_rows->setContentsMargins(24, 14, 24, 20);
                }
                else
                {
                    const int page_margin = 20;
                    page_rows->setContentsMargins(page_margin, page_margin, page_margin, page_margin);
                }
                page_rows->addWidget(pane, 0, Qt::AlignHCenter | Qt::AlignTop);
                page_rows->addStretch();
                if (!pane_choices(name).isEmpty())
                {
                    auto* restore = new QPushButton(word("restore_defaults", "Restore Defaults…"));
                    connect(restore, &QPushButton::clicked, this, [this, name]() { restoreDefaults(name); });
                    page_rows->addWidget(restore, 0, Qt::AlignRight);
                }
            }
            pane_widgets.insert(name, pane);
            pane_pages.insert(name, pages->addWidget(page));
            if (!sidebar_mode && !hybrid_mode)
            {
                page->installEventFilter(this);
            }
            // A title may be broken in two lines for the overview.
            pane_titles.insert(name, QString(title).replace(QLatin1Char('\n'), QLatin1Char(' ')));
            const QString keywords =
                words.value(name + QStringLiteral("_keywords"), QLatin1String(known->keywords)).toString();
            group.append({name, title, QLatin1String(known->icon), keywords});
        }
        groups.append(group);
    }

    if (sidebar_mode)
    {
        QList<QList<SettingsSidebar::Entry>> sidebar_groups;
        for (const QList<Overview::Entry>& group : groups)
        {
            QList<SettingsSidebar::Entry> sg;
            for (const Overview::Entry& entry : group)
            {
                sg.append({entry.name, entry.title, entry.icon, entry.keywords});
            }
            sidebar_groups.append(sg);
        }

        sidebar = new SettingsSidebar(sidebar_groups, words);
        {
            const bool darkPal = SettingsUI::isDarkPalette(palette());
            const QString savedStyle =
                choices.current(QStringLiteral("appearance"), QStringLiteral("icon_style")).toString().trimmed().toLower();
            const QString savedTone =
                choices.current(QStringLiteral("appearance"), QStringLiteral("icon_style_tone")).toString().trimmed().toLower();
            const QString savedAccent =
                choices.current(QStringLiteral("appearance"), QStringLiteral("accent")).toString().trimmed().toLower();
            QColor accentCol = palette().color(QPalette::Highlight);
            if (savedAccent == QLatin1String("blue")) accentCol = darkPal ? QColor(0x0a, 0x84, 0xff) : QColor(0x00, 0x7a, 0xff);
            else if (savedAccent == QLatin1String("purple")) accentCol = darkPal ? QColor(0xbf, 0x5a, 0xf2) : QColor(0x95, 0x3d, 0x96);
            else if (savedAccent == QLatin1String("pink")) accentCol = darkPal ? QColor(0xff, 0x37, 0x5f) : QColor(0xf7, 0x4f, 0x9e);
            else if (savedAccent == QLatin1String("red")) accentCol = darkPal ? QColor(0xff, 0x45, 0x3a) : QColor(0xe0, 0x38, 0x3e);
            else if (savedAccent == QLatin1String("orange")) accentCol = darkPal ? QColor(0xff, 0x9f, 0x0a) : QColor(0xf7, 0x82, 0x1b);
            else if (savedAccent == QLatin1String("yellow")) accentCol = darkPal ? QColor(0xe0, 0xa8, 0x00) : QColor(0xd6, 0x98, 0x00);
            else if (savedAccent == QLatin1String("green")) accentCol = darkPal ? QColor(0x30, 0xd1, 0x58) : QColor(0x62, 0xba, 0x46);
            else if (savedAccent == QLatin1String("graphite")) accentCol = darkPal ? QColor(0x98, 0x98, 0x9d) : QColor(0x8e, 0x8e, 0x93);
            sidebar->setIconStyle(savedStyle, savedTone, accentCol);
        }
        connect(sidebar, &SettingsSidebar::paneSelected, this, &SettingsWindow::showPane);
        connect(sidebar, &SettingsSidebar::optionSelected, this, &SettingsWindow::showPaneAndHighlight);
        connect(sidebar, &SettingsSidebar::resetAllRequested, this, &SettingsWindow::resetAll);
        sidebar->setUpdateCount(PkgBackend::loadCachedUpdateStatus().items.size());

        auto* split_host = new QWidget;
        auto* split = new QHBoxLayout(split_host);
        split->setContentsMargins(0, 0, 0, 0);
        split->setSpacing(0);
        split->addWidget(sidebar);

        sidebar_divider = new QFrame;
        sidebar_divider->setFrameShape(QFrame::VLine);
        sidebar_divider->setFixedWidth(1);
        sidebar_divider->setStyleSheet(QStringLiteral("QFrame { background-color: %1; border: none; }")
                                           .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
        split->addWidget(sidebar_divider);

        auto* right_col = new QWidget;
        right_col->setObjectName(QStringLiteral("settingsRightCanvas"));
        right_col->setFixedWidth(688);
        QPalette right_pal = right_col->palette();
        right_pal.setColor(QPalette::Window, SettingsUI::canvasColor(palette()));
        right_col->setPalette(right_pal);
        right_col->setAutoFillBackground(true);
        right_col->setStyleSheet(SettingsUI::modernControlStyleSheet(palette()));
        auto* right_layout = new QVBoxLayout(right_col);
        right_layout->setContentsMargins(0, 0, 0, 0);
        right_layout->setSpacing(0);

        auto* header = new QWidget;
        header->setFixedHeight(50);
        header_drag_filters.append(new UnifiedChrome::UnifiedTitleDragFilter(header, this));
        auto* header_layout = new QHBoxLayout(header);
        header_layout->setContentsMargins(18, 0, 18, 0);
        header_layout->setSpacing(10);

        header_traffic_lights = new UnifiedChrome::TrafficLightsWidget(header);
        header_traffic_lights->setVisible(false);
        header_layout->addWidget(header_traffic_lights);

        const bool dark = SettingsUI::isDarkPalette(palette());
        const QColor cap_bg = dark ? QColor(0x2c, 0x2c, 0x2e) : QColor(0xff, 0xff, 0xff);
        const QColor cap_border = dark ? QColor(255, 255, 255, 34) : QColor(0, 0, 0, 26);
        const QColor cap_div = dark ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 24);
        const QColor cap_hover = dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 14);
        const QColor chevron_col = palette().color(QPalette::Text);

        nav_capsule = new QFrame;
        nav_capsule->setFixedSize(71, 30);
        nav_capsule->setStyleSheet(
            QStringLiteral("QFrame { background-color: %1; border: 1px solid %2; border-radius: 15px; }")
                .arg(SettingsUI::cssRgba(cap_bg), SettingsUI::cssRgba(cap_border)));
        auto* cap_layout = new QHBoxLayout(nav_capsule);
        cap_layout->setContentsMargins(1, 0, 1, 0);
        cap_layout->setSpacing(0);

        const QString nav_btn_css =
            QStringLiteral("QToolButton { background: transparent; border: none; border-radius: 13px; }"
                           "QToolButton:hover:enabled { background-color: %1; }"
                           "QToolButton:disabled { opacity: 0.35; }")
                .arg(SettingsUI::cssRgba(cap_hover));

        back_button = new QToolButton;
        back_button->setFixedSize(34, 28);
        back_button->setIcon(chevronIcon(true, chevron_col));
        back_button->setIconSize(QSize(14, 14));
        back_button->setAutoRaise(true);
        back_button->setCursor(Qt::PointingHandCursor);
        back_button->setStyleSheet(nav_btn_css);

        nav_capsule_divider = new QFrame;
        nav_capsule_divider->setFixedSize(1, 16);
        nav_capsule_divider->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                                               .arg(SettingsUI::cssRgba(cap_div)));

        forward_button = new QToolButton;
        forward_button->setFixedSize(34, 28);
        forward_button->setIcon(chevronIcon(false, chevron_col));
        forward_button->setIconSize(QSize(14, 14));
        forward_button->setAutoRaise(true);
        forward_button->setCursor(Qt::PointingHandCursor);
        forward_button->setStyleSheet(nav_btn_css);

        connect(back_button, &QToolButton::clicked, this, [this]() { stepInHistory(-1); });
        connect(forward_button, &QToolButton::clicked, this, [this]() { stepInHistory(1); });
        cap_layout->addWidget(back_button);
        cap_layout->addWidget(nav_capsule_divider, 0, Qt::AlignVCenter);
        cap_layout->addWidget(forward_button);
        header_layout->addWidget(nav_capsule);

        sidebar_header_title = new QLabel;
        QFont title_font = SettingsUI::adjustedFont(sidebar_header_title->font(), 2);
        title_font.setBold(true);
        sidebar_header_title->setFont(title_font);
        header_layout->addWidget(sidebar_header_title);
        header_layout->addStretch();
        right_layout->addWidget(header);

        sidebar_header_line = new QFrame;
        sidebar_header_line->setFrameShape(QFrame::HLine);
        sidebar_header_line->setFixedHeight(1);
        sidebar_header_line->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                                               .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
        right_layout->addWidget(sidebar_header_line);

        pages->setAutoFillBackground(false);
        scroll_area = new QScrollArea;
        scroll_area->setObjectName(QStringLiteral("settingsMainScroll"));
        scroll_area->setFrameShape(QFrame::NoFrame);
        scroll_area->setWidgetResizable(true);
        scroll_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll_area->viewport()->setAutoFillBackground(false);
        scroll_area->setWidget(pages);
        right_layout->addWidget(scroll_area, 1);

        split->addWidget(right_col);
        setCentralWidget(split_host);

        makeMenus(words);

        setFixedWidth(236 + 1 + 688);
        setMinimumHeight(480);
        int initial_height = 600;
        if (const QScreen* shown_on = screen())
        {
            initial_height = std::max(480, std::min(620, shown_on->availableGeometry().height() - 140));
        }
        {
            QSettings ui_prefs(QStringLiteral("mavernix"), QStringLiteral("mavernix-settings"));
            const int saved_height = ui_prefs.value(QStringLiteral("sidebar/window_height")).toInt();
            if (saved_height >= 480)
            {
                initial_height = saved_height;
                if (const QScreen* shown_on = screen())
                {
                    initial_height =
                        std::min(initial_height, std::max(480, shown_on->availableGeometry().height() - 40));
                }
            }
        }
        sidebar_save_timer = new QTimer(this);
        sidebar_save_timer->setSingleShot(true);
        sidebar_save_timer->setInterval(250);
        connect(sidebar_save_timer, &QTimer::timeout, this, &SettingsWindow::saveSidebarHeight);
        resize(width(), initial_height);

        const QString first_pane = sidebar->firstPaneName();
        if (!first_pane.isEmpty())
        {
            showPane(first_pane);
        }
        return;
    }

    if (hybrid_mode)
    {
        auto* hybrid_host = new QWidget;
        hybrid_host->setObjectName(QStringLiteral("settingsRightCanvas"));
        QPalette host_pal = hybrid_host->palette();
        host_pal.setColor(QPalette::Window, SettingsUI::canvasColor(palette()));
        hybrid_host->setPalette(host_pal);
        hybrid_host->setAutoFillBackground(true);
        hybrid_host->setStyleSheet(SettingsUI::modernControlStyleSheet(palette()));
        auto* host_layout = new QVBoxLayout(hybrid_host);
        host_layout->setContentsMargins(0, 0, 0, 0);
        host_layout->setSpacing(0);

        // Unified 50 px Big Sur / Monterey header bar: < > ::: Title [Search]
        hybrid_header = new QWidget;
        hybrid_header->setFixedHeight(50);
        const bool dark = SettingsUI::isDarkPalette(palette());
        QPalette hdr_pal = hybrid_header->palette();
        hdr_pal.setColor(QPalette::Window, dark ? QColor(0x32, 0x32, 0x36) : QColor(0xf6, 0xf6, 0xf8));
        hybrid_header->setPalette(hdr_pal);
        hybrid_header->setAutoFillBackground(true);
        auto* hdr_layout = new QHBoxLayout(hybrid_header);
        hdr_layout->setContentsMargins(14, 0, 14, 0);
        hdr_layout->setSpacing(4);

        header_traffic_lights = new UnifiedChrome::TrafficLightsWidget(hybrid_header);
        hdr_layout->addWidget(header_traffic_lights);
        header_drag_filters.append(new UnifiedChrome::UnifiedTitleDragFilter(hybrid_header, this));

        const QColor glyph_col = palette().color(QPalette::Text);
        const QString hbtn_css = QStringLiteral(
            "QToolButton { background: transparent; border: none; border-radius: 6px; padding: 4px; }"
            "QToolButton:hover:enabled { background: rgba(128, 128, 128, 30); }"
            "QToolButton:disabled { opacity: 0.35; }");

        back_button = new QToolButton;
        back_button->setFixedSize(28, 28);
        back_button->setIcon(chevronIcon(true, glyph_col));
        back_button->setIconSize(QSize(14, 14));
        back_button->setAutoRaise(true);
        back_button->setCursor(Qt::PointingHandCursor);
        back_button->setStyleSheet(hbtn_css);
        connect(back_button, &QToolButton::clicked, this, [this]() { stepInHistory(-1); });
        hdr_layout->addWidget(back_button);

        forward_button = new QToolButton;
        forward_button->setFixedSize(28, 28);
        forward_button->setIcon(chevronIcon(false, glyph_col));
        forward_button->setIconSize(QSize(14, 14));
        forward_button->setAutoRaise(true);
        forward_button->setCursor(Qt::PointingHandCursor);
        forward_button->setStyleSheet(hbtn_css);
        connect(forward_button, &QToolButton::clicked, this, [this]() { stepInHistory(1); });
        hdr_layout->addWidget(forward_button);

        hdr_layout->addSpacing(8);

        show_all_button = new QToolButton;
        show_all_button->setFixedSize(28, 28);
        show_all_button->setIcon(gridIcon(glyph_col));
        show_all_button->setIconSize(QSize(16, 16));
        show_all_button->setToolTip(word("show_all", "Show All"));
        show_all_button->setAutoRaise(true);
        show_all_button->setCursor(Qt::PointingHandCursor);
        show_all_button->setStyleSheet(hbtn_css);
        connect(show_all_button, &QToolButton::clicked, this, &SettingsWindow::showOverview);
        hdr_layout->addWidget(show_all_button);

        hdr_layout->addSpacing(8);

        hybrid_header_title = new QLabel(program_name);
        QFont htf = hybrid_header_title->font();
        htf.setPixelSize(14);
        htf.setWeight(QFont::DemiBold);
        hybrid_header_title->setFont(htf);
        hdr_layout->addWidget(hybrid_header_title);

        hdr_layout->addStretch();

        search = new QLineEdit;
        search->setPlaceholderText(word("search", "Search"));
        search->setClearButtonEnabled(true);
        QPalette sp = search->palette();
        sp.setColor(QPalette::PlaceholderText, dark ? QColor(255, 255, 255, 130) : QColor(0, 0, 0, 120));
        search->setPalette(sp);
        hybrid_search_icon = search->addAction(
            magnifyingGlass(sp.color(QPalette::PlaceholderText)), QLineEdit::LeadingPosition);
        search->setFixedSize(188, 28);
        search->setStyleSheet(
            QStringLiteral("QLineEdit { background: %1; color: palette(text); border: 1px solid %2;"
                           " border-radius: 7px; padding: 2px 6px; }"
                           "QLineEdit:focus { border-color: palette(highlight); }")
                .arg(dark ? QStringLiteral("rgba(255,255,255,20)") : QStringLiteral("rgba(0,0,0,12)"),
                    SettingsUI::cssRgba(SettingsUI::cardBorderColor(palette()))));
        hdr_layout->addWidget(search);
        host_layout->addWidget(hybrid_header);

        hybrid_header_line = new QFrame;
        hybrid_header_line->setFrameShape(QFrame::HLine);
        hybrid_header_line->setFixedHeight(1);
        hybrid_header_line->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                                              .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
        host_layout->addWidget(hybrid_header_line);

        // Overview page (index 0): User profile banner + flat 8-column grid + Reset footer
        QVariantMap hybrid_looks;
        hybrid_looks.insert(QStringLiteral("columns"), 8);
        hybrid_looks.insert(QStringLiteral("cell_pitch"), 82);
        hybrid_looks.insert(QStringLiteral("first_cell_middle"), 63);
        hybrid_looks.insert(QStringLiteral("icon_size"), 42);
        hybrid_looks.insert(QStringLiteral("icon_top"), 10);
        hybrid_looks.insert(QStringLiteral("label_baseline"), 67);
        hybrid_looks.insert(QStringLiteral("label_line_pitch"), 14);
        hybrid_looks.insert(QStringLiteral("line_pitch"), 88);
        hybrid_looks.insert(QStringLiteral("group_bottom"), 12);
        hybrid_looks.insert(QStringLiteral("label_font_size"), 11);
        hybrid_looks.insert(QStringLiteral("flat"), true);

        overview = new Overview(groups, hybrid_looks);
        overview->setFixedSize(overview->sizeHint());
        connect(overview, &Overview::chosen, this, &SettingsWindow::showPane);
        connect(search, &QLineEdit::textChanged, this, [this](const QString& text) {
            if (!text.isEmpty() && pages->currentIndex() != 0)
            {
                showOverview();
            }
            overview->mark(text);
        });
        connect(search, &QLineEdit::returnPressed, this, [this]() {
            const QString found = search->text().isEmpty() ? QString() : overview->firstWith(search->text());
            if (!found.isEmpty())
            {
                search->clear();
                showPane(found);
            }
        });
        overview->setFocusPolicy(Qt::ClickFocus);

        QWidget* placeholder = pages->widget(0);
        pages->removeWidget(placeholder);
        delete placeholder;

        auto* front = new QWidget;
        auto* front_rows = new QVBoxLayout(front);
        front_rows->setContentsMargins(0, 0, 0, 0);
        front_rows->setSpacing(0);

        // Top User Profile banner (96 px tall)
        auto* banner = new QWidget;
        banner->setFixedHeight(96);
        auto* banner_row = new QHBoxLayout(banner);
        banner_row->setContentsMargins(20, 12, 20, 12);
        banner_row->setSpacing(12);

        struct passwd* pw = getpwuid(getuid());
        const QString uname = pw ? QString::fromLocal8Bit(pw->pw_name) : qEnvironmentVariable("USER");
        const QString gecos = pw ? QString::fromLocal8Bit(pw->pw_gecos).section(QLatin1Char(','), 0, 0) : QString();
        const QString display_name = gecos.isEmpty() ? uname : gecos;
        const QString home = pw ? QString::fromLocal8Bit(pw->pw_dir) : QDir::homePath();
        QString initials;
        for (const QString& part : display_name.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        {
            initials.append(part.left(1).toUpper());
            if (initials.size() >= 2)
            {
                break;
            }
        }
        if (initials.isEmpty())
        {
            initials = QStringLiteral("U");
        }

        auto* profile_btn = new HybridProfileButton([this]() { showPane(QStringLiteral("users")); }, banner);
        auto* pbtn_row = new QHBoxLayout(profile_btn);
        pbtn_row->setContentsMargins(6, 6, 12, 6);
        pbtn_row->setSpacing(14);

        hybrid_profile_avatar = new QLabel(profile_btn);
        hybrid_profile_avatar->setFixedSize(60, 60);
        hybrid_profile_avatar->setAttribute(Qt::WA_TransparentForMouseEvents);
        hybrid_profile_avatar->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        auto refresh_avatar = [this, home, uname, initials]() {
            QPixmap raw;
            for (const QString& p : {home + QStringLiteral("/.face"), home + QStringLiteral("/.face.icon"),
                     QStringLiteral("/var/lib/AccountsService/icons/") + uname})
            {
                if (QFile::exists(p) && raw.load(p))
                {
                    break;
                }
            }
            hybrid_profile_avatar->setPixmap(circularAvatar(raw, 60, initials, palette().color(QPalette::Highlight)));
        };
        refresh_avatar();
        pbtn_row->addWidget(hybrid_profile_avatar, 0, Qt::AlignVCenter);

        auto* face_watcher = new QFileSystemWatcher(banner);
        face_watcher->addPath(home);
        connect(face_watcher, &QFileSystemWatcher::directoryChanged, banner, refresh_avatar);
        if (QFileInfo::exists(home + QStringLiteral("/.face")))
        {
            face_watcher->addPath(home + QStringLiteral("/.face"));
            connect(face_watcher, &QFileSystemWatcher::fileChanged, banner, refresh_avatar);
        }

        auto* text_col = new QVBoxLayout;
        text_col->setSpacing(3);
        text_col->addStretch();
        hybrid_profile_name = new QLabel(display_name, profile_btn);
        hybrid_profile_name->setAttribute(Qt::WA_TransparentForMouseEvents);
        hybrid_profile_name->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        QFont nf = hybrid_profile_name->font();
        nf.setPixelSize(17);
        nf.setWeight(QFont::DemiBold);
        hybrid_profile_name->setFont(nf);
        text_col->addWidget(hybrid_profile_name);
        hybrid_profile_subtitle = new QLabel(
            word("hybrid_profile_subtitle", "User Account, Internet Accounts & Settings"), profile_btn);
        hybrid_profile_subtitle->setAttribute(Qt::WA_TransparentForMouseEvents);
        hybrid_profile_subtitle->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;")
                                                   .arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
        text_col->addWidget(hybrid_profile_subtitle);
        text_col->addStretch();
        pbtn_row->addLayout(text_col, 1);
        banner_row->addWidget(profile_btn, 1);

        banner_row->addStretch();
        banner_row->addWidget(makeFeaturedCell(
            QStringLiteral("system-users"), word("hybrid_account_label", "Account"),
            [this]() { showPane(QStringLiteral("users")); }));
        banner_row->addWidget(makeFeaturedCell(
            QStringLiteral("preferences-online-accounts"), word("hybrid_accounts_label", "Internet\nAccounts"),
            [this]() { showPane(QStringLiteral("accounts")); }));
        front_rows->addWidget(banner);

        hybrid_banner_line = new QFrame;
        hybrid_banner_line->setFrameShape(QFrame::HLine);
        hybrid_banner_line->setFixedHeight(1);
        hybrid_banner_line->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                                              .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
        front_rows->addWidget(hybrid_banner_line);

        front_rows->addWidget(overview);

        auto* reset_all = new QPushButton(word("reset_all", "Reset All Settings…"));
        connect(reset_all, &QPushButton::clicked, this, &SettingsWindow::resetAll);
        auto* reset_row = new QHBoxLayout;
        reset_row->setContentsMargins(0, 6, 14, 12);
        reset_row->addStretch();
        reset_row->addWidget(reset_all);
        front_rows->addLayout(reset_row);
        pages->insertWidget(0, front);

        host_layout->addWidget(pages, 1);
        setCentralWidget(hybrid_host);

        makeMenus(words);

        setFixedWidth(overview->sizeHint().width());
        showOverview();
        return;
    }

    overview =
        new Overview(groups, choices.themeTable(QStringLiteral("settings")).value(QStringLiteral("overview")).toMap());
    connect(overview, &Overview::chosen, this, &SettingsWindow::showPane);
    connect(search, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (!text.isEmpty() && pages->currentIndex() != 0)
        {
            showOverview();
        }
        overview->mark(text);
    });
    connect(search, &QLineEdit::returnPressed, this, [this]() {
        const QString found = search->text().isEmpty() ? QString() : overview->firstWith(search->text());
        if (!found.isEmpty())
        {
            search->clear();
            showPane(found);
        }
    });
    // The overview takes the focus itself, so no pane button stands marked
    // before a key is touched; Tab still reaches the buttons.
    overview->setFocusPolicy(Qt::ClickFocus);
    QWidget* placeholder = pages->widget(0);
    pages->removeWidget(placeholder);
    delete placeholder;
    auto* front = new QWidget;
    auto* front_rows = new QVBoxLayout(front);
    front_rows->setContentsMargins(0, 0, 0, 0);
    front_rows->addWidget(overview);
    // The window is as wide as the overview: the button's room is its own row's.
    auto* reset_all = new QPushButton(word("reset_all", "Reset All Settings…"));
    connect(reset_all, &QPushButton::clicked, this, &SettingsWindow::resetAll);
    auto* reset_row = new QHBoxLayout;
    const int reset_margin = 12;
    reset_row->setContentsMargins(0, 0, reset_margin, reset_margin);
    reset_row->addStretch();
    reset_row->addWidget(reset_all);
    front_rows->addLayout(reset_row);
    pages->insertWidget(0, front);

    makeMenus(words);

    // Not resizable by hand: it takes each page's own height.
    setFixedWidth(overview->sizeHint().width());
    showOverview();
}

QString SettingsWindow::word(const char* key, const char* fallback) const
{
    return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
}

bool SettingsWindow::askFirst(const QString& question, const QString& note, const QString& button)
{
    QMessageBox asking(this);
    asking.setWindowTitle(windowTitle());
    asking.setIcon(QMessageBox::Warning);
    asking.setText(question);
    asking.setInformativeText(note);
    QPushButton* go = asking.addButton(button, QMessageBox::DestructiveRole);
    QPushButton* cancel = asking.addButton(word("cancel", "Cancel"), QMessageBox::RejectRole);
    // Return and Escape leave everything as it is.
    asking.setDefaultButton(cancel);
    asking.setEscapeButton(cancel);
    asking.exec();
    return asking.clickedButton() == go;
}

void SettingsWindow::restoreDefaults(const QString& name)
{
    const QString title = pane_titles.value(name);
    if (!askFirst(word("restore_defaults_question", "Restore the defaults of %1?").arg(title),
            word("restore_defaults_note", "Your choices in this pane are replaced by the desktop's own. This can't be "
                                          "undone."),
            word("restore_defaults_button", "Restore Defaults")))
    {
        return;
    }
    // The icon themes and appearance overrides are the choices here that the
    // session must rewrite its files for at once; the others are read at the
    // next login or by the shell.
    const QStringList icon_themes = icon_theme_choices(choices);
    const QVariant prev_accent = choices.current(QStringLiteral("appearance"), QStringLiteral("accent"));
    const QVariant prev_font = choices.current(QStringLiteral("appearance"), QStringLiteral("font"));
    const QString problem = choices.remove(pane_choices(name));
    if (!problem.isEmpty())
    {
        QMessageBox::warning(this, windowTitle(), problem);
    }
    if (icon_theme_choices(choices) != icon_themes ||
        choices.current(QStringLiteral("appearance"), QStringLiteral("accent")) != prev_accent ||
        choices.current(QStringLiteral("appearance"), QStringLiteral("font")) != prev_font)
    {
        apply_icon_theme(choices);
    }
    remakePane(name);
}

void SettingsWindow::resetAll()
{
    if (!askFirst(word("reset_all_question", "Reset all settings?"),
            word("reset_all_note", "Every choice you made is replaced by the desktop's own, including the Dock's "
                                   "contents, app icons and names, and keyboard shortcuts. A copy is kept as %1. Some "
                                   "changes take effect the next time you log in.")
                .arg(QString(choices.backupFile())
                        .replace(QRegularExpression(QStringLiteral("^") + QRegularExpression::escape(QDir::homePath())),
                            QStringLiteral("~"))),
            word("reset_all_button", "Reset All")))
    {
        return;
    }
    // As in restoreDefaults; this also covers an icon theme or font picked
    // just before, whose wait to apply ends with its pane.
    const QStringList icon_themes = icon_theme_choices(choices);
    const QVariant prev_accent = choices.current(QStringLiteral("appearance"), QStringLiteral("accent"));
    const QVariant prev_font = choices.current(QStringLiteral("appearance"), QStringLiteral("font"));
    const QString problem = choices.removeAll();
    if (!problem.isEmpty())
    {
        QMessageBox::warning(this, windowTitle(), problem);
    }
    if (icon_theme_choices(choices) != icon_themes ||
        choices.current(QStringLiteral("appearance"), QStringLiteral("accent")) != prev_accent ||
        choices.current(QStringLiteral("appearance"), QStringLiteral("font")) != prev_font)
    {
        apply_icon_theme(choices);
    }
    for (const QString& name : pane_widgets.keys())
    {
        remakePane(name);
    }
}

void SettingsWindow::remakePane(const QString& name)
{
    QWidget* old_pane = pane_widgets.value(name);
    QWidget* page = pages->widget(pane_pages.value(name));
    QWidget* new_pane = makePane(name);
    if (old_pane == nullptr || page == nullptr || new_pane == nullptr)
    {
        delete new_pane;
        return;
    }
    QLayout* host_layout = old_pane->parentWidget() ? old_pane->parentWidget()->layout() : page->layout();
    delete host_layout->replaceWidget(old_pane, new_pane);
    old_pane->hide();
    old_pane->deleteLater();
    // A widget put into a window already shown stays hidden until told.
    new_pane->show();
    pane_widgets.insert(name, new_pane);
    // Once the layout has taken the new pane's size.
    QTimer::singleShot(0, this, &SettingsWindow::fitHeight);
}

// In the desktop's menu bar, as a Mac's System Preferences has them: View
// moves about (back and forward, the overview, the search field, and every
// pane by name), Window minimises and closes.
void SettingsWindow::makeMenus(const QVariantMap& words)
{
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    QMenuBar* bar = AppMenuBuilder::obtainMenuBar(this);
    const QString appLabel = program_name.isEmpty() ? QStringLiteral("System Settings") : program_name;
    AppMenuBuilder::addAppMenu(bar, this, {
        appLabel,
        QStringLiteral("%1 — Configure your Mavernix desktop.").arg(appLabel),
        sidebar_mode ? FinderEra::BigSur : FinderEra::Yosemite,
        {},
        {},
        QString(),
    });

    QMenu* view = bar->addMenu(word("menu_view", "View"));
    back_action = view->addAction(
        word("menu_back", "Back"), QKeySequence(Qt::CTRL | Qt::Key_BracketLeft), this, [this]() { stepInHistory(-1); });
    forward_action = view->addAction(word("menu_forward", "Forward"), QKeySequence(Qt::CTRL | Qt::Key_BracketRight),
        this, [this]() { stepInHistory(1); });
    if (!sidebar_mode)
    {
        view->addAction(
            word("menu_show_all", "Show All"), QKeySequence(Qt::CTRL | Qt::Key_L), this, &SettingsWindow::showOverview);
    }
    view->addAction(word("menu_search", "Search"), QKeySequence::Find, this, [this]() {
        if (sidebar_mode && sidebar != nullptr)
        {
            sidebar->focusSearch();
        }
        else if (search != nullptr)
        {
            search->setFocus();
            search->selectAll();
        }
    });
    view->addSeparator();
    QStringList names = pane_titles.keys();
    std::sort(names.begin(), names.end(), [this](const QString& first, const QString& second) {
        return pane_titles.value(first).localeAwareCompare(pane_titles.value(second)) < 0;
    });
    for (const QString& name : names)
    {
        // "&" would mark a shortcut letter, as in "Dock & Menu Bar".
        const QString title = QString(pane_titles.value(name)).replace(QLatin1Char('&'), QStringLiteral("&&"));
        view->addAction(title, this, [this, name]() { showPane(name); });
    }

    QMenu* window = menuBar()->addMenu(word("menu_window", "Window"));
    window->addAction(
        word("menu_minimize", "Minimize"), QKeySequence(Qt::CTRL | Qt::Key_M), this, &QWidget::showMinimized);
    window->addAction(word("menu_close", "Close"), QKeySequence::Close, this, &QWidget::close);

    AppMenuBuilder::addHelpMenu(bar, this, appLabel,
                                QStringLiteral("Use Ctrl+F to search settings, Ctrl+[ / Ctrl+] to go back and forward."));
}

QWidget* SettingsWindow::makePane(const QString& name)
{
    if (name == QLatin1String("general"))
    {
        auto* pane = new GeneralPane(choices);
        connect(pane, &GeneralPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("control_center"))
    {
        auto* pane = new ControlCenterPane(choices);
        connect(pane, &ControlCenterPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("battery"))
    {
        auto* pane = new BatteryPane(choices);
        connect(pane, &BatteryPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("lock_screen"))
    {
        return new LockScreenPane(choices);
    }
    if (name == QLatin1String("focus"))
    {
        auto* pane = new FocusPane(choices);
        connect(pane, &FocusPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("screen_time"))
    {
        return new ScreenTimePane(choices);
    }
    if (name == QLatin1String("privacy"))
    {
        auto* pane = new PrivacyPane(choices);
        connect(pane, &PrivacyPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("about"))
    {
        auto* pane = new AboutPane(choices);
        connect(pane, &AboutPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("updates"))
    {
        auto* pane = new UpdatesPane(choices);
        connect(pane, &UpdatesPane::updateCountChanged, this, [this](int count) {
            if (sidebar != nullptr)
            {
                sidebar->setUpdateCount(count);
            }
        });
        return pane;
    }
    if (name == QLatin1String("dock"))
    {
        if (hybrid_mode)
        {
            auto* pane = new HybridDockPane(choices);
            connect(pane, &HybridDockPane::openPaneRequested, this, &SettingsWindow::showPane);
            return pane;
        }
        return new DockPane(choices);
    }
    if (name == QLatin1String("icons"))
    {
        return new IconsPane(choices);
    }
    if (name == QLatin1String("theme"))
    {
        auto* pane = new ThemePane(choices);
        connect(pane, &ThemePane::iconStyleChanged, this,
            [this](const QString& style, const QString& tone, const QColor& accent) {
            if (sidebar != nullptr)
            {
                sidebar->setIconStyle(style, tone, accent);
            }
        });
        return pane;
    }
    if (name == QLatin1String("desktop"))
    {
        return new DesktopPane(choices);
    }
    if (name == QLatin1String("sound"))
    {
        return new SoundPane(choices);
    }
    if (name == QLatin1String("trackpad"))
    {
        return new TrackpadPane(choices);
    }
    if (name == QLatin1String("mouse"))
    {
        return new MousePane(choices);
    }
    if (name == QLatin1String("network"))
    {
        return new NetworkPane(choices);
    }
    if (name == QLatin1String("energy"))
    {
        return new EnergyPane(choices);
    }
    if (name == QLatin1String("display"))
    {
        return new DisplayPane(choices);
    }
    if (name == QLatin1String("desktops"))
    {
        return new DesktopsPane(choices);
    }
    if (name == QLatin1String("windows"))
    {
        auto* pane = new WindowsPane(choices);
        connect(pane, &WindowsPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("extensions"))
    {
        return new ExtensionsPane(choices);
    }
    if (name == QLatin1String("toolkits"))
    {
        return new ToolkitsPane(choices);
    }
    if (name == QLatin1String("bluetooth"))
    {
        return new BluetoothPane(choices);
    }
    if (name == QLatin1String("keyboard"))
    {
        return makeKeyboardPane();
    }
    if (name == QLatin1String("defaults"))
    {
        return new DefaultsPane(choices);
    }
    if (name == QLatin1String("startup"))
    {
        return new StartupPane(choices);
    }
    if (name == QLatin1String("notifications"))
    {
        return new NotificationsPane(choices);
    }
    if (name == QLatin1String("search"))
    {
        return new SearchPane(choices);
    }
    if (name == QLatin1String("datetime"))
    {
        return new DateTimePane(choices);
    }
    if (name == QLatin1String("users"))
    {
        auto* pane = new UsersPane(choices);
        connect(pane, &UsersPane::openPaneRequested, this, &SettingsWindow::showPane);
        return pane;
    }
    if (name == QLatin1String("accounts"))
    {
        return new AccountsPane(choices);
    }
    if (name == QLatin1String("printers"))
    {
        return new PrintersPane(choices);
    }
    if (name == QLatin1String("accessibility"))
    {
        return new AccessibilityPane(choices);
    }

    return nullptr;
}

// The keyboard's page: SegmentedControl in sidebar mode, tabs in classic mode.
QWidget* SettingsWindow::makeKeyboardPane()
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    if (!sidebar_mode && !hybrid_mode)
    {
        auto* tabs = new QTabWidget;
        tabs->addTab(new KeyboardPane(choices), word("keyboard_tab_shortcuts", "Shortcuts"));
        tabs->addTab(new InputSourcesPane(choices), word("keyboard_tab_input_sources", "Input Sources"));
        return tabs;
    }

    auto* host = new QWidget;
    host->setFixedWidth(intro_width_px);
    auto* layout = new QVBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    layout->addWidget(SettingsUI::makeHeroBanner(QColor(0x63, 0x63, 0x66), QStringLiteral("input-keyboard"),
        word("keyboard_title", "Keyboard"),
        word("keyboard_intro", "Customize keyboard shortcuts, function keys, and input sources."), nullptr, host));

    auto* seg = new SettingsUI::SegmentedControl(host);
    seg->addSegment(word("keyboard_tab_shortcuts", "Shortcuts"));
    seg->addSegment(word("keyboard_tab_input_sources", "Input Sources"));
    layout->addWidget(seg);

    auto* stack = new QStackedWidget(host);
    stack->addWidget(new KeyboardPane(choices));
    stack->addWidget(new InputSourcesPane(choices));
    layout->addWidget(stack);

    const auto syncPolicy = [stack](int index) {
        stack->setCurrentIndex(index);
        for (int i = 0; i < stack->count(); ++i)
        {
            stack->widget(i)->setSizePolicy(
                QSizePolicy::Preferred, i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        }
        stack->updateGeometry();
    };
    connect(seg, &SettingsUI::SegmentedControl::currentChanged, host, syncPolicy);
    syncPolicy(0);
    return host;
}

void SettingsWindow::showPane(const QString& name)
{
    if (!pane_pages.contains(name))
    {
        QWidget* pane = makePane(name);
        if (pane == nullptr)
        {
            return;
        }
        const KnownPane* known = nullptr;
        for (const KnownPane& candidate : known_panes)
        {
            if (name == QLatin1String(candidate.name))
            {
                known = &candidate;
                break;
            }
        }
        const QString title = known
            ? words.value(name + QStringLiteral("_title"), QLatin1String(known->title)).toString()
            : name;

        auto* page = new QWidget;
        page->setObjectName(QStringLiteral("settingsPage"));
        auto* page_rows = new QVBoxLayout(page);
        if (sidebar_mode)
        {
            page_rows->setContentsMargins(24, 14, 24, 20);
        }
        else
        {
            const int page_margin = 20;
            page_rows->setContentsMargins(page_margin, page_margin, page_margin, page_margin);
        }
        page_rows->addWidget(pane, 0, Qt::AlignHCenter | Qt::AlignTop);
        page_rows->addStretch();
        if (!pane_choices(name).isEmpty())
        {
            auto* restore = new QPushButton(word("restore_defaults", "Restore Defaults…"));
            connect(restore, &QPushButton::clicked, this, [this, name]() { restoreDefaults(name); });
            page_rows->addWidget(restore, 0, Qt::AlignRight);
        }
        pane_widgets.insert(name, pane);
        pane_pages.insert(name, pages->addWidget(page));
        if (!sidebar_mode)
        {
            page->installEventFilter(this);
        }
        pane_titles.insert(name, QString(title).replace(QLatin1Char('\n'), QLatin1Char(' ')));
    }
    visit(name);
}

void SettingsWindow::showPaneAndHighlight(const QString& name, const QString& targetText)
{
    showPane(name);
    if (targetText.isEmpty())
    {
        return;
    }
    QTimer::singleShot(40, this, [this, name, targetText]() {
        QWidget* pane = pane_widgets.value(name);
        if (pane == nullptr)
        {
            return;
        }
        QWidget* match = nullptr;
        for (QLabel* lbl : pane->findChildren<QLabel*>())
        {
            if (lbl->text().contains(targetText, Qt::CaseInsensitive))
            {
                match = lbl;
                break;
            }
        }
        if (match == nullptr)
        {
            for (QAbstractButton* btn : pane->findChildren<QAbstractButton*>())
            {
                if (btn->text().contains(targetText, Qt::CaseInsensitive))
                {
                    match = btn;
                    break;
                }
            }
        }
        if (match == nullptr)
        {
            return;
        }
        if (scroll_area != nullptr)
        {
            scroll_area->ensureWidgetVisible(match, 0, 80);
        }
        const QPointer<QWidget> target = match;
        const QString prevStyle = match->styleSheet();
        const QColor acc = palette().color(QPalette::Highlight);
        match->setStyleSheet(prevStyle + QStringLiteral(
            " background-color: rgba(%1, %2, %3, 60); border-radius: 5px;")
            .arg(acc.red()).arg(acc.green()).arg(acc.blue()));
        QTimer::singleShot(1400, this, [target, prevStyle]() {
            if (target != nullptr)
            {
                target->setStyleSheet(prevStyle);
            }
        });
    });
}

void SettingsWindow::showOverview()
{
    if (sidebar_mode)
    {
        if (history.isEmpty() && sidebar != nullptr && !sidebar->firstPaneName().isEmpty())
        {
            visit(sidebar->firstPaneName());
        }
        if (sidebar != nullptr)
        {
            sidebar->focusSearch();
        }
        return;
    }
    visit(QString());
}

void SettingsWindow::visit(const QString& name)
{
    // Forget what lay ahead, as in a browser.
    while (history.size() > history_place + 1)
    {
        history.removeLast();
    }
    if (history.isEmpty() || history.last() != name)
    {
        history.append(name);
    }
    history_place = int(history.size()) - 1;
    showPlace();
}

void SettingsWindow::stepInHistory(int by)
{
    const int place = history_place + by;
    if (place < 0 || place >= history.size())
    {
        return;
    }
    history_place = place;
    showPlace();
}

void SettingsWindow::showPlace()
{
    const QString name = history.value(history_place);
    if (sidebar_mode)
    {
        const int index = pane_pages.value(name, 0);
        pages->setCurrentIndex(index);
        for (int i = 0; i < pages->count(); ++i)
        {
            const bool shown = (i == index);
            pages->widget(i)->setSizePolicy(
                QSizePolicy::Preferred, shown ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        }
        pages->updateGeometry();
        pages->adjustSize();
        const QString title = pane_titles.value(name, program_name);
        setWindowTitle(title);
        if (sidebar_header_title != nullptr)
        {
            sidebar_header_title->setText(title);
        }
        if (sidebar != nullptr)
        {
            sidebar->selectPane(name);
        }
        if (scroll_area != nullptr)
        {
            scroll_area->verticalScrollBar()->setValue(0);
        }
        back_button->setEnabled(history_place > 0);
        forward_button->setEnabled(history_place + 1 < history.size());
        back_action->setEnabled(back_button->isEnabled());
        forward_action->setEnabled(forward_button->isEnabled());
        return;
    }

    const bool is_overview = name.isEmpty();
    const int index = is_overview ? 0 : pane_pages.value(name);
    const bool animated = isVisible() && index != pages->currentIndex() &&
                          page_motion.value(QStringLiteral("kind")).toString() == QLatin1String("resize");
    // A change of page still under way ends here, so its pictures are not
    // in the picture taken of the page now left.
    endTransition();
    const QPixmap left_page = animated ? pages->grab() : QPixmap();
    const int left_height = height();

    pages->setCurrentIndex(index);
    const QString shown_title = is_overview ? program_name : pane_titles.value(name);
    setWindowTitle(shown_title);
    if (hybrid_header_title != nullptr)
    {
        hybrid_header_title->setText(shown_title);
    }
    if (show_all_button != nullptr)
    {
        show_all_button->setEnabled(!is_overview);
    }
    if (hybrid_mode && !is_overview)
    {
        if (QScrollArea* sa = pane_scrolls.value(name))
        {
            sa->verticalScrollBar()->setValue(0);
        }
    }
    // Not while searching: the field keeps the keyboard.
    if (is_overview && !search->hasFocus())
    {
        overview->setFocus();
    }
    back_button->setEnabled(history_place > 0);
    forward_button->setEnabled(history_place + 1 < history.size());
    back_action->setEnabled(back_button->isEnabled());
    forward_action->setEnabled(forward_button->isEnabled());

    // The window takes the page's height: every page but the one shown
    // gives up its claim to room, else the highest page would decide.
    for (int index = 0; index < pages->count(); index++)
    {
        const bool shown = index == pages->currentIndex();
        pages->widget(index)->setSizePolicy(
            QSizePolicy::Preferred, shown ? QSizePolicy::Preferred : QSizePolicy::Ignored);
    }
    fitHeight();
    if (animated)
    {
        changePage(left_page, left_height);
    }
}

// Screen height kept clear of the window: menu bar, title bar and dock.
static const int screen_room_px = 140;

void SettingsWindow::fitHeight()
{
    if (sidebar_mode)
    {
        return;
    }
    // Only the height follows the page: the width is the overview's, fixed.
    pages->updateGeometry();
    // Never taller than the screen leaves room for: a page that doesn't fit
    // gets its least height (a list gives way) instead of parts drawn over
    // each other. The room is for the menu bar, the title bar and the dock.
    int wanted = sizeHint().height();
    if (hybrid_mode)
    {
        const QString cur = history.value(history_place);
        if (cur.isEmpty())
        {
            // Header (50) + hairline (1) + profile banner (96) + hairline (1) + overview + Reset row (48)
            wanted = 50 + 1 + 96 + 1 + overview->sizeHint().height() + 48;
        }
        else if (cur == QLatin1String("dock"))
        {
            wanted = 560;
        }
        else
        {
            wanted = std::max(wanted, 520);
        }
    }
    if (const QScreen* shown_on = screen())
    {
        const int room = shown_on->availableGeometry().height() - screen_room_px;
        wanted = std::min(wanted, std::max(minimumSizeHint().height(), room));
    }
    if (resizing->state() == QAbstractAnimation::Running)
    {
        // The page changed its mind on the way; the motion goes on there.
        resizing->setEndValue(wanted);
        return;
    }
    setFixedHeight(wanted);
}

void SettingsWindow::changePage(const QPixmap& leftPage, int leftHeight)
{
    // The new page, laid out once at its own height, as a picture: the
    // window's height changes on every frame, and the page itself would be
    // laid out anew on each.
    layout()->activate();
    const QPixmap new_page = pages->grab();
    const int new_height = height();

    // Over the real pages until the motion is done: the new page's picture,
    // and the left page's fading out above it.
    transition = new QWidget(pages);
    transition->setAttribute(Qt::WA_TransparentForMouseEvents);
    transition->setGeometry(0, 0, pages->width(),
        std::max(
            new_page.deviceIndependentSize().toSize().height(), leftPage.deviceIndependentSize().toSize().height()));
    const auto picture_of = [this](const QPixmap& page) {
        auto* shown = new QLabel(transition);
        shown->setPixmap(page);
        shown->setGeometry(QRect(QPoint(0, 0), page.deviceIndependentSize().toSize()));
        return shown;
    };
    picture_of(new_page);
    QLabel* left = picture_of(leftPage);
    auto* opacity = new QGraphicsOpacityEffect(left);
    left->setGraphicsEffect(opacity);
    auto* fading = new QPropertyAnimation(opacity, "opacity", transition);
    fading->setStartValue(1.0);
    fading->setEndValue(0.0);
    transition->show();

    // Timed as AppKit times a window's resizing: duration_ms for a change of
    // 150 points, a larger one taking longer in proportion; the fade along
    // with it, but never quicker than half the time for 150 points.
    const int points_per_duration = 150;
    const int duration_ms = page_motion.value(QStringLiteral("duration_ms"), 200).toInt();
    const int resize_ms = std::abs(new_height - leftHeight) * duration_ms / points_per_duration;
    fading->setDuration(std::max(duration_ms / 2, resize_ms));
    connect(fading, &QAbstractAnimation::finished, this, &SettingsWindow::endTransition);
    fading->start();

    if (resize_ms > 0)
    {
        setFixedHeight(leftHeight);
        resizing->setDuration(resize_ms);
        resizing->setStartValue(leftHeight);
        resizing->setEndValue(new_height);
        resizing->start();
    }
}

void SettingsWindow::endTransition()
{
    if (transition == nullptr)
    {
        return;
    }
    if (resizing->state() == QAbstractAnimation::Running)
    {
        resizing->stop();
        setFixedHeight(resizing->endValue().toInt());
    }
    delete transition;
}

bool SettingsWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (sidebar_mode)
    {
        return QMainWindow::eventFilter(watched, event);
    }
    if (event->type() == QEvent::LayoutRequest && watched == pages->currentWidget())
    {
        // After the page has laid itself out anew.
        QTimer::singleShot(0, this, &SettingsWindow::fitHeight);
    }
    return QMainWindow::eventFilter(watched, event);
}

void SettingsWindow::saveSidebarHeight()
{
    if (!sidebar_mode || height() < 480)
    {
        return;
    }
    QSettings ui_prefs(QStringLiteral("mavernix"), QStringLiteral("mavernix-settings"));
    ui_prefs.setValue(QStringLiteral("sidebar/window_height"), height());
    ui_prefs.sync();
}

void SettingsWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (sidebar_mode && isVisible() && height() >= 480 && sidebar_save_timer != nullptr)
    {
        sidebar_save_timer->start();
    }
}

void SettingsWindow::closeEvent(QCloseEvent* event)
{
    if (sidebar_save_timer != nullptr && sidebar_save_timer->isActive())
    {
        sidebar_save_timer->stop();
    }
    saveSidebarHeight();
    QMainWindow::closeEvent(event);
}

void SettingsWindow::restyleChrome()
{
    const bool dark = SettingsUI::isDarkPalette(palette());
    const QColor div_col = SettingsUI::dividerColor(palette());
    const QString div_css = QStringLiteral("background-color: %1; border: none;")
                                .arg(SettingsUI::cssRgba(div_col));
    const QColor text_col = palette().color(QPalette::Text);

    if (sidebar_mode)
    {
        if (sidebar_divider != nullptr)
        {
            sidebar_divider->setStyleSheet(QStringLiteral("QFrame { %1 }").arg(div_css));
        }
        if (sidebar_header_line != nullptr)
        {
            sidebar_header_line->setStyleSheet(div_css);
        }
        const QColor cap_bg = dark ? QColor(0x2c, 0x2c, 0x2e) : QColor(0xff, 0xff, 0xff);
        const QColor cap_border = dark ? QColor(255, 255, 255, 34) : QColor(0, 0, 0, 26);
        const QColor cap_div = dark ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 24);
        const QColor cap_hover = dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 14);
        if (nav_capsule != nullptr)
        {
            nav_capsule->setStyleSheet(
                QStringLiteral("QFrame { background-color: %1; border: 1px solid %2; border-radius: 15px; }")
                    .arg(SettingsUI::cssRgba(cap_bg), SettingsUI::cssRgba(cap_border)));
        }
        if (nav_capsule_divider != nullptr)
        {
            nav_capsule_divider->setStyleSheet(
                QStringLiteral("background-color: %1; border: none;").arg(SettingsUI::cssRgba(cap_div)));
        }
        const QString nav_btn_css =
            QStringLiteral("QToolButton { background: transparent; border: none; border-radius: 13px; }"
                           "QToolButton:hover:enabled { background-color: %1; }"
                           "QToolButton:disabled { opacity: 0.35; }")
                .arg(SettingsUI::cssRgba(cap_hover));
        if (back_button != nullptr)
        {
            back_button->setIcon(chevronIcon(true, text_col));
            back_button->setStyleSheet(nav_btn_css);
        }
        if (forward_button != nullptr)
        {
            forward_button->setIcon(chevronIcon(false, text_col));
            forward_button->setStyleSheet(nav_btn_css);
        }
    }

    if (hybrid_mode)
    {
        if (hybrid_header != nullptr)
        {
            QPalette hdr_pal = hybrid_header->palette();
            hdr_pal.setColor(QPalette::Window, dark ? QColor(0x32, 0x32, 0x36) : QColor(0xf6, 0xf6, 0xf8));
            hybrid_header->setPalette(hdr_pal);
        }
        if (hybrid_header_line != nullptr)
        {
            hybrid_header_line->setStyleSheet(div_css);
        }
        if (back_button != nullptr)
        {
            back_button->setIcon(chevronIcon(true, text_col));
        }
        if (forward_button != nullptr)
        {
            forward_button->setIcon(chevronIcon(false, text_col));
        }
        if (show_all_button != nullptr)
        {
            show_all_button->setIcon(gridIcon(text_col));
        }
        if (search != nullptr)
        {
            QPalette sp = search->palette();
            const QColor ph = dark ? QColor(255, 255, 255, 130) : QColor(0, 0, 0, 120);
            sp.setColor(QPalette::PlaceholderText, ph);
            search->setPalette(sp);
            if (hybrid_search_icon != nullptr)
            {
                hybrid_search_icon->setIcon(magnifyingGlass(ph));
            }
            search->setStyleSheet(
                QStringLiteral("QLineEdit { background: %1; color: palette(text); border: 1px solid %2;"
                               " border-radius: 7px; padding: 2px 6px; }"
                               "QLineEdit:focus { border-color: palette(highlight); }")
                    .arg(dark ? QStringLiteral("rgba(255,255,255,20)") : QStringLiteral("rgba(0,0,0,12)"),
                         SettingsUI::cssRgba(SettingsUI::cardBorderColor(palette()))));
        }
        if (hybrid_banner_line != nullptr)
        {
            hybrid_banner_line->setStyleSheet(div_css);
        }
        if (hybrid_profile_subtitle != nullptr)
        {
            hybrid_profile_subtitle->setStyleSheet(
                QStringLiteral("background: transparent; border: none; color: %1;")
                    .arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
        }
    }
}

void SettingsWindow::applyLiveTheme(const AppThemeSpec& spec)
{
    choices.reloadFromDisk();
    const QVariantMap settings_theme = choices.themeTable(QStringLiteral("settings"));
    SettingsUI::applyThemeTokens(
        settings_theme.value(QStringLiteral("sidebar")).toMap(),
        settings_theme.value(QStringLiteral("card")).toMap());
    UnifiedChrome::configureUnifiedSurface(this, spec);
    setPalette(QApplication::palette());
    if (auto* right_col = findChild<QWidget*>(QStringLiteral("settingsRightCanvas")))
    {
        QPalette right_pal = right_col->palette();
        right_pal.setColor(QPalette::Window, SettingsUI::canvasColor(palette()));
        right_col->setPalette(right_pal);
        right_col->setStyleSheet(SettingsUI::modernControlStyleSheet(palette()));
    }
    restyleChrome();
    if (sidebar)
    {
        sidebar->setPalette(QApplication::palette());
        sidebar->applyThemePalette();
        sidebar->applyUnifiedChrome(spec);
        const QString savedStyle =
            choices.current(QStringLiteral("appearance"), QStringLiteral("icon_style")).toString().trimmed().toLower();
        const QString savedTone =
            choices.current(QStringLiteral("appearance"), QStringLiteral("icon_style_tone")).toString().trimmed().toLower();
        sidebar->setIconStyle(savedStyle, savedTone, spec.accent);
        sidebar->update();
    }
    if (header_traffic_lights)
    {
        const bool sidebar_has_lights = sidebar_mode && sidebar && (spec.buttonSide == QLatin1String("left"));
        header_traffic_lights->setTheme(spec);
        header_traffic_lights->setVisible(spec.unifiedChrome && !sidebar_has_lights);
    }
    for (UnifiedChrome::UnifiedTitleDragFilter* df : header_drag_filters)
    {
        if (df)
        {
            df->setEnabled(spec.unifiedChrome);
            df->setDoubleClickAction(spec.titleDoubleClick);
        }
    }

    const bool themeSwitched = live_theme_initialized &&
                               (spec.desktopName != last_live_desktop || spec.dark != last_live_dark);
    live_theme_initialized = true;
    last_live_desktop = spec.desktopName;
    last_live_dark = spec.dark;
    if (themeSwitched)
    {
        const int savedScroll = scroll_area ? scroll_area->verticalScrollBar()->value() : 0;
        const QStringList paneNames = pane_widgets.keys();
        for (const QString& name : paneNames)
        {
            remakePane(name);
        }
        if (scroll_area != nullptr)
        {
            QScrollArea* sa = scroll_area;
            QTimer::singleShot(0, sa, [sa, savedScroll]() {
                if (sa->verticalScrollBar())
                {
                    sa->verticalScrollBar()->setValue(savedScroll);
                }
            });
        }
    }
    update();
}
