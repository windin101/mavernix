#include "finder-sidebar.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLinearGradient>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <functional>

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
};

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
    else if (key == QLatin1String("cloud"))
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
            QFont f = option.font;
            f.setPixelSize(11);
            f.setBold(true);
            p->setFont(f);
            p->setPen(m_theme.sidebarMuted);
            QString label = m_theme.uppercaseSidebarHeaders ? text.toUpper() : text;
            if (m_theme.sidebarDisclosureTriangles)
            {
                label = QStringLiteral("▾ ") + label;
            }
            p->drawText(option.rect.adjusted(10, 4, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, label);
            p->restore();
            return;
        }

        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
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

        if (m_theme.sidebarIconMode == SidebarIconMode::ColorTheme)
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
};

class SidebarListWidget : public QListWidget
{
  public:
    std::function<void(const QString& device, const QString& name)> onEject;

    explicit SidebarListWidget(QWidget* parent = nullptr)
        : QListWidget(parent)
    {
        setMouseTracking(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setUniformItemSizes(false);
        setFocusPolicy(Qt::NoFocus);
        viewport()->setAutoFillBackground(false);
    }

  protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            const QModelIndex idx = indexAt(event->pos());
            if (idx.isValid() && idx.data(RoleKind).toInt() == kKindLocation && idx.data(RoleRemovable).toBool())
            {
                const QRect rowRect = visualRect(idx);
                if (ejectButtonRect(rowRect).contains(event->pos()) && onEject)
                {
                    onEject(idx.data(RoleDevice).toString(), idx.data(Qt::DisplayRole).toString());
                    return;
                }
            }
        }
        QListWidget::mousePressEvent(event);
    }
};

} // namespace

FinderSidebar::FinderSidebar(QWidget* parent)
    : QWidget(parent)
{
    setFixedWidth(216);
    setAttribute(Qt::WA_StyledBackground, false);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 4, 0, 4);
    layout->setSpacing(0);

    auto* list = new SidebarListWidget(this);
    list->setItemDelegate(new FinderSidebarDelegate(list));
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->onEject = [this](const QString& dev, const QString& name) { ejectDevice(dev, name); };
    m_list = list;
    layout->addWidget(m_list);

    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item || item->data(RoleKind).toInt() != kKindLocation)
        {
            return;
        }
        const QString path = item->data(RolePath).toString();
        if (!path.isEmpty())
        {
            emit locationActivated(path);
        }
    });
    connect(m_list, &QWidget::customContextMenuRequested, this, &FinderSidebar::showItemContextMenu);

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
    if (auto* del = static_cast<FinderSidebarDelegate*>(m_list->itemDelegate()))
    {
        del->setTheme(spec);
    }
    if (auto* lay = qobject_cast<QVBoxLayout*>(layout()))
    {
        if (spec.era == FinderEra::LiquidGlass)
        {
            const int i = spec.sidebarCardInset;
            lay->setContentsMargins(i, i + 4, i, i + 4);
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
    m_currentPath = QDir::cleanPath(path);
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

    auto addHeader = [this](const QString& title) {
        auto* item = new QListWidgetItem(title, m_list);
        item->setFlags(Qt::NoItemFlags);
        item->setData(RoleKind, kKindHeader);
    };
    auto addDivider = [this]() {
        auto* item = new QListWidgetItem(m_list);
        item->setFlags(Qt::NoItemFlags);
        item->setData(RoleKind, kKindDivider);
    };
    auto addLoc = [this](const QString& title, const QString& path, const QString& icon, const QString& glyph,
                         bool removable = false, const QString& device = QString(), bool network = false) {
        auto* item = new QListWidgetItem(title, m_list);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setData(RoleKind, kKindLocation);
        item->setData(RolePath, QDir::cleanPath(path));
        item->setData(RoleIconName, icon);
        item->setData(RoleGlyphKey, glyph);
        item->setData(RoleRemovable, removable);
        item->setData(RoleDevice, device);
        item->setData(RoleNetwork, network);
    };

    const QString home = QDir::homePath();
    auto addFavorites = [&]() {
        addLoc(QStringLiteral("Home"), home, QStringLiteral("user-home"), QStringLiteral("home"));
        addLoc(QStringLiteral("Desktop"), home + QStringLiteral("/Desktop"), QStringLiteral("user-desktop"), QStringLiteral("desktop"));
        addLoc(QStringLiteral("Documents"), home + QStringLiteral("/Documents"), QStringLiteral("folder-documents"), QStringLiteral("documents"));
        addLoc(QStringLiteral("Downloads"), home + QStringLiteral("/Downloads"), QStringLiteral("folder-download"), QStringLiteral("downloads"));
        addLoc(QStringLiteral("Pictures"), home + QStringLiteral("/Pictures"), QStringLiteral("folder-pictures"), QStringLiteral("pictures"));
        addLoc(QStringLiteral("Music"), home + QStringLiteral("/Music"), QStringLiteral("folder-music"), QStringLiteral("music"));
        addLoc(QStringLiteral("Videos"), home + QStringLiteral("/Videos"), QStringLiteral("folder-videos"), QStringLiteral("videos"));

        const QString gdrive = home + QStringLiteral("/Google Drive");
        if (QDir(gdrive).exists())
        {
            addLoc(QStringLiteral("Google Drive"), gdrive, QStringLiteral("folder-cloud"), QStringLiteral("cloud"), false, QString(), true);
        }
        const QString trash = home + QStringLiteral("/.local/share/Trash/files");
        addLoc(QStringLiteral("Trash"), trash, QStringLiteral("user-trash"), QStringLiteral("trash"));
    };

    auto addDevices = [&]() {
        addLoc(QStringLiteral("Macintosh HD"), QStringLiteral("/"), QStringLiteral("drive-harddisk"), QStringLiteral("disk"));
        for (const MountLocation& m : m_mounts)
        {
            const QString icon = m.isRemovable
                ? QStringLiteral("drive-removable-media")
                : (m.isNetwork ? QStringLiteral("folder-remote") : QStringLiteral("drive-harddisk"));
            const QString glyph = m.isRemovable
                ? QStringLiteral("removable")
                : (m.isNetwork ? QStringLiteral("network") : QStringLiteral("disk"));
            addLoc(m.name, m.path, icon, glyph, m.isRemovable, m.device, m.isNetwork);
        }
    };

    if (!m_theme.showSidebarHeaders)
    {
        // Classic Tiger: Devices, thin hairline divider, then Places (no section headers).
        addDevices();
        addDivider();
        addFavorites();
    }
    else if (m_theme.sidebarDevicesFirst)
    {
        // Snow Leopard: DEVICES first, then PLACES.
        addHeader(QStringLiteral("Devices"));
        addDevices();
        addHeader(QStringLiteral("Places"));
        addFavorites();
    }
    else
    {
        // Mountain Lion+: Favorites first, then Devices / Locations.
        addHeader(QStringLiteral("Favorites"));
        addFavorites();
        addHeader(m_theme.era == FinderEra::MountainLion
                      ? QStringLiteral("Devices")
                      : QStringLiteral("Locations"));
        addDevices();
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
        if (QDir::cleanPath(item->data(RolePath).toString()) == m_currentPath)
        {
            item->setSelected(true);
            return;
        }
    }
}

void FinderSidebar::showItemContextMenu(const QPoint& pos)
{
    QListWidgetItem* item = m_list->itemAt(pos);
    if (!item || item->data(RoleKind).toInt() != kKindLocation)
    {
        return;
    }
    const QString path = item->data(RolePath).toString();
    QMenu menu(this);
    QAction* openAct = menu.addAction(QStringLiteral("Open"));
    QAction* tabAct = menu.addAction(QStringLiteral("Open in New Tab"));
    QAction* ejectAct = nullptr;
    if (item->data(RoleRemovable).toBool())
    {
        menu.addSeparator();
        ejectAct = menu.addAction(QStringLiteral("Eject “%1”").arg(item->text()));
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
    else if (ejectAct && picked == ejectAct)
    {
        ejectDevice(item->data(RoleDevice).toString(), item->text());
    }
}

void FinderSidebar::ejectDevice(const QString& device, const QString& mountName)
{
    if (device.isEmpty())
    {
        return;
    }
    QProcess proc;
    proc.start(QStringLiteral("udisksctl"), {QStringLiteral("unmount"), QStringLiteral("-b"), device});
    if (!proc.waitForFinished(10000) || proc.exitCode() != 0)
    {
        const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        QMessageBox::warning(
            this,
            QStringLiteral("Could Not Eject"),
            QStringLiteral("“%1” could not be ejected.\n%2").arg(mountName, err));
        return;
    }
    refreshMounts();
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
