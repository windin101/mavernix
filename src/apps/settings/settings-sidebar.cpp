#include "settings-sidebar.hpp"
#include "settings-controls.hpp"
#include "unified-chrome.hpp"

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLinearGradient>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <vector>

namespace
{

enum SidebarRoles
{
    RoleKind = Qt::UserRole,
    RolePaneName = Qt::UserRole + 1,
    RoleKeywords = Qt::UserRole + 2,
    RoleSearchTitle = Qt::UserRole + 3,
    RoleIconName = Qt::UserRole + 4,
    RoleBadgeCount = Qt::UserRole + 5,
    RoleTargetText = Qt::UserRole + 6,
};

constexpr int kKindPane = 1;
constexpr int kKindSeparator = 2;
constexpr int kKindOption = 3;

struct OptionIndexEntry
{
    const char* pane;
    const char* label;
    const char* keywords;
    const char* target;
};

static const OptionIndexEntry kOptionIndex[] = {
    {"display", "Night Shift", "night shift warm temperature blue light color", "Night Shift"},
    {"display", "Display Scaling", "resolution scale hidpi retina", "Scaling"},
    {"display", "Display Brightness", "brightness backlight dim", "Brightness"},
    {"dock", "Minimize Effect (Genie / Scale)", "genie scale minimize animation effect", "Minimize windows using"},
    {"dock", "Open Application Indicators", "indicator dot running apps dock", "indicators for open"},
    {"dock", "Animate Opening Applications", "bounce opening animation dock", "Animate opening"},
    {"dock", "Dock Magnification", "magnification enlarge hover zoom dock", "Magnification"},
    {"dock", "Auto-hide Dock", "hide autohide dock", "Automatically hide"},
    {"dock", "Dock Position on Screen", "position bottom left right vertical side dock", "Position on screen"},
    {"dock", "Recent Apps in Dock", "suggested recent apps dock", "suggested and recent"},
    {"dock", "Desktop Stacks", "stacks group desktop icons files", "Use Desktop Stacks"},
    {"dock", "Click Wallpaper to Reveal Desktop", "wallpaper reveal desktop click", "Click wallpaper to reveal desktop"},
    {"dock", "Stage Manager", "stage manager recent apps strip desktop items", "Stage Manager"},
    {"desktop", "Desktop Grid Spacing", "grid spacing icon size text size label position desktop view options", "Grid spacing"},
    {"desktop", "Desktop View Options", "view options stacks sort clean up desktop item info icon preview", "Show Desktop View Options"},
    {"desktops", "Hot Corners", "hot corners active screen corners", "Hot Corners"},
    {"control_center", "Control Center Modules", "control center edit modules hide show", "Control Center Modules"},
    {"control_center", "Menu Bar Auto-hide", "menu bar hide fullscreen always", "Automatically hide and show the menu bar"},
    {"control_center", "Clock Opens Notification Center", "clock notification center panel", "Click clock to open"},
    {"control_center", "Translucent Menu Bar", "translucent glass menu bar", "Translucent menu bar"},
    {"notifications", "Notification Center Style", "floating cards push drawer notification", "Notification Center style"},
    {"notifications", "Banner Duration", "banner time seconds notification", "Banner duration"},
    {"focus", "Focus Profile", "dnd do not disturb work personal sleep focus", "Focus profile"},
    {"focus", "Scheduled Focus", "schedule hours quiet focus dnd", "Scheduled Focus"},
    {"screen_time", "Screen Time History", "screen time usage chart apps daily", "Most Used Today"},
    {"lock_screen", "Screen Saver Style", "screensaver ribbons clock slideshow photo", "Screen Saver style"},
    {"lock_screen", "Screen Saver Delay", "screensaver timeout inactive idle", "Start Screen Saver"},
    {"lock_screen", "Lock Screen Layout", "top clock center card lock screen", "Lock Screen layout"},
    {"lock_screen", "Require Password", "password lock sleep screen off", "Require password"},
    {"battery", "Power Mode", "low power mode balanced high performance battery", "Power mode"},
    {"battery", "Battery Health", "battery health capacity charge percentage", "Battery Status"},
    {"general", "Hostname / Computer Name", "hostname computer name local", "Hostname"},
    {"general", "Storage Breakdown", "disk storage space free used", "Root Volume"},
    {"general", "Language & Region", "locale language region keyboard layout", "System locale"},
    {"general", "Sharing (SSH / SMB / mDNS)", "ssh smb avahi sharing remote login", "Remote Login"},
    {"privacy", "Disk Encryption (LUKS)", "filevault encryption luks disk", "Disk encryption"},
    {"privacy", "System Firewall", "firewall ufw firewalld nftables iptables", "System firewall"},
    {"privacy", "Flatpak App Permissions", "flatpak permissions sandbox camera mic", "App Permissions"},
    {"theme", "Sidebar Icon Size", "sidebar icon size small medium large", "Sidebar icon size"},
    {"theme", "Show Scroll Bars", "scroll bars scrollbar automatically always", "Show scroll bars"},
    {"theme", "Liquid Glass / Translucency", "glass liquid opacity clear tinted", "Liquid Glass"},
    {"theme", "Solar Auto Dark Mode", "solar sunset sunrise dark mode schedule", "Schedule"},
    {"sound", "Alert Volume", "alert volume beep sound effects", "Alert volume"},
    {"keyboard", "Key Repeat Speed", "key repeat delay speed typing", "Key repeat"},
    {"trackpad", "Natural Scrolling", "natural scroll direction trackpad", "Natural scrolling"},
    {"trackpad", "Trackpad Gestures", "swipe pinch mission control expose gesture", "More Gestures"},
    {"search", "Spotlight Preview Pane", "preview pane spotlight search", "Preview Pane"},
    {"search", "Clipboard History", "clipboard history paste spotlight", "Clipboard History"},
    {"search", "Quick Actions", "quick actions spotlight commands", "Quick Actions"},
    {"accessibility", "Reduce Motion", "reduce motion animation accessibility", "Reduce motion"},
    {"accessibility", "Reduce Transparency", "reduce transparency blur glass accessibility", "Reduce transparency"},
    {"accessibility", "Shake Pointer to Locate", "shake cursor pointer find locate", "Shake mouse pointer"},
};

QIcon smallSearchIcon(const QColor& color)
{
    const int side = 16;
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(side * scale, side * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap));
        p.drawEllipse(QRectF(3.5, 3.5, 7.0, 7.0));
        p.drawLine(QPointF(9.5, 9.5), QPointF(12.5, 12.5));
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

QColor badgeColorForPane(const QString& name)
{
    if (name == QLatin1String("general")) return QColor(0x8e, 0x8e, 0x93);
    if (name == QLatin1String("control_center")) return QColor(0x58, 0x56, 0xd6);
    if (name == QLatin1String("battery")) return QColor(0x34, 0xc7, 0x59);
    if (name == QLatin1String("lock_screen")) return QColor(0x58, 0x56, 0xd6);
    if (name == QLatin1String("focus")) return QColor(0x58, 0x56, 0xd6);
    if (name == QLatin1String("screen_time")) return QColor(0x58, 0x56, 0xd6);
    if (name == QLatin1String("privacy")) return QColor(0x00, 0x7a, 0xff);
    if (name == QLatin1String("about")) return QColor(0x8e, 0x8e, 0x93);
    if (name == QLatin1String("updates")) return QColor(0x63, 0x63, 0x66);
    if (name == QLatin1String("network")) return QColor(0x00, 0x7a, 0xff);
    if (name == QLatin1String("bluetooth")) return QColor(0x00, 0x7a, 0xff);
    if (name == QLatin1String("notifications")) return QColor(0xff, 0x3b, 0x30);
    if (name == QLatin1String("sound")) return QColor(0xff, 0x2d, 0x55);
    if (name == QLatin1String("theme")) return QColor(0xaf, 0x52, 0xde);
    if (name == QLatin1String("accessibility")) return QColor(0x00, 0x7a, 0xff);
    if (name == QLatin1String("desktop")) return QColor(0x32, 0xad, 0xe6);
    if (name == QLatin1String("dock")) return QColor(0x58, 0x56, 0xd6);
    if (name == QLatin1String("desktops")) return QColor(0x5a, 0xc8, 0xfa);
    if (name == QLatin1String("windows")) return QColor(0x63, 0x63, 0x66);
    if (name == QLatin1String("search")) return QColor(0x8e, 0x8e, 0x93);
    if (name == QLatin1String("display")) return QColor(0x00, 0x7a, 0xff);
    if (name == QLatin1String("energy")) return QColor(0x34, 0xc7, 0x59);
    if (name == QLatin1String("users")) return QColor(0x58, 0x56, 0xd6);
    if (name == QLatin1String("accounts")) return QColor(0x00, 0x7a, 0xff);
    if (name == QLatin1String("datetime")) return QColor(0xff, 0x95, 0x00);
    if (name == QLatin1String("startup")) return QColor(0x63, 0x63, 0x66);
    if (name == QLatin1String("defaults")) return QColor(0x8e, 0x8e, 0x93);
    if (name == QLatin1String("icons")) return QColor(0xff, 0x95, 0x00);
    if (name == QLatin1String("toolkits")) return QColor(0xaf, 0x52, 0xde);
    if (name == QLatin1String("extensions")) return QColor(0x58, 0x56, 0xd6);
    if (name == QLatin1String("keyboard")) return QColor(0x63, 0x63, 0x66);
    if (name == QLatin1String("trackpad")) return QColor(0x63, 0x63, 0x66);
    if (name == QLatin1String("mouse")) return QColor(0x63, 0x63, 0x66);
    if (name == QLatin1String("printers")) return QColor(0x8e, 0x8e, 0x93);
    return QColor(0x8e, 0x8e, 0x93);
}

QIcon makeSidebarBadge(const QString& paneName, const QString& iconName, const QString& style = QString(),
    bool darkTone = false, const QColor& accent = QColor())
{
    const int size = 22;
    const QColor base = badgeColorForPane(paneName);
    const QString normStyle = style.trimmed().toLower();
    const QColor resolvedAccent = accent.isValid() ? accent : base;
    const QIcon source = QIcon::fromTheme(iconName + QStringLiteral("-symbolic"),
        QIcon::fromTheme(iconName, QIcon::fromTheme(QStringLiteral("preferences-system"))));

    QIcon out;
    for (const int dpr : {1, 2})
    {
        QPixmap pm(size * dpr, size * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);

        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);

        const QRectF badge(0.5, 0.5, size - 1.0, size - 1.0);
        QLinearGradient grad(badge.topLeft(), badge.bottomLeft());
        QColor borderColor(0, 0, 0, 32);
        QColor glyphColor(Qt::white);

        if (normStyle == QLatin1String("dark") && darkTone)
        {
            grad.setColorAt(0.0, QColor(0x2b, 0x2d, 0x34));
            grad.setColorAt(1.0, QColor(0x16, 0x17, 0x1c));
            borderColor = QColor(255, 255, 255, 42);
            glyphColor = base.lighter(115);
        }
        else if (normStyle == QLatin1String("clear"))
        {
            if (darkTone)
            {
                grad.setColorAt(0.0, QColor(0x34, 0x36, 0x3c));
                grad.setColorAt(1.0, QColor(0x1c, 0x1d, 0x22));
                borderColor = QColor(255, 255, 255, 85);
            }
            else
            {
                grad.setColorAt(0.0, QColor(0x8e, 0x92, 0x9a));
                grad.setColorAt(1.0, QColor(0x6e, 0x72, 0x7a));
                borderColor = QColor(255, 255, 255, 130);
            }
            glyphColor = Qt::white;
        }
        else if (normStyle == QLatin1String("tinted"))
        {
            if (darkTone)
            {
                grad.setColorAt(0.0, resolvedAccent.darker(260));
                grad.setColorAt(1.0, resolvedAccent.darker(380));
                borderColor = resolvedAccent;
                borderColor.setAlpha(155);
                glyphColor = resolvedAccent.lighter(135);
            }
            else
            {
                grad.setColorAt(0.0, resolvedAccent.lighter(145));
                grad.setColorAt(1.0, resolvedAccent.lighter(115));
                borderColor = resolvedAccent.darker(115);
                borderColor.setAlpha(110);
                glyphColor = resolvedAccent.darker(145);
            }
        }
        else
        {
            grad.setColorAt(0.0, base.lighter(115));
            grad.setColorAt(1.0, base.darker(108));
        }

        p.setPen(QPen(borderColor, 0.75));
        p.setBrush(grad);
        p.drawRoundedRect(badge, 5.5, 5.5);

        const int glyphSize = 14;
        const double off = (size - glyphSize) / 2.0;
        const QRectF glyphRect(off, off, glyphSize, glyphSize);
        if (paneName == QLatin1String("theme"))
        {
            // Half-filled contrast circle (Light / Dark appearance).
            p.setPen(QPen(glyphColor, 1.35));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(glyphRect.adjusted(1.0, 1.0, -1.0, -1.0));
            p.setPen(Qt::NoPen);
            p.setBrush(glyphColor);
            p.drawPie(glyphRect.adjusted(1.0, 1.0, -1.0, -1.0), 90 * 16, 180 * 16);
        }
        else if (paneName == QLatin1String("dock"))
        {
            // Screen outline with a horizontal Dock pill along the bottom.
            p.setPen(QPen(glyphColor, 1.25));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(glyphRect.adjusted(0.5, 1.5, -0.5, -1.5), 2.2, 2.2);
            p.setPen(Qt::NoPen);
            p.setBrush(glyphColor);
            p.drawRoundedRect(QRectF(glyphRect.left() + 2.5, glyphRect.bottom() - 4.4, glyphRect.width() - 5.0, 2.0),
                1.0, 1.0);
        }
        else if (paneName == QLatin1String("desktops"))
        {
            // 2x2 rounded workspace tiles (Mission Control).
            p.setPen(Qt::NoPen);
            p.setBrush(glyphColor);
            const double tile = 5.2;
            const double gap = 2.0;
            const double ox = glyphRect.left() + (glyphSize - (2 * tile + gap)) / 2.0;
            const double oy = glyphRect.top() + (glyphSize - (2 * tile + gap)) / 2.0;
            p.drawRoundedRect(QRectF(ox, oy, tile, tile), 1.3, 1.3);
            p.drawRoundedRect(QRectF(ox + tile + gap, oy, tile, tile), 1.3, 1.3);
            p.drawRoundedRect(QRectF(ox, oy + tile + gap, tile, tile), 1.3, 1.3);
            p.drawRoundedRect(QRectF(ox + tile + gap, oy + tile + gap, tile, tile), 1.3, 1.3);
        }
        else if (paneName == QLatin1String("accounts"))
        {
            // Clean @ glyph for Internet Accounts.
            QFont atFont = p.font();
            atFont.setPixelSize(13);
            atFont.setBold(true);
            p.setFont(atFont);
            p.setPen(glyphColor);
            p.drawText(glyphRect.adjusted(0.0, -1.0, 0.0, 0.0), Qt::AlignCenter, QStringLiteral("@"));
        }
        else if (paneName == QLatin1String("updates"))
        {
            // Crisp circular sync arrows for Software Update.
            p.setPen(QPen(glyphColor, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            const QRectF arcR = glyphRect.adjusted(1.5, 1.5, -1.5, -1.5);
            p.drawArc(arcR, 35 * 16, 130 * 16);
            p.drawArc(arcR, 215 * 16, 130 * 16);
        }
        else
        {
            QPixmap glyph = source.pixmap(glyphSize * dpr, glyphSize * dpr);
            if (!glyph.isNull())
            {
                QPixmap tinted(glyph.size());
                tinted.setDevicePixelRatio(glyph.devicePixelRatio());
                tinted.fill(Qt::transparent);
                QPainter tp(&tinted);
                tp.drawPixmap(0, 0, glyph);
                tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tp.fillRect(tinted.rect(), glyphColor);
                tp.end();

                p.drawPixmap(glyphRect, tinted, tinted.rect());
            }
        }
        p.end();
        out.addPixmap(pm);
    }
    return out;
}

QPixmap roundAvatar(const QPixmap& source, int size)
{
    const int dpr = 2;
    QPixmap out(size * dpr, size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    p.setClipPath(clip);

    const QPixmap scaled =
        source.scaled(size * dpr, size * dpr, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int sx = (scaled.width() - size * dpr) / 2;
    const int sy = (scaled.height() - size * dpr) / 2;
    p.drawPixmap(QRect(0, 0, size, size), scaled, QRect(sx, sy, size * dpr, size * dpr));

    p.setClipping(false);
    p.setPen(QPen(QColor(0, 0, 0, 38), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(0.5, 0.5, size - 1.0, size - 1.0));
    p.end();
    return out;
}

class SidebarItemDelegate : public QStyledItemDelegate
{
  public:
    explicit SidebarItemDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);

        const int kind = index.data(RoleKind).toInt();
        if (kind == kKindSeparator)
        {
            QColor line = option.palette.color(QPalette::Text);
            line.setAlpha(36);
            const int y = option.rect.center().y();
            painter->setPen(QPen(line, 1.0));
            painter->drawLine(option.rect.left() + 8, y, option.rect.right() - 8, y);
            painter->restore();
            return;
        }

        const QRectF pill = option.rect.adjusted(2, 1, -2, -1);
        const bool selected = (option.state & QStyle::State_Selected) != 0;
        const bool hovered = (option.state & QStyle::State_MouseOver) != 0;

        if (selected)
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(option.palette.color(QPalette::Highlight));
            painter->drawRoundedRect(pill, 7.5, 7.5);
        }
        else if (hovered)
        {
            QColor tint = option.palette.color(QPalette::Text);
            tint.setAlpha(18);
            painter->setPen(Qt::NoPen);
            painter->setBrush(tint);
            painter->drawRoundedRect(pill, 7.5, 7.5);
        }

        const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        const int iconSize = 22;
        const int iconX = option.rect.left() + 8;
        const int iconY = option.rect.top() + (option.rect.height() - iconSize) / 2;
        if (!icon.isNull())
        {
            icon.paint(painter, QRect(iconX, iconY, iconSize, iconSize));
        }

        const QString text = index.data(Qt::DisplayRole).toString();
        const int badgeCount = index.data(RoleBadgeCount).toInt();
        const int badgeReserve = (badgeCount > 0) ? 28 : 0;
        const int textLeft = iconX + iconSize + 9;
        const QRect textRect(textLeft, option.rect.top(),
                             option.rect.right() - textLeft - 8 - badgeReserve, option.rect.height());
        painter->setPen(selected ? option.palette.color(QPalette::HighlightedText)
                                 : option.palette.color(QPalette::Text));
        const QString elided = option.fontMetrics.elidedText(text, Qt::ElideRight, textRect.width());
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);

        if (badgeCount > 0)
        {
            const QString num = (badgeCount > 99) ? QStringLiteral("99+") : QString::number(badgeCount);
            QFont bf = option.font;
            bf.setPixelSize(10);
            bf.setBold(true);
            painter->setFont(bf);
            const QFontMetrics bfm(bf);
            const int bw = qMax(18, bfm.horizontalAdvance(num) + 10);
            const int bh = 18;
            const QRectF br(option.rect.right() - bw - 8,
                            option.rect.top() + (option.rect.height() - bh) / 2.0, bw, bh);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(0xff, 0x3b, 0x30));
            painter->drawRoundedRect(br, bh / 2.0, bh / 2.0);
            painter->setPen(Qt::white);
            painter->drawText(br, Qt::AlignCenter, num);
        }

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.data(RoleKind).toInt() == kKindSeparator)
        {
            return QSize(option.rect.width(), 11);
        }
        return QSize(option.rect.width(), 31);
    }
};

} // namespace

SettingsSidebar::SettingsSidebar(const QList<QList<Entry>>& groups, const QVariantMap& words, QWidget* parent)
    : QWidget(parent)
{
    setFixedWidth(236);
    setAutoFillBackground(true);

    const bool isDark = SettingsUI::isDarkPalette(palette());
    QPalette sidePal = palette();
    sidePal.setColor(QPalette::Window, SettingsUI::sidebarColor(palette()));
    setPalette(sidePal);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 12, 10, 10);
    layout->setSpacing(10);

    traffic_row = new QWidget(this);
    auto* tr_lay = new QHBoxLayout(traffic_row);
    tr_lay->setContentsMargins(2, 0, 2, 0);
    tr_lay->setSpacing(0);
    auto* lights = new UnifiedChrome::TrafficLightsWidget(traffic_row);
    traffic_lights = lights;
    tr_lay->addWidget(lights);
    tr_lay->addStretch(1);
    traffic_row->setVisible(false);
    layout->addWidget(traffic_row);

    auto* drag_filter = new UnifiedChrome::UnifiedTitleDragFilter(traffic_row, this);
    drag_filter->setObjectName(QStringLiteral("settingsSidebarDragFilter"));

    // Search field.
    search_edit = new QLineEdit;
    search_edit->setPlaceholderText(words.value(QStringLiteral("search"), QStringLiteral("Search")).toString());
    if (search_edit->placeholderText().isEmpty())
    {
        search_edit->setPlaceholderText(QStringLiteral("Search"));
    }
    search_edit->setClearButtonEnabled(true);
    search_edit->setFixedHeight(28);
    search_icon_action =
        search_edit->addAction(smallSearchIcon(palette().color(QPalette::PlaceholderText)), QLineEdit::LeadingPosition);
    const QColor search_bg = isDark ? QColor(255, 255, 255, 20) : QColor(128, 128, 128, 30);
    const QColor search_border = isDark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 16);
    search_edit->setStyleSheet(QStringLiteral(
        "QLineEdit { background: %1; color: palette(text);"
        " border: 1px solid %2; border-radius: 14px; padding: 0 8px; }"
        "QLineEdit:focus { border-color: palette(highlight); background: palette(base); }")
            .arg(SettingsUI::cssRgba(search_bg), SettingsUI::cssRgba(search_border)));
    layout->addWidget(search_edit);

    // Clickable user profile card.
    loadUserInfo();
    profile_button = new QPushButton;
    profile_button->setFlat(true);
    profile_button->setCursor(Qt::PointingHandCursor);
    profile_button->setFixedHeight(54);
    auto* profile_layout = new QHBoxLayout(profile_button);
    profile_layout->setContentsMargins(6, 6, 6, 6);
    profile_layout->setSpacing(10);

    profile_avatar = new QLabel;
    profile_avatar->setFixedSize(40, 40);
    profile_avatar->setAttribute(Qt::WA_TransparentForMouseEvents);
    profile_layout->addWidget(profile_avatar);

    auto* profile_text = new QVBoxLayout;
    profile_text->setContentsMargins(0, 0, 0, 0);
    profile_text->setSpacing(1);
    profile_text->addStretch();

    profile_name = new QLabel;
    QFont nameFont = profile_name->font();
    nameFont.setBold(true);
    profile_name->setFont(nameFont);
    profile_name->setAttribute(Qt::WA_TransparentForMouseEvents);
    profile_text->addWidget(profile_name);

    profile_role = new QLabel;
    profile_role->setFont(SettingsUI::adjustedFont(profile_role->font(), -2));
    profile_role->setEnabled(false);
    profile_role->setAttribute(Qt::WA_TransparentForMouseEvents);
    profile_text->addWidget(profile_role);
    profile_text->addStretch();

    profile_layout->addLayout(profile_text, 1);
    layout->addWidget(profile_button);

    connect(profile_button, &QPushButton::clicked, this, [this]() { emit paneSelected(QStringLiteral("users")); });

    // macOS Tahoe-style "Software Update Available  (N)" banner right under profile card.
    updates_banner_btn = new QPushButton(this);
    updates_banner_btn->setFlat(true);
    updates_banner_btn->setCursor(Qt::PointingHandCursor);
    updates_banner_btn->setFixedHeight(32);
    updates_banner_btn->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: none; border-radius: 7px; padding: 0 6px; }"
        "QPushButton:hover { background: rgba(128, 128, 128, 22); }"));
    auto* ubLay = new QHBoxLayout(updates_banner_btn);
    ubLay->setContentsMargins(6, 0, 6, 0);
    ubLay->setSpacing(6);
    auto* ubLbl = new QLabel(QStringLiteral("Software Update Available"), updates_banner_btn);
    ubLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    QFont ubf = ubLbl->font();
    ubf.setPixelSize(12);
    ubf.setWeight(QFont::Medium);
    ubLbl->setFont(ubf);
    ubLay->addWidget(ubLbl, 1);
    updates_banner_badge = new QLabel(updates_banner_btn);
    updates_banner_badge->setAttribute(Qt::WA_TransparentForMouseEvents);
    updates_banner_badge->setAlignment(Qt::AlignCenter);
    updates_banner_badge->setFixedHeight(18);
    updates_banner_badge->setMinimumWidth(18);
    updates_banner_badge->setStyleSheet(QStringLiteral(
        "background-color: #ff3b30; color: #ffffff; border-radius: 9px; "
        "font-size: 10px; font-weight: 700; padding: 0 5px;"));
    ubLay->addWidget(updates_banner_badge);
    updates_banner_btn->setVisible(false);
    connect(updates_banner_btn, &QPushButton::clicked, this, [this]() { emit paneSelected(QStringLiteral("updates")); });
    layout->addWidget(updates_banner_btn);

    refreshProfileCard();
    updateProfileCardStyle();

    face_watcher = new QFileSystemWatcher(this);
    if (!home_dir.isEmpty() && QFileInfo::exists(home_dir))
    {
        face_watcher->addPath(home_dir);
    }
    const QString facePath = home_dir + QStringLiteral("/.face");
    if (QFileInfo::exists(facePath))
    {
        face_watcher->addPath(facePath);
    }
    auto watchFace = [this, facePath]() {
        if (QFileInfo::exists(facePath) && !face_watcher->files().contains(facePath))
        {
            face_watcher->addPath(facePath);
        }
        refreshProfileCard();
    updateProfileCardStyle();
    };
    connect(face_watcher, &QFileSystemWatcher::fileChanged, this, watchFace);
    connect(face_watcher, &QFileSystemWatcher::directoryChanged, this, watchFace);

    // Grouped pane list.
    list = new QListWidget;
    list->setFrameShape(QFrame::NoFrame);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setSpacing(1);
    list->setMouseTracking(true);
    list->setStyleSheet(QStringLiteral("QListWidget { background: transparent; outline: none; }") +
                        SettingsUI::modernScrollBarStyleSheet(palette()));
    list->setItemDelegate(new SidebarItemDelegate(list));

    bool addedGroup = false;
    for (const QList<Entry>& group : groups)
    {
        if (group.isEmpty())
        {
            continue;
        }
        if (addedGroup)
        {
            auto* sep = new QListWidgetItem(list);
            sep->setFlags(Qt::NoItemFlags);
            sep->setData(RoleKind, kKindSeparator);
        }
        for (const Entry& entry : group)
        {
            const QString singleTitle = QString(entry.title).replace(QLatin1Char('\n'), QLatin1Char(' '));
            if (first_pane_name.isEmpty())
            {
                first_pane_name = entry.name;
            }
            auto* item = new QListWidgetItem(makeSidebarBadge(entry.name, entry.icon), singleTitle, list);
            item->setData(RoleKind, kKindPane);
            item->setData(RolePaneName, entry.name);
            item->setData(RoleSearchTitle, singleTitle);
            item->setData(RoleKeywords, entry.keywords);
            item->setData(RoleIconName, entry.icon);
        }
        addedGroup = true;
    }
    layout->addWidget(list, 1);

    connect(list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current, QListWidgetItem*) {
        if (current == nullptr) return;
        const int kind = current->data(RoleKind).toInt();
        if (kind == kKindPane)
        {
            emit paneSelected(current->data(RolePaneName).toString());
        }
    });
    connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item == nullptr) return;
        const int kind = item->data(RoleKind).toInt();
        if (kind == kKindPane)
        {
            emit paneSelected(item->data(RolePaneName).toString());
        }
        else if (kind == kKindOption)
        {
            emit optionSelected(item->data(RolePaneName).toString(), item->data(RoleTargetText).toString());
        }
    });

    connect(search_edit, &QLineEdit::textChanged, this, &SettingsSidebar::filterItems);
    connect(search_edit, &QLineEdit::returnPressed, this, [this]() {
        for (int i = 0; i < list->count(); i++)
        {
            QListWidgetItem* item = list->item(i);
            if (!item->isHidden())
            {
                const int kind = item->data(RoleKind).toInt();
                if (kind == kKindPane)
                {
                    emit paneSelected(item->data(RolePaneName).toString());
                    return;
                }
                if (kind == kKindOption)
                {
                    emit optionSelected(item->data(RolePaneName).toString(), item->data(RoleTargetText).toString());
                    return;
                }
            }
        }
    });

    // Bottom footer button.
    auto* reset_btn =
        new QPushButton(words.value(QStringLiteral("reset_all"), QStringLiteral("Reset All Settings…")).toString());
    reset_btn->setFlat(true);
    reset_btn->setCursor(Qt::PointingHandCursor);
    reset_btn->setFont(SettingsUI::adjustedFont(reset_btn->font(), -1));
    reset_btn->setStyleSheet(QStringLiteral(
        "QPushButton { color: palette(text); border: none; padding: 4px 6px; text-align: left; border-radius: 5px; }"
        "QPushButton:hover { background: rgba(128, 128, 128, 28); }"));
    connect(reset_btn, &QPushButton::clicked, this, &SettingsSidebar::resetAllRequested);
    layout->addWidget(reset_btn);
}

void SettingsSidebar::applyThemePalette()
{
    const bool isDark = SettingsUI::isDarkPalette(palette());
    QPalette sidePal = palette();
    sidePal.setColor(QPalette::Window, SettingsUI::sidebarColor(palette()));
    setPalette(sidePal);

    if (search_edit != nullptr)
    {
        if (search_icon_action != nullptr)
        {
            search_icon_action->setIcon(smallSearchIcon(palette().color(QPalette::PlaceholderText)));
        }
        const QColor search_bg = isDark ? QColor(255, 255, 255, 20) : QColor(128, 128, 128, 30);
        const QColor search_border = isDark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 16);
        search_edit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: %1; color: palette(text);"
            " border: 1px solid %2; border-radius: 14px; padding: 0 8px; }"
            "QLineEdit:focus { border-color: palette(highlight); background: palette(base); }")
                .arg(SettingsUI::cssRgba(search_bg), SettingsUI::cssRgba(search_border)));
    }
    if (list != nullptr)
    {
        list->setStyleSheet(QStringLiteral("QListWidget { background: transparent; outline: none; }") +
                            SettingsUI::modernScrollBarStyleSheet(palette()));
        list->viewport()->update();
    }
    updateProfileCardStyle();
    update();
}

void SettingsSidebar::applyUnifiedChrome(const AppThemeSpec& spec)
{
    const bool show_lights = spec.unifiedChrome && (spec.buttonSide == QLatin1String("left"));
    if (traffic_row)
    {
        traffic_row->setVisible(show_lights);
    }
    if (auto* lights = static_cast<UnifiedChrome::TrafficLightsWidget*>(traffic_lights))
    {
        lights->setTheme(spec);
        lights->setVisible(show_lights);
    }
    if (auto* df = findChild<UnifiedChrome::UnifiedTitleDragFilter*>(QStringLiteral("settingsSidebarDragFilter")))
    {
        df->setEnabled(spec.unifiedChrome);
        df->setDoubleClickAction(spec.titleDoubleClick);
    }
}

void SettingsSidebar::loadUserInfo()
{
    struct passwd* pw = getpwuid(getuid());
    if (pw != nullptr)
    {
        username = QString::fromLocal8Bit(pw->pw_name);
        full_name = QString::fromLocal8Bit(pw->pw_gecos).section(QLatin1Char(','), 0, 0);
        home_dir = QString::fromLocal8Bit(pw->pw_dir);

        bool isAdmin = false;
        int ngroups = 16;
        std::vector<gid_t> groups(ngroups);
        if (getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &ngroups) == -1)
        {
            groups.resize(ngroups);
            getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &ngroups);
        }
        for (int i = 0; i < ngroups; i++)
        {
            struct group* gr = getgrgid(groups[i]);
            if (gr != nullptr)
            {
                const QString gname = QString::fromLocal8Bit(gr->gr_name);
                if (gname == QLatin1String("wheel") || gname == QLatin1String("sudo"))
                {
                    isAdmin = true;
                    break;
                }
            }
        }
        account_type = isAdmin ? QStringLiteral("Administrator") : QStringLiteral("Standard");
    }
    else
    {
        username = qEnvironmentVariable("USER");
        home_dir = QDir::homePath();
        account_type = QStringLiteral("Standard");
    }
}

void SettingsSidebar::refreshProfileCard()
{
    const QStringList candidates = {
        home_dir + QStringLiteral("/.face"),
        home_dir + QStringLiteral("/.face.icon"),
        QStringLiteral("/var/lib/AccountsService/icons/") + username,
    };

    QPixmap raw;
    for (const QString& path : candidates)
    {
        if (QFile::exists(path) && raw.load(path))
        {
            break;
        }
    }
    if (raw.isNull())
    {
        const QIcon fallback =
            QIcon::fromTheme(QStringLiteral("avatar-default"), QIcon::fromTheme(QStringLiteral("user-identity")));
        raw = fallback.pixmap(80, 80);
    }
    profile_avatar->setPixmap(roundAvatar(raw, 40));
    profile_name->setText(full_name.isEmpty() ? username : full_name);
    profile_role->setText(account_type);
}

void SettingsSidebar::updateProfileCardStyle()
{
    if (profile_button == nullptr)
    {
        return;
    }
    if (profile_selected)
    {
        const QColor hi = palette().color(QPalette::Highlight);
        const QColor hi_text = palette().color(QPalette::HighlightedText);
        profile_button->setStyleSheet(QStringLiteral(
            "QPushButton { border: none; border-radius: 8px; text-align: left; padding: 0; background: %1; }")
                .arg(SettingsUI::cssRgba(hi)));
        profile_name->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
                .arg(SettingsUI::cssRgba(hi_text)));
        QColor role_col = hi_text;
        role_col.setAlpha(210);
        profile_role->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
                .arg(SettingsUI::cssRgba(role_col)));
        profile_role->setEnabled(true);
    }
    else
    {
        profile_button->setStyleSheet(QStringLiteral(
            "QPushButton { border: none; border-radius: 8px; text-align: left; padding: 0; background: transparent; }"
            "QPushButton:hover { background: rgba(128, 128, 128, 28); }"));
        profile_name->setStyleSheet(QStringLiteral("background: transparent;"));
        profile_role->setStyleSheet(QStringLiteral("background: transparent;"));
        profile_role->setEnabled(false);
    }
}

void SettingsSidebar::filterItems(const QString& text)
{
    const QString query = text.trimmed();

    // Remove previously appended option search items.
    for (int i = list->count() - 1; i >= 0; --i)
    {
        QListWidgetItem* item = list->item(i);
        if (item->data(RoleKind).toInt() == kKindOption || item->data(RolePaneName).toString() == QLatin1String("__opt_sep__"))
        {
            delete list->takeItem(i);
        }
    }

    QList<int> visibleSeparators;
    bool seenPaneSinceSep = false;
    int lastVisiblePane = -1;

    for (int i = 0; i < list->count(); i++)
    {
        QListWidgetItem* item = list->item(i);
        const int kind = item->data(RoleKind).toInt();
        if (kind == kKindSeparator)
        {
            if (seenPaneSinceSep)
            {
                item->setHidden(false);
                visibleSeparators.append(i);
            }
            else
            {
                item->setHidden(true);
            }
            seenPaneSinceSep = false;
            continue;
        }

        const QString title = item->data(RoleSearchTitle).toString();
        const QString keywords = item->data(RoleKeywords).toString();
        const bool match = query.isEmpty() || title.contains(query, Qt::CaseInsensitive) ||
                           keywords.contains(query, Qt::CaseInsensitive);
        item->setHidden(!match);
        if (match)
        {
            seenPaneSinceSep = true;
            lastVisiblePane = i;
        }
    }

    // Hide trailing separators after the last visible pane.
    for (int i = visibleSeparators.size() - 1; i >= 0; i--)
    {
        const int idx = visibleSeparators[i];
        if (idx > lastVisiblePane)
        {
            list->item(idx)->setHidden(true);
        }
    }

    // Append option-level search matches when querying.
    if (query.size() >= 2)
    {
        bool addedSep = false;
        int added = 0;
        for (const OptionIndexEntry& opt : kOptionIndex)
        {
            const QString label = QLatin1String(opt.label);
            const QString kw = QLatin1String(opt.keywords);
            if (!label.contains(query, Qt::CaseInsensitive) && !kw.contains(query, Qt::CaseInsensitive))
            {
                continue;
            }
            if (!addedSep)
            {
                auto* sep = new QListWidgetItem(list);
                sep->setFlags(Qt::NoItemFlags);
                sep->setData(RoleKind, kKindSeparator);
                sep->setData(RolePaneName, QStringLiteral("__opt_sep__"));
                addedSep = true;
            }
            const QString paneId = QLatin1String(opt.pane);
            auto* item = new QListWidgetItem(makeSidebarBadge(paneId, QStringLiteral("preferences-system")), label, list);
            item->setData(RoleKind, kKindOption);
            item->setData(RolePaneName, paneId);
            item->setData(RoleTargetText, QLatin1String(opt.target));
            item->setToolTip(QStringLiteral("%1 (%2)").arg(label, paneId));
            if (++added >= 10)
            {
                break;
            }
        }
    }
}

void SettingsSidebar::selectPane(const QString& name)
{
    const QSignalBlocker blocker(list);
    if (name == QLatin1String("users"))
    {
        profile_selected = true;
        updateProfileCardStyle();
        list->clearSelection();
        return;
    }
    profile_selected = false;
    updateProfileCardStyle();
    for (int i = 0; i < list->count(); i++)
    {
        QListWidgetItem* item = list->item(i);
        if (item->data(RoleKind).toInt() == kKindPane && item->data(RolePaneName).toString() == name)
        {
            if (!item->isHidden())
            {
                list->setCurrentItem(item);
                list->scrollToItem(item);
            }
            else
            {
                list->clearSelection();
            }
            return;
        }
    }
    list->clearSelection();
}

void SettingsSidebar::focusSearch()
{
    search_edit->setFocus();
    search_edit->selectAll();
}

void SettingsSidebar::setIconStyle(const QString& style, const QString& tone, const QColor& accent)
{
    const QString normStyle = style.trimmed().toLower();
    const QString normTone = tone.trimmed().toLower();
    const bool desktopDark = SettingsUI::isDarkPalette(palette());
    bool darkTone = desktopDark;
    if (normTone == QLatin1String("dark"))
    {
        darkTone = true;
    }
    else if (normTone == QLatin1String("light"))
    {
        darkTone = false;
    }
    else if (normTone == QLatin1String("auto"))
    {
        darkTone = desktopDark;
    }
    else if (normStyle == QLatin1String("dark") || normStyle == QLatin1String("tinted"))
    {
        darkTone = true;
    }

    for (int i = 0; i < list->count(); ++i)
    {
        QListWidgetItem* item = list->item(i);
        if (item->data(RoleKind).toInt() != kKindPane)
        {
            continue;
        }
        const QString paneName = item->data(RolePaneName).toString();
        const QString iconName = item->data(RoleIconName).toString();
        item->setIcon(makeSidebarBadge(paneName, iconName, normStyle, darkTone, accent));
    }
}

QString SettingsSidebar::firstPaneName() const
{
    return first_pane_name;
}

void SettingsSidebar::setUpdateCount(int count)
{
    update_count = qMax(0, count);
    if (updates_banner_btn && updates_banner_badge)
    {
        updates_banner_btn->setVisible(update_count > 0);
        updates_banner_badge->setText(update_count > 99 ? QStringLiteral("99+") : QString::number(update_count));
    }
    if (list)
    {
        for (int i = 0; i < list->count(); ++i)
        {
            QListWidgetItem* item = list->item(i);
            if (item->data(RoleKind).toInt() == kKindPane &&
                item->data(RolePaneName).toString() == QLatin1String("updates"))
            {
                item->setData(RoleBadgeCount, update_count);
                break;
            }
        }
        list->viewport()->update();
    }
}
