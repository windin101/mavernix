#include "settings-sidebar.hpp"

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
};

constexpr int kKindPane = 1;
constexpr int kKindSeparator = 2;

QColor shiftLuminance(const QColor& base, bool isDark)
{
    if (isDark)
    {
        return base.lighter(114);
    }
    return QColor(qMax(0, base.red() - 10), qMax(0, base.green() - 10), qMax(0, base.blue() - 10));
}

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
    if (name == QLatin1String("about")) return QColor(0x8e, 0x8e, 0x93);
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

QIcon makeSidebarBadge(const QString& paneName, const QString& iconName)
{
    const int size = 22;
    const QColor base = badgeColorForPane(paneName);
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
        grad.setColorAt(0.0, base.lighter(115));
        grad.setColorAt(1.0, base.darker(108));
        p.setPen(QPen(QColor(0, 0, 0, 32), 0.75));
        p.setBrush(grad);
        p.drawRoundedRect(badge, 5.5, 5.5);

        const int glyphSize = 14;
        QPixmap glyph = source.pixmap(glyphSize * dpr, glyphSize * dpr);
        if (!glyph.isNull())
        {
            // Render monochrome white badge symbol.
            QPixmap tinted(glyph.size());
            tinted.setDevicePixelRatio(glyph.devicePixelRatio());
            tinted.fill(Qt::transparent);
            QPainter tp(&tinted);
            tp.drawPixmap(0, 0, glyph);
            tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tp.fillRect(tinted.rect(), Qt::white);
            tp.end();

            const double off = (size - glyphSize) / 2.0;
            p.drawPixmap(QRectF(off, off, glyphSize, glyphSize), tinted, tinted.rect());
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
            painter->drawRoundedRect(pill, 6.0, 6.0);
        }
        else if (hovered)
        {
            QColor tint = option.palette.color(QPalette::Text);
            tint.setAlpha(18);
            painter->setPen(Qt::NoPen);
            painter->setBrush(tint);
            painter->drawRoundedRect(pill, 6.0, 6.0);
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
        const int textLeft = iconX + iconSize + 9;
        const QRect textRect(textLeft, option.rect.top(), option.rect.right() - textLeft - 8, option.rect.height());
        painter->setPen(selected ? option.palette.color(QPalette::HighlightedText)
                                 : option.palette.color(QPalette::Text));
        const QString elided = option.fontMetrics.elidedText(text, Qt::ElideRight, textRect.width());
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.data(RoleKind).toInt() == kKindSeparator)
        {
            return QSize(option.rect.width(), 11);
        }
        return QSize(option.rect.width(), 30);
    }
};

} // namespace

SettingsSidebar::SettingsSidebar(const QList<QList<Entry>>& groups, const QVariantMap& words, QWidget* parent)
    : QWidget(parent)
{
    setFixedWidth(236);
    setAutoFillBackground(true);

    const QColor windowColor = palette().color(QPalette::Window);
    const bool isDark = windowColor.lightness() < 128;
    QPalette sidePal = palette();
    sidePal.setColor(QPalette::Window, shiftLuminance(windowColor, isDark));
    setPalette(sidePal);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 12, 10, 10);
    layout->setSpacing(10);

    // Search field.
    search_edit = new QLineEdit;
    search_edit->setPlaceholderText(words.value(QStringLiteral("search"), QStringLiteral("Search")).toString());
    if (search_edit->placeholderText().isEmpty())
    {
        search_edit->setPlaceholderText(QStringLiteral("Search"));
    }
    search_edit->setClearButtonEnabled(true);
    search_edit->setFixedHeight(26);
    search_edit->addAction(smallSearchIcon(palette().color(QPalette::PlaceholderText)), QLineEdit::LeadingPosition);
    search_edit->setStyleSheet(QStringLiteral(
        "QLineEdit { background: palette(base); color: palette(text);"
        " border: 1px solid rgba(128, 128, 128, 70); border-radius: 7px; padding: 0 4px; }"
        "QLineEdit:focus { border-color: palette(highlight); }"));
    layout->addWidget(search_edit);

    // Clickable user profile card.
    loadUserInfo();
    profile_button = new QPushButton;
    profile_button->setFlat(true);
    profile_button->setCursor(Qt::PointingHandCursor);
    profile_button->setFixedHeight(54);
    profile_button->setStyleSheet(QStringLiteral(
        "QPushButton { border: none; border-radius: 7px; text-align: left; padding: 0; background: transparent; }"
        "QPushButton:hover { background: rgba(128, 128, 128, 28); }"));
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
    QFont roleFont = profile_role->font();
    roleFont.setPointSize(qMax(9, roleFont.pointSize() - 2));
    profile_role->setFont(roleFont);
    profile_role->setEnabled(false);
    profile_role->setAttribute(Qt::WA_TransparentForMouseEvents);
    profile_text->addWidget(profile_role);
    profile_text->addStretch();

    profile_layout->addLayout(profile_text, 1);
    layout->addWidget(profile_button);

    connect(profile_button, &QPushButton::clicked, this, [this]() { emit paneSelected(QStringLiteral("users")); });

    refreshProfileCard();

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
    list->setStyleSheet(QStringLiteral("QListWidget { background: transparent; outline: none; }"));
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
        }
        addedGroup = true;
    }
    layout->addWidget(list, 1);

    connect(list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current, QListWidgetItem*) {
        if (current != nullptr && current->data(RoleKind).toInt() == kKindPane)
        {
            emit paneSelected(current->data(RolePaneName).toString());
        }
    });
    connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item != nullptr && item->data(RoleKind).toInt() == kKindPane)
        {
            emit paneSelected(item->data(RolePaneName).toString());
        }
    });

    connect(search_edit, &QLineEdit::textChanged, this, &SettingsSidebar::filterItems);
    connect(search_edit, &QLineEdit::returnPressed, this, [this]() {
        for (int i = 0; i < list->count(); i++)
        {
            QListWidgetItem* item = list->item(i);
            if (!item->isHidden() && item->data(RoleKind).toInt() == kKindPane)
            {
                emit paneSelected(item->data(RolePaneName).toString());
                return;
            }
        }
    });

    // Bottom footer button.
    auto* reset_btn =
        new QPushButton(words.value(QStringLiteral("reset_all"), QStringLiteral("Reset All Settings…")).toString());
    reset_btn->setFlat(true);
    reset_btn->setCursor(Qt::PointingHandCursor);
    QFont footerFont = reset_btn->font();
    footerFont.setPointSize(qMax(9, footerFont.pointSize() - 1));
    reset_btn->setFont(footerFont);
    reset_btn->setStyleSheet(QStringLiteral(
        "QPushButton { color: palette(text); border: none; padding: 4px 6px; text-align: left; border-radius: 5px; }"
        "QPushButton:hover { background: rgba(128, 128, 128, 28); }"));
    connect(reset_btn, &QPushButton::clicked, this, &SettingsSidebar::resetAllRequested);
    layout->addWidget(reset_btn);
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

void SettingsSidebar::filterItems(const QString& text)
{
    const QString query = text.trimmed();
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
}

void SettingsSidebar::selectPane(const QString& name)
{
    const QSignalBlocker blocker(list);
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

QString SettingsSidebar::firstPaneName() const
{
    return first_pane_name;
}
