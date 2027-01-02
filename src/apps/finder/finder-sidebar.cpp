#include "finder-sidebar.hpp"
#include "finder-ops.hpp"
#include "finder-tags.hpp"
#include "unified-chrome.hpp"

#include <QApplication>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QSaveFile>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

constexpr qint64 kMaxFinderConfigBytes = 4LL * 1024 * 1024;

QJsonObject readConfigJsonObject(const QString& jsonPath)
{
    const QByteArray encoded = QFile::encodeName(jsonPath);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return {};
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        st.st_size > kMaxFinderConfigBytes)
    {
        ::close(fd);
        return {};
    }
    QByteArray raw;
    raw.reserve(static_cast<int>(st.st_size));
    char buf[8192];
    for (;;)
    {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0)
        {
            if (raw.size() + static_cast<qint64>(n) > kMaxFinderConfigBytes)
            {
                ::close(fd);
                return {};
            }
            raw.append(buf, static_cast<int>(n));
            continue;
        }
        if (n == 0)
        {
            break;
        }
        if (errno == EINTR)
        {
            continue;
        }
        ::close(fd);
        return {};
    }
    ::close(fd);
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    return doc.isObject() ? doc.object() : QJsonObject{};
}

bool writeConfigJsonObjectAtomic(const QString& jsonPath, const QJsonObject& root)
{
    const QString parentDir = QFileInfo(jsonPath).absolutePath();
    if (!QDir().mkpath(parentDir))
    {
        return false;
    }
    if (parentDir.endsWith(QStringLiteral("/mavernix")))
    {
        const QByteArray dirEnc = QFile::encodeName(parentDir);
        const int dirFd = ::open(dirEnc.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dirFd >= 0)
        {
            struct stat dirSt{};
            if (::fstat(dirFd, &dirSt) == 0 && S_ISDIR(dirSt.st_mode) && dirSt.st_uid == ::getuid())
            {
                ::fchmod(dirFd, 0700);
            }
            ::close(dirFd);
        }
    }
    QSaveFile file(jsonPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size())
    {
        file.cancelWriting();
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!file.commit())
    {
        return false;
    }
    ::chmod(QFile::encodeName(jsonPath).constData(), 0600);
    return true;
}

} // namespace

namespace
{

enum SidebarItemRole
{
    RoleKind = Qt::UserRole,
    RolePath = Qt::UserRole + 1,
    RoleIconName = Qt::UserRole + 2,
    RoleRemovable = Qt::UserRole + 3,
    RoleDevice = Qt::UserRole + 4,
    RoleNetwork = Qt::UserRole + 5,
    RoleGlyphKey = Qt::UserRole + 6,
    RoleIsPinned = Qt::UserRole + 7,
    RoleSection = Qt::UserRole + 8, // 1 = Favorites, 2 = Devices, 3 = Tags
    RoleCollapsed = Qt::UserRole + 9,
    RoleTagName = Qt::UserRole + 10,
    RoleTagColor = Qt::UserRole + 11,
    RoleTagHasColor = Qt::UserRole + 12,
};

constexpr const char* kSidebarReorderMime = "application/x-mavernix-finder-sidebar-item";
constexpr const char* kSidebarDevicesReorderMime = "application/x-mavernix-finder-device-item";

constexpr int kSectionFavorites = 1;
constexpr int kSectionDevices = 2;
constexpr int kSectionTags = 3;

constexpr int kKindHeader = 1;
constexpr int kKindLocation = 2;
constexpr int kKindDivider = 3;

QRect ejectButtonRect(const QRect& rowRect)
{
    const int size = 18;
    return QRect(rowRect.right() - size - 8, rowRect.center().y() - size / 2, size, size);
}

void drawGlyphStroke(QPainter* p, const QRectF& r, const QString& key, const QColor& color)
{
    const qreal cx = r.center().x();
    const qreal cy = r.center().y();
    const qreal s = qMin(r.width(), r.height());
    const qreal k = s / 16.0;

    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(color, 1.35 * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);

    auto pt = [&](qreal x, qreal y) { return QPointF(cx + (x - 8.0) * k, cy + (y - 8.0) * k); };

    if (key == QLatin1String("home"))
    {
        QPainterPath roof;
        roof.moveTo(pt(2.2, 7.6));
        roof.lineTo(pt(8.0, 2.5));
        roof.lineTo(pt(13.8, 7.6));
        p->drawPath(roof);
        QPainterPath house;
        house.moveTo(pt(3.8, 6.8));
        house.lineTo(pt(3.8, 13.4));
        house.lineTo(pt(12.2, 13.4));
        house.lineTo(pt(12.2, 6.8));
        p->drawPath(house);
        p->drawRect(QRectF(pt(6.8, 9.6), pt(9.2, 13.4)));
    }
    else if (key == QLatin1String("desktop"))
    {
        p->drawRoundedRect(QRectF(pt(2.0, 3.0), pt(14.0, 11.0)), 1.4 * k, 1.4 * k);
        p->drawLine(pt(8.0, 11.0), pt(8.0, 13.2));
        p->drawLine(pt(5.5, 13.2), pt(10.5, 13.2));
    }
    else if (key == QLatin1String("documents"))
    {
        QPainterPath doc;
        doc.moveTo(pt(3.8, 2.4));
        doc.lineTo(pt(9.8, 2.4));
        doc.lineTo(pt(12.4, 5.0));
        doc.lineTo(pt(12.4, 13.6));
        doc.lineTo(pt(3.8, 13.6));
        doc.closeSubpath();
        p->drawPath(doc);
        QPainterPath fold;
        fold.moveTo(pt(9.6, 2.4));
        fold.lineTo(pt(9.6, 5.2));
        fold.lineTo(pt(12.4, 5.2));
        p->drawPath(fold);
        p->drawLine(pt(5.8, 8.0), pt(10.4, 8.0));
        p->drawLine(pt(5.8, 10.6), pt(9.6, 10.6));
    }
    else if (key == QLatin1String("downloads"))
    {
        p->drawEllipse(QRectF(pt(2.2, 2.2), pt(13.8, 13.8)));
        p->drawLine(pt(8.0, 5.0), pt(8.0, 10.6));
        p->drawLine(pt(5.5, 8.4), pt(8.0, 11.0));
        p->drawLine(pt(10.5, 8.4), pt(8.0, 11.0));
    }
    else if (key == QLatin1String("pictures"))
    {
        p->drawRoundedRect(QRectF(pt(2.0, 3.0), pt(14.0, 13.0)), 1.4 * k, 1.4 * k);
        p->drawEllipse(QRectF(pt(4.2, 5.0), pt(6.6, 7.4)));
        QPainterPath mtn;
        mtn.moveTo(pt(2.6, 12.2));
        mtn.lineTo(pt(6.2, 8.6));
        mtn.lineTo(pt(8.8, 11.0));
        mtn.lineTo(pt(11.0, 7.8));
        mtn.lineTo(pt(13.5, 12.2));
        p->drawPath(mtn);
    }
    else if (key == QLatin1String("music"))
    {
        p->drawLine(pt(6.0, 11.6), pt(6.0, 4.2));
        p->drawLine(pt(12.0, 10.4), pt(12.0, 3.0));
        p->drawLine(pt(6.0, 4.2), pt(12.0, 3.0));
        p->drawLine(pt(6.0, 6.4), pt(12.0, 5.2));
        p->setBrush(color);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QRectF(pt(3.4, 10.4), pt(6.4, 13.2)));
        p->drawEllipse(QRectF(pt(9.4, 9.2), pt(12.4, 12.0)));
    }
    else if (key == QLatin1String("videos"))
    {
        p->drawRoundedRect(QRectF(pt(2.0, 3.2), pt(14.0, 12.8)), 1.2 * k, 1.2 * k);
        p->drawLine(pt(4.8, 3.2), pt(4.8, 12.8));
        p->drawLine(pt(11.2, 3.2), pt(11.2, 12.8));
        p->drawLine(pt(2.0, 6.4), pt(4.8, 6.4));
        p->drawLine(pt(2.0, 9.6), pt(4.8, 9.6));
        p->drawLine(pt(11.2, 6.4), pt(14.0, 6.4));
        p->drawLine(pt(11.2, 9.6), pt(14.0, 9.6));
        p->drawLine(pt(4.8, 8.0), pt(11.2, 8.0));
    }
    else if (key == QLatin1String("cloud") || key == QLatin1String("onedrive"))
    {
        QPainterPath cloud;
        cloud.moveTo(pt(4.2, 11.6));
        cloud.lineTo(pt(11.8, 11.6));
        cloud.cubicTo(pt(14.0, 11.6), pt(14.2, 7.8), pt(11.8, 7.6));
        cloud.cubicTo(pt(11.6, 4.4), pt(7.2, 3.8), pt(6.0, 6.6));
        cloud.cubicTo(pt(3.4, 6.4), pt(2.2, 11.6), pt(4.2, 11.6));
        p->drawPath(cloud);
    }
    else if (key == QLatin1String("trash"))
    {
        p->drawLine(pt(3.0, 4.6), pt(13.0, 4.6));
        p->drawLine(pt(6.2, 4.6), pt(6.6, 2.8));
        p->drawLine(pt(6.6, 2.8), pt(9.4, 2.8));
        p->drawLine(pt(9.4, 2.8), pt(9.8, 4.6));
        QPainterPath bin;
        bin.moveTo(pt(4.4, 4.6));
        bin.lineTo(pt(5.2, 13.4));
        bin.lineTo(pt(10.8, 13.4));
        bin.lineTo(pt(11.6, 4.6));
        p->drawPath(bin);
        p->drawLine(pt(6.8, 6.8), pt(7.0, 11.4));
        p->drawLine(pt(9.2, 6.8), pt(9.0, 11.4));
    }
    else if (key == QLatin1String("disk") || key == QLatin1String("removable"))
    {
        p->drawRoundedRect(QRectF(pt(2.4, 4.4), pt(13.6, 12.0)), 1.6 * k, 1.6 * k);
        p->drawLine(pt(2.8, 8.8), pt(13.2, 8.8));
        p->setBrush(color);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QRectF(pt(10.2, 9.9), pt(11.8, 11.3)));
    }
    else if (key == QLatin1String("network"))
    {
        p->drawEllipse(QRectF(pt(2.4, 2.4), pt(13.6, 13.6)));
        p->drawEllipse(QRectF(pt(5.4, 2.4), pt(10.6, 13.6)));
        p->drawLine(pt(2.6, 8.0), pt(13.4, 8.0));
    }
    else
    {
        QPainterPath folder;
        folder.moveTo(pt(2.2, 4.0));
        folder.lineTo(pt(6.4, 4.0));
        folder.lineTo(pt(7.6, 5.4));
        folder.lineTo(pt(13.8, 5.4));
        folder.lineTo(pt(13.8, 12.6));
        folder.lineTo(pt(2.2, 12.6));
        folder.closeSubpath();
        p->drawPath(folder);
    }

    p->restore();
}

void paintSidebarGlyph(QPainter* p, const QRect& rect, const QString& key, const QColor& color, bool etched)
{
    if (etched)
    {
        drawGlyphStroke(p, QRectF(rect).translated(0.0, 1.0), key, QColor(255, 255, 255, 155));
    }
    drawGlyphStroke(p, QRectF(rect), key, color);
}

class FinderSidebarDelegate : public QStyledItemDelegate
{
  public:
    explicit FinderSidebarDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent) {}

    void setTheme(const FinderThemeSpec& spec) { m_theme = spec; }
    void setDropHighlightRow(int row) { m_dropRow = row; }
    void setInsertIndicator(int row, bool below) { m_insertRow = row; m_insertBelow = below; }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        const int kind = index.data(RoleKind).toInt();
        if (kind == kKindDivider)
        {
            return QSize(180, 9);
        }
        if (kind == kKindHeader)
        {
            return QSize(180, 22);
        }
        if (m_theme.sidebarIconSize >= 22)
        {
            return QSize(180, 30);
        }
        return QSize(180, m_theme.era == FinderEra::LiquidGlass ? 28 : 25);
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        const int kind = index.data(RoleKind).toInt();
        if (kind == kKindDivider)
        {
            p->setPen(m_theme.divider);
            const int y = option.rect.center().y();
            p->drawLine(option.rect.left() + 8, y, option.rect.right() - 8, y);
            p->restore();
            return;
        }

        const QString text = index.data(Qt::DisplayRole).toString();
        if (kind == kKindHeader)
        {
            const bool collapsed = index.data(RoleCollapsed).toBool();
            const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
            QFont f = option.font;
            f.setPixelSize(11);
            f.setBold(true);
            p->setFont(f);
            QColor hdrCol = m_theme.sidebarMuted;
            if (hovered)
            {
                hdrCol = m_theme.sidebarText;
                hdrCol.setAlpha(190);
            }
            p->setPen(hdrCol);
            QString label = m_theme.uppercaseSidebarHeaders ? text.toUpper() : text;
            if (m_theme.sidebarDisclosureTriangles)
            {
                label = (collapsed ? QStringLiteral("▸ ") : QStringLiteral("▾ ")) + label;
                p->drawText(option.rect.adjusted(10, 4, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, label);
            }
            else
            {
                p->drawText(option.rect.adjusted(10, 4, -24, 0), Qt::AlignLeft | Qt::AlignVCenter, label);
                const qreal cx = option.rect.right() - 14.0;
                const qreal cy = option.rect.center().y() + 2.0;
                p->setPen(QPen(hdrCol, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                if (collapsed)
                {
                    p->drawLine(QPointF(cx - 1.5, cy - 3.5), QPointF(cx + 2.0, cy));
                    p->drawLine(QPointF(cx + 2.0, cy), QPointF(cx - 1.5, cy + 3.5));
                }
                else
                {
                    p->drawLine(QPointF(cx - 3.5, cy - 1.5), QPointF(cx, cy + 2.0));
                    p->drawLine(QPointF(cx, cy + 2.0), QPointF(cx + 3.5, cy - 1.5));
                }
            }
            p->restore();
            return;
        }

        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        const bool isDropTarget = (index.row() == m_dropRow);
        const bool removable = index.data(RoleRemovable).toBool();

        const bool fullWidthSel = (m_theme.era == FinderEra::TigerMetal ||
                                   m_theme.era == FinderEra::TigerAqua ||
                                   m_theme.era == FinderEra::SnowLeopard ||
                                   m_theme.era == FinderEra::MountainLion ||
                                   m_theme.era == FinderEra::Yosemite);
        const QRect bgRect = fullWidthSel ? option.rect : option.rect.adjusted(6, 1, -6, -1);

        QColor textCol = m_theme.sidebarText;
        QColor glyphCol = m_theme.sidebarText;
        bool etched = false;

        if (selected)
        {
            if (m_theme.era == FinderEra::MountainLion)
            {
                QLinearGradient grad(bgRect.topLeft(), bgRect.bottomLeft());
                grad.setColorAt(0.0, QColor(0x6e, 0x90, 0xb4));
                grad.setColorAt(1.0, QColor(0x48, 0x6a, 0x8f));
                p->fillRect(bgRect, grad);
                p->setPen(QColor(0x3a, 0x56, 0x76));
                p->drawLine(bgRect.topLeft(), bgRect.topRight());
                p->drawLine(bgRect.bottomLeft(), bgRect.bottomRight());
                textCol = Qt::white;
                glyphCol = Qt::white;
            }
            else if (m_theme.glossySelection)
            {
                QLinearGradient grad(bgRect.topLeft(), bgRect.bottomLeft());
                grad.setColorAt(0.0, m_theme.accent.lighter(126));
                grad.setColorAt(0.5, m_theme.accent);
                grad.setColorAt(1.0, m_theme.accent.darker(114));
                p->fillRect(bgRect, grad);
                p->setPen(QColor(255, 255, 255, 70));
                p->drawLine(bgRect.topLeft(), bgRect.topRight());
                textCol = m_theme.highlightText;
                glyphCol = m_theme.highlightText;
            }
            else if (m_theme.era == FinderEra::Yosemite)
            {
                p->fillRect(bgRect, m_theme.accent);
                textCol = Qt::white;
                glyphCol = Qt::white;
            }
            else if (m_theme.era == FinderEra::BigSur)
            {
                const QColor pill = m_theme.dark ? QColor(255, 255, 255, 30) : QColor(0, 0, 0, 24);
                p->setPen(Qt::NoPen);
                p->setBrush(pill);
                p->drawRoundedRect(bgRect, m_theme.selectionRadius, m_theme.selectionRadius);
                textCol = m_theme.sidebarText;
                glyphCol = m_theme.accent;
            }
            else if (m_theme.era == FinderEra::LiquidGlass)
            {
                const QColor pill = m_theme.dark ? QColor(255, 255, 255, 26) : QColor(0, 0, 0, 18);
                p->setPen(Qt::NoPen);
                p->setBrush(pill);
                p->drawRoundedRect(bgRect, m_theme.selectionRadius, m_theme.selectionRadius);
                textCol = m_theme.dark ? m_theme.accent.lighter(125) : m_theme.accent;
                glyphCol = textCol;
            }
        }
        else
        {
            if (hovered)
            {
                const QColor hv = m_theme.dark ? QColor(255, 255, 255, 16) : QColor(0, 0, 0, 10);
                p->setPen(Qt::NoPen);
                p->setBrush(hv);
                if (fullWidthSel) p->drawRect(bgRect);
                else p->drawRoundedRect(bgRect, m_theme.selectionRadius, m_theme.selectionRadius);
            }
            switch (m_theme.sidebarIconMode)
            {
              case SidebarIconMode::EtchedGrey:
                glyphCol = QColor(0x66, 0x70, 0x7c);
                etched = true;
                break;
              case SidebarIconMode::FlatGrey:
                glyphCol = m_theme.dark ? QColor(0xa4, 0xa6, 0xac) : QColor(0x66, 0x68, 0x6c);
                break;
              case SidebarIconMode::AccentOutline:
                glyphCol = m_theme.accent;
                break;
              case SidebarIconMode::MonoAdaptive:
                glyphCol = m_theme.sidebarText;
                break;
              case SidebarIconMode::ColorTheme:
              default:
                break;
            }
        }

        const int iconSz = m_theme.sidebarIconSize;
        const int leftPad = fullWidthSel ? 12 : 14;
        const QRect iconRect(option.rect.left() + leftPad, option.rect.center().y() - iconSz / 2, iconSz, iconSz);

        const QString tagName = index.data(RoleTagName).toString();
        const QVariant tagColorVar = index.data(RoleTagColor);
        if (tagName == QLatin1String("__ALL__"))
        {
            p->setPen(QPen(m_theme.sidebarMuted, 1.3));
            p->setBrush(Qt::NoBrush);
            const qreal cx = iconRect.center().x();
            const qreal cy = iconRect.center().y();
            p->drawEllipse(QPointF(cx - 2.2, cy), 4.0, 4.0);
            p->drawEllipse(QPointF(cx + 2.2, cy), 4.0, 4.0);
        }
        else if (!tagName.isEmpty())
        {
            const bool hasColor = index.data(RoleTagHasColor).toBool();
            if (hasColor && tagColorVar.isValid())
            {
                const QColor tc = tagColorVar.value<QColor>();
                p->setPen(QPen(tc.darker(120), 0.9));
                p->setBrush(tc);
                p->drawEllipse(QRectF(iconRect.center().x() - 5.0, iconRect.center().y() - 5.0, 10.0, 10.0));
            }
            else
            {
                p->setPen(QPen(m_theme.sidebarMuted, 1.4));
                p->setBrush(Qt::NoBrush);
                p->drawEllipse(QRectF(iconRect.center().x() - 4.8, iconRect.center().y() - 4.8, 9.6, 9.6));
            }
        }
        else if (m_theme.sidebarIconMode == SidebarIconMode::ColorTheme)
        {
            const QString iconName = index.data(RoleIconName).toString();
            QIcon icon = QIcon::fromTheme(iconName);
            if (icon.isNull() && iconName == QLatin1String("folder-cloud"))
            {
                icon = QIcon::fromTheme(QStringLiteral("folder-remote"));
            }
            if (icon.isNull() && iconName == QLatin1String("user-trash"))
            {
                icon = QIcon::fromTheme(QStringLiteral("user-trash-full"));
            }
            if (icon.isNull())
            {
                icon = QIcon::fromTheme(QStringLiteral("folder"));
            }
            icon.paint(p, iconRect);
        }
        else
        {
            const QString glyphKey = index.data(RoleGlyphKey).toString();
            paintSidebarGlyph(p, iconRect, glyphKey, glyphCol, etched);
        }

        const int rightReserve = removable ? 30 : 10;
        const QRect textRect(iconRect.right() + 8, option.rect.top(),
                             option.rect.right() - iconRect.right() - rightReserve, option.rect.height());

        if (isDropTarget)
        {
            p->setPen(QPen(m_theme.accent, 2.0));
            p->setBrush(QColor(m_theme.accent.red(), m_theme.accent.green(), m_theme.accent.blue(), 36));
            p->drawRoundedRect(bgRect.adjusted(1, 1, -1, -1), qMax(4, m_theme.selectionRadius), qMax(4, m_theme.selectionRadius));
        }

        if (index.row() == m_insertRow)
        {
            const int y = m_insertBelow ? option.rect.bottom() - 1 : option.rect.top() + 1;
            const int x1 = option.rect.left() + 12;
            const int x2 = option.rect.right() - 10;
            p->setPen(QPen(m_theme.accent, 2.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(x1 + 3, y, x2, y);
            p->setBrush(m_theme.accent);
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPointF(x1, y), 3.0, 3.0);
        }

        QFont f = option.font;
        f.setPixelSize(13);
        f.setWeight((selected && fullWidthSel) ? QFont::DemiBold : QFont::Normal);
        p->setFont(f);
        p->setPen(textCol);
        p->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(text, Qt::ElideRight, textRect.width()));

        if (removable)
        {
            const QRect er = ejectButtonRect(option.rect);
            const qreal cx = er.center().x();
            const qreal cy = er.center().y();
            QPainterPath tri;
            tri.moveTo(cx, cy - 4.0);
            tri.lineTo(cx - 4.5, cy + 1.0);
            tri.lineTo(cx + 4.5, cy + 1.0);
            tri.closeSubpath();
            p->setBrush(textCol);
            p->setPen(Qt::NoPen);
            p->drawPath(tri);
            p->fillRect(QRectF(cx - 4.5, cy + 2.5, 9.0, 1.8), textCol);
        }

        p->restore();
    }

  private:
    FinderThemeSpec m_theme;
    int m_dropRow = -1;
    int m_insertRow = -1;
    bool m_insertBelow = false;
};

class SidebarListWidget : public QListWidget
{
  public:
    std::function<void(const QString& device, const QString& name)> onEject;
    std::function<void(const QStringList& sources, const QString& targetPath, bool forceCopy)> onDropToLocation;
    std::function<void(const QStringList& folderPaths, int insertIndex)> onPinFavorites;
    std::function<void(const QString& movingPath, int targetIndex)> onReorderFavorite;
    std::function<void(const QString& movingPath, int targetIndex)> onReorderDevice;

    explicit SidebarListWidget(QWidget* parent = nullptr)
        : QListWidget(parent)
    {
        setMouseTracking(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setUniformItemSizes(false);
        setFocusPolicy(Qt::NoFocus);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
        viewport()->setAutoFillBackground(false);
        if (QScrollBar* sb = verticalScrollBar())
        {
            connect(sb, &QScrollBar::rangeChanged, this, [this](int, int) { updateScrollbarGutter(); });
        }
    }

    void updateScrollbarGutter()
    {
        const QScrollBar* sb = verticalScrollBar();
        const int gutter = (sb && sb->maximum() > sb->minimum()) ? 10 : 0;
        setViewportMargins(0, 0, gutter, 0);
    }

  protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QListWidget::resizeEvent(e);
        updateScrollbarGutter();
    }

    void showEvent(QShowEvent* e) override
    {
        QListWidget::showEvent(e);
        updateScrollbarGutter();
    }
    QPoint m_dragStartPos;
    int m_dragRow = -1;
    void clearDropIndicators()
    {
        if (auto* del = static_cast<FinderSidebarDelegate*>(itemDelegate()))
        {
            del->setDropHighlightRow(-1);
            del->setInsertIndicator(-1, false);
        }
        viewport()->update();
    }

    void setDropHighlight(int row)
    {
        if (auto* del = static_cast<FinderSidebarDelegate*>(itemDelegate()))
        {
            del->setDropHighlightRow(row);
            del->setInsertIndicator(-1, false);
        }
        viewport()->update();
    }

    void setInsertGap(int row, bool below)
    {
        if (auto* del = static_cast<FinderSidebarDelegate*>(itemDelegate()))
        {
            del->setDropHighlightRow(-1);
            del->setInsertIndicator(row, below);
        }
        viewport()->update();
    }

    static QStringList extractLocalSources(const QMimeData* data)
    {
        QStringList sources;
        if (!data || !data->hasUrls())
        {
            return sources;
        }
        for (const QUrl& u : data->urls())
        {
            if (u.isLocalFile())
            {
                const QString local = QDir::cleanPath(u.toLocalFile());
                if (!local.isEmpty() && !sources.contains(local))
                {
                    sources.append(local);
                }
            }
        }
        return sources;
    }

    static bool allAreDirectories(const QStringList& paths)
    {
        if (paths.isEmpty())
        {
            return false;
        }
        for (const QString& p : paths)
        {
            if (!QFileInfo(p).isDir())
            {
                return false;
            }
        }
        return true;
    }

    // Returns true if position maps to an internal reorder target within targetSection (0..sectionCount).
    bool computeInternalReorderTarget(const QPoint& pos, int targetSection,
                                      int* visualRow, bool* below, int* sectionInsertIndex) const
    {
        int firstRow = -1;
        int lastRow = -1;
        int sectionCount = 0;
        for (int i = 0; i < count(); ++i)
        {
            const QListWidgetItem* it = item(i);
            if (it->data(RoleKind).toInt() == kKindLocation &&
                it->data(RoleSection).toInt() == targetSection)
            {
                if (firstRow < 0) firstRow = i;
                lastRow = i;
                sectionCount++;
            }
        }
        if (firstRow < 0)
        {
            return false;
        }

        const QModelIndex idx = indexAt(pos);
        if (!idx.isValid())
        {
            if (visualRow) *visualRow = lastRow;
            if (below) *below = true;
            if (sectionInsertIndex) *sectionInsertIndex = sectionCount;
            return true;
        }
        if (idx.data(RoleKind).toInt() != kKindLocation ||
            idx.data(RoleSection).toInt() != targetSection)
        {
            return false;
        }

        int ordinal = 0;
        for (int i = firstRow; i < idx.row(); ++i)
        {
            const QListWidgetItem* it = item(i);
            if (it->data(RoleKind).toInt() == kKindLocation &&
                it->data(RoleSection).toInt() == targetSection)
            {
                ordinal++;
            }
        }
        const QRect r = visualRect(idx);
        const bool isBelow = pos.y() >= r.center().y();
        if (visualRow) *visualRow = idx.row();
        if (below) *below = isBelow;
        if (sectionInsertIndex) *sectionInsertIndex = isBelow ? ordinal + 1 : ordinal;
        return true;
    }

    // Returns true if position maps to a Favorites insertion gap (for external folder pinning).
    bool computeFavoriteInsert(const QPoint& pos, int* visualRow, bool* below, int* favInsertIndex) const
    {
        int firstFav = -1;
        int lastFav = -1;
        int favCount = 0;
        for (int i = 0; i < count(); ++i)
        {
            const QListWidgetItem* it = item(i);
            if (it->data(RoleKind).toInt() == kKindLocation &&
                it->data(RoleSection).toInt() == kSectionFavorites)
            {
                if (firstFav < 0) firstFav = i;
                lastFav = i;
                favCount++;
            }
        }
        if (firstFav < 0)
        {
            return false;
        }

        const QModelIndex idx = indexAt(pos);
        if (!idx.isValid())
        {
            if (visualRow) *visualRow = lastFav;
            if (below) *below = true;
            if (favInsertIndex) *favInsertIndex = favCount;
            return true;
        }
        if (idx.data(RoleKind).toInt() != kKindLocation ||
            idx.data(RoleSection).toInt() != kSectionFavorites)
        {
            return false;
        }

        const QRect r = visualRect(idx);
        const qreal frac = (pos.y() - r.top()) / qMax(1.0, static_cast<qreal>(r.height()));
        if (frac > 0.25 && frac < 0.75)
        {
            return false; // middle 50%: drop INTO the folder
        }
        int ordinal = 0;
        for (int i = firstFav; i < idx.row(); ++i)
        {
            const QListWidgetItem* it = item(i);
            if (it->data(RoleKind).toInt() == kKindLocation &&
                it->data(RoleSection).toInt() == kSectionFavorites)
            {
                ordinal++;
            }
        }
        const bool isBelow = (frac >= 0.75);
        if (visualRow) *visualRow = idx.row();
        if (below) *below = isBelow;
        if (favInsertIndex) *favInsertIndex = isBelow ? ordinal + 1 : ordinal;
        return true;
    }

    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (event->mimeData() &&
            (event->mimeData()->hasFormat(kSidebarReorderMime) ||
             event->mimeData()->hasFormat(kSidebarDevicesReorderMime)))
        {
            event->setDropAction(Qt::MoveAction);
            event->accept();
            return;
        }
        if (!extractLocalSources(event->mimeData()).isEmpty())
        {
            event->acceptProposedAction();
            return;
        }
        event->ignore();
    }

    void dragMoveEvent(QDragMoveEvent* event) override
    {
        const QPoint pos = event->position().toPoint();
        if (event->mimeData() &&
            (event->mimeData()->hasFormat(kSidebarReorderMime) ||
             event->mimeData()->hasFormat(kSidebarDevicesReorderMime)))
        {
            const bool isDevice = event->mimeData()->hasFormat(kSidebarDevicesReorderMime);
            const int section = isDevice ? kSectionDevices : kSectionFavorites;
            int vRow = -1;
            bool below = false;
            int secIdx = 0;
            if (computeInternalReorderTarget(pos, section, &vRow, &below, &secIdx))
            {
                setInsertGap(vRow, below);
                event->setDropAction(Qt::MoveAction);
                event->accept();
                return;
            }
            clearDropIndicators();
            event->ignore();
            return;
        }

        const QStringList sources = extractLocalSources(event->mimeData());
        if (sources.isEmpty())
        {
            clearDropIndicators();
            event->ignore();
            return;
        }
        int vRow = -1;
        bool below = false;
        int favIdx = 0;
        if (allAreDirectories(sources) && computeFavoriteInsert(pos, &vRow, &below, &favIdx))
        {
            setInsertGap(vRow, below);
            event->acceptProposedAction();
            return;
        }
        const QModelIndex idx = indexAt(pos);
        if (idx.isValid() && idx.data(RoleKind).toInt() == kKindLocation &&
            idx.data(RoleTagName).toString().isEmpty() &&
            !idx.data(RolePath).toString().isEmpty())
        {
            setDropHighlight(idx.row());
            event->acceptProposedAction();
            return;
        }
        clearDropIndicators();
        event->ignore();
    }

    void dragLeaveEvent(QDragLeaveEvent*) override
    {
        clearDropIndicators();
    }

    void dropEvent(QDropEvent* event) override
    {
        clearDropIndicators();
        const QPoint pos = event->position().toPoint();
        if (event->mimeData() &&
            (event->mimeData()->hasFormat(kSidebarReorderMime) ||
             event->mimeData()->hasFormat(kSidebarDevicesReorderMime)))
        {
            const bool isDevice = event->mimeData()->hasFormat(kSidebarDevicesReorderMime);
            const int section = isDevice ? kSectionDevices : kSectionFavorites;
            const char* mimeType = isDevice ? kSidebarDevicesReorderMime : kSidebarReorderMime;
            int vRow = -1;
            bool below = false;
            int secIdx = 0;
            if (computeInternalReorderTarget(pos, section, &vRow, &below, &secIdx))
            {
                const QString movingPath = QString::fromUtf8(event->mimeData()->data(mimeType));
                if (!movingPath.isEmpty())
                {
                    if (isDevice && onReorderDevice)
                    {
                        onReorderDevice(movingPath, secIdx);
                    }
                    else if (!isDevice && onReorderFavorite)
                    {
                        onReorderFavorite(movingPath, secIdx);
                    }
                }
                event->setDropAction(Qt::MoveAction);
                event->accept();
                return;
            }
            event->ignore();
            return;
        }

        const QStringList sources = extractLocalSources(event->mimeData());
        if (sources.isEmpty())
        {
            event->ignore();
            return;
        }
        int vRow = -1;
        bool below = false;
        int favIdx = 0;
        if (allAreDirectories(sources) && computeFavoriteInsert(pos, &vRow, &below, &favIdx))
        {
            if (onPinFavorites)
            {
                onPinFavorites(sources, favIdx);
            }
            event->acceptProposedAction();
            return;
        }
        const QModelIndex idx = indexAt(pos);
        if (!idx.isValid() || idx.data(RoleKind).toInt() != kKindLocation ||
            !idx.data(RoleTagName).toString().isEmpty() ||
            idx.data(RolePath).toString().isEmpty())
        {
            event->ignore();
            return;
        }
        const QString targetPath = idx.data(RolePath).toString();
        const bool forceCopy = event->modifiers().testFlag(Qt::ControlModifier) ||
                               event->dropAction() == Qt::CopyAction;
        if (onDropToLocation)
        {
            onDropToLocation(sources, targetPath, forceCopy);
        }
        event->acceptProposedAction();
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        m_dragRow = -1;
        if (event->button() == Qt::LeftButton)
        {
            const QModelIndex idx = indexAt(event->pos());
            if (idx.isValid() && idx.data(RoleKind).toInt() == kKindLocation)
            {
                if (idx.data(RoleRemovable).toBool())
                {
                    const QRect rowRect = visualRect(idx);
                    if (ejectButtonRect(rowRect).contains(event->pos()) && onEject)
                    {
                        onEject(idx.data(RoleDevice).toString(), idx.data(Qt::DisplayRole).toString());
                        return;
                    }
                }
                const int sec = idx.data(RoleSection).toInt();
                if ((sec == kSectionFavorites || sec == kSectionDevices) &&
                    idx.data(RoleTagName).toString().isEmpty())
                {
                    m_dragStartPos = event->pos();
                    m_dragRow = idx.row();
                }
            }
        }
        QListWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_dragRow >= 0 && (event->buttons() & Qt::LeftButton) &&
            (event->pos() - m_dragStartPos).manhattanLength() >= QApplication::startDragDistance())
        {
            const int row = m_dragRow;
            m_dragRow = -1;
            QListWidgetItem* it = item(row);
            if (it && it->data(RoleKind).toInt() == kKindLocation &&
                it->data(RoleTagName).toString().isEmpty())
            {
                const int sec = it->data(RoleSection).toInt();
                if (sec == kSectionFavorites || sec == kSectionDevices)
                {
                    const QString path = it->data(RolePath).toString();
                    if (!path.isEmpty())
                    {
                        auto* mime = new QMimeData();
                        const char* mimeType = (sec == kSectionDevices)
                                                   ? kSidebarDevicesReorderMime
                                                   : kSidebarReorderMime;
                        mime->setData(mimeType, path.toUtf8());
                        auto* drag = new QDrag(this);
                        drag->setMimeData(mime);
                        const QRect r = visualRect(indexFromItem(it));
                        if (r.isValid() && r.width() > 0 && r.height() > 0)
                        {
                            QPixmap pm = viewport()->grab(r);
                            if (!pm.isNull())
                            {
                                QPixmap faded(pm.size());
                                faded.setDevicePixelRatio(pm.devicePixelRatio());
                                faded.fill(Qt::transparent);
                                QPainter p(&faded);
                                p.setOpacity(0.82);
                                p.drawPixmap(0, 0, pm);
                                drag->setPixmap(faded);
                                drag->setHotSpot(QPoint(event->pos().x() - r.left(), event->pos().y() - r.top()));
                            }
                        }
                        drag->exec(Qt::MoveAction);
                        return;
                    }
                }
            }
        }
        QListWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        m_dragRow = -1;
        QListWidget::mouseReleaseEvent(event);
    }
};

} // namespace

QString finderConfigJsonPath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : cfg)
        .filePath(QStringLiteral("mavernix/finder.json"));
}

QStringList loadPinnedFavorites(const QString& jsonPath)
{
    const QJsonObject root = readConfigJsonObject(jsonPath);
    const QJsonArray arr = root.value(QStringLiteral("pinned_favorites")).toArray();
    QStringList out;
    for (const QJsonValue& v : arr)
    {
        const QString cleaned = QDir::cleanPath(v.toString());
        if (!cleaned.isEmpty() && !out.contains(cleaned))
        {
            out.append(cleaned);
        }
    }
    return out;
}

bool savePinnedFavorites(const QString& jsonPath, const QStringList& paths)
{
    QJsonObject root = readConfigJsonObject(jsonPath);
    QJsonArray arr;
    QStringList seen;
    for (const QString& p : paths)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!cleaned.isEmpty() && !seen.contains(cleaned))
        {
            seen.append(cleaned);
            arr.append(cleaned);
        }
    }
    root.insert(QStringLiteral("pinned_favorites"), arr);
    return writeConfigJsonObjectAtomic(jsonPath, root);
}

QStringList loadFavoritesOrder(const QString& jsonPath)
{
    const QJsonObject root = readConfigJsonObject(jsonPath);
    const QJsonArray arr = root.value(QStringLiteral("favorites_order")).toArray();
    QStringList out;
    for (const QJsonValue& v : arr)
    {
        const QString cleaned = QDir::cleanPath(v.toString());
        if (!cleaned.isEmpty() && !out.contains(cleaned))
        {
            out.append(cleaned);
        }
    }
    return out;
}

bool saveFavoritesOrder(const QString& jsonPath, const QStringList& orderedPaths)
{
    QJsonObject root = readConfigJsonObject(jsonPath);
    QJsonArray arr;
    QStringList seen;
    for (const QString& p : orderedPaths)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!cleaned.isEmpty() && !seen.contains(cleaned))
        {
            seen.append(cleaned);
            arr.append(cleaned);
        }
    }
    root.insert(QStringLiteral("favorites_order"), arr);
    return writeConfigJsonObjectAtomic(jsonPath, root);
}

QStringList buildOrderedFavorites(const QStringList& defaultPaths,
                                  const QStringList& pinnedPaths,
                                  const QStringList& savedOrder)
{
    QStringList eligible;
    for (const QString& p : defaultPaths)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!cleaned.isEmpty() && !eligible.contains(cleaned))
        {
            eligible.append(cleaned);
        }
    }
    for (const QString& p : pinnedPaths)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!cleaned.isEmpty() && !eligible.contains(cleaned))
        {
            eligible.append(cleaned);
        }
    }

    QStringList out;
    for (const QString& p : savedOrder)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!cleaned.isEmpty() && eligible.contains(cleaned) && !out.contains(cleaned))
        {
            out.append(cleaned);
        }
    }
    for (const QString& p : eligible)
    {
        if (!out.contains(p))
        {
            out.append(p);
        }
    }
    return out;
}

QStringList reorderFavoritePath(const QStringList& currentOrder,
                                const QString& movingPath,
                                int targetIndex)
{
    QStringList list;
    for (const QString& p : currentOrder)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!cleaned.isEmpty() && !list.contains(cleaned))
        {
            list.append(cleaned);
        }
    }
    const QString cleanedMoving = QDir::cleanPath(movingPath);
    const int fromIdx = list.indexOf(cleanedMoving);
    if (fromIdx < 0)
    {
        return list;
    }
    int dest = qBound(0, targetIndex, static_cast<int>(list.size()));
    list.removeAt(fromIdx);
    if (fromIdx < dest)
    {
        dest--;
    }
    dest = qBound(0, dest, static_cast<int>(list.size()));
    list.insert(dest, cleanedMoving);
    return list;
}

int locationSortTier(bool isRoot, bool isRemovable, bool isNetwork)
{
    if (isNetwork)
    {
        return 2;
    }
    if (isRemovable && !isRoot)
    {
        return 1;
    }
    return 0;
}

QStringList loadDevicesOrder(const QString& jsonPath)
{
    const QJsonObject root = readConfigJsonObject(jsonPath);
    const QJsonArray arr = root.value(QStringLiteral("devices_order")).toArray();
    QStringList out;
    for (const QJsonValue& v : arr)
    {
        const QString cleaned = QDir::cleanPath(v.toString());
        if (!cleaned.isEmpty() && !out.contains(cleaned))
        {
            out.append(cleaned);
        }
    }
    return out;
}

bool saveDevicesOrder(const QString& jsonPath, const QStringList& orderedPaths)
{
    QJsonObject root = readConfigJsonObject(jsonPath);
    QJsonArray arr;
    QStringList seen;
    for (const QString& p : orderedPaths)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!cleaned.isEmpty() && !seen.contains(cleaned))
        {
            seen.append(cleaned);
            arr.append(cleaned);
        }
    }
    root.insert(QStringLiteral("devices_order"), arr);
    return writeConfigJsonObjectAtomic(jsonPath, root);
}

QStringList buildOrderedLocations(const QVector<SidebarLocationItem>& items,
                                  const QStringList& savedOrder)
{
    QMap<QString, SidebarLocationItem> byPath;
    for (const SidebarLocationItem& raw : items)
    {
        const QString cleaned = QDir::cleanPath(raw.path);
        if (cleaned.isEmpty() || byPath.contains(cleaned))
        {
            continue;
        }
        SidebarLocationItem copy = raw;
        copy.path = cleaned;
        byPath.insert(cleaned, copy);
    }

    QVector<SidebarLocationItem> defaultList;
    defaultList.reserve(byPath.size());
    for (auto it = byPath.cbegin(); it != byPath.cend(); ++it)
    {
        defaultList.push_back(it.value());
    }
    std::sort(defaultList.begin(), defaultList.end(),
              [](const SidebarLocationItem& a, const SidebarLocationItem& b) {
                  const int tierA = locationSortTier(a.isRoot, a.isRemovable, a.isNetwork);
                  const int tierB = locationSortTier(b.isRoot, b.isRemovable, b.isNetwork);
                  if (tierA != tierB) return tierA < tierB;
                  if (a.isRoot != b.isRoot) return a.isRoot;
                  const QString la = a.displayLabel.toLower();
                  const QString lb = b.displayLabel.toLower();
                  if (la != lb) return la < lb;
                  return a.path < b.path;
              });

    QStringList out;
    for (const QString& raw : savedOrder)
    {
        const QString cleaned = QDir::cleanPath(raw);
        if (!cleaned.isEmpty() && byPath.contains(cleaned) && !out.contains(cleaned))
        {
            out.append(cleaned);
        }
    }

    const bool hasCustomOrder = !savedOrder.isEmpty();
    for (const SidebarLocationItem& item : defaultList)
    {
        if (out.contains(item.path))
        {
            continue;
        }
        if (!hasCustomOrder || out.isEmpty())
        {
            out.append(item.path);
            continue;
        }
        if (item.isRoot)
        {
            out.prepend(item.path);
            continue;
        }
        const int itemTier = locationSortTier(item.isRoot, item.isRemovable, item.isNetwork);
        int insertAt = 0;
        for (int i = 0; i < out.size(); ++i)
        {
            const SidebarLocationItem& existing = byPath[out[i]];
            const int exTier = locationSortTier(existing.isRoot, existing.isRemovable, existing.isNetwork);
            if (exTier <= itemTier)
            {
                insertAt = i + 1;
            }
        }
        out.insert(insertAt, item.path);
    }
    return out;
}

namespace
{
QVector<SidebarLocationItem> collectVisibleLocations(const FinderWindowPrefs& prefs,
                                                     const QVector<MountLocation>& mounts,
                                                     const QMap<QString, QString>& customLabels)
{
    QVector<SidebarLocationItem> out;
    if (prefs.showMacintoshHd)
    {
        const QString rootPath = QStringLiteral("/");
        out.push_back({rootPath,
                       displayLabelForPath(rootPath, QStringLiteral("Macintosh HD"), customLabels),
                       true, false, false});
    }
    for (const MountLocation& m : mounts)
    {
        const bool show = m.isRemovable
                              ? prefs.showExternalDisks
                              : (m.isNetwork ? prefs.showNetworkServers : prefs.showMacintoshHd);
        if (!show)
        {
            continue;
        }
        const QString cleaned = QDir::cleanPath(m.path);
        out.push_back({cleaned,
                       displayLabelForPath(cleaned, m.name, customLabels),
                       false, m.isRemovable, m.isNetwork});
    }
    return out;
}
} // namespace

FinderWindowPrefs loadFinderWindowPrefs(const QString& jsonPath)
{
    FinderWindowPrefs prefs;
    const QJsonObject root = readConfigJsonObject(jsonPath);
    if (root.isEmpty())
    {
        return prefs;
    }
    const QJsonObject win = root.value(QStringLiteral("window")).toObject();
    if (win.isEmpty())
    {
        return prefs;
    }
    prefs.width = qBound(700, win.value(QStringLiteral("width")).toInt(prefs.width), 3840);
    prefs.height = qBound(440, win.value(QStringLiteral("height")).toInt(prefs.height), 2160);
    prefs.viewMode = qBound(0, win.value(QStringLiteral("view_mode")).toInt(prefs.viewMode), 2);
    prefs.iconSize = qBound(32, win.value(QStringLiteral("icon_size")).toInt(prefs.iconSize), 128);
    prefs.showPathBar = win.value(QStringLiteral("show_path_bar")).toBool(prefs.showPathBar);
    prefs.showStatusBar = win.value(QStringLiteral("show_status_bar")).toBool(prefs.showStatusBar);
    prefs.showSidebar = win.value(QStringLiteral("show_sidebar")).toBool(prefs.showSidebar);
    prefs.showHidden = win.value(QStringLiteral("show_hidden")).toBool(prefs.showHidden);
    prefs.favoritesCollapsed = win.value(QStringLiteral("favorites_collapsed")).toBool(prefs.favoritesCollapsed);
    prefs.devicesCollapsed = win.value(QStringLiteral("devices_collapsed")).toBool(prefs.devicesCollapsed);
    prefs.tagsCollapsed = win.value(QStringLiteral("tags_collapsed")).toBool(prefs.tagsCollapsed);
    prefs.newWindowPath = win.value(QStringLiteral("new_window_path")).toString();
    prefs.foldersFirst = win.value(QStringLiteral("folders_first")).toBool(prefs.foldersFirst);
    prefs.confirmEmptyTrash = win.value(QStringLiteral("confirm_empty_trash")).toBool(prefs.confirmEmptyTrash);
    prefs.confirmDeleteImmediately = win.value(QStringLiteral("confirm_delete_immediately")).toBool(prefs.confirmDeleteImmediately);
    prefs.defaultSearchRecursive = win.value(QStringLiteral("default_search_recursive")).toBool(prefs.defaultSearchRecursive);
    prefs.showThumbnails = win.value(QStringLiteral("show_thumbnails")).toBool(prefs.showThumbnails);
    prefs.showExtensions = win.value(QStringLiteral("show_extensions")).toBool(prefs.showExtensions);
    prefs.warnExtensionChange = win.value(QStringLiteral("warn_extension_change")).toBool(prefs.warnExtensionChange);
    prefs.openFoldersInNewWindow = win.value(QStringLiteral("open_folders_in_new_window")).toBool(prefs.openFoldersInNewWindow);
    prefs.showMacintoshHd = win.value(QStringLiteral("show_macintosh_hd")).toBool(prefs.showMacintoshHd);
    prefs.showMountedDevices = win.value(QStringLiteral("show_mounted_devices")).toBool(prefs.showMountedDevices);
    prefs.showExternalDisks = win.value(QStringLiteral("show_external_disks")).toBool(prefs.showMountedDevices);
    prefs.showNetworkServers = win.value(QStringLiteral("show_network_servers")).toBool(prefs.showMountedDevices);
    prefs.showSidebarTags = win.value(QStringLiteral("show_sidebar_tags")).toBool(prefs.showSidebarTags);
    const QJsonArray hiddenArr = win.value(QStringLiteral("hidden_sidebar_keys")).toArray();
    for (const QJsonValue& v : hiddenArr)
    {
        const QString k = v.toString().trimmed();
        if (!k.isEmpty() && !prefs.hiddenSidebarKeys.contains(k))
        {
            prefs.hiddenSidebarKeys.append(k);
        }
    }
    return prefs;
}

bool saveFinderWindowPrefs(const QString& jsonPath, const FinderWindowPrefs& prefs)
{
    QJsonObject root = readConfigJsonObject(jsonPath);
    QJsonObject win;
    win.insert(QStringLiteral("width"), qBound(700, prefs.width, 3840));
    win.insert(QStringLiteral("height"), qBound(440, prefs.height, 2160));
    win.insert(QStringLiteral("view_mode"), qBound(0, prefs.viewMode, 2));
    win.insert(QStringLiteral("icon_size"), qBound(32, prefs.iconSize, 128));
    win.insert(QStringLiteral("show_path_bar"), prefs.showPathBar);
    win.insert(QStringLiteral("show_status_bar"), prefs.showStatusBar);
    win.insert(QStringLiteral("show_sidebar"), prefs.showSidebar);
    win.insert(QStringLiteral("show_hidden"), prefs.showHidden);
    win.insert(QStringLiteral("favorites_collapsed"), prefs.favoritesCollapsed);
    win.insert(QStringLiteral("devices_collapsed"), prefs.devicesCollapsed);
    win.insert(QStringLiteral("tags_collapsed"), prefs.tagsCollapsed);
    win.insert(QStringLiteral("new_window_path"), prefs.newWindowPath);
    win.insert(QStringLiteral("folders_first"), prefs.foldersFirst);
    win.insert(QStringLiteral("confirm_empty_trash"), prefs.confirmEmptyTrash);
    win.insert(QStringLiteral("confirm_delete_immediately"), prefs.confirmDeleteImmediately);
    win.insert(QStringLiteral("default_search_recursive"), prefs.defaultSearchRecursive);
    win.insert(QStringLiteral("show_thumbnails"), prefs.showThumbnails);
    win.insert(QStringLiteral("show_extensions"), prefs.showExtensions);
    win.insert(QStringLiteral("warn_extension_change"), prefs.warnExtensionChange);
    win.insert(QStringLiteral("open_folders_in_new_window"), prefs.openFoldersInNewWindow);
    win.insert(QStringLiteral("show_macintosh_hd"), prefs.showMacintoshHd);
    win.insert(QStringLiteral("show_external_disks"), prefs.showExternalDisks);
    win.insert(QStringLiteral("show_network_servers"), prefs.showNetworkServers);
    win.insert(QStringLiteral("show_mounted_devices"), prefs.showExternalDisks || prefs.showNetworkServers);
    win.insert(QStringLiteral("show_sidebar_tags"), prefs.showSidebarTags);
    QJsonArray hiddenArr;
    for (const QString& k : prefs.hiddenSidebarKeys)
    {
        hiddenArr.append(k);
    }
    win.insert(QStringLiteral("hidden_sidebar_keys"), hiddenArr);
    root.insert(QStringLiteral("window"), win);
    return writeConfigJsonObjectAtomic(jsonPath, root);
}

QMap<QString, QString> loadCustomLabels(const QString& jsonPath)
{
    QMap<QString, QString> out;
    const QJsonObject root = readConfigJsonObject(jsonPath);
    const QJsonObject obj = root.value(QStringLiteral("custom_labels")).toObject();
    for (auto it = obj.cbegin(); it != obj.cend(); ++it)
    {
        const QString key = QDir::cleanPath(it.key());
        const QString val = it.value().toString().trimmed();
        if (!key.isEmpty() && !val.isEmpty())
        {
            out.insert(key, val);
        }
    }
    return out;
}

bool saveCustomLabel(const QString& jsonPath, const QString& path, const QString& label)
{
    const QString key = QDir::cleanPath(path);
    if (key.isEmpty())
    {
        return false;
    }
    QJsonObject root = readConfigJsonObject(jsonPath);
    QJsonObject labels = root.value(QStringLiteral("custom_labels")).toObject();
    const QString trimmed = label.trimmed();
    if (trimmed.isEmpty())
    {
        labels.remove(key);
    }
    else
    {
        labels.insert(key, trimmed);
    }
    root.insert(QStringLiteral("custom_labels"), labels);
    return writeConfigJsonObjectAtomic(jsonPath, root);
}

QString displayLabelForPath(const QString& path,
                            const QString& fallback,
                            const QMap<QString, QString>& labels)
{
    const QString cleaned = QDir::cleanPath(path);
    auto it = labels.find(cleaned);
    if (it != labels.end() && !it.value().trimmed().isEmpty())
    {
        return sanitizeDisplayName(it.value().trimmed());
    }
    return fallback;
}

FinderSidebar::FinderSidebar(QWidget* parent)
    : QWidget(parent)
{
    setFixedWidth(228);
    setAttribute(Qt::WA_StyledBackground, false);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 4, 0, 4);
    layout->setSpacing(0);

    m_trafficRow = new QWidget(this);
    auto* trLay = new QHBoxLayout(m_trafficRow);
    trLay->setContentsMargins(10, 6, 8, 2);
    trLay->setSpacing(0);
    auto* lights = new UnifiedChrome::TrafficLightsWidget(m_trafficRow);
    m_trafficLights = lights;
    trLay->addWidget(lights);
    trLay->addStretch(1);
    m_trafficRow->setVisible(false);
    layout->addWidget(m_trafficRow);

    auto* dragFilter = new UnifiedChrome::UnifiedTitleDragFilter(m_trafficRow, this);
    dragFilter->setObjectName(QStringLiteral("finderSidebarDragFilter"));

    auto* list = new SidebarListWidget(this);
    list->setItemDelegate(new FinderSidebarDelegate(list));
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->onEject = [this](const QString& dev, const QString& name) { ejectDevice(dev, name); };
    list->onDropToLocation = [this](const QStringList& sources, const QString& targetPath, bool forceCopy) {
        if (QDir::cleanPath(targetPath) == trashFilesDir())
        {
            emit filesDroppedToTrash(sources);
            return;
        }
        const bool isMove = !forceCopy && !sources.isEmpty() && isSameFilesystem(sources.first(), targetPath);
        emit filesDropped(sources, targetPath, isMove);
    };
    list->onPinFavorites = [this](const QStringList& folderPaths, int insertIndex) {
        pinFavorites(folderPaths, insertIndex);
    };
    list->onReorderFavorite = [this](const QString& movingPath, int targetIndex) {
        reorderFavorite(movingPath, targetIndex);
    };
    list->onReorderDevice = [this](const QString& movingPath, int targetIndex) {
        reorderDevice(movingPath, targetIndex);
    };
    m_list = list;
    layout->addWidget(m_list);

    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item)
        {
            return;
        }
        const int kind = item->data(RoleKind).toInt();
        if (kind == kKindHeader)
        {
            toggleSectionCollapsed(item->data(RoleSection).toInt());
            return;
        }
        if (kind != kKindLocation)
        {
            return;
        }
        const QString tagName = item->data(RoleTagName).toString();
        if (!tagName.isEmpty())
        {
            emit tagActivated(tagName);
            return;
        }
        const QString path = item->data(RolePath).toString();
        if (!path.isEmpty())
        {
            emit locationActivated(path);
        }
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (item && item->data(RoleKind).toInt() == kKindLocation &&
            item->data(RoleTagName).toString().isEmpty())
        {
            startInlineRename(item);
        }
    });
    connect(m_list, &QWidget::customContextMenuRequested, this, &FinderSidebar::showItemContextMenu);

    const QString cfgPath = finderConfigJsonPath();
    m_prefs = loadFinderWindowPrefs(cfgPath);
    m_favoritesCollapsed = m_prefs.favoritesCollapsed;
    m_devicesCollapsed = m_prefs.devicesCollapsed;
    m_tagsCollapsed = m_prefs.tagsCollapsed;
    m_pinnedFavorites = loadPinnedFavorites(cfgPath);
    m_favoritesOrder = loadFavoritesOrder(cfgPath);
    m_devicesOrder = loadDevicesOrder(cfgPath);
    m_customLabels = loadCustomLabels(cfgPath);
    m_mounts = readSystemMounts();
    rebuildItems();

    m_mountTimer.setInterval(4000);
    connect(&m_mountTimer, &QTimer::timeout, this, &FinderSidebar::refreshMounts);
    m_mountTimer.start();
}

void FinderSidebar::applyTheme(const FinderThemeSpec& spec)
{
    const bool layoutChanged =
        (m_theme.showSidebarHeaders != spec.showSidebarHeaders) ||
        (m_theme.sidebarDevicesFirst != spec.sidebarDevicesFirst) ||
        (m_theme.era != spec.era);

    m_theme = spec;
    const bool showLights = spec.unifiedChrome && spec.fullHeightSidebar && (spec.buttonSide == QLatin1String("left"));
    if (m_trafficRow)
    {
        m_trafficRow->setVisible(showLights);
    }
    if (auto* lights = static_cast<UnifiedChrome::TrafficLightsWidget*>(m_trafficLights))
    {
        lights->setTheme(spec);
        lights->setVisible(showLights);
    }
    if (auto* df = findChild<UnifiedChrome::UnifiedTitleDragFilter*>(QStringLiteral("finderSidebarDragFilter")))
    {
        df->setEnabled(spec.unifiedChrome);
        df->setDoubleClickAction(spec.titleDoubleClick);
    }
    if (auto* del = static_cast<FinderSidebarDelegate*>(m_list->itemDelegate()))
    {
        del->setTheme(spec);
    }
    if (auto* lay = qobject_cast<QVBoxLayout*>(layout()))
    {
        if (spec.era == FinderEra::LiquidGlass)
        {
            const int i = spec.sidebarCardInset;
            lay->setContentsMargins(i + 2, i + 6, i + 3, i + 8);
        }
        else if (spec.recessedBoxes)
        {
            lay->setContentsMargins(2, 2, 2, 2);
        }
        else if (spec.fullHeightSidebar)
        {
            lay->setContentsMargins(0, 12, 0, 4);
        }
        else
        {
            lay->setContentsMargins(0, 4, 0, 4);
        }
    }
    m_list->setStyleSheet(
        QStringLiteral("QListWidget { background: transparent; border: none; outline: none; } "
                       "QScrollBar:vertical { background: transparent; border: none; width: 6px; margin: 4px 1px; } "
                       "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 24px; } "
                       "QScrollBar::handle:vertical:hover { background: %2; } "
                       "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: none; } "
                       "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
            .arg(spec.dark ? QStringLiteral("rgba(255,255,255,0.24)") : QStringLiteral("rgba(0,0,0,0.22)"),
                 spec.dark ? QStringLiteral("rgba(255,255,255,0.42)") : QStringLiteral("rgba(0,0,0,0.38)")));
    static_cast<SidebarListWidget*>(m_list)->updateScrollbarGutter();
    if (layoutChanged)
    {
        rebuildItems();
        updateSelectionForPath();
    }
    m_list->viewport()->update();
    update();
}

void FinderSidebar::setCurrentPath(const QString& path)
{
    m_activeTag.clear();
    m_currentPath = QDir::cleanPath(path);
    updateSelectionForPath();
}

void FinderSidebar::setActiveTag(const QString& tagName)
{
    m_activeTag = tagName;
    if (!tagName.isEmpty())
    {
        m_currentPath.clear();
    }
    updateSelectionForPath();
}

QVector<MountLocation> FinderSidebar::readSystemMounts()
{
    QFile file(QStringLiteral("/proc/mounts"));
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return parseProcMounts(QString::fromUtf8(file.readAll()), QDir::homePath());
}

void FinderSidebar::refreshMounts()
{
    const QVector<MountLocation> latest = readSystemMounts();
    if (latest != m_mounts)
    {
        m_mounts = latest;
        rebuildItems();
        updateSelectionForPath();
    }
}

void FinderSidebar::rebuildItems()
{
    m_list->clear();

    auto addHeader = [this](const QString& title, int section, bool collapsed) {
        auto* item = new QListWidgetItem(title, m_list);
        item->setFlags(Qt::ItemIsEnabled);
        item->setData(RoleKind, kKindHeader);
        item->setData(RoleSection, section);
        item->setData(RoleCollapsed, collapsed);
    };
    auto addDivider = [this]() {
        auto* item = new QListWidgetItem(m_list);
        item->setFlags(Qt::NoItemFlags);
        item->setData(RoleKind, kKindDivider);
    };
    auto addLoc = [this](const QString& title, const QString& path, const QString& icon, const QString& glyph,
                         int section, bool removable = false, const QString& device = QString(),
                         bool network = false, bool isPinned = false) {
        const QString cleaned = QDir::cleanPath(path);
        const QString shown = displayLabelForPath(cleaned, title, m_customLabels);
        auto* item = new QListWidgetItem(shown, m_list);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setData(RoleKind, kKindLocation);
        item->setData(RolePath, cleaned);
        item->setData(RoleIconName, icon);
        item->setData(RoleGlyphKey, glyph);
        item->setData(RoleRemovable, removable);
        item->setData(RoleDevice, device);
        item->setData(RoleNetwork, network);
        item->setData(RoleIsPinned, isPinned);
        item->setData(RoleSection, section);
    };

    struct FavMeta
    {
        QString title;
        QString icon;
        QString glyph;
        bool network = false;
    };

    const QString home = QDir::cleanPath(QDir::homePath());
    auto addFavorites = [&]() {
        QMap<QString, FavMeta> meta;
        QStringList defaultPaths;
        auto reg = [&](const QString& title, const QString& rawPath, const QString& icon,
                       const QString& glyph, bool network = false) {
            if (m_prefs.hiddenSidebarKeys.contains(glyph))
            {
                return;
            }
            const QString cleaned = QDir::cleanPath(rawPath);
            meta.insert(cleaned, {title, icon, glyph, network});
            defaultPaths.append(cleaned);
        };
        reg(QStringLiteral("Recents"), QStringLiteral("recents:///"), QStringLiteral("document-open-recent"), QStringLiteral("recents"));
        reg(QStringLiteral("Applications"), QStringLiteral("applications:///"), QStringLiteral("folder-applications"), QStringLiteral("applications"));
        reg(QStringLiteral("Home"), home, QStringLiteral("user-home"), QStringLiteral("home"));
        reg(QStringLiteral("Desktop"), home + QStringLiteral("/Desktop"), QStringLiteral("user-desktop"), QStringLiteral("desktop"));
        reg(QStringLiteral("Documents"), home + QStringLiteral("/Documents"), QStringLiteral("folder-documents"), QStringLiteral("documents"));
        reg(QStringLiteral("Downloads"), home + QStringLiteral("/Downloads"), QStringLiteral("folder-download"), QStringLiteral("downloads"));
        reg(QStringLiteral("Pictures"), home + QStringLiteral("/Pictures"), QStringLiteral("folder-pictures"), QStringLiteral("pictures"));
        reg(QStringLiteral("Music"), home + QStringLiteral("/Music"), QStringLiteral("folder-music"), QStringLiteral("music"));
        reg(QStringLiteral("Movies"), home + QStringLiteral("/Videos"), QStringLiteral("folder-videos"), QStringLiteral("videos"));
        const QString gdrive = home + QStringLiteral("/Google Drive");
        if (QDir(gdrive).exists())
        {
            reg(QStringLiteral("Google Drive"), gdrive, QStringLiteral("folder-cloud"), QStringLiteral("cloud"), true);
        }
        const QString onedrive = home + QStringLiteral("/OneDrive");
        if (QDir(onedrive).exists())
        {
            reg(QStringLiteral("OneDrive"), onedrive, QStringLiteral("folder-cloud"), QStringLiteral("onedrive"), true);
        }
        reg(QStringLiteral("Trash"), trashFilesDir(), QStringLiteral("user-trash"), QStringLiteral("trash"));

        QStringList validPinned;
        for (const QString& pinned : m_pinnedFavorites)
        {
            const QString cleaned = QDir::cleanPath(pinned);
            if (!meta.contains(cleaned) && QDir(cleaned).exists())
            {
                validPinned.append(cleaned);
            }
        }

        const QStringList ordered = buildOrderedFavorites(defaultPaths, validPinned, m_favoritesOrder);
        for (const QString& cleaned : ordered)
        {
            auto it = meta.find(cleaned);
            if (it != meta.end())
            {
                addLoc(it->title, cleaned, it->icon, it->glyph, kSectionFavorites,
                       false, QString(), it->network, false);
            }
            else
            {
                const QString label = sanitizeDisplayName(QFileInfo(cleaned).fileName());
                addLoc(label.isEmpty() ? cleaned : label, cleaned, QStringLiteral("folder"),
                       QStringLiteral("folder"), kSectionFavorites, false, QString(), false, true);
            }
        }
    };

    auto addDevices = [&]() {
        QMap<QString, MountLocation> mountByPath;
        for (const MountLocation& m : m_mounts)
        {
            mountByPath.insert(QDir::cleanPath(m.path), m);
        }
        const QVector<SidebarLocationItem> visible = collectVisibleLocations(m_prefs, m_mounts, m_customLabels);
        const QStringList ordered = buildOrderedLocations(visible, m_devicesOrder);
        for (const QString& path : ordered)
        {
            if (path == QStringLiteral("/"))
            {
                addLoc(QStringLiteral("Macintosh HD"), path, QStringLiteral("drive-harddisk"),
                       QStringLiteral("disk"), kSectionDevices);
                continue;
            }
            auto it = mountByPath.find(path);
            if (it == mountByPath.end())
            {
                continue;
            }
            const MountLocation& m = it.value();
            const QString icon = m.isRemovable
                                     ? QStringLiteral("drive-removable-media")
                                     : (m.isNetwork ? QStringLiteral("folder-remote") : QStringLiteral("drive-harddisk"));
            const QString glyph = m.isRemovable
                                      ? QStringLiteral("removable")
                                      : (m.isNetwork ? QStringLiteral("network") : QStringLiteral("disk"));
            addLoc(m.name, m.path, icon, glyph, kSectionDevices, m.isRemovable, m.device, m.isNetwork);
        }
    };

    auto addTags = [&]() {
        const QVector<FinderTagDef> defs = loadTagDefinitions(finderTagsJsonPath());
        for (const FinderTagDef& def : defs)
        {
            if (!def.visibleInSidebar)
            {
                continue;
            }
            auto* item = new QListWidgetItem(def.name, m_list);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            item->setData(RoleKind, kKindLocation);
            item->setData(RoleSection, kSectionTags);
            item->setData(RoleTagName, def.name);
            item->setData(RoleTagColor, def.color);
            item->setData(RoleTagHasColor, def.hasColor);
        }
        auto* allItem = new QListWidgetItem(QStringLiteral("All Tags…"), m_list);
        allItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        allItem->setData(RoleKind, kKindLocation);
        allItem->setData(RoleSection, kSectionTags);
        allItem->setData(RoleTagName, QStringLiteral("__ALL__"));
    };

    if (!m_theme.showSidebarHeaders)
    {
        // Classic Tiger: Devices, thin hairline divider, then Places (no section headers).
        addDevices();
        addDivider();
        addFavorites();
        if (m_prefs.showSidebarTags)
        {
            addDivider();
            addTags();
        }
    }
    else if (m_theme.sidebarDevicesFirst)
    {
        // Snow Leopard: DEVICES first, then PLACES, then TAGS.
        addHeader(QStringLiteral("Devices"), kSectionDevices, m_devicesCollapsed);
        if (!m_devicesCollapsed)
        {
            addDevices();
        }
        addHeader(QStringLiteral("Places"), kSectionFavorites, m_favoritesCollapsed);
        if (!m_favoritesCollapsed)
        {
            addFavorites();
        }
        if (m_prefs.showSidebarTags)
        {
            addHeader(QStringLiteral("Tags"), kSectionTags, m_tagsCollapsed);
            if (!m_tagsCollapsed)
            {
                addTags();
            }
        }
    }
    else
    {
        // Mountain Lion+: Favorites first, then Devices / Locations, then Tags.
        addHeader(QStringLiteral("Favorites"), kSectionFavorites, m_favoritesCollapsed);
        if (!m_favoritesCollapsed)
        {
            addFavorites();
        }
        addHeader(m_theme.era == FinderEra::MountainLion
                      ? QStringLiteral("Devices")
                      : QStringLiteral("Locations"),
                  kSectionDevices, m_devicesCollapsed);
        if (!m_devicesCollapsed)
        {
            addDevices();
        }
        if (m_prefs.showSidebarTags)
        {
            addHeader(QStringLiteral("Tags"), kSectionTags, m_tagsCollapsed);
            if (!m_tagsCollapsed)
            {
                addTags();
            }
        }
    }
}

void FinderSidebar::updateSelectionForPath()
{
    m_list->clearSelection();
    for (int i = 0; i < m_list->count(); ++i)
    {
        QListWidgetItem* item = m_list->item(i);
        if (item->data(RoleKind).toInt() != kKindLocation)
        {
            continue;
        }
        if (!m_activeTag.isEmpty())
        {
            if (item->data(RoleTagName).toString().compare(m_activeTag, Qt::CaseInsensitive) == 0)
            {
                item->setSelected(true);
                return;
            }
            continue;
        }
        if (!m_currentPath.isEmpty() && item->data(RoleTagName).toString().isEmpty() &&
            QDir::cleanPath(item->data(RolePath).toString()) == m_currentPath)
        {
            item->setSelected(true);
            return;
        }
    }
}

void FinderSidebar::reloadCustomLabels()
{
    m_customLabels = loadCustomLabels(finderConfigJsonPath());
    rebuildItems();
    updateSelectionForPath();
}

void FinderSidebar::reloadFromPrefs()
{
    const QString cfgPath = finderConfigJsonPath();
    m_prefs = loadFinderWindowPrefs(cfgPath);
    m_favoritesCollapsed = m_prefs.favoritesCollapsed;
    m_devicesCollapsed = m_prefs.devicesCollapsed;
    m_tagsCollapsed = m_prefs.tagsCollapsed;
    m_devicesOrder = loadDevicesOrder(cfgPath);
    m_customLabels = loadCustomLabels(cfgPath);
    rebuildItems();
    updateSelectionForPath();
}

void FinderSidebar::startInlineRename(QListWidgetItem* item)
{
    if (!item || item->data(RoleKind).toInt() != kKindLocation)
    {
        return;
    }
    const QString path = QDir::cleanPath(item->data(RolePath).toString());
    const QModelIndex idx = m_list->indexFromItem(item);
    if (!idx.isValid() || path.isEmpty())
    {
        return;
    }
    const QRect rowRect = m_list->visualRect(idx);
    const int leftOffset = m_theme.sidebarIconSize + 20;
    const QRect editRect(rowRect.left() + leftOffset, rowRect.top() + 2,
                         qMax(80, rowRect.width() - leftOffset - 6),
                         qMax(20, rowRect.height() - 4));

    auto* editor = new QLineEdit(m_list->viewport());
    editor->setGeometry(editRect);
    editor->setText(item->text());
    editor->setStyleSheet(QStringLiteral(
                              "QLineEdit { background: %1; color: %2; border: 1.5px solid %3; "
                              "border-radius: 4px; padding: 0 4px; font-size: 13px; }")
                              .arg(m_theme.contentBg.name(QColor::HexArgb),
                                   m_theme.textColor.name(QColor::HexArgb),
                                   m_theme.accent.name(QColor::HexArgb)));
    editor->selectAll();
    editor->show();
    editor->setFocus();

    auto finished = std::make_shared<bool>(false);
    auto commit = [this, editor, path, finished](bool save) {
        if (*finished)
        {
            return;
        }
        *finished = true;
        const QString nextText = editor->text().trimmed();
        editor->deleteLater();
        if (!save || nextText.isEmpty())
        {
            return;
        }
        saveCustomLabel(finderConfigJsonPath(), path, nextText);
        reloadCustomLabels();
        emit customLabelChanged(path, nextText);
    };

    connect(editor, &QLineEdit::returnPressed, this, [commit]() { commit(true); });
    connect(editor, &QLineEdit::editingFinished, this, [commit]() { commit(true); });
    class EscFilter : public QObject
    {
      public:
        std::function<void()> onCancel;
        explicit EscFilter(QObject* p) : QObject(p) {}
      protected:
        bool eventFilter(QObject*, QEvent* ev) override
        {
            if (ev->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(ev)->key() == Qt::Key_Escape)
            {
                if (onCancel) onCancel();
                return true;
            }
            return false;
        }
    };
    auto* esc = new EscFilter(editor);
    esc->onCancel = [commit]() { commit(false); };
    editor->installEventFilter(esc);
}

void FinderSidebar::showItemContextMenu(const QPoint& pos)
{
    QListWidgetItem* item = m_list->itemAt(pos);
    if (!item || item->data(RoleKind).toInt() != kKindLocation ||
        !item->data(RoleTagName).toString().isEmpty())
    {
        return;
    }
    const QString path = QDir::cleanPath(item->data(RolePath).toString());
    const bool isPinned = item->data(RoleIsPinned).toBool();
    const int section = item->data(RoleSection).toInt();
    const bool isRemovable = item->data(RoleRemovable).toBool();
    const QString device = item->data(RoleDevice).toString();
    const QString displayText = item->text();

    QMenu menu(this);
    QAction* openAct = menu.addAction(QStringLiteral("Open"));
    QAction* tabAct = menu.addAction(QStringLiteral("Open in New Tab"));
    menu.addSeparator();
    QAction* infoAct = menu.addAction(QStringLiteral("Get Info"));
    QAction* renameAct = menu.addAction(QStringLiteral("Rename"));
    QAction* resetAct = nullptr;
    if (m_customLabels.contains(path))
    {
        resetAct = menu.addAction(QStringLiteral("Reset Name"));
    }
    QAction* removePinAct = nullptr;
    if (isPinned)
    {
        menu.addSeparator();
        removePinAct = menu.addAction(QStringLiteral("Remove from Sidebar"));
    }
    QAction* resetOrderAct = nullptr;
    if (section == kSectionDevices && !m_devicesOrder.isEmpty())
    {
        menu.addSeparator();
        resetOrderAct = menu.addAction(QStringLiteral("Reset Locations Order"));
    }
    QAction* ejectAct = nullptr;
    if (isRemovable)
    {
        menu.addSeparator();
        ejectAct = menu.addAction(QStringLiteral("Eject “%1”").arg(displayText));
    }
    QAction* picked = menu.exec(m_list->viewport()->mapToGlobal(pos));
    if (picked == openAct)
    {
        emit locationActivated(path);
    }
    else if (picked == tabAct)
    {
        emit openInNewTabRequested(path);
    }
    else if (picked == infoAct)
    {
        emit getInfoRequested(path);
    }
    else if (picked == renameAct)
    {
        for (int i = 0; i < m_list->count(); ++i)
        {
            QListWidgetItem* candidate = m_list->item(i);
            if (candidate && candidate->data(RoleKind).toInt() == kKindLocation &&
                candidate->data(RoleTagName).toString().isEmpty() &&
                QDir::cleanPath(candidate->data(RolePath).toString()) == path)
            {
                startInlineRename(candidate);
                break;
            }
        }
    }
    else if (resetAct && picked == resetAct)
    {
        saveCustomLabel(finderConfigJsonPath(), path, QString());
        reloadCustomLabels();
        emit customLabelChanged(path, QString());
    }
    else if (removePinAct && picked == removePinAct)
    {
        removePinnedFavorite(path);
    }
    else if (resetOrderAct && picked == resetOrderAct)
    {
        resetDevicesOrder();
    }
    else if (ejectAct && picked == ejectAct)
    {
        ejectDevice(device, displayText);
    }
}

QStringList FinderSidebar::currentFavoritesOrder() const
{
    const QString home = QDir::cleanPath(QDir::homePath());
    QStringList defaultPaths;
    auto regDefault = [&](const QString& rawPath, const QString& glyph) {
        if (!m_prefs.hiddenSidebarKeys.contains(glyph))
        {
            defaultPaths.append(QDir::cleanPath(rawPath));
        }
    };
    regDefault(home, QStringLiteral("home"));
    regDefault(home + QStringLiteral("/Desktop"), QStringLiteral("desktop"));
    regDefault(home + QStringLiteral("/Documents"), QStringLiteral("documents"));
    regDefault(home + QStringLiteral("/Downloads"), QStringLiteral("downloads"));
    regDefault(home + QStringLiteral("/Pictures"), QStringLiteral("pictures"));
    regDefault(home + QStringLiteral("/Music"), QStringLiteral("music"));
    regDefault(home + QStringLiteral("/Videos"), QStringLiteral("videos"));
    const QString gdrive = home + QStringLiteral("/Google Drive");
    if (QDir(gdrive).exists())
    {
        regDefault(gdrive, QStringLiteral("cloud"));
    }
    const QString onedrive = home + QStringLiteral("/OneDrive");
    if (QDir(onedrive).exists())
    {
        regDefault(onedrive, QStringLiteral("onedrive"));
    }
    regDefault(trashFilesDir(), QStringLiteral("trash"));

    QStringList validPinned;
    for (const QString& p : m_pinnedFavorites)
    {
        const QString cleaned = QDir::cleanPath(p);
        if (!defaultPaths.contains(cleaned) && QDir(cleaned).exists())
        {
            validPinned.append(cleaned);
        }
    }
    return buildOrderedFavorites(defaultPaths, validPinned, m_favoritesOrder);
}

void FinderSidebar::toggleSectionCollapsed(int section)
{
    if (section == kSectionFavorites)
    {
        m_favoritesCollapsed = !m_favoritesCollapsed;
    }
    else if (section == kSectionDevices)
    {
        m_devicesCollapsed = !m_devicesCollapsed;
    }
    else if (section == kSectionTags)
    {
        m_tagsCollapsed = !m_tagsCollapsed;
    }
    else
    {
        return;
    }
    const QString cfgPath = finderConfigJsonPath();
    FinderWindowPrefs prefs = loadFinderWindowPrefs(cfgPath);
    prefs.favoritesCollapsed = m_favoritesCollapsed;
    prefs.devicesCollapsed = m_devicesCollapsed;
    prefs.tagsCollapsed = m_tagsCollapsed;
    saveFinderWindowPrefs(cfgPath, prefs);
    rebuildItems();
    updateSelectionForPath();
}

void FinderSidebar::reorderFavorite(const QString& path, int targetIndex)
{
    const QStringList next = reorderFavoritePath(currentFavoritesOrder(), path, targetIndex);
    if (next == m_favoritesOrder)
    {
        return;
    }
    m_favoritesOrder = next;
    saveFavoritesOrder(finderConfigJsonPath(), m_favoritesOrder);
    rebuildItems();
    updateSelectionForPath();
}

QStringList FinderSidebar::currentDevicesOrder() const
{
    const QVector<SidebarLocationItem> visible = collectVisibleLocations(m_prefs, m_mounts, m_customLabels);
    return buildOrderedLocations(visible, m_devicesOrder);
}

void FinderSidebar::reorderDevice(const QString& path, int targetIndex)
{
    const QStringList next = reorderFavoritePath(currentDevicesOrder(), path, targetIndex);
    if (next == m_devicesOrder)
    {
        return;
    }
    m_devicesOrder = next;
    saveDevicesOrder(finderConfigJsonPath(), m_devicesOrder);
    rebuildItems();
    updateSelectionForPath();
}

void FinderSidebar::resetDevicesOrder()
{
    if (m_devicesOrder.isEmpty())
    {
        return;
    }
    m_devicesOrder.clear();
    saveDevicesOrder(finderConfigJsonPath(), {});
    rebuildItems();
    updateSelectionForPath();
}

void FinderSidebar::pinFavorites(const QStringList& folderPaths, int insertIndex)
{
    QStringList order = currentFavoritesOrder();
    int insertPos = qBound(0, insertIndex, static_cast<int>(order.size()));
    bool changed = false;
    for (const QString& raw : folderPaths)
    {
        const QString cleaned = QDir::cleanPath(raw);
        if (cleaned.isEmpty() || !QFileInfo(cleaned).isDir() || m_pinnedFavorites.contains(cleaned))
        {
            continue;
        }
        if (order.contains(cleaned))
        {
            continue;
        }
        m_pinnedFavorites.append(cleaned);
        order.insert(insertPos++, cleaned);
        changed = true;
    }
    if (changed)
    {
        m_favoritesOrder = order;
        const QString cfgPath = finderConfigJsonPath();
        savePinnedFavorites(cfgPath, m_pinnedFavorites);
        saveFavoritesOrder(cfgPath, m_favoritesOrder);
        rebuildItems();
        updateSelectionForPath();
    }
}

void FinderSidebar::removePinnedFavorite(const QString& path)
{
    const QString cleaned = QDir::cleanPath(path);
    const bool pinRemoved = m_pinnedFavorites.removeAll(cleaned) > 0;
    const bool ordRemoved = m_favoritesOrder.removeAll(cleaned) > 0;
    if (pinRemoved || ordRemoved)
    {
        const QString cfgPath = finderConfigJsonPath();
        savePinnedFavorites(cfgPath, m_pinnedFavorites);
        saveFavoritesOrder(cfgPath, m_favoritesOrder);
        rebuildItems();
        updateSelectionForPath();
    }
}

void FinderSidebar::ejectDevice(const QString& device, const QString& mountName)
{
    const bool isNetwork = !device.startsWith(QStringLiteral("/dev/"));
    if (isNetwork)
    {
        if (device.isEmpty()) return;
        auto* proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, proc, mountName](int exitCode, QProcess::ExitStatus status) {
                    const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                    proc->deleteLater();
                    if (status != QProcess::NormalExit || exitCode != 0)
                    {
                        QMessageBox box(this);
                        box.setIcon(QMessageBox::Warning);
                        box.setTextFormat(Qt::PlainText);
                        box.setWindowTitle(QStringLiteral("Could Not Eject"));
                        box.setText(QStringLiteral("“%1” could not be ejected.\n%2").arg(mountName, err));
                        box.exec();
                        return;
                    }
                    refreshMounts();
                });
        proc->start(QStringLiteral("gio"), {QStringLiteral("mount"), QStringLiteral("-u"), device});
        return;
    }
    if (device.contains(QStringLiteral("..")))
    {
        return;
    }
    auto* unmountProc = new QProcess(this);
    connect(unmountProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, unmountProc, device, mountName](int exitCode, QProcess::ExitStatus status) {
                const QString err = QString::fromUtf8(unmountProc->readAllStandardError()).trimmed();
                unmountProc->deleteLater();
                if (status != QProcess::NormalExit || exitCode != 0)
                {
                    QMessageBox box(this);
                    box.setIcon(QMessageBox::Warning);
                    box.setTextFormat(Qt::PlainText);
                    box.setWindowTitle(QStringLiteral("Could Not Eject"));
                    box.setText(QStringLiteral("“%1” could not be ejected.\n%2").arg(mountName, err));
                    box.exec();
                    return;
                }
                auto* powerOffProc = new QProcess(this);
                connect(powerOffProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                        [this, powerOffProc](int, QProcess::ExitStatus) {
                            powerOffProc->deleteLater();
                            refreshMounts();
                        });
                powerOffProc->start(QStringLiteral("udisksctl"), {QStringLiteral("power-off"), QStringLiteral("-b"), device});
            });
    unmountProc->start(QStringLiteral("udisksctl"), {QStringLiteral("unmount"), QStringLiteral("-b"), device});
}

void FinderSidebar::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (m_theme.era == FinderEra::LiquidGlass)
    {
        const int inset = m_theme.sidebarCardInset;
        const QRectF card = QRectF(rect()).adjusted(inset, inset - 2, -inset, -(inset - 2));
        p.setBrush(m_theme.sidebarBg);
        p.setPen(QPen(m_theme.divider, 1.0));
        p.drawRoundedRect(card, m_theme.sidebarCardRadius, m_theme.sidebarCardRadius);
        UnifiedChrome::paintGlassRim(p, card, m_theme.sidebarCardRadius, m_theme);
        return;
    }

    if (m_theme.recessedBoxes)
    {
        p.fillRect(rect(), m_theme.sidebarBg);
        p.setPen(m_theme.divider);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        p.setPen(QColor(0, 0, 0, 26));
        p.drawLine(1, 1, width() - 2, 1);
        return;
    }

    p.fillRect(rect(), m_theme.sidebarBg);
    p.setPen(m_theme.divider);
    p.drawLine(width() - 1, 0, width() - 1, height());
}
