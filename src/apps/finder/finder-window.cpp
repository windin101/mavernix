#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "finder-window.hpp"

#include "finder-actions.hpp"
#include "finder-connect.hpp"
#include "finder-gallery.hpp"
#include "finder-info.hpp"
#include "finder-prefs.hpp"
#include "finder-quicklook.hpp"
#include "finder-sidebar.hpp"
#include "finder-tags.hpp"
#include "finder-thumbs.hpp"
#include "finder-views.hpp"
#include "window-state.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QRunnable>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <functional>

namespace
{

void paintTiledTexture(QPainter* p, const QRect& rect, const QPixmap& tex, const QPoint& originOffset = QPoint(0, 0))
{
    if (tex.isNull())
    {
        return;
    }
    const qreal dpr = tex.devicePixelRatio();
    const int tileW = qMax(1, qRound(tex.width() / dpr));
    const int tileH = qMax(1, qRound(tex.height() / dpr));
    const int startX = rect.left() - ((rect.left() + originOffset.x()) % tileW + tileW) % tileW;
    const int startY = rect.top() - ((rect.top() + originOffset.y()) % tileH + tileH) % tileH;

    p->save();
    p->setClipRect(rect);
    for (int y = startY; y < rect.bottom() + 1; y += tileH)
    {
        for (int x = startX; x < rect.right() + 1; x += tileW)
        {
            p->drawPixmap(QPoint(x, y), tex);
        }
    }
    p->restore();
}

QIcon makeChevronIcon(bool right, const QColor& color)
{
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(16 * scale, 16 * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (right)
        {
            p.drawLine(QPointF(6.0, 3.5), QPointF(10.5, 8.0));
            p.drawLine(QPointF(10.5, 8.0), QPointF(6.0, 12.5));
        }
        else
        {
            p.drawLine(QPointF(10.0, 3.5), QPointF(5.5, 8.0));
            p.drawLine(QPointF(5.5, 8.0), QPointF(10.0, 12.5));
        }
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon makeViewIcon(FinderWindow::ViewMode mode, const QColor& color)
{
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(16 * scale, 16 * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(color);
        p.setPen(Qt::NoPen);

        if (mode == FinderWindow::ViewIcons)
        {
            p.drawRoundedRect(QRectF(2, 2, 5, 5), 1, 1);
            p.drawRoundedRect(QRectF(9, 2, 5, 5), 1, 1);
            p.drawRoundedRect(QRectF(2, 9, 5, 5), 1, 1);
            p.drawRoundedRect(QRectF(9, 9, 5, 5), 1, 1);
        }
        else if (mode == FinderWindow::ViewList)
        {
            p.drawRoundedRect(QRectF(2, 3, 12, 2), 0.8, 0.8);
            p.drawRoundedRect(QRectF(2, 7, 12, 2), 0.8, 0.8);
            p.drawRoundedRect(QRectF(2, 11, 12, 2), 0.8, 0.8);
        }
        else if (mode == FinderWindow::ViewGallery)
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(color, 1.3));
            p.drawRoundedRect(QRectF(2, 2, 12, 7.5), 1.2, 1.2);
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(2, 11.2, 3, 2.5), 0.6, 0.6);
            p.drawRoundedRect(QRectF(6.5, 11.2, 3, 2.5), 0.6, 0.6);
            p.drawRoundedRect(QRectF(11, 11.2, 3, 2.5), 0.6, 0.6);
        }
        else
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(color, 1.3));
            p.drawRoundedRect(QRectF(1.5, 2.5, 13, 11), 1.5, 1.5);
            p.drawLine(QPointF(5.8, 2.5), QPointF(5.8, 13.5));
            p.drawLine(QPointF(10.2, 2.5), QPointF(10.2, 13.5));
        }
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon makeSearchIcon(const QColor& color)
{
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(14 * scale, 14 * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap));
        p.drawEllipse(QRectF(2.5, 2.5, 6.2, 6.2));
        p.drawLine(QPointF(7.8, 7.8), QPointF(11.2, 11.2));
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon makeSortIcon(const QColor& color)
{
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(16 * scale, 16 * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(5, 3), QPointF(5, 13));
        p.drawLine(QPointF(2.8, 5.5), QPointF(5, 3));
        p.drawLine(QPointF(7.2, 5.5), QPointF(5, 3));
        p.drawLine(QPointF(11, 3), QPointF(11, 13));
        p.drawLine(QPointF(8.8, 10.5), QPointF(11, 13));
        p.drawLine(QPointF(13.2, 10.5), QPointF(11, 13));
        icon.addPixmap(pm);
    }
    return icon;
}

} // namespace

class FinderFrameWidget : public QWidget
{
  public:
    explicit FinderFrameWidget(QWidget* parent = nullptr)
        : QWidget(parent) {}

    void setTheme(const FinderThemeSpec& spec) { m_theme = spec; update(); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        if (m_theme.era == FinderEra::TigerMetal && !m_theme.windowTexture.isNull())
        {
            paintTiledTexture(&p, rect(), m_theme.windowTexture);
            return;
        }
        p.fillRect(rect(), m_theme.windowBg);
    }

  private:
    FinderThemeSpec m_theme;
};

class FinderContentFrame : public QWidget
{
  public:
    explicit FinderContentFrame(QWidget* parent = nullptr)
        : QWidget(parent) {}

    void setTheme(const FinderThemeSpec& spec)
    {
        m_theme = spec;
        if (auto* lay = qobject_cast<QVBoxLayout*>(layout()))
        {
            if (spec.era == FinderEra::LiquidGlass)
            {
                lay->setContentsMargins(1, 1, 1, 1);
            }
            else if (spec.recessedBoxes)
            {
                lay->setContentsMargins(1, 1, 1, 1);
            }
            else
            {
                lay->setContentsMargins(0, 0, 0, 0);
            }
        }
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (m_theme.era == FinderEra::LiquidGlass)
        {
            p.setBrush(m_theme.contentBg);
            p.setPen(QPen(m_theme.divider, 1.0));
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                              m_theme.sidebarCardRadius, m_theme.sidebarCardRadius);
            return;
        }
        p.fillRect(rect(), m_theme.contentBg);
        if (m_theme.recessedBoxes)
        {
            p.setPen(m_theme.divider);
            p.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }

  private:
    FinderThemeSpec m_theme;
};

class FinderToolbar : public QWidget
{
  public:
    QToolButton* backBtn = nullptr;
    QToolButton* fwdBtn = nullptr;
    QWidget* navWrap = nullptr;
    QWidget* segWrap = nullptr;
    QWidget* cheetahSep = nullptr;
    QWidget* cheetahStrip = nullptr;
    QLabel* titleLabel = nullptr;
    QToolButton* iconModeBtn = nullptr;
    QToolButton* listModeBtn = nullptr;
    QToolButton* colModeBtn = nullptr;
    QToolButton* galleryModeBtn = nullptr;
    QToolButton* sortBtn = nullptr;
    QToolButton* actionsBtn = nullptr;
    QLineEdit* searchEdit = nullptr;
    UnifiedChrome::TrafficLightsWidget* trafficLights = nullptr;
    UnifiedChrome::UnifiedTitleDragFilter* dragFilter = nullptr;
    std::function<void(const QString& path)> onQuickJump;

    explicit FinderToolbar(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(40);
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(10, 5, 10, 5);
        row->setSpacing(6);

        trafficLights = new UnifiedChrome::TrafficLightsWidget(this);
        row->addWidget(trafficLights);
        dragFilter = new UnifiedChrome::UnifiedTitleDragFilter(this, this);

        // Back / Forward pair
        navWrap = new QWidget(this);
        auto* navLay = new QHBoxLayout(navWrap);
        navLay->setContentsMargins(0, 0, 0, 0);
        navLay->setSpacing(0);
        backBtn = new QToolButton(navWrap);
        backBtn->setToolTip(QStringLiteral("Back"));
        backBtn->setFixedSize(28, 26);
        fwdBtn = new QToolButton(navWrap);
        fwdBtn->setToolTip(QStringLiteral("Forward"));
        fwdBtn->setFixedSize(28, 26);
        navLay->addWidget(backBtn);
        navLay->addWidget(fwdBtn);
        row->addWidget(navWrap);

        titleLabel = new QLabel(QStringLiteral("Home"), this);
        QFont tf = titleLabel->font();
        tf.setBold(true);
        tf.setPixelSize(14);
        titleLabel->setFont(tf);
        titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        titleLabel->setMinimumWidth(0);
        row->addWidget(titleLabel, 1);

        // Segmented view switcher
        segWrap = new QWidget(this);
        auto* segLay = new QHBoxLayout(segWrap);
        segLay->setContentsMargins(0, 0, 0, 0);
        segLay->setSpacing(0);
        iconModeBtn = new QToolButton(segWrap);
        listModeBtn = new QToolButton(segWrap);
        colModeBtn = new QToolButton(segWrap);
        galleryModeBtn = new QToolButton(segWrap);
        iconModeBtn->setCheckable(true);
        listModeBtn->setCheckable(true);
        colModeBtn->setCheckable(true);
        galleryModeBtn->setCheckable(true);
        iconModeBtn->setToolTip(QStringLiteral("as Icons (Ctrl+1)"));
        listModeBtn->setToolTip(QStringLiteral("as List (Ctrl+2)"));
        colModeBtn->setToolTip(QStringLiteral("as Columns (Ctrl+3)"));
        galleryModeBtn->setToolTip(QStringLiteral("as Gallery (Ctrl+4)"));
        for (auto* b : {iconModeBtn, listModeBtn, colModeBtn, galleryModeBtn})
        {
            b->setFixedSize(30, 26);
            segLay->addWidget(b);
        }
        row->addWidget(segWrap);

        // Cheetah 10.0 quick-jump toolbar icons (shown only in Cheetah era)
        cheetahSep = new QWidget(this);
        cheetahSep->setFixedSize(1, 36);
        cheetahSep->hide();
        row->addWidget(cheetahSep);

        cheetahStrip = new QWidget(this);
        auto* csLay = new QHBoxLayout(cheetahStrip);
        csLay->setContentsMargins(4, 0, 4, 0);
        csLay->setSpacing(8);
        const QString home = QDir::homePath();
        const QVector<QPair<QPair<QString, QString>, QString>> quickItems = {
            {{QStringLiteral("Computer"), QStringLiteral("drive-harddisk")}, QStringLiteral("/")},
            {{QStringLiteral("Home"), QStringLiteral("user-home")}, home},
            {{QStringLiteral("Desktop"), QStringLiteral("user-desktop")}, home + QStringLiteral("/Desktop")},
            {{QStringLiteral("Downloads"), QStringLiteral("folder-download")}, home + QStringLiteral("/Downloads")},
            {{QStringLiteral("Documents"), QStringLiteral("folder-documents")}, home + QStringLiteral("/Documents")},
        };
        for (const auto& entry : quickItems)
        {
            auto* b = new QToolButton(cheetahStrip);
            b->setText(entry.first.first);
            b->setProperty("iconName", entry.first.second);
            b->setProperty("targetPath", entry.second);
            b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            b->setIconSize(QSize(30, 30));
            b->setAutoRaise(true);
            b->setFixedHeight(52);
            connect(b, &QToolButton::clicked, this, [this, p = entry.second]() {
                if (onQuickJump) onQuickJump(p);
            });
            m_cheetahButtons.append(b);
            csLay->addWidget(b);
        }
        if (QDir(home + QStringLiteral("/Google Drive")).exists())
        {
            auto* b = new QToolButton(cheetahStrip);
            const QString gd = home + QStringLiteral("/Google Drive");
            b->setText(QStringLiteral("Drive"));
            b->setProperty("iconName", QStringLiteral("folder-cloud"));
            b->setProperty("targetPath", gd);
            b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            b->setIconSize(QSize(30, 30));
            b->setAutoRaise(true);
            b->setFixedHeight(52);
            connect(b, &QToolButton::clicked, this, [this, gd]() {
                if (onQuickJump) onQuickJump(gd);
            });
            m_cheetahButtons.append(b);
            csLay->addWidget(b);
        }
        cheetahStrip->hide();
        row->addWidget(cheetahStrip);

        m_classicSpacer = new QWidget(this);
        m_classicSpacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        m_classicSpacer->hide();
        row->addWidget(m_classicSpacer, 1);

        sortBtn = new QToolButton(this);
        sortBtn->setToolTip(QStringLiteral("Sort"));
        sortBtn->setPopupMode(QToolButton::InstantPopup);
        sortBtn->setFixedSize(30, 26);
        row->addWidget(sortBtn);

        actionsBtn = new QToolButton(this);
        actionsBtn->setText(QStringLiteral("•••"));
        actionsBtn->setToolTip(QStringLiteral("Actions"));
        actionsBtn->setPopupMode(QToolButton::InstantPopup);
        actionsBtn->setFixedSize(30, 26);
        row->addWidget(actionsBtn);

        searchEdit = new QLineEdit(this);
        searchEdit->setPlaceholderText(QStringLiteral("Search"));
        searchEdit->setClearButtonEnabled(true);
        searchEdit->setFixedWidth(185);
        searchEdit->setFixedHeight(26);
        row->addWidget(searchEdit);
    }

    void setActiveViewMode(FinderWindow::ViewMode mode)
    {
        m_activeViewMode = mode;
        refreshViewIcons();
    }

    void refreshViewIcons()
    {
        const QColor fg = m_theme.textColor;
        const bool darkActive = m_theme.darkActiveViewSegment;
        iconModeBtn->setIcon(makeViewIcon(
            FinderWindow::ViewIcons,
            (darkActive && m_activeViewMode == FinderWindow::ViewIcons) ? Qt::white : fg));
        listModeBtn->setIcon(makeViewIcon(
            FinderWindow::ViewList,
            (darkActive && m_activeViewMode == FinderWindow::ViewList) ? Qt::white : fg));
        colModeBtn->setIcon(makeViewIcon(
            FinderWindow::ViewColumns,
            (darkActive && m_activeViewMode == FinderWindow::ViewColumns) ? Qt::white : fg));
        galleryModeBtn->setIcon(makeViewIcon(
            FinderWindow::ViewGallery,
            (darkActive && m_activeViewMode == FinderWindow::ViewGallery) ? Qt::white : fg));
    }

    void applyTheme(const FinderThemeSpec& spec)
    {
        m_theme = spec;
        setFixedHeight(spec.toolbarHeight);

        const bool isCheetah = (spec.era == FinderEra::Cheetah);
        const bool isClassic = (spec.era == FinderEra::Cheetah ||
                                spec.era == FinderEra::TigerAqua ||
                                spec.era == FinderEra::TigerMetal ||
                                spec.era == FinderEra::SnowLeopard ||
                                spec.era == FinderEra::MountainLion);
        const bool isBigSur = (spec.era == FinderEra::BigSur);
        const bool isGlass = (spec.era == FinderEra::LiquidGlass);
        const bool showTitle = spec.showToolbarTitle;

        titleLabel->setVisible(showTitle);
        m_classicSpacer->setVisible(!showTitle);
        cheetahSep->setVisible(isCheetah);
        cheetahStrip->setVisible(isCheetah);
        cheetahSep->setStyleSheet(QStringLiteral("background: %1;").arg(spec.divider.name(QColor::HexArgb)));

        if (isCheetah)
        {
            for (QToolButton* b : m_cheetahButtons)
            {
                const QString iconName = b->property("iconName").toString();
                QIcon icon = QIcon::fromTheme(iconName);
                if (icon.isNull() && iconName == QLatin1String("folder-cloud"))
                {
                    icon = QIcon::fromTheme(QStringLiteral("folder-remote"));
                }
                if (icon.isNull())
                {
                    icon = QIcon::fromTheme(QStringLiteral("folder"));
                }
                b->setIcon(icon);
                b->setStyleSheet(QStringLiteral(
                                     "QToolButton { color: %1; background: transparent; border: none; "
                                     "font-size: 11px; padding: 2px 4px; } "
                                     "QToolButton:hover { background: rgba(0,0,0,14); border-radius: 4px; }")
                                     .arg(spec.textColor.name(QColor::HexArgb)));
            }
        }

        const QColor fg = spec.textColor;
        backBtn->setIcon(makeChevronIcon(false, fg));
        fwdBtn->setIcon(makeChevronIcon(true, fg));
        refreshViewIcons();
        sortBtn->setIcon(makeSortIcon(fg));

        // Update search magnifying glass action cleanly
        for (QAction* a : searchEdit->actions())
        {
            if (a->objectName() == QLatin1String("searchGlyph"))
            {
                searchEdit->removeAction(a);
                delete a;
            }
        }
        QAction* glyph = searchEdit->addAction(makeSearchIcon(spec.mutedText), QLineEdit::LeadingPosition);
        glyph->setObjectName(QStringLiteral("searchGlyph"));

        titleLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(fg.name(QColor::HexArgb)));

        const int r = isGlass ? 13 : qMin(spec.controlRadius, 8);
        const QString checkedBg = spec.darkActiveViewSegment
            ? QStringLiteral("#5c5e62")
            : spec.buttonActive.name(QColor::HexArgb);

        // Capsule containers for Liquid Glass toolbar groups
        if (isGlass)
        {
            const QString capQss = QStringLiteral(
                                       "QWidget { background: %1; border: 1px solid %2; border-radius: 14px; }")
                                       .arg(spec.buttonBg.name(QColor::HexArgb),
                                            spec.buttonBorder.name(QColor::HexArgb));
            navWrap->setStyleSheet(capQss);
            segWrap->setStyleSheet(capQss);
        }
        else
        {
            navWrap->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
            segWrap->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        }

        auto makeBtnQss = [&](int tl, int tr, int br, int bl, bool hideLeftBorder) {
            const QString leftBorder = hideLeftBorder ? QStringLiteral("border-left: none;") : QString();
            if (isGlass)
            {
                const QString activeFill = spec.dark ? QStringLiteral("rgba(255,255,255,44)") : QStringLiteral("rgba(0,0,0,22)");
                const QString hoverFill = spec.dark ? QStringLiteral("rgba(255,255,255,24)") : QStringLiteral("rgba(0,0,0,12)");
                return QStringLiteral(
                           "QToolButton { background: transparent; color: %1; border: none; "
                           "border-radius: 11px; padding: 2px; margin: 1px; } "
                           "QToolButton:hover { background: %2; } "
                           "QToolButton:pressed, QToolButton:checked { background: %3; } "
                           "QToolButton:disabled { opacity: 0.35; } "
                           "QToolButton::menu-indicator { image: none; width: 0; }")
                    .arg(spec.textColor.name(QColor::HexArgb), hoverFill, activeFill);
            }
            if (isBigSur)
            {
                const QString hoverFill = spec.dark ? QStringLiteral("rgba(255,255,255,22)") : QStringLiteral("rgba(0,0,0,16)");
                const QString activeFill = spec.dark ? QStringLiteral("rgba(255,255,255,40)") : QStringLiteral("rgba(0,0,0,28)");
                return QStringLiteral(
                           "QToolButton { background: transparent; color: %1; border: none; "
                           "border-radius: %2px; padding: 2px; } "
                           "QToolButton:hover { background: %3; } "
                           "QToolButton:pressed, QToolButton:checked { background: %4; } "
                           "QToolButton:disabled { opacity: 0.4; } "
                           "QToolButton::menu-indicator { image: none; width: 0; }")
                    .arg(spec.textColor.name(QColor::HexArgb))
                    .arg(r)
                    .arg(hoverFill, activeFill);
            }
            if (isClassic)
            {
                const QColor top = spec.buttonBg.lighter(108);
                const QColor mid = spec.buttonBg;
                const QColor bot = spec.buttonBg.darker(114);
                const QColor pCol(checkedBg);
                const QColor pTop = spec.darkActiveViewSegment ? pCol.darker(112) : pCol.darker(106);
                const QColor pBot = spec.darkActiveViewSegment ? pCol.lighter(112) : pCol.lighter(106);
                return QStringLiteral(
                           "QToolButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                           "stop:0 %1, stop:0.48 %2, stop:1 %3); color: %4; border: 1px solid %5; %6 "
                           "border-top-left-radius: %7px; border-top-right-radius: %8px; "
                           "border-bottom-right-radius: %9px; border-bottom-left-radius: %10px; padding: 2px; } "
                           "QToolButton:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                           "stop:0 %11, stop:1 %2); } "
                           "QToolButton:pressed, QToolButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                           "stop:0 %12, stop:1 %13); color: %14; } "
                           "QToolButton:disabled { opacity: 0.45; } "
                           "QToolButton::menu-indicator { image: none; width: 0; }")
                    .arg(top.name(QColor::HexArgb),
                         mid.name(QColor::HexArgb),
                         bot.name(QColor::HexArgb),
                         spec.textColor.name(QColor::HexArgb),
                         spec.buttonBorder.name(QColor::HexArgb),
                         leftBorder)
                    .arg(tl).arg(tr).arg(br).arg(bl)
                    .arg(spec.buttonHover.name(QColor::HexArgb),
                         pTop.name(QColor::HexArgb),
                         pBot.name(QColor::HexArgb),
                         spec.darkActiveViewSegment ? QStringLiteral("#ffffff") : spec.textColor.name(QColor::HexArgb));
            }
            // Yosemite flat joined segments
            return QStringLiteral(
                       "QToolButton { background: %1; color: %2; border: 1px solid %3; %4 "
                       "border-top-left-radius: %5px; border-top-right-radius: %6px; "
                       "border-bottom-right-radius: %7px; border-bottom-left-radius: %8px; padding: 2px; } "
                       "QToolButton:hover { background: %9; } "
                       "QToolButton:pressed, QToolButton:checked { background: %10; color: %11; } "
                       "QToolButton:disabled { opacity: 0.45; } "
                       "QToolButton::menu-indicator { image: none; width: 0; }")
                .arg(spec.buttonBg.name(QColor::HexArgb),
                     spec.textColor.name(QColor::HexArgb),
                     spec.buttonBorder.name(QColor::HexArgb),
                     leftBorder)
                .arg(tl).arg(tr).arg(br).arg(bl)
                .arg(spec.buttonHover.name(QColor::HexArgb),
                     checkedBg,
                     spec.darkActiveViewSegment ? QStringLiteral("#ffffff") : spec.textColor.name(QColor::HexArgb));
        };

        backBtn->setStyleSheet(makeBtnQss(r, 0, 0, r, false));
        fwdBtn->setStyleSheet(makeBtnQss(0, r, r, 0, !isBigSur && !isGlass));
        iconModeBtn->setStyleSheet(makeBtnQss(r, 0, 0, r, false));
        listModeBtn->setStyleSheet(makeBtnQss(0, 0, 0, 0, !isBigSur && !isGlass));
        colModeBtn->setStyleSheet(makeBtnQss(0, 0, 0, 0, !isBigSur && !isGlass));
        galleryModeBtn->setStyleSheet(makeBtnQss(0, r, r, 0, !isBigSur && !isGlass));
        const QString soloQss = isGlass
            ? QStringLiteral(
                  "QToolButton { background: %1; color: %2; border: 1px solid %3; "
                  "border-radius: 13px; padding: 2px; } "
                  "QToolButton:hover { background: %4; } "
                  "QToolButton:pressed { background: %5; } "
                  "QToolButton::menu-indicator { image: none; width: 0; }")
                  .arg(spec.buttonBg.name(QColor::HexArgb),
                       spec.textColor.name(QColor::HexArgb),
                       spec.buttonBorder.name(QColor::HexArgb),
                       spec.buttonHover.name(QColor::HexArgb),
                       spec.buttonActive.name(QColor::HexArgb))
            : makeBtnQss(r, r, r, r, false);
        sortBtn->setStyleSheet(soloQss);
        actionsBtn->setStyleSheet(soloQss);

        searchEdit->setFixedWidth(isCheetah ? 140 : 185);
        searchEdit->setStyleSheet(QStringLiteral(
                                      "QLineEdit { background: %1; color: %2; border: 1px solid %3; "
                                      "border-radius: %4px; padding-left: 4px; padding-right: 6px; font-size: 12px; } "
                                      "QLineEdit:focus { border-color: %5; }")
                                      .arg(spec.searchBg.name(QColor::HexArgb),
                                           spec.textColor.name(QColor::HexArgb),
                                           spec.searchBorder.name(QColor::HexArgb))
                                      .arg(isGlass ? 13 : (isClassic ? 13 : qMax(6, spec.controlRadius + 2)))
                                      .arg(spec.accent.name(QColor::HexArgb)));
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        if (m_theme.era == FinderEra::TigerMetal && !m_theme.windowTexture.isNull())
        {
            paintTiledTexture(&p, rect(), m_theme.windowTexture);
            QLinearGradient sheen(0, 0, 0, height());
            sheen.setColorAt(0.0, QColor(255, 255, 255, 38));
            sheen.setColorAt(1.0, QColor(0, 0, 0, 26));
            p.fillRect(rect(), sheen);
        }
        else if (m_theme.pinstripeToolbar)
        {
            QLinearGradient grad(0, 0, 0, height());
            grad.setColorAt(0.0, m_theme.toolbarTop);
            grad.setColorAt(1.0, m_theme.toolbarBottom);
            p.fillRect(rect(), grad);
            p.setPen(QColor(0, 0, 0, 14));
            for (int y = 1; y < height(); y += 3)
            {
                p.drawLine(0, y, width(), y);
            }
        }
        else
        {
            QLinearGradient grad(0, 0, 0, height());
            grad.setColorAt(0.0, m_theme.toolbarTop);
            grad.setColorAt(1.0, m_theme.toolbarBottom);
            p.fillRect(rect(), grad);
        }

        if (m_theme.era != FinderEra::LiquidGlass && m_theme.era != FinderEra::TigerMetal)
        {
            p.setPen(m_theme.toolbarBorder);
            p.drawLine(0, height() - 1, width(), height() - 1);
        }
    }

  private:
    FinderThemeSpec m_theme;
    FinderWindow::ViewMode m_activeViewMode = FinderWindow::ViewColumns;
    QWidget* m_classicSpacer = nullptr;
    QVector<QToolButton*> m_cheetahButtons;
};

FinderWindow::FinderWindow(FinderThemeEngine* themeEngine,
                           const QString& initialPath,
                           QWidget* parent,
                           const QString& configPath)
    : QMainWindow(parent),
      m_themeEngine(themeEngine),
      m_configPath(configPath.isEmpty() ? finderConfigJsonPath() : configPath)
{
    const FinderWindowPrefs prefs = loadFinderWindowPrefs(m_configPath);
    m_defaultViewMode = static_cast<ViewMode>(qBound(0, prefs.viewMode, 2));
    m_showHidden = prefs.showHidden;
    m_showPathBar = prefs.showPathBar;
    m_showStatusBar = prefs.showStatusBar;
    m_showSidebar = prefs.showSidebar;
    m_foldersFirst = prefs.foldersFirst;
    m_showThumbnails = prefs.showThumbnails;
    m_showExtensions = prefs.showExtensions;
    m_warnExtensionChange = prefs.warnExtensionChange;
    m_openFoldersInNewWindow = prefs.openFoldersInNewWindow;
    m_searchRecursive = prefs.defaultSearchRecursive;
    m_confirmEmptyTrash = prefs.confirmEmptyTrash;
    m_confirmDeleteImmediately = prefs.confirmDeleteImmediately;

    setMinimumSize(700, 440);
    MavernixWindowState::restoreAndAttachWindowState(this, QStringLiteral("mavernix-finder"),
                                                     QSize(prefs.width, prefs.height));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-file-manager")));

    m_model = new FinderDirModel(this);
    buildMenuBar();
    buildUi();

    m_actShowHidden->blockSignals(true);
    m_actShowHidden->setChecked(m_showHidden);
    m_actShowHidden->blockSignals(false);
    m_actPathBar->blockSignals(true);
    m_actPathBar->setChecked(m_showPathBar);
    m_actPathBar->blockSignals(false);
    m_actStatusBar->blockSignals(true);
    m_actStatusBar->setChecked(m_showStatusBar);
    m_actStatusBar->blockSignals(false);
    m_actSidebar->blockSignals(true);
    m_actSidebar->setChecked(m_showSidebar);
    m_actSidebar->blockSignals(false);
    m_pathBar->setVisible(m_showPathBar);
    m_statusBar->setVisible(m_showStatusBar);
    m_sidebar->setVisible(m_showSidebar);
    m_iconSizeSlider->setValue(prefs.iconSize);
    m_iconView->setGridIconSize(prefs.iconSize);
    m_scopeHereBtn->setChecked(!m_searchRecursive);
    m_scopeSubBtn->setChecked(m_searchRecursive);
    m_model->setSort(m_sortColumn, m_sortOrder, m_foldersFirst);
    m_columnView->setSort(m_sortColumn, m_sortOrder, m_foldersFirst);
    m_model->setShowExtensions(m_showExtensions);
    m_model->setWarnExtensionChange(m_warnExtensionChange);
    m_columnView->setShowExtensions(m_showExtensions);
    m_columnView->setWarnExtensionChange(m_warnExtensionChange);

    connect(m_model, &FinderDirModel::loadFinished, this,
            [this](int itemCount, qint64 freeBytes, const QString& error) {
                updateStatusBar(itemCount, freeBytes, error);
            });
    connect(m_model, &FinderDirModel::recursiveSearchFinished, this,
            [this](int matchCount, bool truncated) {
                if (!m_scopeStatusLabel) return;
                if (truncated)
                {
                    m_scopeStatusLabel->setText(QStringLiteral("Showing first %1 matches").arg(matchCount));
                }
                else if (matchCount == 1)
                {
                    m_scopeStatusLabel->setText(QStringLiteral("1 match"));
                }
                else
                {
                    m_scopeStatusLabel->setText(QStringLiteral("%1 matches").arg(matchCount));
                }
            });
    connect(m_model, &FinderDirModel::filesDropped, this, &FinderWindow::handleFilesDropped);
    connect(m_model, &FinderDirModel::renameFailed, this, [this](const QString& err) {
        QMessageBox::warning(this, QStringLiteral("Rename"), err);
    });

    if (m_themeEngine)
    {
        applyTheme(m_themeEngine->spec());
        connect(m_themeEngine, &FinderThemeEngine::themeChanged, this, &FinderWindow::applyTheme);
    }

    const QString fallbackStart = (!prefs.newWindowPath.isEmpty() && QDir(prefs.newWindowPath).exists())
        ? QDir::cleanPath(prefs.newWindowPath)
        : QDir::homePath();
    const QString startPath = (!initialPath.isEmpty() && QDir(initialPath).exists())
        ? QDir::cleanPath(initialPath)
        : fallbackStart;
    openNewTab(startPath);
    m_readyToSave = true;
}

void FinderWindow::buildMenuBar()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    AppMenuBuilder::addAppMenu(bar, this, {
        QStringLiteral("Finder"),
        QStringLiteral("Finder — Browse files, folders, volumes, and tags on Mavernix."),
        m_theme.era,
        [this]() { showPreferences(); },
        {},
        QString(),
    });

    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    auto* newWinAct = fileMenu->addAction(QStringLiteral("New Finder Window"));
    newWinAct->setShortcut(QKeySequence::New);
    connect(newWinAct, &QAction::triggered, this, [this]() {
        auto* win = new FinderWindow(m_themeEngine, currentTab() ? currentTab()->path : QDir::homePath());
        win->setAttribute(Qt::WA_DeleteOnClose);
        win->show();
    });
    auto* newTabAct = fileMenu->addAction(QStringLiteral("New Tab"));
    newTabAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+T")));
    connect(newTabAct, &QAction::triggered, this, [this]() {
        openNewTab(currentTab() ? currentTab()->path : QDir::homePath());
    });
    auto* newFolderAct = fileMenu->addAction(QStringLiteral("New Folder"));
    newFolderAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    connect(newFolderAct, &QAction::triggered, this, &FinderWindow::createNewFolder);
    auto* newFolderSelAct = fileMenu->addAction(QStringLiteral("New Folder with Selection"));
    newFolderSelAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+N")));
    connect(newFolderSelAct, &QAction::triggered, this, &FinderWindow::createNewFolderWithSelection);
    auto* openAct = fileMenu->addAction(QStringLiteral("Open"));
    openAct->setShortcuts({QKeySequence(QStringLiteral("Ctrl+O")), QKeySequence(QStringLiteral("Ctrl+Down"))});
    connect(openAct, &QAction::triggered, this, [this]() {
        const auto sel = currentSelection();
        if (!sel.isEmpty())
        {
            handleEntryActivated(sel.first());
        }
    });
    auto* infoAct = fileMenu->addAction(QStringLiteral("Get Info"));
    infoAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+I")));
    connect(infoAct, &QAction::triggered, this, &FinderWindow::showGetInfo);
    auto* qlAct = fileMenu->addAction(QStringLiteral("Quick Look"));
    connect(qlAct, &QAction::triggered, this, &FinderWindow::toggleQuickLook);
    fileMenu->addSeparator();
    auto* renameAct = fileMenu->addAction(QStringLiteral("Rename..."));
    renameAct->setShortcut(QKeySequence(Qt::Key_F2));
    connect(renameAct, &QAction::triggered, this, &FinderWindow::renameSelected);
    auto* dupAct = fileMenu->addAction(QStringLiteral("Duplicate"));
    dupAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    connect(dupAct, &QAction::triggered, this, &FinderWindow::duplicateSelected);
    auto* compressAct = fileMenu->addAction(QStringLiteral("Compress"));
    connect(compressAct, &QAction::triggered, this, &FinderWindow::compressSelected);
    auto* extractAct = fileMenu->addAction(QStringLiteral("Extract Here"));
    connect(extractAct, &QAction::triggered, this, &FinderWindow::extractSelected);
    fileMenu->addSeparator();
    auto* trashAct = fileMenu->addAction(QStringLiteral("Move to Trash"));
    trashAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Backspace")));
    connect(trashAct, &QAction::triggered, this, &FinderWindow::moveSelectedToTrash);
    auto* putBackAct = fileMenu->addAction(QStringLiteral("Put Back"));
    connect(putBackAct, &QAction::triggered, this, &FinderWindow::putBackSelected);
    auto* emptyTrashAct = fileMenu->addAction(QStringLiteral("Empty Trash..."));
    emptyTrashAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Backspace")));
    connect(emptyTrashAct, &QAction::triggered, this, &FinderWindow::emptyTrash);
    fileMenu->addSeparator();
    auto* closeTabAct = fileMenu->addAction(QStringLiteral("Close Tab"));
    closeTabAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+W")));
    connect(closeTabAct, &QAction::triggered, this, [this]() {
        if (m_tabs.size() > 1)
        {
            closeTab(m_currentTabIndex);
        }
        else
        {
            close();
        }
    });
    auto* closeWinAct = fileMenu->addAction(QStringLiteral("Close Window"));
    closeWinAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+W")));
    connect(closeWinAct, &QAction::triggered, this, &QWidget::close);

    auto* editMenu = menuBar()->addMenu(QStringLiteral("&Edit"));
    m_actUndo = editMenu->addAction(QStringLiteral("Undo"));
    m_actUndo->setShortcut(QKeySequence(QStringLiteral("Ctrl+Z")));
    m_actUndo->setEnabled(false);
    connect(m_actUndo, &QAction::triggered, this, &FinderWindow::performUndo);
    m_actRedo = editMenu->addAction(QStringLiteral("Redo"));
    m_actRedo->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Z")));
    m_actRedo->setEnabled(false);
    connect(m_actRedo, &QAction::triggered, this, &FinderWindow::performRedo);
    editMenu->addSeparator();
    auto* copyAct = editMenu->addAction(QStringLiteral("Copy"));
    copyAct->setShortcut(QKeySequence::Copy);
    connect(copyAct, &QAction::triggered, this, &FinderWindow::copySelectedFiles);
    auto* pasteAct = editMenu->addAction(QStringLiteral("Paste Item"));
    pasteAct->setShortcut(QKeySequence::Paste);
    connect(pasteAct, &QAction::triggered, this, [this]() { pasteFiles(false); });
    auto* moveHereAct = editMenu->addAction(QStringLiteral("Move Item Here"));
    moveHereAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+V")));
    connect(moveHereAct, &QAction::triggered, this, [this]() { pasteFiles(true); });
    editMenu->addSeparator();
    auto* selAllAct = editMenu->addAction(QStringLiteral("Select All"));
    selAllAct->setShortcut(QKeySequence::SelectAll);
    connect(selAllAct, &QAction::triggered, this, [this]() {
        if (m_viewStack->currentWidget() == m_iconView) m_iconView->selectAll();
        else if (m_viewStack->currentWidget() == m_listView) m_listView->selectAll();
        else if (m_viewStack->currentWidget() == m_columnView) m_columnView->selectAll();
        else if (m_viewStack->currentWidget() == m_galleryView) m_galleryView->selectAll();
    });
    auto* copyPathAct = editMenu->addAction(QStringLiteral("Copy Path"));
    copyPathAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+C")));
    connect(copyPathAct, &QAction::triggered, this, &FinderWindow::copySelectedPaths);
    auto* findAct = editMenu->addAction(QStringLiteral("Find..."));
    findAct->setShortcut(QKeySequence::Find);
    connect(findAct, &QAction::triggered, this, [this]() {
        m_toolbar->searchEdit->setFocus();
        m_toolbar->searchEdit->selectAll();
    });

    auto* viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
    auto* viewGroup = new QActionGroup(this);
    m_actViewIcons = viewMenu->addAction(QStringLiteral("as Icons"));
    m_actViewIcons->setCheckable(true);
    m_actViewIcons->setShortcut(QKeySequence(QStringLiteral("Ctrl+1")));
    viewGroup->addAction(m_actViewIcons);
    connect(m_actViewIcons, &QAction::triggered, this, [this]() { setViewMode(ViewIcons); });

    m_actViewList = viewMenu->addAction(QStringLiteral("as List"));
    m_actViewList->setCheckable(true);
    m_actViewList->setShortcut(QKeySequence(QStringLiteral("Ctrl+2")));
    viewGroup->addAction(m_actViewList);
    connect(m_actViewList, &QAction::triggered, this, [this]() { setViewMode(ViewList); });

    m_actViewColumns = viewMenu->addAction(QStringLiteral("as Columns"));
    m_actViewColumns->setCheckable(true);
    m_actViewColumns->setShortcut(QKeySequence(QStringLiteral("Ctrl+3")));
    viewGroup->addAction(m_actViewColumns);
    connect(m_actViewColumns, &QAction::triggered, this, [this]() { setViewMode(ViewColumns); });

    m_actViewGallery = viewMenu->addAction(QStringLiteral("as Gallery"));
    m_actViewGallery->setCheckable(true);
    m_actViewGallery->setShortcut(QKeySequence(QStringLiteral("Ctrl+4")));
    viewGroup->addAction(m_actViewGallery);
    connect(m_actViewGallery, &QAction::triggered, this, [this]() { setViewMode(ViewGallery); });

    viewMenu->addSeparator();
    m_actShowHidden = viewMenu->addAction(QStringLiteral("Show Hidden Files"));
    m_actShowHidden->setCheckable(true);
    m_actShowHidden->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+.")));
    connect(m_actShowHidden, &QAction::toggled, this, &FinderWindow::setShowHidden);

    m_actPathBar = viewMenu->addAction(QStringLiteral("Show Path Bar"));
    m_actPathBar->setCheckable(true);
    m_actPathBar->setChecked(true);
    m_actPathBar->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+P")));
    connect(m_actPathBar, &QAction::toggled, this, [this](bool on) {
        m_showPathBar = on;
        m_pathBar->setVisible(on);
        saveWindowPrefs();
    });

    m_actStatusBar = viewMenu->addAction(QStringLiteral("Show Status Bar"));
    m_actStatusBar->setCheckable(true);
    m_actStatusBar->setChecked(true);
    m_actStatusBar->setShortcut(QKeySequence(QStringLiteral("Ctrl+/")));
    connect(m_actStatusBar, &QAction::toggled, this, [this](bool on) {
        m_showStatusBar = on;
        m_statusBar->setVisible(on);
        saveWindowPrefs();
    });

    m_actSidebar = viewMenu->addAction(QStringLiteral("Show Sidebar"));
    m_actSidebar->setCheckable(true);
    m_actSidebar->setChecked(true);
    m_actSidebar->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+S")));
    connect(m_actSidebar, &QAction::toggled, this, [this](bool on) {
        m_showSidebar = on;
        m_sidebar->setVisible(on);
        if (m_toolbar->trafficLights)
        {
            const bool sidebarHasLights =
                m_theme.fullHeightSidebar && m_theme.hasSidebar && m_showSidebar &&
                (m_theme.buttonSide == QLatin1String("left"));
            m_toolbar->trafficLights->setVisible(m_theme.unifiedChrome && !sidebarHasLights);
        }
        saveWindowPrefs();
    });

    viewMenu->addSeparator();
    auto* viewOptsAct = viewMenu->addAction(QStringLiteral("Show View Options…"));
    viewOptsAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+J")));
    connect(viewOptsAct, &QAction::triggered, this, &FinderWindow::showViewOptionsDialog);
    auto* refreshAct = viewMenu->addAction(QStringLiteral("Refresh"));
    refreshAct->setShortcut(QKeySequence::Refresh);
    connect(refreshAct, &QAction::triggered, this, &FinderWindow::refreshCurrent);

    auto* goMenu = menuBar()->addMenu(QStringLiteral("&Go"));
    auto* backAct = goMenu->addAction(QStringLiteral("Back"));
    backAct->setShortcuts({QKeySequence(QStringLiteral("Ctrl+[")), QKeySequence(QStringLiteral("Alt+Left"))});
    connect(backAct, &QAction::triggered, this, &FinderWindow::goBack);
    auto* fwdAct = goMenu->addAction(QStringLiteral("Forward"));
    fwdAct->setShortcuts({QKeySequence(QStringLiteral("Ctrl+]")), QKeySequence(QStringLiteral("Alt+Right"))});
    connect(fwdAct, &QAction::triggered, this, &FinderWindow::goForward);
    auto* upAct = goMenu->addAction(QStringLiteral("Enclosing Folder"));
    upAct->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Up")), QKeySequence(QStringLiteral("Alt+Up"))});
    connect(upAct, &QAction::triggered, this, &FinderWindow::goUp);
    goMenu->addSeparator();
    const QString home = QDir::homePath();
    struct GoEntry { QString label; QString path; QString shortcut; };
    for (const GoEntry& g : QVector<GoEntry>{
             {QStringLiteral("Recents"), QStringLiteral("recents:///"), QStringLiteral("Ctrl+Shift+F")},
             {QStringLiteral("Documents"), home + QStringLiteral("/Documents"), QStringLiteral("Ctrl+Shift+O")},
             {QStringLiteral("Desktop"), home + QStringLiteral("/Desktop"), QStringLiteral("Ctrl+Shift+D")},
             {QStringLiteral("Downloads"), home + QStringLiteral("/Downloads"), QStringLiteral("Ctrl+Shift+L")},
             {QStringLiteral("Home"), home, QStringLiteral("Ctrl+Shift+H")},
             {QStringLiteral("Applications"), QStringLiteral("applications:///"), QStringLiteral("Ctrl+Shift+A")},
             {QStringLiteral("Utilities"), QStringLiteral("utilities:///"), QStringLiteral("Ctrl+Shift+U")},
             {QStringLiteral("Google Drive"), home + QStringLiteral("/Google Drive"), QString()},
             {QStringLiteral("Trash"), home + QStringLiteral("/.local/share/Trash/files"), QString()},
         })
    {
        if (g.label == QLatin1String("Google Drive") && !QDir(g.path).exists())
        {
            continue;
        }
        auto* a = goMenu->addAction(g.label);
        if (!g.shortcut.isEmpty()) a->setShortcut(QKeySequence(g.shortcut));
        connect(a, &QAction::triggered, this, [this, p = g.path]() { openLocation(p); });
    }
    goMenu->addSeparator();
    auto* goToAct = goMenu->addAction(QStringLiteral("Go to Folder..."));
    goToAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+G")));
    connect(goToAct, &QAction::triggered, this, &FinderWindow::goToFolderDialog);
    auto* connectAct = goMenu->addAction(QStringLiteral("Connect to Server…"));
    connectAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+K")));
    connect(connectAct, &QAction::triggered, this, &FinderWindow::showConnectToServerDialog);

    auto* winMenu = menuBar()->addMenu(QStringLiteral("&Window"));
    auto* prevTabAct = winMenu->addAction(QStringLiteral("Show Previous Tab"));
    prevTabAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Tab")));
    connect(prevTabAct, &QAction::triggered, this, [this]() {
        if (m_tabs.size() > 1)
        {
            m_tabBar->setCurrentIndex((m_currentTabIndex + m_tabs.size() - 1) % m_tabs.size());
        }
    });
    auto* nextTabAct = winMenu->addAction(QStringLiteral("Show Next Tab"));
    nextTabAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Tab")));
    connect(nextTabAct, &QAction::triggered, this, [this]() {
        if (m_tabs.size() > 1)
        {
            m_tabBar->setCurrentIndex((m_currentTabIndex + 1) % m_tabs.size());
        }
    });

    AppMenuBuilder::addHelpMenu(bar, this, QStringLiteral("Finder"),
                                QStringLiteral("Use Cmd+N for a new window, Cmd+T for a new tab, Space for Quick Look, and Cmd+I for Get Info."));
}

void FinderWindow::buildUi()
{
    auto* frame = new FinderFrameWidget(this);
    m_frameWidget = frame;
    setCentralWidget(frame);

    auto* outer = new QVBoxLayout(frame);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    m_rootLayout = outer;

    m_toolbar = new FinderToolbar(frame);
    m_toolbar->setMinimumWidth(0);

    // Sort menu
    auto* sortMenu = new QMenu(m_toolbar->sortBtn);
    auto* sortGroup = new QActionGroup(sortMenu);
    for (const auto& pair : QVector<QPair<QString, int>>{
             {QStringLiteral("Name"), FinderDirModel::ColName},
             {QStringLiteral("Date Modified"), FinderDirModel::ColModified},
             {QStringLiteral("Size"), FinderDirModel::ColSize},
             {QStringLiteral("Kind"), FinderDirModel::ColKind},
         })
    {
        QAction* a = sortMenu->addAction(pair.first);
        a->setCheckable(true);
        a->setChecked(pair.second == m_sortColumn);
        sortGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, col = pair.second]() {
            setSort(col, m_sortOrder, m_foldersFirst);
        });
    }
    sortMenu->addSeparator();
    auto* ascAct = sortMenu->addAction(QStringLiteral("Ascending"));
    ascAct->setCheckable(true);
    ascAct->setChecked(true);
    auto* descAct = sortMenu->addAction(QStringLiteral("Descending"));
    descAct->setCheckable(true);
    auto* orderGroup = new QActionGroup(sortMenu);
    orderGroup->addAction(ascAct);
    orderGroup->addAction(descAct);
    connect(ascAct, &QAction::triggered, this, [this]() { setSort(m_sortColumn, Qt::AscendingOrder, m_foldersFirst); });
    connect(descAct, &QAction::triggered, this, [this]() { setSort(m_sortColumn, Qt::DescendingOrder, m_foldersFirst); });
    sortMenu->addSeparator();
    auto* foldersFirstAct = sortMenu->addAction(QStringLiteral("Keep Folders on Top"));
    foldersFirstAct->setCheckable(true);
    foldersFirstAct->setChecked(m_foldersFirst);
    connect(foldersFirstAct, &QAction::toggled, this, [this](bool on) {
        setSort(m_sortColumn, m_sortOrder, on);
    });
    m_toolbar->sortBtn->setMenu(sortMenu);

    // Actions menu
    auto* actMenu = new QMenu(m_toolbar->actionsBtn);
    connect(actMenu->addAction(QStringLiteral("New Folder")), &QAction::triggered, this, &FinderWindow::createNewFolder);
    connect(actMenu->addAction(QStringLiteral("New Tab")), &QAction::triggered, this, [this]() {
        openNewTab(currentTab() ? currentTab()->path : QDir::homePath());
    });
    actMenu->addAction(m_actShowHidden);
    actMenu->addSeparator();
    connect(actMenu->addAction(QStringLiteral("Open in Terminal")), &QAction::triggered, this, [this]() {
        if (auto* t = currentTab()) openInTerminal(t->path);
    });
    actMenu->addSeparator();
    connect(actMenu->addAction(QStringLiteral("Show View Options…")), &QAction::triggered, this, &FinderWindow::showViewOptionsDialog);
    connect(actMenu->addAction(QStringLiteral("Connect to Server…")), &QAction::triggered, this, &FinderWindow::showConnectToServerDialog);
    actMenu->addSeparator();
    connect(actMenu->addAction(QStringLiteral("Preferences…")), &QAction::triggered, this, &FinderWindow::showPreferences);
    m_toolbar->actionsBtn->setMenu(actMenu);

    // Toolbar signals
    connect(m_toolbar->backBtn, &QToolButton::clicked, this, &FinderWindow::goBack);
    connect(m_toolbar->fwdBtn, &QToolButton::clicked, this, &FinderWindow::goForward);
    connect(m_toolbar->iconModeBtn, &QToolButton::clicked, this, [this]() { setViewMode(ViewIcons); });
    connect(m_toolbar->listModeBtn, &QToolButton::clicked, this, [this]() { setViewMode(ViewList); });
    connect(m_toolbar->colModeBtn, &QToolButton::clicked, this, [this]() { setViewMode(ViewColumns); });
    connect(m_toolbar->galleryModeBtn, &QToolButton::clicked, this, [this]() { setViewMode(ViewGallery); });
    m_toolbar->onQuickJump = [this](const QString& p) { openLocation(p); };
    m_searchDebounce = new QTimer(this);
    m_searchDebounce->setSingleShot(true);
    m_searchDebounce->setInterval(220);
    connect(m_searchDebounce, &QTimer::timeout, this, &FinderWindow::runActiveSearch);
    connect(m_toolbar->searchEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (auto* t = currentTab())
        {
            t->filterText = text;
        }
        const bool hasText = !text.trimmed().isEmpty();
        if (m_searchScopeBar)
        {
            m_searchScopeBar->setVisible(hasText);
        }
        if (!hasText)
        {
            m_searchDebounce->stop();
            if (m_model->isRecursiveSearchActive())
            {
                m_model->stopRecursiveSearch();
                if (auto* t = currentTab())
                {
                    if (t->viewMode == ViewColumns)
                    {
                        m_viewStack->setCurrentWidget(m_columnView);
                    }
                    else
                    {
                        m_model->loadDirectory(t->path, m_showHidden);
                    }
                }
            }
            m_model->setFilterText(QString());
            m_columnView->setFilterText(QString());
            if (m_scopeStatusLabel) m_scopeStatusLabel->clear();
            return;
        }
        if (m_searchRecursive)
        {
            if (m_scopeStatusLabel) m_scopeStatusLabel->setText(QStringLiteral("Searching…"));
            m_searchDebounce->start();
        }
        else
        {
            m_model->setFilterText(text);
            m_columnView->setFilterText(text);
            if (m_scopeStatusLabel) m_scopeStatusLabel->clear();
        }
    });

    // Tab bar row (auto-hidden when only 1 tab)
    m_tabRow = new QWidget(frame);
    auto* tabRowLay = new QHBoxLayout(m_tabRow);
    tabRowLay->setContentsMargins(6, 2, 6, 2);
    tabRowLay->setSpacing(4);
    m_tabBar = new QTabBar(m_tabRow);
    m_tabBar->setExpanding(true);
    m_tabBar->setTabsClosable(true);
    m_tabBar->setMovable(true);
    m_newTabBtn = new QToolButton(m_tabRow);
    m_newTabBtn->setText(QStringLiteral("+"));
    m_newTabBtn->setFixedSize(24, 22);
    tabRowLay->addWidget(m_tabBar, 1);
    tabRowLay->addWidget(m_newTabBtn);
    m_tabRow->hide();

    connect(m_tabBar, &QTabBar::currentChanged, this, &FinderWindow::switchToTab);
    connect(m_tabBar, &QTabBar::tabCloseRequested, this, &FinderWindow::closeTab);
    connect(m_newTabBtn, &QToolButton::clicked, this, [this]() {
        openNewTab(currentTab() ? currentTab()->path : QDir::homePath());
    });

    // Body container (Sidebar + Content pane in classic mode; Sidebar + Right column in full-height mode)
    m_body = new QWidget(frame);
    m_body->setObjectName(QStringLiteral("finderBody"));
    m_bodyLayout = new QHBoxLayout(m_body);
    m_bodyLayout->setContentsMargins(0, 0, 0, 0);
    m_bodyLayout->setSpacing(0);

    m_rightCol = new QWidget(m_body);
    m_rightLayout = new QVBoxLayout(m_rightCol);
    m_rightLayout->setContentsMargins(0, 0, 0, 0);
    m_rightLayout->setSpacing(0);
    m_rightCol->hide();

    m_sidebar = new FinderSidebar(m_body);
    connect(m_sidebar, &FinderSidebar::locationActivated, this, [this](const QString& p) { openLocation(p); });
    connect(m_sidebar, &FinderSidebar::openInNewTabRequested, this, &FinderWindow::openNewTab);
    connect(m_sidebar, &FinderSidebar::filesDropped, this, &FinderWindow::handleFilesDropped);
    connect(m_sidebar, &FinderSidebar::filesDroppedToTrash, this, &FinderWindow::handleMoveToTrash);
    connect(m_sidebar, &FinderSidebar::getInfoRequested, this, &FinderWindow::showGetInfoForPath);
    connect(m_sidebar, &FinderSidebar::customLabelChanged, this, [this](const QString&, const QString&) {
        updateToolbarState();
        if (const auto* t = currentTab()) updatePathBar(t->path);
    });
    connect(m_sidebar, &FinderSidebar::tagActivated, this, &FinderWindow::openTagView);

    auto* contentFrame = new FinderContentFrame(m_body);
    m_contentFrame = contentFrame;
    auto* contentLay = new QVBoxLayout(contentFrame);
    contentLay->setContentsMargins(0, 0, 0, 0);
    contentLay->setSpacing(0);

    // Trash action banner (shown only when viewing ~/.local/share/Trash/files)
    m_trashBanner = new QWidget(contentFrame);
    auto* trashLay = new QHBoxLayout(m_trashBanner);
    trashLay->setContentsMargins(14, 6, 12, 6);
    trashLay->setSpacing(8);
    auto* trashLabel = new QLabel(QStringLiteral("Trash"), m_trashBanner);
    QFont tf = trashLabel->font();
    tf.setBold(true);
    trashLabel->setFont(tf);
    auto* putBackBtn = new QPushButton(QStringLiteral("Put Back"), m_trashBanner);
    auto* emptyBtn = new QPushButton(QStringLiteral("Empty..."), m_trashBanner);
    connect(putBackBtn, &QPushButton::clicked, this, &FinderWindow::putBackSelected);
    connect(emptyBtn, &QPushButton::clicked, this, &FinderWindow::emptyTrash);
    trashLay->addWidget(trashLabel);
    trashLay->addStretch(1);
    trashLay->addWidget(putBackBtn);
    trashLay->addWidget(emptyBtn);
    m_trashBanner->hide();
    contentLay->addWidget(m_trashBanner);

    m_errorBanner = new QLabel(contentFrame);
    m_errorBanner->setTextFormat(Qt::PlainText);
    m_errorBanner->setWordWrap(true);
    m_errorBanner->setContentsMargins(12, 8, 12, 8);
    m_errorBanner->hide();
    contentLay->addWidget(m_errorBanner);

    // Search scope bar (shown when search text is non-empty)
    m_searchScopeBar = new QWidget(contentFrame);
    auto* scopeLay = new QHBoxLayout(m_searchScopeBar);
    scopeLay->setContentsMargins(12, 4, 12, 4);
    scopeLay->setSpacing(6);
    auto* scopeLabel = new QLabel(QStringLiteral("Search:"), m_searchScopeBar);
    m_scopeHereBtn = new QToolButton(m_searchScopeBar);
    m_scopeHereBtn->setText(QStringLiteral("This Folder"));
    m_scopeHereBtn->setCheckable(true);
    m_scopeHereBtn->setChecked(true);
    m_scopeSubBtn = new QToolButton(m_searchScopeBar);
    m_scopeSubBtn->setText(QStringLiteral("Subfolders"));
    m_scopeSubBtn->setCheckable(true);
    m_scopeStatusLabel = new QLabel(m_searchScopeBar);
    connect(m_scopeHereBtn, &QToolButton::clicked, this, [this]() { setSearchRecursive(false); });
    connect(m_scopeSubBtn, &QToolButton::clicked, this, [this]() { setSearchRecursive(true); });
    scopeLay->addWidget(scopeLabel);
    scopeLay->addWidget(m_scopeHereBtn);
    scopeLay->addWidget(m_scopeSubBtn);
    scopeLay->addStretch(1);
    scopeLay->addWidget(m_scopeStatusLabel);
    m_searchScopeBar->hide();
    contentLay->addWidget(m_searchScopeBar);

    m_viewStack = new QStackedWidget(contentFrame);
    m_iconView = new FinderIconView(m_viewStack);
    m_iconView->setModel(m_model);
    m_listView = new FinderListView(m_viewStack);
    m_listView->setModel(m_model);
    m_columnView = new FinderColumnView(m_viewStack);
    m_galleryView = new FinderGalleryView(m_viewStack);
    m_galleryView->setModel(m_model);
    m_viewStack->addWidget(m_iconView);
    m_viewStack->addWidget(m_listView);
    m_viewStack->addWidget(m_columnView);
    m_viewStack->addWidget(m_galleryView);
    contentLay->addWidget(m_viewStack, 1);

    connect(m_iconView, &FinderIconView::entryActivated, this, &FinderWindow::handleEntryActivated);
    connect(m_listView, &FinderListView::entryActivated, this, &FinderWindow::handleEntryActivated);
    connect(m_columnView, &FinderColumnView::entryActivated, this, &FinderWindow::handleEntryActivated);
    connect(m_model, &FinderDirModel::entryRenamed, this, [this](const QString& oldPath, const QString& newPath) {
        m_undoStack.push({FinderUndoKind::Rename, QStringLiteral("Rename"), {{oldPath, newPath}}});
        updateUndoRedoActions();
    });
    connect(m_galleryView, &FinderGalleryView::entryActivated, this, &FinderWindow::handleEntryActivated);
    connect(m_iconView, &FinderIconView::quickLookRequested, this, &FinderWindow::toggleQuickLook);
    connect(m_listView, &FinderListView::quickLookRequested, this, &FinderWindow::toggleQuickLook);
    connect(m_columnView, &FinderColumnView::quickLookRequested, this, &FinderWindow::toggleQuickLook);
    connect(m_galleryView, &FinderGalleryView::quickLookRequested, this, &FinderWindow::toggleQuickLook);
    connect(m_galleryView, &FinderGalleryView::getInfoRequested, this, &FinderWindow::showGetInfoForPath);
    connect(m_iconView, &FinderIconView::contextMenuForEntries, this, &FinderWindow::showContextMenu);
    connect(m_listView, &FinderListView::contextMenuForEntries, this, &FinderWindow::showContextMenu);
    connect(m_columnView, &FinderColumnView::contextMenuForEntries, this, &FinderWindow::showContextMenu);
    connect(m_galleryView, &FinderGalleryView::contextMenuForEntries, this, &FinderWindow::showContextMenu);
    connect(m_columnView, &FinderColumnView::filesDropped, this, &FinderWindow::handleFilesDropped);
    connect(m_columnView, &FinderColumnView::renameFailed, this, [this](const QString& err) {
        QMessageBox::warning(this, QStringLiteral("Rename"), err);
    });
    connect(m_columnView, &FinderColumnView::pathChanged, this,
            [this](const QString& path, int itemCount, qint64 freeBytes, const QString& err) {
                if (auto* t = currentTab(); t && t->viewMode == ViewColumns)
                {
                    if (t->path != path)
                    {
                        t->path = path;
                        if (t->historyIndex < t->history.size() - 1)
                        {
                            t->history = t->history.mid(0, t->historyIndex + 1);
                        }
                        if (t->history.isEmpty() || t->history.last() != path)
                        {
                            t->history.append(path);
                            t->historyIndex = static_cast<int>(t->history.size()) - 1;
                        }
                    }
                    updateToolbarState();
                    updatePathBar(path);
                    m_sidebar->setCurrentPath(path);
                    updateStatusBar(itemCount, freeBytes, err);
                }
            });

    // Breadcrumb path bar
    m_pathBar = new QWidget(contentFrame);
    m_pathBar->setFixedHeight(26);
    m_pathBar->setMinimumWidth(0);
    m_pathBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_pathLayout = new QHBoxLayout(m_pathBar);
    m_pathLayout->setContentsMargins(10, 0, 10, 0);
    m_pathLayout->setSpacing(2);
    contentLay->addWidget(m_pathBar);

    // Status bar
    m_statusBar = new QWidget(frame);
    m_statusBar->setFixedHeight(24);
    m_statusBar->setMinimumWidth(0);
    auto* statusLay = new QHBoxLayout(m_statusBar);
    statusLay->setContentsMargins(12, 0, 12, 0);
    m_statusLabel = new QLabel(m_statusBar);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_iconSizeSlider = new QSlider(Qt::Horizontal, m_statusBar);
    m_iconSizeSlider->setRange(32, 128);
    m_iconSizeSlider->setValue(64);
    m_iconSizeSlider->setFixedWidth(96);
    connect(m_iconSizeSlider, &QSlider::valueChanged, m_iconView, &FinderIconView::setGridIconSize);
    connect(m_iconSizeSlider, &QSlider::sliderReleased, this, &FinderWindow::saveWindowPrefs);
    statusLay->addStretch(1);
    statusLay->addWidget(m_statusLabel);
    statusLay->addStretch(1);
    statusLay->addWidget(m_iconSizeSlider);

    rebuildEraLayout(false);
}

void FinderWindow::rebuildEraLayout(bool fullHeightSidebar)
{
    if (m_layoutInitialized && m_usingFullHeightLayout == fullHeightSidebar)
    {
        return;
    }
    m_layoutInitialized = true;
    m_usingFullHeightLayout = fullHeightSidebar;

    // Detach reusable widgets from both layouts before repacking.
    for (QWidget* w : {static_cast<QWidget*>(m_toolbar), m_tabRow, static_cast<QWidget*>(m_sidebar),
                       m_contentFrame, m_statusBar, m_body, m_rightCol})
    {
        m_rootLayout->removeWidget(w);
        m_bodyLayout->removeWidget(w);
        m_rightLayout->removeWidget(w);
    }

    if (fullHeightSidebar)
    {
        m_rightCol->show();
        m_rightLayout->addWidget(m_toolbar);
        m_rightLayout->addWidget(m_tabRow);
        m_rightLayout->addWidget(m_contentFrame, 1);
        m_rightLayout->addWidget(m_statusBar);

        m_bodyLayout->addWidget(m_sidebar);
        m_bodyLayout->addWidget(m_rightCol, 1);
        m_rootLayout->addWidget(m_body, 1);
    }
    else
    {
        m_rightCol->hide();
        m_bodyLayout->addWidget(m_sidebar);
        m_bodyLayout->addWidget(m_contentFrame, 1);

        m_rootLayout->addWidget(m_toolbar);
        m_rootLayout->addWidget(m_tabRow);
        m_rootLayout->addWidget(m_body, 1);
        m_rootLayout->addWidget(m_statusBar);
    }

    m_sidebar->setVisible(m_theme.hasSidebar && m_showSidebar);
    m_pathBar->setVisible(m_showPathBar);
    m_statusBar->setVisible(m_showStatusBar);
    m_tabRow->setVisible(m_tabs.size() > 1);
}

void FinderWindow::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    if (qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    UnifiedChrome::configureUnifiedSurface(this, spec);
    FinderDirModel::setFolderTint(spec.folderTintColor, spec.folderTintStrength);

    // Apply era icon theme and font BEFORE repainting views/sidebar/window icon.
    applyFinderIconTheme(spec.iconTheme);
    if (!spec.fontFamily.isEmpty())
    {
        QFont font(spec.fontFamily);
        font.setPixelSize(spec.fontPixelSize);
        QApplication::setFont(font);
    }
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-file-manager")));
    qApp->setStyleSheet(finderMenuStylesheet(spec));

    rebuildEraLayout(spec.fullHeightSidebar);

    m_sidebar->setVisible(spec.hasSidebar && m_showSidebar);
    if (m_actSidebar)
    {
        m_actSidebar->setEnabled(spec.hasSidebar);
        m_actSidebar->blockSignals(true);
        m_actSidebar->setChecked(spec.hasSidebar && m_showSidebar);
        m_actSidebar->blockSignals(false);
    }

    static_cast<FinderFrameWidget*>(m_frameWidget)->setTheme(spec);
    static_cast<FinderContentFrame*>(m_contentFrame)->setTheme(spec);
    m_toolbar->applyTheme(spec);
    if (m_toolbar->trafficLights)
    {
        const bool sidebarHasLights = spec.fullHeightSidebar && spec.hasSidebar && m_showSidebar && (spec.buttonSide == QLatin1String("left"));
        m_toolbar->trafficLights->setTheme(spec);
        m_toolbar->trafficLights->setVisible(spec.unifiedChrome && !sidebarHasLights);
    }
    if (m_toolbar->dragFilter)
    {
        m_toolbar->dragFilter->setEnabled(spec.unifiedChrome);
        m_toolbar->dragFilter->setDoubleClickAction(spec.titleDoubleClick);
    }
    m_toolbar->setActiveViewMode(currentTab() ? currentTab()->viewMode : m_defaultViewMode);
    m_sidebar->applyTheme(spec);
    m_model->notifyIconsChanged();
    m_columnView->notifyIconsChanged();
    m_iconView->applyTheme(spec);
    m_listView->applyTheme(spec);
    m_columnView->applyTheme(spec);
    if (m_galleryView) m_galleryView->applyTheme(spec);
    if (m_viewOptionsDialog) m_viewOptionsDialog->applyTheme(spec);

    if (spec.recessedBoxes)
    {
        m_bodyLayout->setContentsMargins(6, 2, 6, 4);
        m_bodyLayout->setSpacing(6);
        m_rightLayout->setContentsMargins(0, 0, 0, 0);
    }
    else if (spec.era == FinderEra::LiquidGlass)
    {
        m_bodyLayout->setContentsMargins(0, 2, 8, 6);
        m_bodyLayout->setSpacing(4);
        m_rightLayout->setContentsMargins(0, 0, 0, 0);
    }
    else
    {
        m_bodyLayout->setContentsMargins(0, 0, 0, 0);
        m_bodyLayout->setSpacing(0);
        m_rightLayout->setContentsMargins(0, 0, 0, 0);
    }

    FinderDirModel::clearIconCache();
    m_model->notifyIconsChanged();
    m_columnView->notifyIconsChanged();
    m_iconView->viewport()->update();
    m_listView->viewport()->update();

    m_tabRow->setStyleSheet(QStringLiteral("background: transparent; border-bottom: 1px solid %1;")
                                .arg(spec.divider.name(QColor::HexArgb)));
    m_pathBar->setStyleSheet(QStringLiteral("background: %1; border-top: 1px solid %2;")
                                 .arg(spec.contentBg.name(QColor::HexArgb),
                                      spec.divider.name(QColor::HexArgb)));
    m_statusBar->setStyleSheet(QStringLiteral("background: transparent; border-top: %1;")
                                   .arg(spec.era == FinderEra::TigerMetal
                                            ? QStringLiteral("none")
                                            : QStringLiteral("1px solid %1").arg(spec.divider.name(QColor::HexArgb))));
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; background: transparent;")
                                     .arg(spec.mutedText.name(QColor::HexArgb)));
    m_errorBanner->setStyleSheet(QStringLiteral("background: %1; color: %2; font-size: 12px;")
                                     .arg(spec.dark ? QStringLiteral("#4a2d2d") : QStringLiteral("#fff1f0"),
                                          spec.dark ? QStringLiteral("#ffd6d6") : QStringLiteral("#8a1c1c")));
    m_trashBanner->setStyleSheet(QStringLiteral("background: %1; color: %2; border-bottom: 1px solid %3;")
                                     .arg(spec.dark ? QStringLiteral("#2e2e32") : QStringLiteral("#f2f2f5"),
                                          spec.textColor.name(QColor::HexArgb),
                                          spec.divider.name(QColor::HexArgb)));
    if (m_searchScopeBar)
    {
        m_searchScopeBar->setStyleSheet(QStringLiteral("background: %1; color: %2; border-bottom: 1px solid %3; font-size: 11px;")
                                            .arg(spec.toolbarBottom.name(QColor::HexArgb),
                                                 spec.textColor.name(QColor::HexArgb),
                                                 spec.divider.name(QColor::HexArgb)));
        const QString pillQss = QStringLiteral(
                                    "QToolButton { background: transparent; color: %1; border: none; border-radius: 10px; "
                                    "padding: 2px 10px; font-size: 11px; } "
                                    "QToolButton:checked { background: %2; color: %3; font-weight: 600; } "
                                    "QToolButton:hover:!checked { background: %4; }")
                                    .arg(spec.textColor.name(QColor::HexArgb),
                                         spec.accent.name(QColor::HexArgb),
                                         spec.highlightText.name(QColor::HexArgb),
                                         spec.buttonHover.name(QColor::HexArgb));
        m_scopeHereBtn->setStyleSheet(pillQss);
        m_scopeSubBtn->setStyleSheet(pillQss);
        m_scopeStatusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; background: transparent; border: none;")
                                              .arg(spec.mutedText.name(QColor::HexArgb)));
    }
    if (m_quickLook)
    {
        m_quickLook->applyTheme(spec);
    }
    if (m_prefsDialog)
    {
        m_prefsDialog->applyTheme(spec);
    }
    for (int i = m_infoDialogs.size() - 1; i >= 0; --i)
    {
        if (m_infoDialogs[i])
        {
            m_infoDialogs[i]->applyTheme(spec);
        }
        else
        {
            m_infoDialogs.removeAt(i);
        }
    }
    for (int i = m_checksumDialogs.size() - 1; i >= 0; --i)
    {
        if (m_checksumDialogs[i])
        {
            m_checksumDialogs[i]->applyTheme(spec);
        }
        else
        {
            m_checksumDialogs.removeAt(i);
        }
    }

    if (auto* t = currentTab())
    {
        updatePathBar(t->path);
    }
    update();
}

void FinderWindow::openNewTab(const QString& path)
{
    TabState state;
    state.path = QDir::cleanPath(path);
    state.history = {state.path};
    state.historyIndex = 0;
    state.viewMode = currentTab() ? currentTab()->viewMode : m_defaultViewMode;
    m_tabs.append(state);

    const int idx = m_tabBar->addTab(QFileInfo(state.path).fileName().isEmpty()
                                         ? QStringLiteral("Macintosh HD")
                                         : sanitizeDisplayName(QFileInfo(state.path).fileName()));
    m_tabRow->setVisible(m_tabs.size() > 1);
    m_tabBar->setCurrentIndex(idx);
    if (m_currentTabIndex != idx)
    {
        switchToTab(idx);
    }
}

void FinderWindow::switchToTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
    {
        return;
    }
    m_currentTabIndex = index;
    const TabState& t = m_tabs[index];
    m_toolbar->searchEdit->blockSignals(true);
    m_toolbar->searchEdit->setText(t.filterText);
    m_toolbar->searchEdit->blockSignals(false);
    m_model->setFilterText(t.filterText);
    m_columnView->setFilterText(t.filterText);

    setViewMode(t.viewMode);
    openLocation(t.path, false);
}

void FinderWindow::closeTab(int index)
{
    if (m_tabs.size() <= 1 || index < 0 || index >= m_tabs.size())
    {
        return;
    }
    m_tabs.removeAt(index);
    m_tabBar->blockSignals(true);
    m_tabBar->removeTab(index);
    m_tabBar->blockSignals(false);
    m_tabRow->setVisible(m_tabs.size() > 1);
    const int next = qMin(index, static_cast<int>(m_tabs.size()) - 1);
    m_currentTabIndex = -1;
    m_tabBar->setCurrentIndex(next);
    switchToTab(next);
}

bool FinderWindow::isVirtualLocation(const QString& path) const
{
    return path == QLatin1String("recents:///") ||
           path == QLatin1String("applications:///") ||
           path == QLatin1String("utilities:///");
}

void FinderWindow::openLocation(const QString& path, bool recordHistory)
{
    auto* t = currentTab();
    if (!t)
    {
        return;
    }
    if (m_searchDebounce)
    {
        m_searchDebounce->stop();
    }
    if (m_model->isRecursiveSearchActive())
    {
        m_model->stopRecursiveSearch();
        if (t->viewMode == ViewColumns)
        {
            m_viewStack->setCurrentWidget(m_columnView);
        }
    }
    if (!m_model->activeTag().isEmpty() && t->viewMode == ViewColumns)
    {
        m_viewStack->setCurrentWidget(m_columnView);
    }
    m_sidebar->setActiveTag(QString());
    if (m_searchScopeBar)
    {
        m_searchScopeBar->setVisible(false);
    }
    if (m_scopeStatusLabel)
    {
        m_scopeStatusLabel->clear();
    }
    if (!m_toolbar->searchEdit->text().isEmpty())
    {
        t->filterText.clear();
        m_toolbar->searchEdit->blockSignals(true);
        m_toolbar->searchEdit->clear();
        m_toolbar->searchEdit->blockSignals(false);
        m_model->setFilterText(QString());
        m_columnView->setFilterText(QString());
    }

    const bool virt = isVirtualLocation(path);
    const QString cleaned = virt ? path : QDir::cleanPath(path);
    t->path = cleaned;
    if (recordHistory)
    {
        if (t->historyIndex < t->history.size() - 1)
        {
            t->history = t->history.mid(0, t->historyIndex + 1);
        }
        if (t->history.isEmpty() || t->history.last() != cleaned)
        {
            t->history.append(cleaned);
            t->historyIndex = static_cast<int>(t->history.size()) - 1;
        }
    }

    m_sidebar->setCurrentPath(cleaned);
    updateToolbarState();
    updatePathBar(cleaned);

    if (virt)
    {
        if (t->viewMode == ViewColumns)
        {
            m_viewStack->setCurrentWidget(m_iconView);
        }
        if (cleaned == QLatin1String("recents:///")) m_model->loadRecents();
        else if (cleaned == QLatin1String("utilities:///")) m_model->loadApplications(true);
        else m_model->loadApplications(false);
        return;
    }

    // Apply per-folder saved View Options if any exist.
    FinderFolderViewOptions fopts;
    if (loadFolderViewOptions(finderFolderViewsJsonPath(), cleaned, fopts))
    {
        applyFolderViewOptions(fopts);
    }

    if (m_viewOptionsDialog && m_viewOptionsDialog->isVisible())
    {
        FinderFolderViewOptions cur;
        cur.viewMode = static_cast<int>(t->viewMode);
        cur.sortColumn = m_sortColumn;
        cur.sortOrder = m_sortOrder;
        cur.iconSize = m_iconSizeSlider ? m_iconSizeSlider->value() : 64;
        if (m_iconView)
        {
            cur.gridSpacing = m_iconView->gridSpacing();
            cur.textSize = m_iconView->textSize();
            cur.labelPosition = m_iconView->isLabelRight() ? QStringLiteral("right") : QStringLiteral("bottom");
            cur.showItemInfo = m_iconView->showItemInfo();
        }
        cur.showExtensions = m_showExtensions;
        cur.useRelativeDates = m_model->useRelativeDates();
        cur.showThumbnails = m_showThumbnails;
        cur.foldersFirst = m_foldersFirst;
        loadFolderViewOptions(finderFolderViewsJsonPath(), cleaned, cur);
        m_viewOptionsDialog->setFolder(cleaned, cur);
    }

    if (t->viewMode == ViewColumns)
    {
        m_viewStack->setCurrentWidget(m_columnView);
        m_columnView->navigateTo(cleaned, m_showHidden);
    }
    else
    {
        m_viewStack->setCurrentIndex(static_cast<int>(t->viewMode));
        m_model->loadDirectory(cleaned, m_showHidden);
    }
}

void FinderWindow::goBack()
{
    auto* t = currentTab();
    if (!t || t->historyIndex <= 0)
    {
        return;
    }
    t->historyIndex--;
    openLocation(t->history[t->historyIndex], false);
}

void FinderWindow::goForward()
{
    auto* t = currentTab();
    if (!t || t->historyIndex + 1 >= t->history.size())
    {
        return;
    }
    t->historyIndex++;
    openLocation(t->history[t->historyIndex], false);
}

void FinderWindow::goUp()
{
    auto* t = currentTab();
    if (!t)
    {
        return;
    }
    QDir dir(t->path);
    if (dir.cdUp())
    {
        openLocation(dir.absolutePath());
    }
}

void FinderWindow::goToFolderDialog()
{
    bool ok = false;
    const QString text = QInputDialog::getText(
        this,
        QStringLiteral("Go to Folder"),
        QStringLiteral("Enter a folder path:"),
        QLineEdit::Normal,
        currentTab() ? currentTab()->path : QDir::homePath(),
        &ok);
    if (!ok || text.trimmed().isEmpty())
    {
        return;
    }
    QString target = text.trimmed();
    if (target.startsWith(QLatin1Char('~')))
    {
        target = QDir::homePath() + target.mid(1);
    }
    openLocation(target);
}

void FinderWindow::setViewMode(ViewMode mode)
{
    m_defaultViewMode = mode;
    if (auto* t = currentTab())
    {
        t->viewMode = mode;
    }
    m_viewStack->setCurrentIndex(static_cast<int>(mode));
    m_toolbar->iconModeBtn->setChecked(mode == ViewIcons);
    m_toolbar->listModeBtn->setChecked(mode == ViewList);
    m_toolbar->colModeBtn->setChecked(mode == ViewColumns);
    m_toolbar->galleryModeBtn->setChecked(mode == ViewGallery);
    m_toolbar->setActiveViewMode(mode);
    m_actViewIcons->setChecked(mode == ViewIcons);
    m_actViewList->setChecked(mode == ViewList);
    m_actViewColumns->setChecked(mode == ViewColumns);
    if (m_actViewGallery) m_actViewGallery->setChecked(mode == ViewGallery);
    m_iconSizeSlider->setVisible(mode == ViewIcons);
    m_model->setThumbnailsEnabled((mode == ViewIcons || mode == ViewGallery) && m_showThumbnails);

    if (auto* t = currentTab())
    {
        if (isVirtualLocation(t->path))
        {
            if (mode == ViewColumns) m_viewStack->setCurrentWidget(m_iconView);
            if (t->path == QLatin1String("recents:///")) m_model->loadRecents();
            else if (t->path == QLatin1String("utilities:///")) m_model->loadApplications(true);
            else m_model->loadApplications(false);
        }
        else if (mode == ViewColumns)
        {
            m_columnView->navigateTo(t->path, m_showHidden);
        }
        else
        {
            m_model->loadDirectory(t->path, m_showHidden);
        }
    }
    saveWindowPrefs();
}

void FinderWindow::setShowHidden(bool show)
{
    m_showHidden = show;
    if (m_actShowHidden->isChecked() != show)
    {
        m_actShowHidden->setChecked(show);
    }
    if (auto* t = currentTab())
    {
        if (t->viewMode == ViewColumns)
        {
            m_columnView->setShowHidden(show);
        }
        else
        {
            m_model->loadDirectory(t->path, show);
        }
    }
    saveWindowPrefs();
}

void FinderWindow::setSort(int column, Qt::SortOrder order, bool foldersFirst)
{
    m_sortColumn = column;
    m_sortOrder = order;
    m_foldersFirst = foldersFirst;
    m_model->setSort(column, order, foldersFirst);
    m_columnView->setSort(column, order, foldersFirst);
    m_listView->header()->setSortIndicator(column, order);
}

void FinderWindow::updateToolbarState()
{
    const auto* t = currentTab();
    if (!t)
    {
        return;
    }
    m_toolbar->backBtn->setEnabled(t->historyIndex > 0);
    m_toolbar->fwdBtn->setEnabled(t->historyIndex + 1 < t->history.size());

    QString label = sanitizeDisplayName(QFileInfo(t->path).fileName());
    if (t->path == QLatin1String("/"))
    {
        label = QStringLiteral("Macintosh HD");
    }
    else if (t->path == trashFilesDir())
    {
        label = QStringLiteral("Trash");
    }
    else if (t->path == QLatin1String("recents:///"))
    {
        label = QStringLiteral("Recents");
    }
    else if (t->path == QLatin1String("applications:///"))
    {
        label = QStringLiteral("Applications");
    }
    else if (t->path == QLatin1String("utilities:///"))
    {
        label = QStringLiteral("Utilities");
    }
    else if (label.isEmpty())
    {
        label = t->path;
    }
    if (m_sidebar)
    {
        label = displayLabelForPath(t->path, label, m_sidebar->customLabels());
    }
    m_toolbar->titleLabel->setText(label);
    setWindowTitle(label);
    if (m_trashBanner)
    {
        m_trashBanner->setVisible(QDir::cleanPath(t->path) == trashFilesDir());
    }
    if (m_currentTabIndex >= 0 && m_currentTabIndex < m_tabBar->count())
    {
        m_tabBar->setTabText(m_currentTabIndex, label);
    }
}

void FinderWindow::updatePathBar(const QString& path)
{
    while (QLayoutItem* item = m_pathLayout->takeAt(0))
    {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    const QString cleaned = QDir::cleanPath(path);
    const QStringList parts = cleaned.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString running = QStringLiteral("/");

    auto addSeg = [this](const QString& label, const QString& fullPath, bool isLast) {
        auto* btn = new QToolButton(m_pathBar);
        const QString cleanLabel = sanitizeDisplayName(label);
        btn->setText(btn->fontMetrics().elidedText(cleanLabel, Qt::ElideMiddle, 140));
        btn->setToolTip(cleanLabel);
        btn->setAutoRaise(true);
        btn->setStyleSheet(QStringLiteral(
                               "QToolButton { color: %1; border: none; background: transparent; "
                               "font-size: 11px; padding: 1px 4px; font-weight: %2; } "
                               "QToolButton:hover { color: %3; }")
                               .arg(isLast ? m_theme.textColor.name(QColor::HexArgb)
                                           : m_theme.mutedText.name(QColor::HexArgb),
                                    isLast ? QStringLiteral("600") : QStringLiteral("400"),
                                    m_theme.accent.name(QColor::HexArgb)));
        connect(btn, &QToolButton::clicked, this, [this, fullPath]() { openLocation(fullPath); });
        m_pathLayout->addWidget(btn);
    };

    const int maxVisible = 6;
    const int startIdx = qMax(0, static_cast<int>(parts.size()) - maxVisible);
    const QString rootLabel = m_sidebar
        ? displayLabelForPath(QStringLiteral("/"), QStringLiteral("Macintosh HD"), m_sidebar->customLabels())
        : QStringLiteral("Macintosh HD");
    addSeg(rootLabel, QStringLiteral("/"), parts.isEmpty());
    if (startIdx > 0)
    {
        auto* sep = new QLabel(QStringLiteral("› …"), m_pathBar);
        sep->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexArgb)));
        m_pathLayout->addWidget(sep);
        for (int i = 0; i < startIdx; ++i)
        {
            running = QDir::cleanPath(running + QLatin1Char('/') + parts[i]);
        }
    }
    for (int i = startIdx; i < parts.size(); ++i)
    {
        auto* sep = new QLabel(QStringLiteral("›"), m_pathBar);
        sep->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(m_theme.mutedText.name(QColor::HexArgb)));
        m_pathLayout->addWidget(sep);
        running = QDir::cleanPath(running + QLatin1Char('/') + parts[i]);
        const QString segLabel = m_sidebar
            ? displayLabelForPath(running, parts[i], m_sidebar->customLabels())
            : parts[i];
        addSeg(segLabel, running, i == parts.size() - 1);
    }
    m_pathLayout->addStretch(1);
}

void FinderWindow::updateStatusBar(int itemCount, qint64 freeBytes, const QString& errorMessage)
{
    m_lastItemCount = itemCount;
    m_lastFreeBytes = freeBytes;
    if (!errorMessage.isEmpty())
    {
        m_errorBanner->setText(errorMessage);
        m_errorBanner->show();
    }
    else
    {
        m_errorBanner->hide();
    }

    const QString countText = (itemCount == 1)
        ? QStringLiteral("1 item")
        : QStringLiteral("%1 items").arg(itemCount);
    if (freeBytes >= 0)
    {
        m_statusLabel->setText(QStringLiteral("%1, %2 available").arg(countText, formatByteSize(freeBytes)));
    }
    else
    {
        m_statusLabel->setText(countText);
    }
}

void FinderWindow::showContextMenu(const QPoint& globalPos, const QVector<FinderEntry>& entries)
{
    QMenu menu(this);
    const QString fallbackDir = currentTab() ? currentTab()->path : QDir::homePath();
    const bool inTrash = isInTrash();

    if (!entries.isEmpty())
    {
        const FinderEntry& first = entries.first();
        const QString singleLabel = first.displayName;
        const QString countLabel = (entries.size() == 1)
            ? QStringLiteral("“%1”").arg(singleLabel)
            : QStringLiteral("%1 Items").arg(entries.size());

        connect(menu.addAction(QStringLiteral("Open")), &QAction::triggered, this, [this, first]() {
            handleEntryActivated(first);
        });
        if (entries.size() == 1 && !first.isDir && !isUntrustedDesktopFile(first.fullPath))
        {
            QMenu* openWithMenu = menu.addMenu(QStringLiteral("Open With"));
            const QString filePath = first.fullPath;
            connect(openWithMenu, &QMenu::aboutToShow, openWithMenu, [this, openWithMenu, filePath]() {
                if (!openWithMenu->isEmpty())
                {
                    return;
                }
                QMimeDatabase db;
                const QString mime = db.mimeTypeForFile(QFileInfo(filePath).fileName(), QMimeDatabase::MatchExtension).name();
                const QVector<AppHandler> handlers = findDesktopHandlersForMime(mime);
                if (handlers.isEmpty())
                {
                    QAction* none = openWithMenu->addAction(QStringLiteral("No applications found"));
                    none->setEnabled(false);
                    return;
                }
                for (const AppHandler& h : handlers)
                {
                    connect(openWithMenu->addAction(h.name), &QAction::triggered, this,
                            [this, dp = h.desktopPath, filePath]() {
                                openWithDesktopFile(dp, filePath);
                            });
                }
            });
        }
        if (first.isDir)
        {
            connect(menu.addAction(QStringLiteral("Open in New Tab")), &QAction::triggered, this, [this, p = first.fullPath]() {
                openNewTab(p);
            });
        }
        menu.addSeparator();
        if (inTrash)
        {
            connect(menu.addAction(QStringLiteral("Put Back")), &QAction::triggered, this, &FinderWindow::putBackSelected);
            connect(menu.addAction(QStringLiteral("Delete Immediately...")), &QAction::triggered, this, &FinderWindow::deleteImmediatelySelected);
            menu.addSeparator();
            connect(menu.addAction(QStringLiteral("Get Info")), &QAction::triggered, this, &FinderWindow::showGetInfo);
            connect(menu.addAction(QStringLiteral("Quick Look")), &QAction::triggered, this, &FinderWindow::toggleQuickLook);
        }
        else
        {
            connect(menu.addAction(QStringLiteral("Move to Trash")), &QAction::triggered, this, &FinderWindow::moveSelectedToTrash);
            connect(menu.addAction(QStringLiteral("Move to…")), &QAction::triggered, this, &FinderWindow::moveSelectedToDialog);
            menu.addSeparator();
            connect(menu.addAction(QStringLiteral("Get Info")), &QAction::triggered, this, &FinderWindow::showGetInfo);
            if (entries.size() == 1)
            {
                connect(menu.addAction(QStringLiteral("Rename")), &QAction::triggered, this, &FinderWindow::renameSelected);
            }
            connect(menu.addAction(QStringLiteral("Compress %1").arg(countLabel)), &QAction::triggered, this, &FinderWindow::compressSelected);
            if (entries.size() == 1 && isSupportedArchivePath(first.fullPath))
            {
                connect(menu.addAction(QStringLiteral("Extract Here")), &QAction::triggered, this, &FinderWindow::extractSelected);
            }
            connect(menu.addAction(QStringLiteral("Duplicate")), &QAction::triggered, this, &FinderWindow::duplicateSelected);
            connect(menu.addAction(QStringLiteral("Make Alias")), &QAction::triggered, this, &FinderWindow::makeAliasSelected);
            connect(menu.addAction(entries.size() == 1
                                       ? QStringLiteral("Quick Look “%1”").arg(singleLabel)
                                       : QStringLiteral("Quick Look")),
                    &QAction::triggered, this, &FinderWindow::toggleQuickLook);
            menu.addSeparator();
            connect(menu.addAction(QStringLiteral("Copy %1").arg(countLabel)), &QAction::triggered, this, &FinderWindow::copySelectedFiles);
            connect(menu.addAction(QStringLiteral("Copy Path")), &QAction::triggered, this, &FinderWindow::copySelectedPaths);
            menu.addSeparator();

            // Color tag dot row
            const QMap<QString, QStringList> allTags = loadAllTags(finderTagsJsonPath());
            QStringList activeTags;
            if (!entries.isEmpty())
            {
                activeTags = tagsForPath(entries.first().fullPath, allTags);
                for (int i = 1; i < entries.size(); ++i)
                {
                    const QStringList other = tagsForPath(entries[i].fullPath, allTags);
                    for (int j = activeTags.size() - 1; j >= 0; --j)
                    {
                        if (!other.contains(activeTags[j], Qt::CaseInsensitive))
                        {
                            activeTags.removeAt(j);
                        }
                    }
                }
            }
            auto* tagRowAct = new QWidgetAction(&menu);
            auto* tagRow = new FinderTagRowWidget(activeTags, m_theme, resolveFavoriteTagDefs(finderTagsJsonPath()), &menu);
            tagRowAct->setDefaultWidget(tagRow);
            connect(tagRow, &FinderTagRowWidget::tagClicked, this, [this, &menu](const QString& tagName) {
                menu.close();
                toggleTagOnSelected(tagName);
            });
            menu.addAction(tagRowAct);
            connect(menu.addAction(QStringLiteral("Tags…")), &QAction::triggered, this, &FinderWindow::editTagsDialog);

            if (entries.size() == 1 && !first.isDir && !first.isSymlink)
            {
                menu.addSeparator();
                QMenu* qaMenu = menu.addMenu(QStringLiteral("Quick Actions"));
                const PreviewKind pk = classifyPreviewPath(first.fullPath, false, false);
                const QString fp = first.fullPath;
                if (pk == PreviewKind::Image)
                {
                    connect(qaMenu->addAction(QStringLiteral("Rotate Left")), &QAction::triggered, this, [this, fp]() {
                        runQuickAction(QStringLiteral("Rotating image…"), [fp](QString* err) {
                            return rotateImageFileSafe(fp, -90, err);
                        });
                    });
                    connect(qaMenu->addAction(QStringLiteral("Rotate Right")), &QAction::triggered, this, [this, fp]() {
                        runQuickAction(QStringLiteral("Rotating image…"), [fp](QString* err) {
                            return rotateImageFileSafe(fp, 90, err);
                        });
                    });
                    qaMenu->addSeparator();
                    for (const QPair<QString, QString>& fmt : QVector<QPair<QString, QString>>{
                             {QStringLiteral("Convert to PNG"), QStringLiteral("png")},
                             {QStringLiteral("Convert to JPEG"), QStringLiteral("jpg")},
                             {QStringLiteral("Convert to WebP"), QStringLiteral("webp")},
                         })
                    {
                        connect(qaMenu->addAction(fmt.first), &QAction::triggered, this, [this, fp, ext = fmt.second]() {
                            runQuickAction(QStringLiteral("Converting image…"), [fp, ext](QString* err) {
                                QString created;
                                return convertImageFileSafe(fp, ext, &created, err);
                            });
                        });
                    }
                    qaMenu->addSeparator();
                }
                else if (pk == PreviewKind::Video)
                {
                    connect(qaMenu->addAction(QStringLiteral("Duplicate as MP4")), &QAction::triggered, this, [this, fp]() {
                        runQuickAction(QStringLiteral("Converting video to MP4…"), [fp](QString* err) {
                            QString created;
                            return convertVideoToMp4Safe(fp, &created, err);
                        });
                    });
                    connect(qaMenu->addAction(QStringLiteral("Extract Audio (MP3)")), &QAction::triggered, this, [this, fp]() {
                        runQuickAction(QStringLiteral("Extracting audio…"), [fp](QString* err) {
                            QString created;
                            return extractAudioMp3Safe(fp, &created, err);
                        });
                    });
                    qaMenu->addSeparator();
                }
                connect(qaMenu->addAction(QStringLiteral("Show Checksums (SHA-256 / MD5)")), &QAction::triggered,
                        this, [this, fp]() { showChecksumsForFile(fp); });
            }
        }
        if (inTrash)
        {
            connect(menu.addAction(QStringLiteral("Copy Path")), &QAction::triggered, this, &FinderWindow::copySelectedPaths);
        }
        menu.addSeparator();
        const QString termDir = first.isDir ? first.fullPath : QFileInfo(first.fullPath).absolutePath();
        connect(menu.addAction(QStringLiteral("Open in Terminal")), &QAction::triggered, this, [this, termDir]() {
            openInTerminal(termDir);
        });
    }
    else
    {
        if (inTrash)
        {
            connect(menu.addAction(QStringLiteral("Empty Trash...")), &QAction::triggered, this, &FinderWindow::emptyTrash);
            menu.addSeparator();
        }
        else if (!isVirtualLocation(fallbackDir))
        {
            connect(menu.addAction(QStringLiteral("New Folder")), &QAction::triggered, this, &FinderWindow::createNewFolder);
            const QMimeData* clip = QApplication::clipboard()->mimeData();
            if (clip && (clip->hasImage() || (clip->hasText() && !clip->text().isEmpty())))
            {
                connect(menu.addAction(QStringLiteral("New File from Clipboard")), &QAction::triggered, this, &FinderWindow::createFileFromClipboard);
            }
            if (clip && clip->hasUrls())
            {
                connect(menu.addAction(QStringLiteral("Paste Item")), &QAction::triggered, this, [this]() { pasteFiles(false); });
                connect(menu.addAction(QStringLiteral("Move Item Here")), &QAction::triggered, this, [this]() { pasteFiles(true); });
            }
            menu.addSeparator();
        }
        connect(menu.addAction(QStringLiteral("Get Info")), &QAction::triggered, this, &FinderWindow::showGetInfo);
        connect(menu.addAction(QStringLiteral("Show View Options…")), &QAction::triggered, this, &FinderWindow::showViewOptionsDialog);
        connect(menu.addAction(QStringLiteral("Refresh")), &QAction::triggered, this, &FinderWindow::refreshCurrent);
        menu.addSeparator();
        if (!isVirtualLocation(fallbackDir))
        {
            connect(menu.addAction(QStringLiteral("Copy Folder Path")), &QAction::triggered, this, [fallbackDir]() {
                QApplication::clipboard()->setText(fallbackDir);
            });
            connect(menu.addAction(QStringLiteral("Open in Terminal")), &QAction::triggered, this, [this, fallbackDir]() {
                openInTerminal(fallbackDir);
            });
        }
    }

    menu.exec(globalPos);
}

void FinderWindow::handleEntryActivated(const FinderEntry& entry)
{
    if (entry.isDir)
    {
        if (m_openFoldersInNewWindow)
        {
            auto* win = new FinderWindow(m_themeEngine, entry.fullPath, nullptr, m_configPath);
            win->setAttribute(Qt::WA_DeleteOnClose);
            win->show();
            return;
        }
        openLocation(entry.fullPath);
    }
    else
    {
        openEntrySafely(entry, this);
    }
}

void FinderWindow::openInTerminal(const QString& dirPath)
{
    const QString cleaned = QDir::cleanPath(dirPath);
    QProcess proc;
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    if (!QStandardPaths::findExecutable(QStringLiteral("konsole")).isEmpty())
    {
        proc.setProgram(QStringLiteral("konsole"));
        proc.setArguments({QStringLiteral("--workdir"), cleaned});
        proc.startDetached();
    }
    else if (!QStandardPaths::findExecutable(QStringLiteral("foot")).isEmpty())
    {
        proc.setProgram(QStringLiteral("foot"));
        proc.setArguments({QStringLiteral("-D"), cleaned});
        proc.startDetached();
    }
}

void FinderWindow::refreshCurrent()
{
    if (auto* t = currentTab())
    {
        if (t->viewMode == ViewColumns) m_columnView->refreshAll();
        else m_model->refresh();
    }
}

void FinderWindow::copySelectedPaths()
{
    const auto sel = currentSelection();
    QStringList paths;
    for (const FinderEntry& e : sel)
    {
        paths.append(e.fullPath);
    }
    if (paths.isEmpty() && currentTab())
    {
        paths.append(currentTab()->path);
    }
    QApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
}

bool FinderWindow::isInTrash() const
{
    const auto* t = currentTab();
    return t && QDir::cleanPath(t->path) == trashFilesDir();
}

QStringList FinderWindow::selectedPaths() const
{
    QStringList out;
    for (const FinderEntry& e : currentSelection())
    {
        if (!e.fullPath.isEmpty() && !out.contains(e.fullPath))
        {
            out.append(e.fullPath);
        }
    }
    return out;
}

void FinderWindow::copySelectedFiles()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
    {
        return;
    }
    auto* mime = new QMimeData();
    QList<QUrl> urls;
    for (const QString& p : paths)
    {
        urls.append(QUrl::fromLocalFile(p));
    }
    mime->setUrls(urls);
    mime->setText(paths.join(QLatin1Char('\n')));
    QApplication::clipboard()->setMimeData(mime);
}

void FinderWindow::pasteFiles(bool move)
{
    const auto* t = currentTab();
    if (!t || isInTrash())
    {
        return;
    }
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasUrls())
    {
        return;
    }
    QStringList srcs;
    for (const QUrl& u : mime->urls())
    {
        if (u.isLocalFile())
        {
            const QString local = QDir::cleanPath(u.toLocalFile());
            if (!local.isEmpty() && !srcs.contains(local))
            {
                srcs.append(local);
            }
        }
    }
    if (srcs.isEmpty())
    {
        return;
    }
    runFileOp(move ? FinderOpKind::Move : FinderOpKind::Copy, srcs, t->path);
}

void FinderWindow::createNewFolder()
{
    const auto* t = currentTab();
    if (!t || isInTrash() || isVirtualLocation(t->path))
    {
        return;
    }
    QString created;
    QString err;
    if (!createNewFolderSafe(t->path, &created, &err))
    {
        QMessageBox::warning(this, QStringLiteral("New Folder"), err);
        return;
    }
    m_undoStack.push({FinderUndoKind::NewFolder, QStringLiteral("New Folder"), {{created, QString()}}});
    updateUndoRedoActions();
    refreshCurrent();
    QTimer::singleShot(150, this, [this, created]() {
        const int row = m_model->rowForPath(created);
        if (row >= 0)
        {
            const QModelIndex idx = m_model->index(row, FinderDirModel::ColName);
            if (m_viewStack->currentWidget() == m_iconView)
            {
                m_iconView->setCurrentIndex(idx);
                m_iconView->editSelected();
            }
            else if (m_viewStack->currentWidget() == m_listView)
            {
                m_listView->setCurrentIndex(idx);
                m_listView->editSelected();
            }
            else if (m_viewStack->currentWidget() == m_galleryView)
            {
                m_galleryView->editSelected();
            }
        }
    });
}

void FinderWindow::createNewFolderWithSelection()
{
    const auto* t = currentTab();
    const QStringList selPaths = selectedPaths();
    if (!t || selPaths.isEmpty() || isInTrash() || isVirtualLocation(t->path))
    {
        return;
    }
    QString created;
    QString err;
    if (!createNewFolderSafe(t->path, &created, &err))
    {
        QMessageBox::warning(this, QStringLiteral("New Folder with Selection"), err);
        return;
    }
    QVector<QPair<QString, QString>> movedPairs;
    for (const QString& src : selPaths)
    {
        const QString dst = QDir(created).filePath(QFileInfo(src).fileName());
        if (moveEntrySafe(src, dst, nullptr, {}, &err))
        {
            movedPairs.append({src, dst});
        }
    }
    if (!movedPairs.isEmpty())
    {
        m_undoStack.push({FinderUndoKind::Move, QStringLiteral("New Folder with Selection"), movedPairs});
        updateUndoRedoActions();
    }
    refreshCurrent();
}

void FinderWindow::renameSelected()
{
    const auto sel = currentSelection();
    if (sel.isEmpty() || isInTrash() || (currentTab() && isVirtualLocation(currentTab()->path)))
    {
        return;
    }
    if (sel.size() > 1)
    {
        QStringList paths;
        for (const FinderEntry& e : sel) paths.append(e.fullPath);
        FinderBatchRenameDialog dlg(paths, m_theme, this);
        if (dlg.exec() == QDialog::Accepted)
        {
            const auto plan = dlg.acceptedPlan();
            QVector<QPair<QString, QString>> donePairs;
            for (const auto& step : plan)
            {
                QString newPath;
                QString err;
                if (!renameEntrySafe(step.first, step.second, &newPath, &err))
                {
                    QMessageBox::warning(this, QStringLiteral("Rename Items"), err);
                    break;
                }
                updateTagPathOnRename(finderTagsJsonPath(), step.first, newPath);
                donePairs.append({step.first, newPath});
            }
            if (!donePairs.isEmpty())
            {
                m_undoStack.push({FinderUndoKind::BatchRename, QStringLiteral("Rename Items"), donePairs});
                updateUndoRedoActions();
            }
            refreshCurrent();
        }
        return;
    }
    bool started = false;
    if (m_viewStack->currentWidget() == m_iconView)
    {
        started = m_iconView->editSelected();
    }
    else if (m_viewStack->currentWidget() == m_listView)
    {
        started = m_listView->editSelected();
    }
    else if (m_viewStack->currentWidget() == m_columnView)
    {
        started = m_columnView->editSelected();
    }
    else if (m_viewStack->currentWidget() == m_galleryView)
    {
        started = m_galleryView->editSelected();
    }
    if (started)
    {
        return;
    }
    const FinderEntry& entry = sel.first();
    bool ok = false;
    const QString newName = QInputDialog::getText(
        this,
        QStringLiteral("Rename"),
        QStringLiteral("New name for “%1”:").arg(entry.displayName),
        QLineEdit::Normal,
        entry.name,
        &ok);
    if (!ok || newName.isEmpty() || newName == entry.name)
    {
        return;
    }
    QString newPath;
    QString err;
    if (!renameEntrySafe(entry.fullPath, newName, &newPath, &err))
    {
        QMessageBox::warning(this, QStringLiteral("Rename"), err);
        return;
    }
    m_undoStack.push({FinderUndoKind::Rename, QStringLiteral("Rename"), {{entry.fullPath, newPath}}});
    updateUndoRedoActions();
    refreshCurrent();
}

void FinderWindow::showViewOptionsDialog()
{
    const auto* t = currentTab();
    if (!t) return;
    if (!m_viewOptionsDialog)
    {
        m_viewOptionsDialog = new FinderViewOptionsDialog(m_theme, this);
        connect(m_viewOptionsDialog, &FinderViewOptionsDialog::optionsChanged, this,
                [this](const QString&, const FinderFolderViewOptions& opts) {
                    applyFolderViewOptions(opts);
                });
        connect(m_viewOptionsDialog, &FinderViewOptionsDialog::useAsDefaultsRequested, this,
                [this](const FinderFolderViewOptions& opts) {
                    applyFolderViewOptions(opts);
                    m_defaultViewMode = static_cast<ViewMode>(qBound(0, opts.viewMode, 3));
                    m_showExtensions = opts.showExtensions;
                    m_showThumbnails = opts.showThumbnails;
                    saveWindowPrefs();
                });
    }
    FinderFolderViewOptions cur;
    cur.viewMode = static_cast<int>(t->viewMode);
    cur.sortColumn = m_sortColumn;
    cur.sortOrder = m_sortOrder;
    cur.iconSize = m_iconSizeSlider ? m_iconSizeSlider->value() : 64;
    if (m_iconView)
    {
        cur.gridSpacing = m_iconView->gridSpacing();
        cur.textSize = m_iconView->textSize();
        cur.labelPosition = m_iconView->isLabelRight() ? QStringLiteral("right") : QStringLiteral("bottom");
        cur.showItemInfo = m_iconView->showItemInfo();
    }
    cur.showExtensions = m_showExtensions;
    cur.useRelativeDates = m_model->useRelativeDates();
    cur.showThumbnails = m_showThumbnails;
    cur.foldersFirst = m_foldersFirst;
    loadFolderViewOptions(finderFolderViewsJsonPath(), t->path, cur);
    m_viewOptionsDialog->applyTheme(m_theme);
    m_viewOptionsDialog->setFolder(t->path, cur);
    m_viewOptionsDialog->show();
    m_viewOptionsDialog->raise();
}

void FinderWindow::applyFolderViewOptions(const FinderFolderViewOptions& opts)
{
    m_sortColumn = opts.sortColumn;
    m_sortOrder = opts.sortOrder;
    m_foldersFirst = opts.foldersFirst;
    m_showExtensions = opts.showExtensions;
    m_showThumbnails = opts.showThumbnails;
    m_model->setShowExtensions(opts.showExtensions);
    m_model->setUseRelativeDates(opts.useRelativeDates);
    m_model->setThumbnailsEnabled(opts.showThumbnails);
    m_model->setSort(opts.sortColumn, opts.sortOrder, opts.foldersFirst);
    m_columnView->setShowExtensions(opts.showExtensions);
    m_columnView->setUseRelativeDates(opts.useRelativeDates);
    m_columnView->setSort(opts.sortColumn, opts.sortOrder, opts.foldersFirst);
    if (m_iconView)
    {
        m_iconView->setGridIconSize(opts.iconSize);
        m_iconView->setGridSpacing(opts.gridSpacing);
        m_iconView->setTextSize(opts.textSize);
        m_iconView->setLabelPosition(opts.labelPosition == QLatin1String("right"));
        m_iconView->setShowItemInfo(opts.showItemInfo);
    }
    if (m_iconSizeSlider)
    {
        m_iconSizeSlider->blockSignals(true);
        m_iconSizeSlider->setValue(opts.iconSize);
        m_iconSizeSlider->blockSignals(false);
    }
    if (auto* t = currentTab())
    {
        const ViewMode nextMode = static_cast<ViewMode>(qBound(0, opts.viewMode, 3));
        if (t->viewMode != nextMode && !isVirtualLocation(t->path))
        {
            setViewMode(nextMode);
        }
    }
}

void FinderWindow::showConnectToServerDialog()
{
    FinderConnectDialog dlg(m_theme, this);
    connect(&dlg, &FinderConnectDialog::serverMounted, this, [this](const QString& mountPath) {
        openLocation(mountPath);
    });
    dlg.exec();
}

void FinderWindow::updateUndoRedoActions()
{
    if (m_actUndo)
    {
        m_actUndo->setEnabled(m_undoStack.canUndo());
        m_actUndo->setText(m_undoStack.undoLabel());
    }
    if (m_actRedo)
    {
        m_actRedo->setEnabled(m_undoStack.canRedo());
        m_actRedo->setText(m_undoStack.redoLabel());
    }
}

void FinderWindow::performUndo()
{
    QString err;
    if (!m_undoStack.applyUndo(&err))
    {
        if (!err.isEmpty()) QMessageBox::warning(this, QStringLiteral("Undo"), err);
    }
    updateUndoRedoActions();
    refreshCurrent();
}

void FinderWindow::performRedo()
{
    QString err;
    if (!m_undoStack.applyRedo(&err))
    {
        if (!err.isEmpty()) QMessageBox::warning(this, QStringLiteral("Redo"), err);
    }
    updateUndoRedoActions();
    refreshCurrent();
}

void FinderWindow::makeAliasSelected()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || isInTrash())
    {
        return;
    }
    for (const QString& p : paths)
    {
        QString created;
        QString err;
        if (!createAliasSafe(p, &created, &err))
        {
            QMessageBox::warning(this, QStringLiteral("Make Alias"), err);
            break;
        }
    }
    refreshCurrent();
}

void FinderWindow::openWithDesktopFile(const QString& desktopPath, const QString& filePath)
{
    if (!desktopPath.startsWith(QLatin1Char('/')) || !filePath.startsWith(QLatin1Char('/')) ||
        isUntrustedDesktopFile(desktopPath) || isUntrustedDesktopFile(filePath))
    {
        return;
    }
    QProcess proc;
    proc.setProgram(QStringLiteral("gio"));
    proc.setArguments({QStringLiteral("launch"), desktopPath, filePath});
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    proc.startDetached();
}

void FinderWindow::duplicateSelected()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || isInTrash())
    {
        return;
    }
    runFileOp(FinderOpKind::Duplicate, paths, QString());
}

void FinderWindow::moveSelectedToTrash()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
    {
        return;
    }
    if (isInTrash())
    {
        deleteImmediatelySelected();
        return;
    }
    handleMoveToTrash(paths);
}

void FinderWindow::putBackSelected()
{
    if (!isInTrash())
    {
        return;
    }
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
    {
        return;
    }
    runFileOp(FinderOpKind::PutBack, paths, QString());
}

void FinderWindow::deleteImmediatelySelected()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
    {
        return;
    }
    if (m_confirmDeleteImmediately)
    {
        const QString prompt = (paths.size() == 1)
            ? QStringLiteral("Delete “%1” permanently? This cannot be undone.")
                  .arg(sanitizeDisplayName(QFileInfo(paths.first()).fileName()))
            : QStringLiteral("Delete %1 items permanently? This cannot be undone.").arg(paths.size());
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setTextFormat(Qt::PlainText);
        box.setWindowTitle(QStringLiteral("Delete Immediately"));
        box.setText(prompt);
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() != QMessageBox::Yes)
        {
            return;
        }
    }
    runFileOp(FinderOpKind::DeleteImmediately, paths, QString());
}

void FinderWindow::emptyTrash()
{
    if (m_confirmEmptyTrash)
    {
        if (QMessageBox::warning(this, QStringLiteral("Empty Trash"),
                                 QStringLiteral("Permanently erase the items in the Trash? This cannot be undone."),
                                 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        {
            return;
        }
    }
    runFileOp(FinderOpKind::EmptyTrash, {}, QString());
}

void FinderWindow::compressSelected()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || isInTrash())
    {
        return;
    }
    runFileOp(FinderOpKind::CompressZip, paths, QString());
}

void FinderWindow::extractSelected()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || isInTrash())
    {
        return;
    }
    QStringList archives;
    for (const QString& p : paths)
    {
        if (isSupportedArchivePath(p))
        {
            archives.append(p);
        }
    }
    if (!archives.isEmpty())
    {
        runFileOp(FinderOpKind::ExtractArchive, archives, QString());
    }
}

void FinderWindow::handleFilesDropped(const QStringList& sourcePaths, const QString& targetDir, bool isMove)
{
    if (sourcePaths.isEmpty() || targetDir.isEmpty())
    {
        return;
    }
    if (QDir::cleanPath(targetDir) == trashFilesDir())
    {
        handleMoveToTrash(sourcePaths);
        return;
    }
    runFileOp(isMove ? FinderOpKind::Move : FinderOpKind::Copy, sourcePaths, targetDir);
}

void FinderWindow::handleMoveToTrash(const QStringList& sourcePaths)
{
    if (sourcePaths.isEmpty())
    {
        return;
    }
    runFileOp(FinderOpKind::MoveToTrash, sourcePaths, QString());
}

void FinderWindow::runFileOp(FinderOpKind kind, const QStringList& sources, const QString& destDir)
{
    auto* runner = new FinderOpRunner(kind, sources, destDir, this);
    connect(runner, &FinderOpRunner::finished, this, [this, kind, sources, destDir](bool ok, const QString& errorMessage) {
        if (ok && kind == FinderOpKind::MoveToTrash)
        {
            QVector<QPair<QString, QString>> pairs;
            for (const QString& s : sources) pairs.append({s, QString()});
            if (!pairs.isEmpty())
            {
                m_undoStack.push({FinderUndoKind::Trash, QStringLiteral("Move to Trash"), pairs});
                updateUndoRedoActions();
            }
            QProcess::startDetached(QStringLiteral("mavernix-sound"), {QStringLiteral("file-trash")});
        }
        else if (ok && kind == FinderOpKind::Move && !destDir.isEmpty())
        {
            QVector<QPair<QString, QString>> pairs;
            for (const QString& s : sources)
            {
                const QString dst = QDir(destDir).filePath(QFileInfo(s).fileName());
                if (pathExistsNoFollow(dst)) pairs.append({s, dst});
            }
            if (!pairs.isEmpty())
            {
                m_undoStack.push({FinderUndoKind::Move, QStringLiteral("Move"), pairs});
                updateUndoRedoActions();
            }
        }
        if (!ok && !errorMessage.isEmpty() &&
            !errorMessage.contains(QLatin1String("cancelled"), Qt::CaseInsensitive) &&
            !errorMessage.contains(QLatin1String("stopped"), Qt::CaseInsensitive))
        {
            QMessageBox::warning(this, QStringLiteral("Finder"), errorMessage);
        }
        refreshCurrent();
    });
    runner->start();
}

void FinderWindow::toggleQuickLook()
{
    if (m_quickLook && m_quickLook->isVisible())
    {
        m_quickLook->hide();
        return;
    }
    const auto sel = currentSelection();
    if (sel.isEmpty())
    {
        return;
    }
    const auto* t = currentTab();
    QVector<FinderEntry> siblings;
    if (t && t->viewMode == ViewColumns && !m_model->isRecursiveSearchActive())
    {
        siblings = m_columnView->currentColumnEntries();
    }
    else
    {
        const int n = m_model->rowCount();
        siblings.reserve(n);
        for (int i = 0; i < n; ++i)
        {
            siblings.push_back(m_model->entryAt(i));
        }
    }
    int idx = 0;
    const QString targetPath = sel.first().fullPath;
    for (int i = 0; i < siblings.size(); ++i)
    {
        if (siblings[i].fullPath == targetPath)
        {
            idx = i;
            break;
        }
    }
    if (siblings.isEmpty())
    {
        siblings = sel;
        idx = 0;
    }

    if (!m_quickLook)
    {
        m_quickLook = new FinderQuickLookDialog(this);
        m_quickLook->applyTheme(m_theme);
        connect(m_quickLook, &FinderQuickLookDialog::openEntryRequested, this, &FinderWindow::handleEntryActivated);
    }
    m_quickLook->showEntries(siblings, idx);
}

void FinderWindow::showGetInfo()
{
    QString targetPath;
    const auto sel = currentSelection();
    if (!sel.isEmpty())
    {
        targetPath = sel.first().fullPath;
    }
    else if (const auto* t = currentTab())
    {
        targetPath = t->path;
    }
    if (!targetPath.isEmpty())
    {
        showGetInfoForPath(targetPath);
    }
}

void FinderWindow::showGetInfoForPath(const QString& path)
{
    if (path.isEmpty())
    {
        return;
    }
    auto* dlg = new FinderInfoDialog(path, this);
    dlg->applyTheme(m_theme);
    connect(dlg, &FinderInfoDialog::entryRenamed, this, [this](const QString&, const QString&) {
        refreshCurrent();
    });
    connect(dlg, &FinderInfoDialog::labelChanged, this, [this](const QString&, const QString&) {
        if (m_sidebar) m_sidebar->reloadCustomLabels();
        updateToolbarState();
        if (const auto* t = currentTab()) updatePathBar(t->path);
    });
    connect(dlg, &FinderInfoDialog::tagsChanged, this, [this](const QString&) {
        m_model->reloadTags();
        if (m_columnView) m_columnView->notifyIconsChanged();
    });
    m_infoDialogs.append(dlg);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void FinderWindow::openTagView(const QString& tagName)
{
    if (tagName.isEmpty())
    {
        return;
    }
    const bool isAll = (tagName == QLatin1String("__ALL__"));
    const QString label = isAll ? QStringLiteral("All Tags") : tagName;
    m_sidebar->setActiveTag(tagName);
    if (const auto* t = currentTab(); t && t->viewMode == ViewColumns)
    {
        m_viewStack->setCurrentWidget(m_listView);
    }
    m_toolbar->titleLabel->setText(label);
    setWindowTitle(label);
    if (m_currentTabIndex >= 0 && m_currentTabIndex < m_tabBar->count())
    {
        m_tabBar->setTabText(m_currentTabIndex, label);
    }
    const QStringList paths = isAll
        ? allTaggedPaths(finderTagsJsonPath())
        : pathsForTag(finderTagsJsonPath(), tagName);
    m_model->loadTaggedEntries(label, paths);
}

void FinderWindow::moveSelectedToDialog()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || isInTrash())
    {
        return;
    }
    const QString startDir = currentTab() ? currentTab()->path : QDir::homePath();
    const QString dest = QFileDialog::getExistingDirectory(this, QStringLiteral("Move to…"), startDir);
    if (dest.isEmpty())
    {
        return;
    }
    runFileOp(FinderOpKind::Move, paths, dest);
}

void FinderWindow::createFileFromClipboard()
{
    const auto* t = currentTab();
    if (!t || isInTrash())
    {
        return;
    }
    QString created;
    QString err;
    if (!createFileFromClipboardSafe(t->path, QApplication::clipboard()->mimeData(), &created, &err))
    {
        QMessageBox::warning(this, QStringLiteral("New File from Clipboard"), err);
        return;
    }
    refreshCurrent();
}

void FinderWindow::toggleTagOnSelected(const QString& tagName)
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
    {
        return;
    }
    toggleTagForPaths(finderTagsJsonPath(), paths, tagName);
    if (m_sidebar)
    {
        m_sidebar->reloadFromPrefs();
    }
    if (!m_model->activeTag().isEmpty())
    {
        openTagView(m_model->activeTag() == QLatin1String("All Tags") ? QStringLiteral("__ALL__") : m_model->activeTag());
    }
    else if (m_viewStack->currentWidget() == m_columnView)
    {
        m_columnView->refreshAll();
    }
    else
    {
        m_model->reloadTags();
    }
}

void FinderWindow::editTagsDialog()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
    {
        return;
    }
    const QMap<QString, QStringList> allTags = loadAllTags(finderTagsJsonPath());
    const QStringList firstTags = tagsForPath(paths.first(), allTags);
    const QVector<FinderTagDef> defs = loadTagDefinitions(finderTagsJsonPath());

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Tags"));
    dlg.setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; }")
                          .arg(m_theme.windowBg.name(QColor::HexArgb),
                               m_theme.textColor.name(QColor::HexArgb)));
    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(6);

    QVector<QPair<QString, QCheckBox*>> boxes;
    for (const FinderTagDef& def : defs)
    {
        auto* cb = new QCheckBox(def.name, &dlg);
        cb->setChecked(firstTags.contains(def.name, Qt::CaseInsensitive));
        const QColor labelCol = def.hasColor ? def.color : m_theme.textColor;
        cb->setStyleSheet(QStringLiteral("QCheckBox { color: %1; font-weight: 600; }")
                              .arg(labelCol.name(QColor::HexRgb)));
        lay->addWidget(cb);
        boxes.append({def.name, cb});
    }
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() != QDialog::Accepted)
    {
        return;
    }
    QStringList chosen;
    for (const auto& pair : boxes)
    {
        if (pair.second->isChecked())
        {
            chosen.append(pair.first);
        }
    }
    for (const QString& p : paths)
    {
        setTagsForPath(finderTagsJsonPath(), p, chosen);
    }
    if (m_sidebar)
    {
        m_sidebar->reloadFromPrefs();
    }
    if (!m_model->activeTag().isEmpty())
    {
        openTagView(m_model->activeTag() == QLatin1String("All Tags") ? QStringLiteral("__ALL__") : m_model->activeTag());
    }
    else if (m_viewStack->currentWidget() == m_columnView)
    {
        m_columnView->refreshAll();
    }
    else
    {
        m_model->reloadTags();
    }
}

void FinderWindow::runQuickAction(const QString& label, std::function<bool(QString* errOut)> work)
{
    m_statusLabel->setText(label);
    QPointer<FinderWindow> self(this);
    class QuickActionTask : public QRunnable
    {
      public:
        QuickActionTask(QPointer<FinderWindow> w, std::function<bool(QString*)> fn)
            : m_win(std::move(w)), m_fn(std::move(fn))
        {
            setAutoDelete(true);
        }
        void run() override
        {
            QString err;
            const bool ok = m_fn(&err);
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                QMetaObject::invokeMethod(
                    app,
                    [w = m_win, ok, err]() {
                        if (!w) return;
                        if (!ok && !err.isEmpty())
                        {
                            QMessageBox box(w.data());
                            box.setIcon(QMessageBox::Warning);
                            box.setTextFormat(Qt::PlainText);
                            box.setWindowTitle(QStringLiteral("Quick Action"));
                            box.setText(err);
                            box.exec();
                        }
                        w->refreshCurrent();
                    },
                    Qt::QueuedConnection);
            }
        }

      private:
        QPointer<FinderWindow> m_win;
        std::function<bool(QString*)> m_fn;
    };
    QThreadPool::globalInstance()->start(new QuickActionTask(self, std::move(work)));
}

void FinderWindow::showChecksumsForFile(const QString& path)
{
    auto* dlg = new FinderChecksumDialog(path, this);
    dlg->applyTheme(m_theme);
    m_checksumDialogs.append(dlg);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void FinderWindow::showPreferences()
{
    if (m_prefsDialog)
    {
        m_prefsDialog->show();
        m_prefsDialog->raise();
        m_prefsDialog->activateWindow();
        return;
    }
    auto* dlg = new FinderPrefsDialog(this, m_configPath, finderTagsJsonPath());
    dlg->applyTheme(m_theme);
    connect(dlg, &FinderPrefsDialog::preferencesChanged, this, &FinderWindow::applyPreferencesFromDisk);
    m_prefsDialog = dlg;
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void FinderWindow::applyPreferencesFromDisk()
{
    const FinderWindowPrefs prefs = loadFinderWindowPrefs(m_configPath);
    const bool hiddenChanged = (m_showHidden != prefs.showHidden);
    m_foldersFirst = prefs.foldersFirst;
    m_showThumbnails = prefs.showThumbnails;
    m_showExtensions = prefs.showExtensions;
    m_warnExtensionChange = prefs.warnExtensionChange;
    m_openFoldersInNewWindow = prefs.openFoldersInNewWindow;
    m_searchRecursive = prefs.defaultSearchRecursive;
    m_confirmEmptyTrash = prefs.confirmEmptyTrash;
    m_confirmDeleteImmediately = prefs.confirmDeleteImmediately;
    m_defaultViewMode = static_cast<ViewMode>(qBound(0, prefs.viewMode, 2));

    m_scopeHereBtn->setChecked(!m_searchRecursive);
    m_scopeSubBtn->setChecked(m_searchRecursive);
    m_model->setThumbnailsEnabled(activeViewMode() == ViewIcons && m_showThumbnails);
    m_model->setShowExtensions(m_showExtensions);
    m_model->setWarnExtensionChange(m_warnExtensionChange);
    m_columnView->setShowExtensions(m_showExtensions);
    m_columnView->setWarnExtensionChange(m_warnExtensionChange);
    m_model->setSort(m_sortColumn, m_sortOrder, m_foldersFirst);
    m_columnView->setSort(m_sortColumn, m_sortOrder, m_foldersFirst);

    if (m_sidebar)
    {
        m_sidebar->reloadFromPrefs();
    }
    if (hiddenChanged)
    {
        m_showHidden = prefs.showHidden;
        m_actShowHidden->blockSignals(true);
        m_actShowHidden->setChecked(m_showHidden);
        m_actShowHidden->blockSignals(false);
        if (const auto* t = currentTab())
        {
            if (t->viewMode == ViewColumns) m_columnView->setShowHidden(m_showHidden);
            else m_model->loadDirectory(t->path, m_showHidden);
        }
    }
    else if (!m_model->activeTag().isEmpty())
    {
        openTagView(m_model->activeTag() == QLatin1String("All Tags") ? QStringLiteral("__ALL__") : m_model->activeTag());
    }
    else
    {
        m_model->reloadTags();
    }
}

void FinderWindow::setSearchRecursive(bool recursive)
{
    m_searchRecursive = recursive;
    if (m_scopeHereBtn)
    {
        m_scopeHereBtn->setChecked(!recursive);
    }
    if (m_scopeSubBtn)
    {
        m_scopeSubBtn->setChecked(recursive);
    }
    const QString q = m_toolbar->searchEdit->text().trimmed();
    if (q.isEmpty())
    {
        return;
    }
    if (recursive)
    {
        runActiveSearch();
    }
    else
    {
        m_searchDebounce->stop();
        m_model->stopRecursiveSearch();
        if (m_scopeStatusLabel) m_scopeStatusLabel->clear();
        if (const auto* t = currentTab())
        {
            if (t->viewMode == ViewColumns)
            {
                m_viewStack->setCurrentWidget(m_columnView);
                m_columnView->setFilterText(q);
            }
            else
            {
                m_model->setFilterText(q);
                m_model->loadDirectory(t->path, m_showHidden);
            }
        }
    }
}

void FinderWindow::runActiveSearch()
{
    const auto* t = currentTab();
    const QString q = m_toolbar->searchEdit->text().trimmed();
    if (!t || q.isEmpty() || !m_searchRecursive)
    {
        return;
    }
    if (t->viewMode == ViewColumns)
    {
        m_viewStack->setCurrentWidget(m_listView);
    }
    if (m_scopeStatusLabel) m_scopeStatusLabel->setText(QStringLiteral("Searching…"));
    m_model->startRecursiveSearch(t->path, q, m_showHidden);
}

QVector<FinderEntry> FinderWindow::currentSelection() const
{
    const auto* t = currentTab();
    if (!t)
    {
        return {};
    }
    if (t->viewMode == ViewColumns && !m_model->isRecursiveSearchActive() && m_model->activeTag().isEmpty())
    {
        return m_columnView->selectedEntries();
    }
    if (t->viewMode == ViewGallery)
    {
        return m_galleryView->selectedEntries();
    }
    QAbstractItemView* view = (t->viewMode == ViewIcons)
        ? static_cast<QAbstractItemView*>(m_iconView)
        : static_cast<QAbstractItemView*>(m_listView);
    QVector<FinderEntry> out;
    if (!view->selectionModel())
    {
        return out;
    }
    for (const QModelIndex& idx : view->selectionModel()->selectedIndexes())
    {
        if (idx.column() == 0)
        {
            out.push_back(m_model->entryAt(idx.row()));
        }
    }
    return out;
}

FinderWindow::TabState* FinderWindow::currentTab()
{
    if (m_currentTabIndex < 0 || m_currentTabIndex >= m_tabs.size())
    {
        return nullptr;
    }
    return &m_tabs[m_currentTabIndex];
}

const FinderWindow::TabState* FinderWindow::currentTab() const
{
    if (m_currentTabIndex < 0 || m_currentTabIndex >= m_tabs.size())
    {
        return nullptr;
    }
    return &m_tabs[m_currentTabIndex];
}

FinderWindow::ViewMode FinderWindow::activeViewMode() const
{
    return currentTab() ? currentTab()->viewMode : m_defaultViewMode;
}

void FinderWindow::saveWindowPrefs()
{
    if (!m_readyToSave)
    {
        return;
    }
    // Re-read first so sidebar section-collapsed states stay intact.
    FinderWindowPrefs prefs = loadFinderWindowPrefs(m_configPath);
    prefs.width = width();
    prefs.height = height();
    prefs.viewMode = static_cast<int>(activeViewMode());
    prefs.iconSize = m_iconView ? m_iconView->gridIconSize() : 64;
    prefs.showPathBar = m_showPathBar;
    prefs.showStatusBar = m_showStatusBar;
    prefs.showSidebar = m_showSidebar;
    prefs.showHidden = m_showHidden;
    saveFinderWindowPrefs(m_configPath, prefs);
}

void FinderWindow::closeEvent(QCloseEvent* event)
{
    saveWindowPrefs();
    QMainWindow::closeEvent(event);
}
