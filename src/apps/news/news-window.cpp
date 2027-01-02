#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "news-window.hpp"
#include "window-state.hpp"

#include <QAction>
#include <QApplication>
#include <QAudioOutput>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMediaPlayer>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace
{

constexpr int kRoleKind = Qt::UserRole;

class SafeReaderBrowser : public QTextBrowser
{
  public:
    explicit SafeReaderBrowser(QWidget* parent = nullptr) : QTextBrowser(parent) {}

  protected:
    QVariant loadResource(int, const QUrl&) override { return QVariant(); }
};
constexpr int kRoleKey = Qt::UserRole + 1;
constexpr int kRoleIconId = Qt::UserRole + 2;
constexpr int kRoleColor = Qt::UserRole + 3;

constexpr int kItemHeader = 0;
constexpr int kItemToday = 1;
constexpr int kItemTopStories = 2;
constexpr int kItemAudio = 3;
constexpr int kItemSports = 4;
constexpr int kItemSaved = 5;
constexpr int kItemHistory = 6;
constexpr int kItemTopic = 7;
constexpr int kItemChannel = 8;

constexpr int kFeedPageSize = 24;

QString formatDurationMs(qint64 ms)
{
    if (ms < 0) ms = 0;
    const qint64 secs = ms / 1000;
    const qint64 hrs = secs / 3600;
    const qint64 mins = (secs % 3600) / 60;
    const qint64 rem = secs % 60;
    if (hrs > 0)
    {
        return QStringLiteral("%1:%2:%3").arg(hrs).arg(mins, 2, 10, QLatin1Char('0')).arg(rem, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(mins, 2, 10, QLatin1Char('0')).arg(rem, 2, 10, QLatin1Char('0'));
}

void clearLayout(QLayout* layout)
{
    if (!layout)
    {
        return;
    }
    while (QLayoutItem* item = layout->takeAt(0))
    {
        if (QWidget* w = item->widget())
        {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
            delete item;
        }
        else if (QLayout* sub = item->layout())
        {
            clearLayout(sub);
            delete sub; // QLayout inherits QLayoutItem (sub == item)
        }
        else
        {
            delete item;
        }
    }
}

QColor newsAccentForTheme(const FinderThemeSpec& spec)
{
    return spec.dark ? QColor(0xff, 0x37, 0x5f) : QColor(0xfa, 0x2d, 0x48);
}

QString monogramLetters(const QString& name)
{
    const QStringList parts = name.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty())
    {
        return QStringLiteral("N");
    }
    if (parts.size() >= 2)
    {
        return (parts[0].left(1) + parts[1].left(1)).toUpper();
    }
    return parts[0].left(2).toUpper();
}

QPixmap paintChannelBadge(const QString& name, const QColor& color, int sizePx = 18)
{
    const int dpr = 2;
    QPixmap pm(sizePx * dpr, sizePx * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor fill = color.isValid() ? color : QColor(0xfa, 0x2d, 0x48);
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(QRectF(0.5, 0.5, sizePx - 1.0, sizePx - 1.0), sizePx * 0.24, sizePx * 0.24);

    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(qMax(7, static_cast<int>(sizePx * 0.44)));
    p.setFont(f);
    p.setPen(fill.lightness() > 170 ? QColor(0x11, 0x11, 0x11) : Qt::white);
    p.drawText(QRectF(0, 0, sizePx, sizePx), Qt::AlignCenter, monogramLetters(name));
    return pm;
}

QPixmap paintNewsGlyph(const QString& id, const QColor& color, int sizePx = 18)
{
    const int dpr = 2;
    QPixmap pm(sizePx * dpr, sizePx * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = sizePx / 18.0;
    p.scale(s, s);

    if (id == QLatin1String("search"))
    {
        p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(2.8, 2.8, 8.8, 8.8));
        p.drawLine(QPointF(10.5, 10.5), QPointF(14.8, 14.8));
    }
    else if (id == QLatin1String("sidebar"))
    {
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(2.2, 3.2, 13.6, 11.6), 2.2, 2.2);
        p.drawLine(QPointF(6.5, 3.5), QPointF(6.5, 14.5));
        p.drawLine(QPointF(3.8, 6.2), QPointF(5.0, 6.2));
        p.drawLine(QPointF(3.8, 8.8), QPointF(5.0, 8.8));
    }
    else if (id == QLatin1String("today"))
    {
        // Stylized N news badge
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2.0, 2.0, 14.0, 14.0), 3.4, 3.4);
        p.setPen(QPen(Qt::white, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(6.0, 12.6), QPointF(6.0, 5.4));
        p.drawLine(QPointF(6.0, 5.4), QPointF(12.0, 12.6));
        p.drawLine(QPointF(12.0, 12.6), QPointF(12.0, 5.4));
    }
    else if (id == QLatin1String("top"))
    {
        // Newspaper / headline bars
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(2.2, 2.6, 13.6, 12.8), 2.2, 2.2);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(4.4, 4.9, 9.2, 3.6), 0.8, 0.8);
        p.drawRoundedRect(QRectF(4.4, 10.0, 5.0, 1.4), 0.6, 0.6);
        p.drawRoundedRect(QRectF(4.4, 12.4, 9.2, 1.4), 0.6, 0.6);
    }
    else if (id == QLatin1String("saved"))
    {
        QPainterPath bm;
        bm.moveTo(4.2, 2.5);
        bm.lineTo(13.8, 2.5);
        bm.lineTo(13.8, 15.5);
        bm.lineTo(9.0, 12.0);
        bm.lineTo(4.2, 15.5);
        bm.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(bm);
    }
    else if (id == QLatin1String("history"))
    {
        p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(2.6, 2.6, 12.8, 12.8));
        p.drawLine(QPointF(9.0, 5.2), QPointF(9.0, 9.2));
        p.drawLine(QPointF(9.0, 9.2), QPointF(12.2, 11.0));
    }
    else if (id == QLatin1String("World"))
    {
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(2.5, 2.5, 13.0, 13.0));
        p.drawEllipse(QRectF(6.0, 2.5, 6.0, 13.0));
        p.drawLine(QPointF(2.8, 9.0), QPointF(15.2, 9.0));
    }
    else if (id == QLatin1String("Technology"))
    {
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(4.8, 4.8, 8.4, 8.4), 1.6, 1.6);
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(7.0, 7.0, 4.0, 4.0), 0.7, 0.7);
        p.setPen(QPen(color, 1.3, Qt::SolidLine, Qt::RoundCap));
        for (qreal offset : {6.8, 9.0, 11.2})
        {
            p.drawLine(QPointF(offset, 2.5), QPointF(offset, 4.6));
            p.drawLine(QPointF(offset, 13.4), QPointF(offset, 15.5));
            p.drawLine(QPointF(2.5, offset), QPointF(4.6, offset));
            p.drawLine(QPointF(13.4, offset), QPointF(15.5, offset));
        }
    }
    else if (id == QLatin1String("Business"))
    {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2.2, 5.6, 13.6, 9.6), 2.0, 2.0);
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(6.2, 3.2, 5.6, 3.0), 1.0, 1.0);
    }
    else if (id == QLatin1String("Science"))
    {
        QPainterPath flask;
        flask.moveTo(7.2, 2.6);
        flask.lineTo(10.8, 2.6);
        flask.lineTo(10.8, 6.8);
        flask.lineTo(14.8, 14.2);
        flask.quadTo(15.1, 15.2, 13.8, 15.2);
        flask.lineTo(4.2, 15.2);
        flask.quadTo(2.9, 15.2, 3.2, 14.2);
        flask.lineTo(7.2, 6.8);
        flask.closeSubpath();
        p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor(color.red(), color.green(), color.blue(), 60));
        p.drawPath(flask);
    }
    else if (id == QLatin1String("Audio"))
    {
        // Headphones glyph
        p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(3.0, 2.8, 12.0, 12.0), 0, 180 * 16);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2.4, 8.8, 3.6, 6.2), 1.4, 1.4);
        p.drawRoundedRect(QRectF(12.0, 8.8, 3.6, 6.2), 1.4, 1.4);
    }
    else if (id == QLatin1String("Sports"))
    {
        p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor(color.red(), color.green(), color.blue(), 50));
        p.drawEllipse(QRectF(2.6, 2.6, 12.8, 12.8));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(-2.5, 4.5, 9.0, 9.0), -50 * 16, 100 * 16);
        p.drawArc(QRectF(11.5, 4.5, 9.0, 9.0), 130 * 16, 100 * 16);
        p.drawLine(QPointF(9.0, 2.8), QPointF(9.0, 15.2));
    }
    return pm;
}

QPixmap paintPlaceholderBanner(const QString& title, const QColor& baseColor, int w, int h,
    int radius, bool roundAllCorners)
{
    const int dpr = 2;
    QPixmap pm(qMax(1, w) * dpr, qMax(1, h) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    QPainterPath clip;
    if (roundAllCorners)
    {
        clip.addRoundedRect(QRectF(0, 0, w, h), radius, radius);
    }
    else
    {
        clip.moveTo(0, h);
        clip.lineTo(0, radius);
        clip.quadTo(0, 0, radius, 0);
        clip.lineTo(w - radius, 0);
        clip.quadTo(w, 0, w, radius);
        clip.lineTo(w, h);
        clip.closeSubpath();
    }
    p.setClipPath(clip);

    const QColor c1 = baseColor.isValid() ? baseColor.darker(115) : QColor(0x2c, 0x2c, 0x35);
    const QColor c2 = baseColor.isValid() ? baseColor.lighter(128) : QColor(0x4c, 0x4c, 0x58);
    QLinearGradient grad(0, 0, w, h);
    grad.setColorAt(0.0, c1);
    grad.setColorAt(1.0, c2);
    p.fillRect(QRectF(0, 0, w, h), grad);

    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(qBound(18, static_cast<int>(h * 0.28), 38));
    p.setFont(f);
    p.setPen(QColor(255, 255, 255, 190));
    p.drawText(QRectF(12, 8, w - 24, h - 16), Qt::AlignCenter, monogramLetters(title));
    return pm;
}

class ElidedLabel : public QLabel
{
  public:
    explicit ElidedLabel(const QString& text, QWidget* parent = nullptr) : QLabel(text, parent)
    {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
        setToolTip(text);
    }

    QSize minimumSizeHint() const override
    {
        return QSize(0, fontMetrics().height() + 2);
    }

    QSize sizeHint() const override
    {
        return QSize(qMin(220, fontMetrics().horizontalAdvance(text()) + 2), fontMetrics().height() + 2);
    }

  protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter p(this);
        p.setPen(palette().color(foregroundRole()));
        p.setFont(font());
        const QRect r = contentsRect();
        const QString elided = fontMetrics().elidedText(text(), Qt::ElideRight, qMax(0, r.width()));
        p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, elided);
    }
};

class WrappedCardLabel : public QLabel
{
  public:
    explicit WrappedCardLabel(const QString& text, QWidget* parent = nullptr) : QLabel(text, parent)
    {
        setTextFormat(Qt::PlainText);
        setWordWrap(true);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
    }

    QSize minimumSizeHint() const override
    {
        return QSize(0, fontMetrics().lineSpacing());
    }
};

class StoryCardFrame : public QFrame
{
  public:
    StoryCardFrame(std::function<void()> onClick,
        std::function<void(const QPoint&)> onContextMenu,
        QWidget* parent = nullptr)
        : QFrame(parent), m_onClick(std::move(onClick)), m_onContextMenu(std::move(onContextMenu))
    {
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
    }

  protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_onClick)
        {
            m_onClick();
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton && m_onContextMenu)
        {
            m_onContextMenu(event->globalPosition().toPoint());
            event->accept();
            return;
        }
        QFrame::mousePressEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent* event) override
    {
        if (m_onContextMenu)
        {
            m_onContextMenu(event->globalPos());
            event->accept();
            return;
        }
        QFrame::contextMenuEvent(event);
    }

  private:
    std::function<void()> m_onClick;
    std::function<void(const QPoint&)> m_onContextMenu;
};

QString cardStyleSheet(const FinderThemeSpec& theme, const QString& objectName, int radius)
{
    const bool isGlass = (theme.era == FinderEra::LiquidGlass);
    const QColor bg = theme.dark ? QColor(255, 255, 255, isGlass ? 20 : 14)
                                 : (isGlass ? QColor(255, 255, 255, 232) : theme.windowBg.lighter(103));
    const QColor bgHover = theme.dark ? QColor(255, 255, 255, isGlass ? 28 : 22)
                                      : (isGlass ? QColor(255, 255, 255, 248) : theme.windowBg.lighter(106));
    const QColor border = theme.dark ? QColor(255, 255, 255, isGlass ? 26 : 22)
                                     : QColor(0, 0, 0, isGlass ? 18 : 28);
    return QStringLiteral(
               "QFrame#%1 { background-color: %2; border: 1px solid %3; border-radius: %4px; }"
               "QFrame#%1:hover { background-color: %5; }")
        .arg(objectName, finderCssColor(bg), finderCssColor(border))
        .arg(radius)
        .arg(finderCssColor(bgHover));
}

} // namespace

NewsWindow::NewsWindow(NewsBackend::NewsStore* store, const QString& initialView,
    const QString& initialQuery, QWidget* parent)
    : QMainWindow(parent), m_store(store), m_themeEngine(this)
{
    setWindowTitle(QStringLiteral("News"));
    setMinimumSize(820, 560);
    MavernixWindowState::restoreAndAttachWindowState(this, QStringLiteral("mavernix-news"), QSize(1180, 780));

    m_theme = m_themeEngine.spec();
    m_lastGridCols = activeGridColumns();

    m_searchDebounce = new QTimer(this);
    m_searchDebounce->setSingleShot(true);
    m_searchDebounce->setInterval(250);
    connect(m_searchDebounce, &QTimer::timeout, this, [this]() {
        const QString q = m_searchEdit->text().trimmed();
        m_activeSearchQuery = q;
        if (q.isEmpty())
        {
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == ViewKind::Search)
            {
                navigateTo({ViewKind::Today, QString()}, true);
            }
            return;
        }
        navigateTo({ViewKind::Search, q}, true);
    });

    m_resizeDebounce = new QTimer(this);
    m_resizeDebounce->setSingleShot(true);
    m_resizeDebounce->setInterval(120);
    connect(m_resizeDebounce, &QTimer::timeout, this, [this]() {
        if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == ViewKind::Reader)
        {
            syncReaderBrowserHeight();
            return;
        }
        const int cols = activeGridColumns();
        if (cols != m_lastGridCols)
        {
            m_lastGridCols = cols;
            rebuildFeedView();
        }
    });

    buildUi();
    buildMenuBar();
    wireStoreSignals();
    rebuildSidebar();
    applyTheme(m_theme);
    connect(&m_themeEngine, &FinderThemeEngine::themeChanged, this, &NewsWindow::applyTheme);

    // Honor optional CLI launch argument.
    const QString viewLower = initialView.trimmed().toLower();
    if (viewLower == QLatin1String("top"))
    {
        navigateTo({ViewKind::TopStories, QString()}, true);
    }
    else if (viewLower == QLatin1String("audio"))
    {
        navigateTo({ViewKind::Audio, QString()}, true);
    }
    else if (viewLower == QLatin1String("sports"))
    {
        navigateTo({ViewKind::Sports, QString()}, true);
    }
    else if (viewLower == QLatin1String("saved"))
    {
        navigateTo({ViewKind::Saved, QString()}, true);
    }
    else if (viewLower == QLatin1String("history"))
    {
        navigateTo({ViewKind::History, QString()}, true);
    }
    else if (viewLower == QLatin1String("search") && !initialQuery.trimmed().isEmpty())
    {
        m_searchEdit->setText(initialQuery.trimmed());
        m_activeSearchQuery = initialQuery.trimmed();
        navigateTo({ViewKind::Search, m_activeSearchQuery}, true);
    }
    else
    {
        navigateTo({ViewKind::Today, QString()}, true);
    }

    if (m_store)
    {
        m_autoRefreshTimer = new QTimer(this);
        m_autoRefreshTimer->setInterval(15 * 60 * 1000);
        connect(m_autoRefreshTimer, &QTimer::timeout, this, [this]() {
            if (m_store && !m_store->isRefreshing())
            {
                m_store->refreshAll();
            }
        });
        m_autoRefreshTimer->start();

        QTimer::singleShot(150, this, [this]() {
            if (m_store && !m_store->isRefreshing())
            {
                m_store->refreshAll();
            }
        });
    }
}

void NewsWindow::buildMenuBar()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    AppMenuBuilder::addAppMenu(bar, this, {
        QStringLiteral("News"),
        QStringLiteral("News — Open RSS/Atom news aggregator with Reader Mode and Audio briefings on Mavernix."),
        m_theme.era,
        [this]() { openRegionsSourcesDialog(); },
        {},
        QString(),
    });

    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    auto* refreshAct = fileMenu->addAction(QStringLiteral("Refresh"));
    refreshAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    connect(refreshAct, &QAction::triggered, this, [this]() {
        if (m_store && !m_store->isRefreshing())
        {
            m_store->refreshAll();
        }
    });
    fileMenu->addAction(QStringLiteral("Regions & Sources…"), this, [this]() { openRegionsSourcesDialog(); });
    fileMenu->addAction(QStringLiteral("Notifications…"), this, &NewsWindow::openNotificationsDialog);
    fileMenu->addSeparator();
    auto* closeAct = fileMenu->addAction(QStringLiteral("Close Window"));
    closeAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+W")));
    connect(closeAct, &QAction::triggered, this, &QWidget::close);

    auto* editMenu = bar->addMenu(QStringLiteral("&Edit"));
    auto* findAct = editMenu->addAction(QStringLiteral("Find…"));
    findAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+F")));
    connect(findAct, &QAction::triggered, this, [this]() {
        if (!m_sidebarVisible) toggleSidebar();
        if (m_searchEdit)
        {
            m_searchEdit->setFocus();
            m_searchEdit->selectAll();
        }
    });

    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    auto* toggleAct = viewMenu->addAction(QStringLiteral("Toggle Sidebar"));
    toggleAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+S")));
    connect(toggleAct, &QAction::triggered, this, &NewsWindow::toggleSidebar);
    viewMenu->addSeparator();
    viewMenu->addAction(QStringLiteral("Back"), this, [this]() { stepHistory(-1); });
    viewMenu->addAction(QStringLiteral("Forward"), this, [this]() { stepHistory(1); });

    auto* winMenu = bar->addMenu(QStringLiteral("&Window"));
    winMenu->addAction(QStringLiteral("Minimize"), QKeySequence(QStringLiteral("Ctrl+M")), this, &QWidget::showMinimized);

    AppMenuBuilder::addHelpMenu(bar, this, QStringLiteral("News"),
                                QStringLiteral("Use Cmd+R to refresh stories, Cmd+F to search, and Opt+Cmd+S to toggle the sidebar."));
}

void NewsWindow::buildUi()
{
    auto* central = new QWidget(this);
    setCentralWidget(central);
    auto* rootH = new QHBoxLayout(central);
    rootH->setContentsMargins(0, 0, 0, 0);
    rootH->setSpacing(0);

    // --- Collapsible Left Sidebar ---
    m_sidebarCard = new QFrame(central);
    m_sidebarCard->setObjectName(QStringLiteral("newsSidebar"));
    m_sidebarCard->setFixedWidth(232);
    auto* sbLay = new QVBoxLayout(m_sidebarCard);
    sbLay->setContentsMargins(10, 12, 10, 10);
    sbLay->setSpacing(8);

    auto* trafficRow = new QWidget(m_sidebarCard);
    trafficRow->setObjectName(QStringLiteral("unifiedSidebarTrafficRow"));
    auto* trLay = new QHBoxLayout(trafficRow);
    trLay->setContentsMargins(0, 0, 0, 0);
    auto* newsLights = new UnifiedChrome::TrafficLightsWidget(trafficRow);
    newsLights->setObjectName(QStringLiteral("unifiedSidebarTrafficLights"));
    trLay->addWidget(newsLights);
    trLay->addStretch(1);
    trafficRow->setVisible(false);
    sbLay->addWidget(trafficRow);
    new UnifiedChrome::UnifiedTitleDragFilter(trafficRow, this);

    // Editorial masthead header inside sidebar
    auto* brandRow = new QHBoxLayout();
    brandRow->setContentsMargins(4, 0, 4, 2);
    auto* brandLabel = new QLabel(QStringLiteral("News"), m_sidebarCard);
    QFont bf = brandLabel->font();
    bf.setBold(true);
    bf.setPixelSize(17);
    brandLabel->setFont(bf);
    brandRow->addWidget(brandLabel);
    brandRow->addStretch(1);
    auto* dateBadge = new QLabel(QDate::currentDate().toString(QStringLiteral("MMM d")).toUpper(), m_sidebarCard);
    QFont df = dateBadge->font();
    df.setBold(true);
    df.setPixelSize(11);
    dateBadge->setFont(df);
    dateBadge->setObjectName(QStringLiteral("newsDateBadge"));
    brandRow->addWidget(dateBadge);
    sbLay->addLayout(brandRow);

    m_searchEdit = new QLineEdit(m_sidebarCard);
    m_searchEdit->setObjectName(QStringLiteral("newsSearch"));
    m_searchEdit->setPlaceholderText(QStringLiteral("Search stories\u2026"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchIconAction = m_searchEdit->addAction(QIcon(), QLineEdit::LeadingPosition);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() { m_searchDebounce->start(); });
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() {
        m_searchDebounce->stop();
        const QString q = m_searchEdit->text().trimmed();
        m_activeSearchQuery = q;
        if (!q.isEmpty())
        {
            navigateTo({ViewKind::Search, q}, true);
        }
    });
    sbLay->addWidget(m_searchEdit);

    m_sidebarList = new QListWidget(m_sidebarCard);
    m_sidebarList->setObjectName(QStringLiteral("newsSidebarList"));
    m_sidebarList->setFrameShape(QFrame::NoFrame);
    m_sidebarList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sidebarList->setFocusPolicy(Qt::NoFocus);
    m_sidebarList->setIconSize(QSize(18, 18));
    connect(m_sidebarList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const int kind = item->data(kRoleKind).toInt();
        const QString key = item->data(kRoleKey).toString();
        if (kind == kItemToday) navigateTo({ViewKind::Today, QString()});
        else if (kind == kItemTopStories) navigateTo({ViewKind::TopStories, QString()});
        else if (kind == kItemAudio) navigateTo({ViewKind::Audio, QString()});
        else if (kind == kItemSports) navigateTo({ViewKind::Sports, QString()});
        else if (kind == kItemSaved) navigateTo({ViewKind::Saved, QString()});
        else if (kind == kItemHistory) navigateTo({ViewKind::History, QString()});
        else if (kind == kItemTopic) navigateTo({ViewKind::Topic, key});
        else if (kind == kItemChannel) navigateTo({ViewKind::Channel, key});
    });
    sbLay->addWidget(m_sidebarList, 1);

    m_sidebarSourcesBtn = new QPushButton(QStringLiteral("Regions && Sources\u2026"), m_sidebarCard);
    m_sidebarSourcesBtn->setCursor(Qt::PointingHandCursor);
    connect(m_sidebarSourcesBtn, &QPushButton::clicked, this, [this]() { openRegionsSourcesDialog(0); });
    sbLay->addWidget(m_sidebarSourcesBtn);

    m_sidebarStatus = new QLabel(QStringLiteral("Ready"), m_sidebarCard);
    m_sidebarStatus->setWordWrap(true);
    sbLay->addWidget(m_sidebarStatus);

    rootH->addWidget(m_sidebarCard);

    // --- Right Column (Toolbar + Error Card + Stack) ---
    auto* rightCol = new QWidget(central);
    rightCol->setObjectName(QStringLiteral("newsRightCol"));
    auto* rightV = new QVBoxLayout(rightCol);
    rightV->setContentsMargins(0, 0, 0, 0);
    rightV->setSpacing(0);

    m_toolbar = new QWidget(rightCol);
    m_toolbar->setObjectName(QStringLiteral("newsToolbar"));
    m_toolbar->setFixedHeight(48);
    new UnifiedChrome::UnifiedTitleDragFilter(m_toolbar, this);
    auto* tbLay = new QHBoxLayout(m_toolbar);
    tbLay->setContentsMargins(14, 6, 16, 6);
    tbLay->setSpacing(8);

    auto* newsTbLights = new UnifiedChrome::TrafficLightsWidget(m_toolbar);
    newsTbLights->setObjectName(QStringLiteral("unifiedToolbarTrafficLights"));
    tbLay->addWidget(newsTbLights);

    m_sidebarToggleBtn = new QPushButton(m_toolbar);
    m_sidebarToggleBtn->setFixedSize(30, 28);
    m_sidebarToggleBtn->setToolTip(QStringLiteral("Toggle Sidebar (Ctrl+Alt+S)"));
    m_sidebarToggleBtn->setCursor(Qt::PointingHandCursor);
    connect(m_sidebarToggleBtn, &QPushButton::clicked, this, &NewsWindow::toggleSidebar);
    tbLay->addWidget(m_sidebarToggleBtn);

    m_backBtn = new QPushButton(QStringLiteral("\u2039"), m_toolbar);
    m_backBtn->setFixedSize(28, 28);
    m_backBtn->setToolTip(QStringLiteral("Back"));
    connect(m_backBtn, &QPushButton::clicked, this, [this]() { stepHistory(-1); });
    tbLay->addWidget(m_backBtn);

    m_fwdBtn = new QPushButton(QStringLiteral("\u203A"), m_toolbar);
    m_fwdBtn->setFixedSize(28, 28);
    m_fwdBtn->setToolTip(QStringLiteral("Forward"));
    connect(m_fwdBtn, &QPushButton::clicked, this, [this]() { stepHistory(1); });
    tbLay->addWidget(m_fwdBtn);

    m_toolbarTitle = new QLabel(QStringLiteral("Today"), m_toolbar);
    m_toolbarTitle->setTextFormat(Qt::PlainText);
    QFont ttf = m_toolbarTitle->font();
    ttf.setBold(true);
    ttf.setPixelSize(15);
    m_toolbarTitle->setFont(ttf);
    tbLay->addWidget(m_toolbarTitle);
    tbLay->addStretch(1);

    m_notifyBtn = new QPushButton(QStringLiteral("Notifications\u2026"), m_toolbar);
    m_notifyBtn->setCursor(Qt::PointingHandCursor);
    connect(m_notifyBtn, &QPushButton::clicked, this, &NewsWindow::openNotificationsDialog);
    tbLay->addWidget(m_notifyBtn);

    m_sourcesBtn = new QPushButton(QStringLiteral("Regions && Sources\u2026"), m_toolbar);
    m_sourcesBtn->setCursor(Qt::PointingHandCursor);
    connect(m_sourcesBtn, &QPushButton::clicked, this, [this]() { openRegionsSourcesDialog(0); });
    tbLay->addWidget(m_sourcesBtn);

    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), m_toolbar);
    m_refreshBtn->setCursor(Qt::PointingHandCursor);
    connect(m_refreshBtn, &QPushButton::clicked, this, [this]() {
        if (m_store && !m_store->isRefreshing())
        {
            m_store->refreshAll();
        }
    });
    tbLay->addWidget(m_refreshBtn);

    rightV->addWidget(m_toolbar);

    // Prominent Auto-Expanded Fault-Finding Error Card
    auto* bannerWrap = new QWidget(rightCol);
    auto* bannerLay = new QVBoxLayout(bannerWrap);
    bannerLay->setContentsMargins(16, 10, 16, 0);
    bannerLay->setSpacing(0);

    m_errorCard = new QFrame(bannerWrap);
    m_errorCard->setObjectName(QStringLiteral("newsErrorCard"));
    auto* errLay = new QVBoxLayout(m_errorCard);
    errLay->setContentsMargins(14, 12, 14, 12);
    errLay->setSpacing(6);

    m_errorTitle = new QLabel(m_errorCard);
    m_errorTitle->setWordWrap(true);
    QFont ef = m_errorTitle->font();
    ef.setBold(true);
    m_errorTitle->setFont(ef);
    m_errorTitle->setStyleSheet(QStringLiteral("color: #ff3b30; background: transparent; border: none;"));
    errLay->addWidget(m_errorTitle);

    m_errorOutput = new QPlainTextEdit(m_errorCard);
    m_errorOutput->setReadOnly(true);
    m_errorOutput->setMinimumHeight(88);
    m_errorOutput->setMaximumHeight(180);
    m_errorOutput->setFont(QFont(QStringLiteral("monospace"), 9));
    errLay->addWidget(m_errorOutput);

    auto* errBtns = new QHBoxLayout();
    auto* copyBtn = new QPushButton(QStringLiteral("Copy Error Report"), m_errorCard);
    m_copyErrorBtn = copyBtn;
    connect(copyBtn, &QPushButton::clicked, this, &NewsWindow::copyErrorsToClipboard);
    errBtns->addWidget(copyBtn);

    auto* retryBtn = new QPushButton(QStringLiteral("Retry Failed"), m_errorCard);
    connect(retryBtn, &QPushButton::clicked, this, [this]() {
        if (m_store)
        {
            m_store->retryFailed();
        }
    });
    errBtns->addWidget(retryBtn);
    errBtns->addStretch(1);

    auto* dismissBtn = new QPushButton(QStringLiteral("Dismiss"), m_errorCard);
    connect(dismissBtn, &QPushButton::clicked, this, &NewsWindow::hideErrorBanner);
    errBtns->addWidget(dismissBtn);
    errLay->addLayout(errBtns);
    m_errorCard->setVisible(false);
    bannerLay->addWidget(m_errorCard);
    rightV->addWidget(bannerWrap);

    // --- Stacked Pages (0 = Feed Grid, 1 = Reader View) ---
    m_stack = new QStackedWidget(rightCol);

    m_feedScroll = new QScrollArea(m_stack);
    m_feedScroll->setFrameShape(QFrame::NoFrame);
    m_feedScroll->setWidgetResizable(true);
    m_feedScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* feedHost = new QWidget(m_feedScroll);
    feedHost->setObjectName(QStringLiteral("newsPageHost"));
    m_feedLayout = new QVBoxLayout(feedHost);
    m_feedLayout->setContentsMargins(20, 14, 20, 28);
    m_feedLayout->setSpacing(14);
    m_feedScroll->setWidget(feedHost);
    m_stack->addWidget(m_feedScroll);

    // Built-in Typography-First Reader Page
    m_readerPage = new QWidget(m_stack);
    m_readerPage->setObjectName(QStringLiteral("newsReaderPage"));
    auto* readerRootV = new QVBoxLayout(m_readerPage);
    readerRootV->setContentsMargins(0, 0, 0, 0);
    readerRootV->setSpacing(0);

    m_readerBar = new QWidget(m_readerPage);
    m_readerBar->setObjectName(QStringLiteral("newsReaderBar"));
    m_readerBar->setFixedHeight(44);
    auto* rbLay = new QHBoxLayout(m_readerBar);
    rbLay->setContentsMargins(16, 6, 16, 6);
    rbLay->setSpacing(8);

    auto* backFeedBtn = new QPushButton(QStringLiteral("\u2190 Back"), m_readerBar);
    backFeedBtn->setCursor(Qt::PointingHandCursor);
    connect(backFeedBtn, &QPushButton::clicked, this, [this]() {
        if (m_historyIndex > 0) stepHistory(-1);
        else navigateTo({ViewKind::Today, QString()}, true);
    });
    rbLay->addWidget(backFeedBtn);

    m_readerBarPublisher = new QLabel(m_readerBar);
    m_readerBarPublisher->setTextFormat(Qt::PlainText);
    QFont pf = m_readerBarPublisher->font();
    pf.setBold(true);
    m_readerBarPublisher->setFont(pf);
    rbLay->addWidget(m_readerBarPublisher);
    rbLay->addStretch(1);

    auto* fontSmallerBtn = new QPushButton(QStringLiteral("Aa\u2212"), m_readerBar);
    fontSmallerBtn->setFixedWidth(44);
    connect(fontSmallerBtn, &QPushButton::clicked, this, [this]() {
        if (!m_store) return;
        const auto& st = m_store->state();
        m_store->setReaderPrefs(st.readerFontSize - 1, st.readerSerif, st.readerTheme);
        applyReaderAppearance();
    });
    rbLay->addWidget(fontSmallerBtn);

    auto* fontLargerBtn = new QPushButton(QStringLiteral("Aa+"), m_readerBar);
    fontLargerBtn->setFixedWidth(44);
    connect(fontLargerBtn, &QPushButton::clicked, this, [this]() {
        if (!m_store) return;
        const auto& st = m_store->state();
        m_store->setReaderPrefs(st.readerFontSize + 1, st.readerSerif, st.readerTheme);
        applyReaderAppearance();
    });
    rbLay->addWidget(fontLargerBtn);

    m_readerSerifBtn = new QPushButton(QStringLiteral("Serif"), m_readerBar);
    m_readerSerifBtn->setCheckable(true);
    connect(m_readerSerifBtn, &QPushButton::clicked, this, [this](bool on) {
        if (!m_store) return;
        const auto& st = m_store->state();
        m_store->setReaderPrefs(st.readerFontSize, on, st.readerTheme);
        m_readerSerifBtn->setText(on ? QStringLiteral("Serif") : QStringLiteral("Sans"));
        applyReaderAppearance();
    });
    rbLay->addWidget(m_readerSerifBtn);

    m_readerThemeCombo = new QComboBox(m_readerBar);
    m_readerThemeCombo->addItem(QStringLiteral("Auto"), QStringLiteral("auto"));
    m_readerThemeCombo->addItem(QStringLiteral("Light"), QStringLiteral("light"));
    m_readerThemeCombo->addItem(QStringLiteral("Sepia"), QStringLiteral("sepia"));
    m_readerThemeCombo->addItem(QStringLiteral("Dark"), QStringLiteral("dark"));
    connect(m_readerThemeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (!m_store) return;
        const QString th = m_readerThemeCombo->itemData(idx).toString();
        const auto& st = m_store->state();
        m_store->setReaderPrefs(st.readerFontSize, st.readerSerif, th);
        applyReaderAppearance();
    });
    rbLay->addWidget(m_readerThemeCombo);

    m_readerSaveBtn = new QPushButton(QStringLiteral("Save Offline"), m_readerBar);
    m_readerSaveBtn->setCheckable(true);
    connect(m_readerSaveBtn, &QPushButton::clicked, this, [this]() {
        if (m_hasReaderArticle) toggleSaveStory(m_readerArticle);
    });
    rbLay->addWidget(m_readerSaveBtn);

    auto* copyLinkBtn = new QPushButton(QStringLiteral("Copy Link"), m_readerBar);
    connect(copyLinkBtn, &QPushButton::clicked, this, [this]() {
        if (m_hasReaderArticle) copyTextToClipboard(m_readerArticle.link);
    });
    rbLay->addWidget(copyLinkBtn);

    auto* openBrowserBtn = new QPushButton(QStringLiteral("Open in Browser"), m_readerBar);
    openBrowserBtn->setObjectName(QStringLiteral("newsPrimaryBtn"));
    connect(openBrowserBtn, &QPushButton::clicked, this, [this]() {
        if (m_hasReaderArticle) openUrlSafely(m_readerArticle.link);
    });
    rbLay->addWidget(openBrowserBtn);

    readerRootV->addWidget(m_readerBar);

    m_readerScroll = new QScrollArea(m_readerPage);
    m_readerScroll->setFrameShape(QFrame::NoFrame);
    m_readerScroll->setWidgetResizable(true);
    m_readerScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_readerCanvas = new QWidget(m_readerScroll);
    m_readerCanvas->setObjectName(QStringLiteral("newsReaderCanvas"));
    auto* canvasH = new QHBoxLayout(m_readerCanvas);
    canvasH->setContentsMargins(24, 24, 24, 48);
    canvasH->addStretch(1);

    auto* colWidget = new QWidget(m_readerCanvas);
    colWidget->setMaximumWidth(740);
    colWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* colV = new QVBoxLayout(colWidget);
    colV->setContentsMargins(0, 0, 0, 0);
    colV->setSpacing(14);

    m_readerEyebrow = new QLabel(colWidget);
    m_readerEyebrow->setTextFormat(Qt::PlainText);
    QFont eyf = m_readerEyebrow->font();
    eyf.setBold(true);
    eyf.setPixelSize(11);
    m_readerEyebrow->setFont(eyf);
    colV->addWidget(m_readerEyebrow);

    m_readerTitle = new QLabel(colWidget);
    m_readerTitle->setTextFormat(Qt::PlainText);
    m_readerTitle->setWordWrap(true);
    m_readerTitle->setTextInteractionFlags(Qt::TextSelectableByMouse);
    colV->addWidget(m_readerTitle);

    m_readerStandfirst = new QLabel(colWidget);
    m_readerStandfirst->setTextFormat(Qt::PlainText);
    m_readerStandfirst->setWordWrap(true);
    m_readerStandfirst->setTextInteractionFlags(Qt::TextSelectableByMouse);
    colV->addWidget(m_readerStandfirst);

    m_readerMeta = new QLabel(colWidget);
    m_readerMeta->setTextFormat(Qt::PlainText);
    m_readerMeta->setWordWrap(true);
    colV->addWidget(m_readerMeta);

    m_readerHeroImage = new QLabel(colWidget);
    m_readerHeroImage->setAlignment(Qt::AlignCenter);
    m_readerHeroImage->setVisible(false);
    colV->addWidget(m_readerHeroImage);

    m_readerNoticeFrame = new QFrame(colWidget);
    m_readerNoticeFrame->setObjectName(QStringLiteral("newsNoticeCard"));
    auto* nfLay = new QHBoxLayout(m_readerNoticeFrame);
    nfLay->setContentsMargins(14, 10, 14, 10);
    nfLay->setSpacing(12);
    m_readerNoticeLabel = new QLabel(m_readerNoticeFrame);
    m_readerNoticeLabel->setTextFormat(Qt::PlainText);
    m_readerNoticeLabel->setWordWrap(true);
    nfLay->addWidget(m_readerNoticeLabel, 1);
    auto* noticeOpenBtn = new QPushButton(QStringLiteral("Open Full Article in Browser"), m_readerNoticeFrame);
    noticeOpenBtn->setObjectName(QStringLiteral("newsPrimaryBtn"));
    connect(noticeOpenBtn, &QPushButton::clicked, this, [this]() {
        if (m_hasReaderArticle) openUrlSafely(m_readerArticle.link);
    });
    nfLay->addWidget(noticeOpenBtn);
    m_readerNoticeFrame->setVisible(false);
    colV->addWidget(m_readerNoticeFrame);

    m_readerLoadingLabel = new QLabel(QStringLiteral("Extracting clean article view\u2026"), colWidget);
    m_readerLoadingLabel->setVisible(false);
    colV->addWidget(m_readerLoadingLabel);

    m_readerBrowser = new SafeReaderBrowser(colWidget);
    m_readerBrowser->setFrameShape(QFrame::NoFrame);
    m_readerBrowser->setOpenLinks(false);
    m_readerBrowser->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_readerBrowser->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_readerBrowser, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        openUrlSafely(url.toString());
    });
    colV->addWidget(m_readerBrowser);
    colV->addStretch(1);

    canvasH->addWidget(colWidget, 6);
    canvasH->addStretch(1);
    m_readerScroll->setWidget(m_readerCanvas);
    readerRootV->addWidget(m_readerScroll, 1);
    m_stack->addWidget(m_readerPage);

    rightV->addWidget(m_stack, 1);

    // --- Persistent Bottom Audio Briefing Player Bar ---
    m_audioBar = new QFrame(rightCol);
    m_audioBar->setObjectName(QStringLiteral("newsAudioBar"));
    m_audioBar->setVisible(false);
    auto* abLay = new QHBoxLayout(m_audioBar);
    abLay->setContentsMargins(14, 8, 14, 8);
    abLay->setSpacing(10);

    m_audioArt = new QLabel(m_audioBar);
    m_audioArt->setFixedSize(40, 40);
    m_audioArt->setAlignment(Qt::AlignCenter);
    abLay->addWidget(m_audioArt);

    auto* metaV = new QVBoxLayout();
    metaV->setSpacing(1);
    m_audioTitle = new ElidedLabel(QString(), m_audioBar);
    QFont atf = m_audioTitle->font();
    atf.setBold(true);
    atf.setPixelSize(12);
    m_audioTitle->setFont(atf);
    metaV->addWidget(m_audioTitle);

    m_audioSubtitle = new ElidedLabel(QString(), m_audioBar);
    m_audioSubtitle->setStyleSheet(QStringLiteral("font-size: 11px;"));
    metaV->addWidget(m_audioSubtitle);

    m_audioError = new ElidedLabel(QString(), m_audioBar);
    m_audioError->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 11px;"));
    m_audioError->setVisible(false);
    metaV->addWidget(m_audioError);
    abLay->addLayout(metaV, 2);

    auto* back15Btn = new QPushButton(QStringLiteral("-15s"), m_audioBar);
    back15Btn->setFixedWidth(48);
    back15Btn->setCursor(Qt::PointingHandCursor);
    connect(back15Btn, &QPushButton::clicked, this, [this]() {
        if (m_audioPlayer) m_audioPlayer->setPosition(qMax<qint64>(0, m_audioPlayer->position() - 15000));
    });
    abLay->addWidget(back15Btn);

    m_audioPlayBtn = new QPushButton(QStringLiteral("Play"), m_audioBar);
    m_audioPlayBtn->setObjectName(QStringLiteral("newsPrimaryBtn"));
    m_audioPlayBtn->setFixedWidth(68);
    m_audioPlayBtn->setCursor(Qt::PointingHandCursor);
    connect(m_audioPlayBtn, &QPushButton::clicked, this, [this]() {
        if (!m_audioPlayer) return;
        if (m_audioPlayer->playbackState() == QMediaPlayer::PlayingState)
        {
            m_audioPlayer->pause();
        }
        else
        {
            m_audioPlayer->play();
        }
    });
    abLay->addWidget(m_audioPlayBtn);

    auto* fwd15Btn = new QPushButton(QStringLiteral("+15s"), m_audioBar);
    fwd15Btn->setFixedWidth(48);
    fwd15Btn->setCursor(Qt::PointingHandCursor);
    connect(fwd15Btn, &QPushButton::clicked, this, [this]() {
        if (m_audioPlayer)
        {
            const qint64 dur = m_audioPlayer->duration();
            const qint64 next = m_audioPlayer->position() + 15000;
            m_audioPlayer->setPosition(dur > 0 ? qMin(dur, next) : next);
        }
    });
    abLay->addWidget(fwd15Btn);

    m_audioSlider = new QSlider(Qt::Horizontal, m_audioBar);
    m_audioSlider->setRange(0, 0);
    m_audioSlider->setMinimumWidth(120);
    connect(m_audioSlider, &QSlider::sliderPressed, this, [this]() { m_audioSeeking = true; });
    connect(m_audioSlider, &QSlider::sliderReleased, this, [this]() {
        m_audioSeeking = false;
        if (m_audioPlayer) m_audioPlayer->setPosition(m_audioSlider->value());
    });
    abLay->addWidget(m_audioSlider, 3);

    m_audioTime = new QLabel(QStringLiteral("00:00 / 00:00"), m_audioBar);
    m_audioTime->setStyleSheet(QStringLiteral("font-size: 11px;"));
    m_audioTime->setMinimumWidth(84);
    m_audioTime->setAlignment(Qt::AlignCenter);
    abLay->addWidget(m_audioTime);

    m_audioSpeedBtn = new QPushButton(QStringLiteral("1\u00D7"), m_audioBar);
    m_audioSpeedBtn->setFixedWidth(48);
    m_audioSpeedBtn->setCursor(Qt::PointingHandCursor);
    connect(m_audioSpeedBtn, &QPushButton::clicked, this, &NewsWindow::cycleAudioSpeed);
    abLay->addWidget(m_audioSpeedBtn);

    m_audioMuteBtn = new QPushButton(QStringLiteral("Mute"), m_audioBar);
    m_audioMuteBtn->setCheckable(true);
    m_audioMuteBtn->setCursor(Qt::PointingHandCursor);
    connect(m_audioMuteBtn, &QPushButton::clicked, this, [this](bool muted) {
        if (m_audioOutput) m_audioOutput->setMuted(muted);
        m_audioMuteBtn->setText(muted ? QStringLiteral("Muted") : QStringLiteral("Mute"));
    });
    abLay->addWidget(m_audioMuteBtn);

    auto* closeAudioBtn = new QPushButton(QStringLiteral("\u00D7"), m_audioBar);
    closeAudioBtn->setFixedSize(26, 26);
    closeAudioBtn->setToolTip(QStringLiteral("Stop and close player"));
    connect(closeAudioBtn, &QPushButton::clicked, this, &NewsWindow::stopAndHideAudioBar);
    abLay->addWidget(closeAudioBtn);

    rightV->addWidget(m_audioBar);
    rootH->addWidget(rightCol, 1);
}

void NewsWindow::wireStoreSignals()
{
    if (!m_store) return;

    connect(m_store, &NewsBackend::NewsStore::refreshStarted, this, [this]() {
        m_refreshBtn->setEnabled(false);
        m_refreshBtn->setText(QStringLiteral("Refreshing\u2026"));
        updateSidebarStatus();
    });
    connect(m_store, &NewsBackend::NewsStore::refreshFinished, this,
        [this](int /*articleCount*/, const QVector<NewsBackend::NewsFetchError>& errors) {
            m_refreshBtn->setEnabled(true);
            m_refreshBtn->setText(QStringLiteral("Refresh"));
            if (!errors.isEmpty())
            {
                showErrorBanner(
                    errors.size() == 1
                        ? QStringLiteral("1 news source failed to refresh")
                        : QStringLiteral("%1 news sources failed to refresh").arg(errors.size()),
                    errors);
            }
            else
            {
                hideErrorBanner();
            }
            updateSidebarStatus();
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind != ViewKind::Reader)
            {
                rebuildFeedView();
            }
        });
    connect(m_store, &NewsBackend::NewsStore::stateChanged, this, [this]() {
        rebuildSidebar();
        updateSidebarStatus();
        if (m_hasReaderArticle)
        {
            const bool saved = m_store->isSaved(m_readerArticle.id);
            m_readerSaveBtn->setChecked(saved);
            m_readerSaveBtn->setText(saved ? QStringLiteral("Saved Offline") : QStringLiteral("Save Offline"));
        }
        if (m_historyIndex >= 0 && m_history[m_historyIndex].kind != ViewKind::Reader)
        {
            rebuildFeedView();
        }
    });
    connect(m_store, &NewsBackend::NewsStore::thumbnailReady, this, &NewsWindow::updateThumbLabelsForUrl);
    connect(m_store, &NewsBackend::NewsStore::articleImageDiscovered, this,
        [this](const QString& articleId, const QString& imageUrl) {
            if (m_hasReaderArticle && m_readerArticle.id == articleId && m_readerArticle.imageUrl.isEmpty())
            {
                m_readerArticle.imageUrl = imageUrl;
                m_store->requestThumbnail(imageUrl);
            }
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind != ViewKind::Reader)
            {
                // Avoid tearing down the whole scroll view on every single og:image; only repaint if visible.
                QTimer::singleShot(250, this, [this]() {
                    if (m_historyIndex >= 0 && m_history[m_historyIndex].kind != ViewKind::Reader)
                    {
                        rebuildFeedView();
                    }
                });
            }
        });
    connect(m_store, &NewsBackend::NewsStore::readerReady, this,
        [this](const QString& articleId, const NewsBackend::NewsReaderContent& content) {
            if (!m_hasReaderArticle || m_readerArticle.id != articleId)
            {
                return;
            }
            m_readerLoading = false;
            m_readerContent = content;
            m_hasReaderContent = true;
            renderReaderContent(content);
        });
    connect(m_store, &NewsBackend::NewsStore::readerFailed, this,
        [this](const QString& articleId, const NewsBackend::NewsFetchError& error) {
            if (!m_hasReaderArticle || m_readerArticle.id != articleId)
            {
                return;
            }
            m_readerLoading = false;
            showReaderError(error);
        });
    connect(m_store, &NewsBackend::NewsStore::newNotificationsReady, this,
        [](const QVector<NewsBackend::NewsNotificationItem>& items) {
            for (const auto& item : items)
            {
                NewsBackend::sendDesktopNotification(
                    item.channelName.isEmpty() ? QStringLiteral("News") : item.channelName,
                    item.title);
            }
        });
}

void NewsWindow::paintEvent(QPaintEvent* event)
{
    if (!m_theme.windowTexture.isNull())
    {
        QPainter p(this);
        p.drawTiledPixmap(rect(), m_theme.windowTexture);
    }
    QMainWindow::paintEvent(event);
}

void NewsWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (m_resizeDebounce)
    {
        m_resizeDebounce->start();
    }
}

void NewsWindow::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    if (qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    UnifiedChrome::configureUnifiedSurface(this, spec);
    const bool showSbLights = spec.unifiedChrome && m_sidebarVisible && (spec.buttonSide == QLatin1String("left"));
    const bool showTbLights = spec.unifiedChrome && !showSbLights;
    if (auto* row = findChild<QWidget*>(QStringLiteral("unifiedSidebarTrafficRow")))
    {
        row->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedSidebarTrafficLights")))
    {
        lights->setTheme(spec);
        lights->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedToolbarTrafficLights")))
    {
        lights->setTheme(spec);
        lights->setVisible(showTbLights);
    }
    for (auto* df : findChildren<UnifiedChrome::UnifiedTitleDragFilter*>())
    {
        df->setEnabled(spec.unifiedChrome);
        df->setDoubleClickAction(spec.titleDoubleClick);
    }
    const bool isGlass = (spec.era == FinderEra::LiquidGlass);
    const bool isModernPill = (spec.era == FinderEra::LiquidGlass || spec.era == FinderEra::BigSur);
    const QColor newsAccent = newsAccentForTheme(spec);

    const QString scrollCss = finderScrollBarStylesheet(spec);
    const QString comboCss = finderComboStylesheet(spec);
    const QString menuCss = finderMenuStylesheet(spec);

    const QString sbBg = spec.windowTexture.isNull()
                             ? finderCssColor(isGlass ? (spec.dark ? QColor(36, 36, 40, 212) : QColor(246, 246, 248, 228))
                                                      : spec.sidebarBg)
                             : QStringLiteral("transparent");
    const QString winBg = spec.windowTexture.isNull() ? finderCssColor(spec.contentBg) : QStringLiteral("transparent");
    const QString divCss = finderCssColor(spec.divider);
    const QString textCss = finderCssColor(spec.textColor);
    const QString mutedCss = finderCssColor(spec.mutedText);
    const QString accentCss = newsAccent.name(QColor::HexRgb);
    const QString selBgCss = isModernPill
                                 ? finderCssColor(spec.dark ? QColor(255, 255, 255, 34) : QColor(0, 0, 0, 18))
                                 : spec.accent.name(QColor::HexRgb);
    const QString selTextCss = isModernPill ? textCss : spec.highlightText.name(QColor::HexRgb);
    const QString selWeightCss = isModernPill ? QStringLiteral("font-weight: 600;") : QString();

    const int inset = isGlass ? spec.sidebarCardInset : 0;
    const int sbRad = isGlass ? spec.sidebarCardRadius : 0;
    if (auto* rootH = qobject_cast<QHBoxLayout*>(centralWidget()->layout()))
    {
        rootH->setContentsMargins(inset, inset, 0, inset);
    }

    const QString globalCss =
        QStringLiteral(
            "QMainWindow, QWidget#newsRightCol, QWidget#newsPageHost { background-color: %1; color: %2; }"
            "QFrame#newsSidebar { background-color: %3; border-right: 1px solid %4; border-radius: %5px; }"
            "QWidget#newsToolbar, QWidget#newsReaderBar { background-color: %6; border-bottom: 1px solid %4; }"
            "QLabel#newsDateBadge { color: %7; background: transparent; }"
            "QListWidget#newsSidebarList { background: transparent; border: none; outline: none; color: %2; }"
            "QListWidget#newsSidebarList::item { padding: 4px 10px; border-radius: %8px; margin: 1px 0; }"
            "QListWidget#newsSidebarList::item:selected { background-color: %9; color: %10; %11 }"
            "QListWidget#newsSidebarList::item:hover:!selected { background-color: %12; }"
            "QLineEdit#newsSearch { background-color: %13; color: %2; border: 1px solid %14;"
            "  border-radius: %15px; padding: 4px 10px; }"
            "QLineEdit#newsSearch:focus { border-color: %7; }"
            "QPushButton { background-color: %16; color: %2; border: 1px solid %17;"
            "  border-radius: %18px; padding: 4px 11px; }"
            "QPushButton:hover { background-color: %19; }"
            "QPushButton:checked { background-color: %7; color: #ffffff; border-color: %7; }"
            "QPushButton:disabled { color: %20; }"
            "QPushButton#newsPrimaryBtn { background-color: %7; color: #ffffff; border: none; font-weight: 600; }"
            "QPushButton#newsPrimaryBtn:hover { background-color: %21; }"
            "QPushButton#newsChipBtn { border-radius: 13px; padding: 3px 12px; font-size: 12px; }"
            "QPushButton#newsMoreBtn { background: transparent; border: none; padding: 2px 6px; font-weight: 700; color: %20; }"
            "QPushButton#newsMoreBtn:hover { background-color: %12; color: %2; }"
            "QFrame#newsErrorCard { background-color: %22; border: 1px solid #ff3b30; border-radius: 10px; }"
            "QFrame#newsNoticeCard { background-color: %23; border: 1px solid %4; border-radius: 10px; }"
            "QFrame#newsAudioBar { background-color: %23; border-top: 1px solid %4; }"
            "QPlainTextEdit { background-color: %24; color: %2; border: 1px solid %4; border-radius: 6px; padding: 6px; }"
            "QScrollArea { background: transparent; border: none; }")
            .arg(winBg, textCss, sbBg, divCss)
            .arg(sbRad)
            .arg(isGlass ? QStringLiteral("transparent") : finderCssColor(spec.toolbarTop), accentCss)
            .arg(qMax(6, spec.selectionRadius))
            .arg(selBgCss, selTextCss, selWeightCss,
                finderCssColor(spec.dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 14)),
                finderCssColor(spec.searchBg), finderCssColor(spec.searchBorder),
                QString::number(isGlass ? 13 : 6))
            .arg(finderCssColor(spec.buttonBg), finderCssColor(spec.buttonBorder),
                QString::number(qMax(5, spec.controlRadius)), finderCssColor(spec.buttonHover), mutedCss,
                newsAccent.lighter(112).name(QColor::HexRgb),
                spec.dark ? QStringLiteral("rgba(255,59,48,0.12)") : QStringLiteral("rgba(255,59,48,0.08)"),
                finderCssColor(spec.dark ? QColor(255, 255, 255, 16) : QColor(0, 0, 0, 8)),
                spec.dark ? QStringLiteral("#1a1a1d") : QStringLiteral("#f5f5f7"));

    setStyleSheet(globalCss + scrollCss + comboCss + menuCss);
    if (m_sidebarStatus)
    {
        m_sidebarStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; padding: 2px 4px;").arg(mutedCss));
    }
    if (m_readerThemeCombo)
    {
        applyFinderComboPalette(m_readerThemeCombo, spec);
    }

    refreshSidebarIcons();
    applyReaderAppearance();
    refreshCurrentView();
    update();
}

void NewsWindow::rebuildSidebar()
{
    if (!m_sidebarList) return;
    QSignalBlocker block(m_sidebarList);
    m_sidebarList->clear();

    auto addRow = [this](const QString& label, int kind, const QString& iconId,
                      const QString& key = QString(), const QColor& badgeColor = QColor()) {
        auto* item = new QListWidgetItem(label, m_sidebarList);
        item->setData(kRoleKind, kind);
        item->setData(kRoleKey, key);
        item->setData(kRoleIconId, iconId);
        if (badgeColor.isValid())
        {
            item->setData(kRoleColor, badgeColor);
        }
        if (kind == kItemHeader)
        {
            item->setFlags(Qt::NoItemFlags);
            QFont f = item->font();
            f.setBold(true);
            f.setPixelSize(11);
            item->setFont(f);
        }
        return item;
    };

    const int savedCount = m_store ? m_store->state().savedStories.size() : 0;
    addRow(QStringLiteral("Today"), kItemToday, QStringLiteral("today"));
    addRow(QStringLiteral("Top Stories"), kItemTopStories, QStringLiteral("top"));
    addRow(QStringLiteral("Audio"), kItemAudio, QStringLiteral("Audio"));
    addRow(QStringLiteral("Sports"), kItemSports, QStringLiteral("Sports"));
    addRow(savedCount > 0 ? QStringLiteral("Saved Stories (%1)").arg(savedCount) : QStringLiteral("Saved Stories"),
        kItemSaved, QStringLiteral("saved"));
    addRow(QStringLiteral("History"), kItemHistory, QStringLiteral("history"));

    addRow(m_theme.uppercaseSidebarHeaders ? QStringLiteral("TOPICS") : QStringLiteral("Topics"),
        kItemHeader, QString());
    for (const QString& topic : NewsBackend::standardTopics())
    {
        if (topic == QLatin1String("Sports")) continue;
        if (m_store && m_store->state().blockedTopics.contains(topic))
        {
            continue;
        }
        addRow(topic, kItemTopic, topic, topic);
    }

    if (m_store)
    {
        const QVector<NewsBackend::NewsChannel> active = m_store->activeNewsChannels();
        if (!active.isEmpty())
        {
            addRow(m_theme.uppercaseSidebarHeaders ? QStringLiteral("FOLLOWING") : QStringLiteral("Following"),
                kItemHeader, QString());
            for (const NewsBackend::NewsChannel& ch : active)
            {
                const QString label = QStringLiteral("%1 \u00B7 %2").arg(ch.name, ch.countryCode);
                addRow(label, kItemChannel, QStringLiteral("channel"), ch.id, ch.brandColor);
            }
        }
    }

    refreshSidebarIcons();
    updateSidebarSelection();
}

void NewsWindow::refreshSidebarIcons()
{
    const QColor newsAccent = newsAccentForTheme(m_theme);
    const bool isGreyEra = (m_theme.era == FinderEra::MountainLion || m_theme.era == FinderEra::Yosemite);
    const QColor iconCol = isGreyEra ? m_theme.sidebarMuted : newsAccent;

    if (m_searchIconAction)
    {
        m_searchIconAction->setIcon(QIcon(paintNewsGlyph(QStringLiteral("search"), iconCol, 15)));
    }
    if (m_sidebarToggleBtn)
    {
        m_sidebarToggleBtn->setIcon(QIcon(paintNewsGlyph(QStringLiteral("sidebar"), m_theme.textColor, 16)));
    }
    if (!m_sidebarList) return;

    for (int i = 0; i < m_sidebarList->count(); ++i)
    {
        QListWidgetItem* item = m_sidebarList->item(i);
        const int kind = item->data(kRoleKind).toInt();
        if (kind == kItemHeader)
        {
            item->setForeground(m_theme.sidebarMuted);
            continue;
        }
        if (kind == kItemChannel)
        {
            const QColor badgeCol = item->data(kRoleColor).value<QColor>();
            const QString chName = item->text().section(QStringLiteral(" \u00B7 "), 0, 0);
            item->setIcon(QIcon(paintChannelBadge(chName, badgeCol, 18)));
        }
        else
        {
            const QString iconId = item->data(kRoleIconId).toString();
            item->setIcon(QIcon(paintNewsGlyph(iconId, iconCol, 18)));
        }
    }
}

void NewsWindow::updateSidebarSelection()
{
    if (!m_sidebarList || m_historyIndex < 0) return;
    const NavState& nav = m_history[m_historyIndex];
    QSignalBlocker block(m_sidebarList);
    m_sidebarList->clearSelection();

    for (int i = 0; i < m_sidebarList->count(); ++i)
    {
        QListWidgetItem* item = m_sidebarList->item(i);
        const int kind = item->data(kRoleKind).toInt();
        const QString key = item->data(kRoleKey).toString();
        bool match = false;
        if (nav.kind == ViewKind::Today && kind == kItemToday) match = true;
        else if (nav.kind == ViewKind::TopStories && kind == kItemTopStories) match = true;
        else if (nav.kind == ViewKind::Audio && kind == kItemAudio) match = true;
        else if (nav.kind == ViewKind::Sports && kind == kItemSports) match = true;
        else if (nav.kind == ViewKind::Saved && kind == kItemSaved) match = true;
        else if (nav.kind == ViewKind::History && kind == kItemHistory) match = true;
        else if (nav.kind == ViewKind::Topic && kind == kItemTopic && key == nav.key) match = true;
        else if (nav.kind == ViewKind::Channel && kind == kItemChannel && key == nav.key) match = true;
        if (match)
        {
            item->setSelected(true);
            m_sidebarList->setCurrentItem(item);
            break;
        }
    }
}

void NewsWindow::updateSidebarStatus()
{
    if (!m_sidebarStatus || !m_store) return;
    if (m_store->isRefreshing())
    {
        m_sidebarStatus->setText(QStringLiteral("Refreshing %1 sources\u2026")
                                     .arg(m_store->activeNewsChannels().size()));
        return;
    }
    const QStringList countries = m_store->enabledCountryCodesOrdered();
    const QString regionSummary = countries.isEmpty() ? QStringLiteral("No regions") : countries.join(QStringLiteral(", "));
    m_sidebarStatus->setText(QStringLiteral("%1 \u00B7 %2 stories").arg(regionSummary).arg(m_store->articles().size()));
}

void NewsWindow::navigateTo(const NavState& state, bool recordHistory)
{
    if (recordHistory)
    {
        if (m_historyIndex >= 0 && m_history[m_historyIndex] == state)
        {
            refreshCurrentView();
            return;
        }
        if (m_historyIndex + 1 < m_history.size())
        {
            m_history.resize(m_historyIndex + 1);
        }
        m_history.append(state);
        m_historyIndex = m_history.size() - 1;
    }
    m_feedShownCount = kFeedPageSize;
    updateHistoryButtons();
    updateSidebarSelection();
    refreshCurrentView();
}

void NewsWindow::stepHistory(int delta)
{
    const int next = m_historyIndex + delta;
    if (next < 0 || next >= m_history.size())
    {
        return;
    }
    m_historyIndex = next;
    updateHistoryButtons();
    updateSidebarSelection();
    refreshCurrentView();
}

void NewsWindow::updateHistoryButtons()
{
    m_backBtn->setEnabled(m_historyIndex > 0);
    m_fwdBtn->setEnabled(m_historyIndex >= 0 && m_historyIndex + 1 < m_history.size());
}

void NewsWindow::toggleSidebar()
{
    m_sidebarVisible = !m_sidebarVisible;
    m_sidebarCard->setVisible(m_sidebarVisible);
    const bool showSbLights = m_theme.unifiedChrome && m_sidebarVisible && (m_theme.buttonSide == QLatin1String("left"));
    const bool showTbLights = m_theme.unifiedChrome && !showSbLights;
    if (auto* row = findChild<QWidget*>(QStringLiteral("unifiedSidebarTrafficRow")))
    {
        row->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedSidebarTrafficLights")))
    {
        lights->setVisible(showSbLights);
    }
    if (auto* lights = findChild<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedToolbarTrafficLights")))
    {
        lights->setVisible(showTbLights);
    }
}

void NewsWindow::refreshCurrentView()
{
    if (m_historyIndex < 0) return;
    const NavState& nav = m_history[m_historyIndex];
    if (nav.kind == ViewKind::Reader)
    {
        m_stack->setCurrentIndex(1);
        m_toolbarTitle->setText(m_readerArticle.channelName.isEmpty()
                                    ? QStringLiteral("Article")
                                    : m_readerArticle.channelName);
        applyReaderAppearance();
        return;
    }
    m_stack->setCurrentIndex(0);
    rebuildFeedView();
}

int NewsWindow::activeGridColumns() const
{
    const int avail = width() - (m_sidebarVisible ? 232 : 0);
    return avail >= 900 ? 3 : 2;
}

QVector<NewsBackend::NewsArticle> NewsWindow::filteredArticlesForView(const NavState& nav) const
{
    if (!m_store) return {};
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    if (nav.kind == ViewKind::Audio)
    {
        return m_store->audioEpisodes();
    }
    if (nav.kind == ViewKind::Sports)
    {
        const QVector<NewsBackend::NewsArticle> pool = m_store->sportsArticles();
        if (m_sportsFilter.isEmpty())
        {
            return pool;
        }
        QVector<NewsBackend::NewsArticle> out;
        if (m_sportsFilter == QLatin1String("__my__"))
        {
            const QSet<QString> followed = m_store->state().followedSportsLeagues;
            for (const auto& a : pool)
            {
                for (const QString& league : followed)
                {
                    if (NewsBackend::matchesSportsLeague(a, league))
                    {
                        out.append(a);
                        break;
                    }
                }
            }
            return out;
        }
        for (const auto& a : pool)
        {
            if (NewsBackend::matchesSportsLeague(a, m_sportsFilter))
            {
                out.append(a);
            }
        }
        return out;
    }
    if (nav.kind == ViewKind::Saved)
    {
        QVector<NewsBackend::NewsArticle> out;
        for (const auto& rec : m_store->state().savedStories) out.append(rec.article);
        return out;
    }
    if (nav.kind == ViewKind::History)
    {
        QVector<NewsBackend::NewsArticle> out;
        for (const auto& rec : m_store->state().history) out.append(rec.article);
        return out;
    }

    QVector<NewsBackend::NewsArticle> pool = NewsBackend::rankArticlesForYou(m_store->articles(), m_store->state(), now);

    if ((nav.kind == ViewKind::Today || nav.kind == ViewKind::TopStories) && !m_countryFilter.isEmpty())
    {
        QVector<NewsBackend::NewsArticle> filtered;
        for (const auto& a : pool)
        {
            if (a.countryCode == m_countryFilter) filtered.append(a);
        }
        pool = filtered;
    }

    if (nav.kind == ViewKind::TopStories)
    {
        QVector<NewsBackend::NewsArticle> tops;
        for (const auto& a : pool)
        {
            if (a.isTopStory) tops.append(a);
        }
        return tops.isEmpty() ? pool : tops;
    }
    if (nav.kind == ViewKind::Topic)
    {
        QVector<NewsBackend::NewsArticle> out;
        for (const auto& a : pool)
        {
            bool match = a.topic.compare(nav.key, Qt::CaseInsensitive) == 0;
            if (!match)
            {
                for (const QString& cat : a.categories)
                {
                    if (cat.contains(nav.key, Qt::CaseInsensitive))
                    {
                        match = true;
                        break;
                    }
                }
            }
            if (match) out.append(a);
        }
        return out;
    }
    if (nav.kind == ViewKind::Channel)
    {
        QVector<NewsBackend::NewsArticle> out;
        for (const auto& a : pool)
        {
            if (a.channelId == nav.key) out.append(a);
        }
        return out;
    }
    if (nav.kind == ViewKind::Search)
    {
        const QString needle = nav.key.trimmed().toLower();
        QVector<NewsBackend::NewsArticle> out;
        for (const auto& a : pool)
        {
            if (a.title.toLower().contains(needle) || a.summary.toLower().contains(needle) ||
                a.channelName.toLower().contains(needle) || a.topic.toLower().contains(needle) ||
                a.countryCode.toLower().contains(needle))
            {
                out.append(a);
            }
        }
        return out;
    }
    return pool;
}

QWidget* NewsWindow::makeCountryFilterBar(QWidget* parent)
{
    auto* wrap = new QWidget(parent);
    auto* row = new QHBoxLayout(wrap);
    row->setContentsMargins(0, 0, 0, 4);
    row->setSpacing(6);

    auto addChip = [this, wrap, row](const QString& label, const QString& code) {
        auto* btn = new QPushButton(label, wrap);
        btn->setObjectName(QStringLiteral("newsChipBtn"));
        btn->setCheckable(true);
        btn->setChecked(m_countryFilter == code);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, code]() {
            m_countryFilter = code;
            m_feedShownCount = kFeedPageSize;
            rebuildFeedView();
        });
        row->addWidget(btn);
    };

    addChip(QStringLiteral("All Regions"), QString());
    if (m_store)
    {
        const QStringList enabled = m_store->enabledCountryCodesOrdered();
        if (!m_countryFilter.isEmpty() && !enabled.contains(m_countryFilter))
        {
            m_countryFilter.clear();
        }
        for (const QString& code : enabled)
        {
            addChip(NewsBackend::countryShortLabel(code), code);
        }
    }

    auto* addRegBtn = new QPushButton(QStringLiteral("+ Regions\u2026"), wrap);
    addRegBtn->setObjectName(QStringLiteral("newsChipBtn"));
    addRegBtn->setCursor(Qt::PointingHandCursor);
    connect(addRegBtn, &QPushButton::clicked, this, [this]() { openRegionsSourcesDialog(0); });
    row->addWidget(addRegBtn);
    row->addStretch(1);
    return wrap;
}

QWidget* NewsWindow::makePublisherRow(const NewsBackend::NewsArticle& article, QWidget* parent)
{
    auto* rowWidget = new QWidget(parent);
    rowWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* row = new QHBoxLayout(rowWidget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);

    auto* badge = new QLabel(rowWidget);
    badge->setPixmap(paintChannelBadge(article.channelName, article.brandColor, 16));
    badge->setFixedSize(16, 16);
    row->addWidget(badge);

    auto* pub = new ElidedLabel(article.channelName, rowWidget);
    QFont pf = pub->font();
    pf.setBold(true);
    pf.setPixelSize(11);
    pub->setFont(pf);
    row->addWidget(pub, 1);

    auto* country = new QLabel(article.countryCode, rowWidget);
    country->setTextFormat(Qt::PlainText);
    QFont cf = country->font();
    cf.setBold(true);
    cf.setPixelSize(9);
    country->setFont(cf);
    country->setStyleSheet(QStringLiteral("color: %1; background-color: %2; border-radius: 4px; padding: 1px 5px;")
                               .arg(finderCssColor(m_theme.mutedText),
                                   finderCssColor(m_theme.dark ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 12))));
    row->addWidget(country);
    return rowWidget;
}

QWidget* NewsWindow::makeThumbnailWidget(const NewsBackend::NewsArticle& article, int fixedHeight, QWidget* parent)
{
    auto* lbl = new QLabel(parent);
    lbl->setFixedHeight(fixedHeight);
    lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    lbl->setMinimumWidth(0);
    lbl->setAlignment(Qt::AlignCenter);
    lbl->setScaledContents(false);
    const int approxW = fixedHeight >= 170 ? 480 : 320;
    const int rad = m_theme.era == FinderEra::LiquidGlass ? 13 : qMax(6, m_theme.controlRadius + 3);
    registerThumbWidget(article.imageUrl, lbl, approxW, fixedHeight, article.brandColor, article.channelName, false);
    if (!article.imageUrl.isEmpty() && m_store)
    {
        const QPixmap cached = m_store->cachedThumbnail(article.imageUrl);
        if (!cached.isNull())
        {
            applyCroppedPixmap(lbl, cached, approxW, fixedHeight, rad, false);
            return lbl;
        }
        m_store->requestThumbnail(article.imageUrl);
    }
    lbl->setPixmap(paintPlaceholderBanner(article.channelName, article.brandColor, approxW, fixedHeight, rad, false));
    return lbl;
}

QWidget* NewsWindow::makeHeroCard(const NewsBackend::NewsArticle& article, QWidget* parent)
{
    const int rad = m_theme.era == FinderEra::LiquidGlass ? 14 : qMax(7, m_theme.controlRadius + 3);
    auto* card = new StoryCardFrame(
        [this, article]() { openArticleInReader(article); },
        [this, article](const QPoint& pt) { showStoryContextMenu(article, pt); },
        parent);
    card->setObjectName(QStringLiteral("newsHeroCard"));
    card->setStyleSheet(cardStyleSheet(m_theme, QStringLiteral("newsHeroCard"), rad));

    auto* v = new QVBoxLayout(card);
    v->setContentsMargins(0, 0, 0, 12);
    v->setSpacing(8);
    v->addWidget(makeThumbnailWidget(article, 196, card));

    auto* body = new QWidget(card);
    auto* bv = new QVBoxLayout(body);
    bv->setContentsMargins(14, 2, 14, 0);
    bv->setSpacing(6);
    bv->addWidget(makePublisherRow(article, body));

    auto* title = new WrappedCardLabel(article.title, body);
    QFont tf = title->font();
    tf.setBold(true);
    tf.setPixelSize(17);
    title->setFont(tf);
    bv->addWidget(title);

    if (!article.summary.isEmpty())
    {
        QString snip = article.summary;
        if (snip.length() > 145) snip = snip.left(142).trimmed() + QStringLiteral("\u2026");
        auto* sum = new WrappedCardLabel(snip, body);
        sum->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(finderCssColor(m_theme.mutedText)));
        bv->addWidget(sum);
    }

    bv->addStretch(1);
    auto* foot = new QHBoxLayout();
    foot->setSpacing(6);
    const QString age = NewsBackend::formatAge(article.timestamp, QDateTime::currentSecsSinceEpoch());
    auto* ageLbl = new ElidedLabel(age.isEmpty() ? article.topic : QStringLiteral("%1 \u00B7 %2").arg(age, article.topic), body);
    ageLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(finderCssColor(m_theme.mutedText)));
    foot->addWidget(ageLbl, 1);

    if (m_store && m_store->isSaved(article.id))
    {
        auto* bm = new QLabel(QStringLiteral("Saved"), body);
        bm->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; font-weight: 600;")
                              .arg(newsAccentForTheme(m_theme).name(QColor::HexRgb)));
        foot->addWidget(bm);
    }

    auto* moreBtn = new QPushButton(QStringLiteral("\u2022\u2022\u2022"), body);
    moreBtn->setObjectName(QStringLiteral("newsMoreBtn"));
    moreBtn->setFixedWidth(28);
    connect(moreBtn, &QPushButton::clicked, this, [this, article, moreBtn]() {
        showStoryContextMenu(article, moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
    });
    foot->addWidget(moreBtn);
    bv->addLayout(foot);

    v->addWidget(body, 1);
    return card;
}

QWidget* NewsWindow::makeCompactTopCard(const NewsBackend::NewsArticle& article, QWidget* parent)
{
    const int rad = m_theme.era == FinderEra::LiquidGlass ? 12 : qMax(6, m_theme.controlRadius + 2);
    auto* card = new StoryCardFrame(
        [this, article]() { openArticleInReader(article); },
        [this, article](const QPoint& pt) { showStoryContextMenu(article, pt); },
        parent);
    card->setObjectName(QStringLiteral("newsCompactCard"));
    card->setStyleSheet(cardStyleSheet(m_theme, QStringLiteral("newsCompactCard"), rad));

    auto* h = new QHBoxLayout(card);
    h->setContentsMargins(12, 10, 10, 10);
    h->setSpacing(10);

    auto* left = new QVBoxLayout();
    left->setSpacing(4);
    left->addWidget(makePublisherRow(article, card));

    auto* title = new WrappedCardLabel(article.title, card);
    QFont tf = title->font();
    tf.setBold(true);
    tf.setPixelSize(13);
    title->setFont(tf);
    left->addWidget(title);
    left->addStretch(1);

    auto* age = new ElidedLabel(NewsBackend::formatAge(article.timestamp, QDateTime::currentSecsSinceEpoch()), card);
    age->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(finderCssColor(m_theme.mutedText)));
    left->addWidget(age);
    h->addLayout(left, 1);

    auto* thumb = new QLabel(card);
    thumb->setFixedSize(76, 76);
    thumb->setAlignment(Qt::AlignCenter);
    registerThumbWidget(article.imageUrl, thumb, 76, 76, article.brandColor, article.channelName, true);
    if (!article.imageUrl.isEmpty() && m_store)
    {
        const QPixmap cached = m_store->cachedThumbnail(article.imageUrl);
        if (!cached.isNull())
        {
            applyCroppedPixmap(thumb, cached, 76, 76, 8, true);
            h->addWidget(thumb);
            return card;
        }
        m_store->requestThumbnail(article.imageUrl);
    }
    thumb->setPixmap(paintPlaceholderBanner(article.channelName, article.brandColor, 76, 76, 8, true));
    h->addWidget(thumb);
    return card;
}

QWidget* NewsWindow::makeStoryCard(const NewsBackend::NewsArticle& article, QWidget* parent)
{
    const int rad = m_theme.era == FinderEra::LiquidGlass ? 13 : qMax(6, m_theme.controlRadius + 2);
    auto* card = new StoryCardFrame(
        [this, article]() { openArticleInReader(article); },
        [this, article](const QPoint& pt) { showStoryContextMenu(article, pt); },
        parent);
    card->setObjectName(QStringLiteral("newsStoryCard"));
    card->setStyleSheet(cardStyleSheet(m_theme, QStringLiteral("newsStoryCard"), rad));

    auto* v = new QVBoxLayout(card);
    v->setContentsMargins(0, 0, 0, 10);
    v->setSpacing(6);
    v->addWidget(makeThumbnailWidget(article, 140, card));

    auto* body = new QWidget(card);
    auto* bv = new QVBoxLayout(body);
    bv->setContentsMargins(12, 2, 12, 0);
    bv->setSpacing(5);
    bv->addWidget(makePublisherRow(article, body));

    auto* title = new WrappedCardLabel(article.title, body);
    QFont tf = title->font();
    tf.setBold(true);
    tf.setPixelSize(14);
    title->setFont(tf);
    bv->addWidget(title);

    bv->addStretch(1);
    auto* foot = new QHBoxLayout();
    foot->setSpacing(6);
    const QString age = NewsBackend::formatAge(article.timestamp, QDateTime::currentSecsSinceEpoch());
    auto* ageLbl = new ElidedLabel(age.isEmpty() ? article.topic : age, body);
    ageLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(finderCssColor(m_theme.mutedText)));
    foot->addWidget(ageLbl, 1);

    if (m_store && m_store->isSaved(article.id))
    {
        auto* bm = new QLabel(QStringLiteral("Saved"), body);
        bm->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; font-weight: 600;")
                              .arg(newsAccentForTheme(m_theme).name(QColor::HexRgb)));
        foot->addWidget(bm);
    }

    auto* moreBtn = new QPushButton(QStringLiteral("\u2022\u2022\u2022"), body);
    moreBtn->setObjectName(QStringLiteral("newsMoreBtn"));
    moreBtn->setFixedWidth(28);
    connect(moreBtn, &QPushButton::clicked, this, [this, article, moreBtn]() {
        showStoryContextMenu(article, moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
    });
    foot->addWidget(moreBtn);
    bv->addLayout(foot);

    v->addWidget(body, 1);
    return card;
}

void NewsWindow::rebuildFeedView()
{
    if (!m_feedLayout || m_historyIndex < 0) return;
    m_thumbBindings.clear();
    clearLayout(m_feedLayout);

    const NavState& nav = m_history[m_historyIndex];
    const QVector<NewsBackend::NewsArticle> items = filteredArticlesForView(nav);
    const QColor accent = newsAccentForTheme(m_theme);
    const QString mutedCss = finderCssColor(m_theme.mutedText);
    const int cols = activeGridColumns();
    m_lastGridCols = cols;

    QString viewTitle = QStringLiteral("Today");
    if (nav.kind == ViewKind::TopStories) viewTitle = QStringLiteral("Top Stories");
    else if (nav.kind == ViewKind::Audio) viewTitle = QStringLiteral("Audio");
    else if (nav.kind == ViewKind::Sports) viewTitle = QStringLiteral("Sports");
    else if (nav.kind == ViewKind::Saved) viewTitle = QStringLiteral("Saved Stories");
    else if (nav.kind == ViewKind::History) viewTitle = QStringLiteral("History");
    else if (nav.kind == ViewKind::Topic) viewTitle = nav.key;
    else if (nav.kind == ViewKind::Search) viewTitle = QStringLiteral("Search: %1").arg(nav.key);
    else if (nav.kind == ViewKind::Channel && m_store)
    {
        for (const auto& c : m_store->allChannels())
        {
            if (c.id == nav.key)
            {
                viewTitle = c.name;
                break;
            }
        }
    }
    m_toolbarTitle->setText(viewTitle);

    auto* host = m_feedLayout->parentWidget();

    // Header masthead
    auto* hdrRow = new QHBoxLayout();
    auto* titleLbl = new QLabel(viewTitle, host);
    titleLbl->setTextFormat(Qt::PlainText);
    QFont hf = titleLbl->font();
    hf.setBold(true);
    hf.setPixelSize(28);
    titleLbl->setFont(hf);
    hdrRow->addWidget(titleLbl);

    if (nav.kind == ViewKind::Today)
    {
        auto* dateLbl = new QLabel(QDate::currentDate().toString(QStringLiteral("dddd, MMMM d")), host);
        QFont df = dateLbl->font();
        df.setBold(true);
        df.setPixelSize(24);
        dateLbl->setFont(df);
        dateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(mutedCss));
        hdrRow->addSpacing(8);
        hdrRow->addWidget(dateLbl);
    }
    if (nav.kind == ViewKind::Audio)
    {
        auto* subLbl = new QLabel(QStringLiteral("Open daily news briefings & podcasts"), host);
        subLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 13px;").arg(mutedCss));
        hdrRow->addSpacing(8);
        hdrRow->addWidget(subLbl, 0, Qt::AlignVCenter);
        hdrRow->addStretch(1);
        auto* addPodBtn = new QPushButton(QStringLiteral("Add Podcast Feed\u2026"), host);
        addPodBtn->setCursor(Qt::PointingHandCursor);
        connect(addPodBtn, &QPushButton::clicked, this, [this]() {
            openRegionsSourcesDialog(1, QStringLiteral("Audio"));
        });
        hdrRow->addWidget(addPodBtn);
    }
    else if (nav.kind == ViewKind::Sports)
    {
        hdrRow->addStretch(1);
        auto* leaguesBtn = new QPushButton(QStringLiteral("Follow Leagues\u2026"), host);
        leaguesBtn->setCursor(Qt::PointingHandCursor);
        connect(leaguesBtn, &QPushButton::clicked, this, &NewsWindow::openSportsLeaguesDialog);
        hdrRow->addWidget(leaguesBtn);
    }
    else
    {
        hdrRow->addStretch(1);
    }

    if (nav.kind == ViewKind::History && !items.isEmpty())
    {
        auto* clearBtn = new QPushButton(QStringLiteral("Clear History"), host);
        connect(clearBtn, &QPushButton::clicked, this, [this]() {
            if (m_store) m_store->clearHistory();
        });
        hdrRow->addWidget(clearBtn);
    }
    else if (nav.kind == ViewKind::Channel && m_store)
    {
        NewsBackend::NewsChannel ch;
        for (const auto& c : m_store->allChannels())
        {
            if (c.id == nav.key)
            {
                ch = c;
                break;
            }
        }
        if (!ch.id.isEmpty())
        {
            if (NewsBackend::isSafeHttpUrl(ch.siteUrl))
            {
                auto* webBtn = new QPushButton(QStringLiteral("Open Website"), host);
                connect(webBtn, &QPushButton::clicked, this, [this, url = ch.siteUrl]() { openUrlSafely(url); });
                hdrRow->addWidget(webBtn);
            }
            auto* blockBtn = new QPushButton(QStringLiteral("Block Channel"), host);
            connect(blockBtn, &QPushButton::clicked, this, [this, id = ch.id]() {
                if (m_store)
                {
                    m_store->setChannelBlocked(id, true);
                    navigateTo({ViewKind::Today, QString()}, true);
                }
            });
            hdrRow->addWidget(blockBtn);
        }
    }
    m_feedLayout->addLayout(hdrRow);

    if (nav.kind == ViewKind::Today || nav.kind == ViewKind::TopStories)
    {
        m_feedLayout->addWidget(makeCountryFilterBar(host));
    }
    else if (nav.kind == ViewKind::Sports)
    {
        m_feedLayout->addWidget(makeSportsFilterBar(host));
    }

    if (items.isEmpty())
    {
        auto* empty = new QLabel(host);
        empty->setWordWrap(true);
        empty->setAlignment(Qt::AlignCenter);
        empty->setStyleSheet(QStringLiteral("color: %1; padding: 48px 20px; font-size: 14px;").arg(mutedCss));
        if (m_store && m_store->isRefreshing())
        {
            empty->setText(QStringLiteral("Loading headlines from your selected regions\u2026"));
        }
        else if (nav.kind == ViewKind::Audio)
        {
            empty->setText(QStringLiteral("No audio briefings loaded yet. Click Refresh or add a custom podcast RSS feed."));
        }
        else if (nav.kind == ViewKind::Sports)
        {
            empty->setText(QStringLiteral("No sports stories match this filter. Try switching to All Sports or enabling UK/CA/AU/NZ sources."));
        }
        else if (nav.kind == ViewKind::Saved)
        {
            empty->setText(QStringLiteral("No saved stories yet. Right-click any story or open it in Reader Mode to save it for offline reading."));
        }
        else if (nav.kind == ViewKind::History)
        {
            empty->setText(QStringLiteral("Stories you open will appear here."));
        }
        else
        {
            empty->setText(QStringLiteral("No stories match this view. Try enabling more countries in Regions & Sources or clicking Refresh."));
        }
        m_feedLayout->addWidget(empty);
        m_feedLayout->addStretch(1);
        return;
    }

    if (nav.kind == ViewKind::Audio)
    {
        const int audioCols = activeGridColumns() >= 3 ? 2 : 1;
        const int showCount = qMin(items.size(), m_feedShownCount);
        auto* grid = new QGridLayout();
        grid->setSpacing(14);
        for (int c = 0; c < audioCols; ++c) grid->setColumnStretch(c, 1);
        for (int i = 0; i < showCount; ++i)
        {
            grid->addWidget(makeAudioEpisodeCard(items[i], host), i / audioCols, i % audioCols);
        }
        m_feedLayout->addLayout(grid);
        m_feedLayout->addStretch(1);
        return;
    }

    int gridStartIdx = 0;
    if (nav.kind == ViewKind::Today && items.size() >= 2)
    {
        auto* secLbl = new QLabel(QStringLiteral("TOP STORIES"), host);
        QFont sf = secLbl->font();
        sf.setBold(true);
        sf.setPixelSize(13);
        secLbl->setFont(sf);
        secLbl->setStyleSheet(QStringLiteral("color: %1; letter-spacing: 0.6px;").arg(accent.name(QColor::HexRgb)));
        m_feedLayout->addWidget(secLbl);

        auto* heroGrid = new QGridLayout();
        heroGrid->setSpacing(14);
        heroGrid->setColumnStretch(0, 1);
        heroGrid->setColumnStretch(1, 1);
        heroGrid->addWidget(makeHeroCard(items[0], host), 0, 0);
        heroGrid->addWidget(makeHeroCard(items[1], host), 0, 1);
        m_feedLayout->addLayout(heroGrid);
        gridStartIdx = 2;

        if (items.size() >= 5)
        {
            auto* compactGrid = new QGridLayout();
            compactGrid->setSpacing(12);
            for (int c = 0; c < 3; ++c)
            {
                compactGrid->setColumnStretch(c, 1);
                compactGrid->addWidget(makeCompactTopCard(items[2 + c], host), 0, c);
            }
            m_feedLayout->addLayout(compactGrid);
            gridStartIdx = 5;
        }

        if (gridStartIdx < items.size())
        {
            auto* fyLbl = new QLabel(QStringLiteral("FOR YOU"), host);
            QFont ff = fyLbl->font();
            ff.setBold(true);
            ff.setPixelSize(13);
            fyLbl->setFont(ff);
            fyLbl->setStyleSheet(QStringLiteral("color: %1; padding-top: 8px;").arg(finderCssColor(m_theme.textColor)));
            m_feedLayout->addWidget(fyLbl);
        }
    }

    const int remaining = items.size() - gridStartIdx;
    if (remaining > 0)
    {
        const int showCount = qMin(remaining, m_feedShownCount);
        auto* grid = new QGridLayout();
        grid->setSpacing(14);
        for (int c = 0; c < cols; ++c)
        {
            grid->setColumnStretch(c, 1);
        }
        for (int i = 0; i < showCount; ++i)
        {
            grid->addWidget(makeStoryCard(items[gridStartIdx + i], host), i / cols, i % cols);
        }
        m_feedLayout->addLayout(grid);

        if (showCount < remaining)
        {
            auto* moreRow = new QHBoxLayout();
            moreRow->addStretch(1);
            auto* loadMore = new QPushButton(
                QStringLiteral("Load More Stories (%1 remaining)").arg(remaining - showCount), host);
            loadMore->setCursor(Qt::PointingHandCursor);
            connect(loadMore, &QPushButton::clicked, this, [this]() {
                m_feedShownCount += kFeedPageSize;
                rebuildFeedView();
            });
            moreRow->addWidget(loadMore);
            moreRow->addStretch(1);
            m_feedLayout->addLayout(moreRow);
        }
    }

    m_feedLayout->addStretch(1);
}

void NewsWindow::registerThumbWidget(const QString& imageUrl, QLabel* label, int targetW, int targetH,
    const QColor& /*fallbackBg*/, const QString& /*fallbackText*/, bool roundAllCorners)
{
    if (imageUrl.isEmpty() || !label) return;
    const int rad = m_theme.era == FinderEra::LiquidGlass ? 13 : qMax(6, m_theme.controlRadius + 3);
    m_thumbBindings[imageUrl].append({label, targetW, targetH, roundAllCorners ? 8 : rad, roundAllCorners});
}

void NewsWindow::updateThumbLabelsForUrl(const QString& url)
{
    if (!m_store) return;
    const QPixmap pix = m_store->cachedThumbnail(url);
    if (pix.isNull()) return;

    if (m_hasActiveEpisode && m_activeEpisode.imageUrl == url && m_audioArt)
    {
        applyCroppedPixmap(m_audioArt, pix, 40, 40, 6, true);
    }

    if (m_hasReaderArticle && m_readerArticle.imageUrl == url && m_readerHeroImage)
    {
        const int w = qMin(720, qMax(360, m_readerScroll->viewport()->width() - 60));
        const int h = qRound(w * 9.0 / 16.0);
        applyCroppedPixmap(m_readerHeroImage, pix, w, h, 10, true);
        m_readerHeroImage->setVisible(true);
    }

    const auto it = m_thumbBindings.constFind(url);
    if (it == m_thumbBindings.cend()) return;
    for (const ThumbBinding& b : it.value())
    {
        if (b.label)
        {
            applyCroppedPixmap(b.label, pix, b.targetW, b.targetH, b.radius, b.roundAllCorners);
        }
    }
}

void NewsWindow::applyCroppedPixmap(QLabel* label, const QPixmap& src, int targetW, int targetH,
    int radius, bool roundAllCorners)
{
    if (!label || src.isNull() || targetW <= 0 || targetH <= 0)
    {
        return;
    }
    const int dpr = 2;
    const QSize outSize(targetW * dpr, targetH * dpr);
    const QPixmap scaled = src.scaled(outSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    if (scaled.isNull())
    {
        return;
    }

    QPixmap canvas(outSize);
    canvas.setDevicePixelRatio(dpr);
    canvas.fill(Qt::transparent);

    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath clip;
    if (roundAllCorners)
    {
        clip.addRoundedRect(QRectF(0, 0, targetW, targetH), radius, radius);
    }
    else
    {
        clip.moveTo(0, targetH);
        clip.lineTo(0, radius);
        clip.quadTo(0, 0, radius, 0);
        clip.lineTo(targetW - radius, 0);
        clip.quadTo(targetW, 0, targetW, radius);
        clip.lineTo(targetW, targetH);
        clip.closeSubpath();
    }
    p.setClipPath(clip);

    const int sx = qMax(0, (scaled.width() - outSize.width()) / 2);
    const int sy = qMax(0, (scaled.height() - outSize.height()) / 2);
    p.drawPixmap(QRect(0, 0, targetW, targetH), scaled, QRect(sx, sy, outSize.width(), outSize.height()));
    label->setPixmap(canvas);
}

void NewsWindow::showStoryContextMenu(const NewsBackend::NewsArticle& article, const QPoint& globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(finderMenuStylesheet(m_theme));

    menu.addAction(QStringLiteral("Read in News"), this, [this, article]() { openArticleInReader(article); });
    menu.addAction(QStringLiteral("Open in Browser"), this, [this, article]() { openUrlSafely(article.link); });
    const bool saved = m_store && m_store->isSaved(article.id);
    menu.addAction(saved ? QStringLiteral("Remove from Saved") : QStringLiteral("Save Story"), this,
        [this, article]() { toggleSaveStory(article); });

    menu.addSeparator();
    menu.addAction(QStringLiteral("Suggest More Like This"), this, [this, article]() {
        if (m_store) m_store->adjustAffinity(article.channelId, article.topic, +1);
    });
    menu.addAction(QStringLiteral("Suggest Less Like This"), this, [this, article]() {
        if (m_store) m_store->adjustAffinity(article.channelId, article.topic, -1);
    });

    menu.addSeparator();
    menu.addAction(QStringLiteral("Go to %1").arg(article.channelName), this, [this, article]() {
        navigateTo({ViewKind::Channel, article.channelId}, true);
    });
    if (m_store)
    {
        menu.addAction(QStringLiteral("Unfollow %1").arg(article.channelName), this, [this, article]() {
            m_store->setChannelFollowed(article.channelId, false);
        });
        menu.addAction(QStringLiteral("Block %1").arg(article.channelName), this, [this, article]() {
            m_store->setChannelBlocked(article.channelId, true);
        });
    }

    menu.addSeparator();
    menu.addAction(QStringLiteral("Copy Link"), this, [this, article]() { copyTextToClipboard(article.link); });
    menu.exec(globalPos);
}

void NewsWindow::openArticleInReader(const NewsBackend::NewsArticle& article)
{
    m_readerArticle = article;
    m_hasReaderArticle = true;
    m_hasReaderContent = false;
    m_readerLoading = true;
    if (m_store)
    {
        m_store->recordHistory(article);
    }
    populateReaderHeader(article);
    navigateTo({ViewKind::Reader, article.id}, true);
    m_readerScroll->verticalScrollBar()->setValue(0);
    if (m_store)
    {
        m_store->requestReaderArticle(article, false);
    }
}

void NewsWindow::populateReaderHeader(const NewsBackend::NewsArticle& article)
{
    m_readerBarPublisher->setText(QStringLiteral("%1 \u00B7 %2").arg(article.channelName, article.countryCode));
    m_readerEyebrow->setText(QStringLiteral("%1  \u00B7  %2").arg(article.channelName.toUpper(), article.topic.toUpper()));
    m_readerTitle->setText(article.title);
    m_readerStandfirst->setText(article.summary);
    m_readerStandfirst->setVisible(!article.summary.isEmpty());

    QStringList meta;
    if (!article.author.isEmpty()) meta.append(article.author);
    if (article.timestamp > 0)
    {
        meta.append(QDateTime::fromSecsSinceEpoch(article.timestamp).toString(QStringLiteral("MMM d, yyyy \u00B7 h:mm AP")));
    }
    m_readerMeta->setText(meta.join(QStringLiteral("  \u2022  ")));
    m_readerMeta->setVisible(!meta.isEmpty());

    m_readerNoticeFrame->setVisible(false);
    m_readerLoadingLabel->setVisible(true);
    m_readerBrowser->clear();

    if (m_store)
    {
        const auto& st = m_store->state();
        m_readerSerifBtn->setChecked(st.readerSerif);
        m_readerSerifBtn->setText(st.readerSerif ? QStringLiteral("Serif") : QStringLiteral("Sans"));
        const int idx = m_readerThemeCombo->findData(st.readerTheme);
        if (idx >= 0)
        {
            QSignalBlocker b(m_readerThemeCombo);
            m_readerThemeCombo->setCurrentIndex(idx);
        }
        const bool saved = m_store->isSaved(article.id);
        m_readerSaveBtn->setChecked(saved);
        m_readerSaveBtn->setText(saved ? QStringLiteral("Saved Offline") : QStringLiteral("Save Offline"));

        if (!article.imageUrl.isEmpty())
        {
            const QPixmap cached = m_store->cachedThumbnail(article.imageUrl);
            if (!cached.isNull())
            {
                const int w = qMin(720, qMax(360, m_readerScroll->viewport()->width() - 60));
                applyCroppedPixmap(m_readerHeroImage, cached, w, qRound(w * 9.0 / 16.0), 10, true);
                m_readerHeroImage->setVisible(true);
            }
            else
            {
                m_readerHeroImage->setVisible(false);
                m_store->requestThumbnail(article.imageUrl);
            }
        }
        else
        {
            m_readerHeroImage->setVisible(false);
        }
    }
    applyReaderAppearance();
}

void NewsWindow::renderReaderContent(const NewsBackend::NewsReaderContent& content)
{
    m_readerLoadingLabel->setVisible(false);
    if (!content.title.isEmpty()) m_readerTitle->setText(content.title);
    if (!content.standfirst.isEmpty())
    {
        m_readerStandfirst->setText(content.standfirst);
        m_readerStandfirst->setVisible(true);
    }
    if (!content.author.isEmpty() && !m_readerMeta->text().contains(content.author))
    {
        m_readerMeta->setText(m_readerMeta->text().isEmpty()
                                  ? content.author
                                  : (content.author + QStringLiteral("  \u2022  ") + m_readerMeta->text()));
        m_readerMeta->setVisible(true);
    }
    if (!content.heroImageUrl.isEmpty() && m_readerArticle.imageUrl.isEmpty() && m_store)
    {
        m_readerArticle.imageUrl = content.heroImageUrl;
        const QPixmap cached = m_store->cachedThumbnail(content.heroImageUrl);
        if (!cached.isNull())
        {
            const int w = qMin(720, qMax(360, m_readerScroll->viewport()->width() - 60));
            applyCroppedPixmap(m_readerHeroImage, cached, w, qRound(w * 9.0 / 16.0), 10, true);
            m_readerHeroImage->setVisible(true);
        }
        else
        {
            m_store->requestThumbnail(content.heroImageUrl);
        }
    }

    if (content.likelyTruncatedOrGated && !content.notice.isEmpty())
    {
        m_readerNoticeLabel->setText(content.notice);
        m_readerNoticeFrame->setVisible(true);
    }
    else
    {
        m_readerNoticeFrame->setVisible(false);
    }
    applyReaderAppearance();
}

void NewsWindow::showReaderError(const NewsBackend::NewsFetchError& error)
{
    m_readerLoadingLabel->setVisible(false);
    QString msg = QStringLiteral("Could not load article page (%1)").arg(error.errorDetail);
    if (error.httpStatus > 0)
    {
        msg += QStringLiteral(" [HTTP %1]").arg(error.httpStatus);
    }
    msg += QStringLiteral(". Open the article in your browser to view it directly.");
    m_readerNoticeLabel->setText(msg);
    m_readerNoticeFrame->setVisible(true);

    if (!m_readerArticle.summary.isEmpty())
    {
        m_readerContent = NewsBackend::NewsReaderContent();
        m_readerContent.articleId = m_readerArticle.id;
        m_readerContent.bodyHtml = QStringLiteral("<p>%1</p>").arg(m_readerArticle.summary.toHtmlEscaped());
        m_hasReaderContent = true;
        applyReaderAppearance();
    }
}

void NewsWindow::applyReaderAppearance()
{
    if (!m_readerCanvas || !m_store) return;
    const auto& st = m_store->state();
    QString mode = st.readerTheme;
    if (mode == QLatin1String("auto"))
    {
        mode = m_theme.dark ? QStringLiteral("dark") : QStringLiteral("light");
    }

    QColor bg(0xff, 0xff, 0xff);
    QColor fg(0x1d, 0x1d, 0x1f);
    QColor muted(0x63, 0x63, 0x66);
    QColor link = newsAccentForTheme(m_theme);
    if (mode == QLatin1String("sepia"))
    {
        bg = QColor(0xf8, 0xf1, 0xe3);
        fg = QColor(0x3b, 0x2f, 0x23);
        muted = QColor(0x73, 0x60, 0x4b);
        link = QColor(0x9a, 0x34, 0x12);
    }
    else if (mode == QLatin1String("dark"))
    {
        bg = QColor(0x1c, 0x1c, 0x1e);
        fg = QColor(0xe5, 0xe5, 0xea);
        muted = QColor(0x98, 0x98, 0x9f);
        link = QColor(0xff, 0x64, 0x82);
    }

    const QString family = st.readerSerif ? QStringLiteral("Georgia, 'Liberation Serif', serif")
                                          : QStringLiteral("'Inter', 'Noto Sans', sans-serif");
    m_readerCanvas->setStyleSheet(QStringLiteral("QWidget#newsReaderCanvas { background-color: %1; }").arg(bg.name()));
    m_readerEyebrow->setStyleSheet(QStringLiteral("color: %1;").arg(link.name()));
    m_readerTitle->setStyleSheet(
        QStringLiteral("color: %1; font-family: %2; font-size: 28px; font-weight: 700;").arg(fg.name(), family));
    m_readerStandfirst->setStyleSheet(
        QStringLiteral("color: %1; font-family: %2; font-size: 16px;").arg(muted.name(), family));
    m_readerMeta->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(muted.name()));
    m_readerLoadingLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; padding: 12px 0;").arg(muted.name()));
    m_readerBrowser->setStyleSheet(QStringLiteral("QTextBrowser { background: transparent; border: none; color: %1; }").arg(fg.name()));

    if (m_hasReaderContent)
    {
        const QString docHtml = QStringLiteral(
                                    "<html><head><style>"
                                    "body { font-family: %1; font-size: %2px; line-height: 1.62; color: %3; }"
                                    "p { margin: 0 0 14px 0; }"
                                    "h2, h3, h4 { margin: 22px 0 8px 0; font-weight: bold; }"
                                    "blockquote { margin: 14px 20px; padding-left: 12px; border-left: 3px solid %4; color: %5; }"
                                    "a { color: %4; text-decoration: none; }"
                                    "</style></head><body>%6</body></html>")
                                    .arg(family)
                                    .arg(st.readerFontSize)
                                    .arg(fg.name(), link.name(), muted.name(), m_readerContent.bodyHtml);
        m_readerBrowser->setHtml(docHtml);
        syncReaderBrowserHeight();
    }
}

void NewsWindow::syncReaderBrowserHeight()
{
    if (!m_readerBrowser || !m_readerBrowser->document()) return;
    const int w = qMax(260, m_readerBrowser->width());
    m_readerBrowser->document()->setTextWidth(w);
    const int h = static_cast<int>(std::ceil(m_readerBrowser->document()->size().height())) + 24;
    m_readerBrowser->setMinimumHeight(qMax(120, h));
    m_readerBrowser->setMaximumHeight(qMax(120, h));
}

void NewsWindow::openUrlSafely(const QString& url)
{
    if (NewsBackend::isSafeHttpUrl(url))
    {
        QDesktopServices::openUrl(QUrl(url));
    }
}

void NewsWindow::copyTextToClipboard(const QString& text)
{
    if (QClipboard* cb = QApplication::clipboard())
    {
        cb->setText(text);
    }
}

void NewsWindow::toggleSaveStory(const NewsBackend::NewsArticle& article)
{
    if (!m_store) return;
    if (m_store->isSaved(article.id))
    {
        m_store->removeSavedStory(article.id);
    }
    else
    {
        m_store->saveStory(article, (m_hasReaderArticle && m_readerArticle.id == article.id && m_hasReaderContent)
                                        ? m_readerContent
                                        : NewsBackend::NewsReaderContent());
    }
}

void NewsWindow::showErrorBanner(const QString& title, const QVector<NewsBackend::NewsFetchError>& errors)
{
    m_displayedErrors = errors;
    m_errorTitle->setText(title);
    m_errorOutput->setPlainText(NewsBackend::serializeErrorsReport(errors));
    m_errorCard->setVisible(true);
}

void NewsWindow::hideErrorBanner()
{
    m_displayedErrors.clear();
    m_errorCard->setVisible(false);
}

void NewsWindow::copyErrorsToClipboard()
{
    copyTextToClipboard(NewsBackend::serializeErrorsReport(m_displayedErrors));
    if (m_copyErrorBtn)
    {
        m_copyErrorBtn->setText(QStringLiteral("Copied"));
        QTimer::singleShot(1400, m_copyErrorBtn, [btn = m_copyErrorBtn]() {
            if (btn) btn->setText(QStringLiteral("Copy Error Report"));
        });
    }
}

void NewsWindow::openRegionsSourcesDialog(int initialTab, const QString& presetTopic)
{
    if (!m_store) return;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Regions & News Sources"));
    dlg.resize(660, 520);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme) + finderScrollBarStylesheet(m_theme) +
                      finderComboStylesheet(m_theme));

    auto* root = new QVBoxLayout(&dlg);
    auto* tabs = new QTabWidget(&dlg);
    root->addWidget(tabs, 1);

    // --- Tab 1: Countries & Regions ---
    auto* countriesTab = new QWidget(tabs);
    auto* cLay = new QVBoxLayout(countriesTab);
    cLay->setContentsMargins(14, 14, 14, 14);
    cLay->setSpacing(10);
    auto* cInfo = new QLabel(
        QStringLiteral("Choose which countries' open news sources appear in your Today feed. Changes refresh automatically when you close this dialog."),
        countriesTab);
    cInfo->setWordWrap(true);
    cLay->addWidget(cInfo);

    bool dirty = false;
    const QVector<NewsBackend::NewsChannel> builtIns = NewsBackend::builtInChannels();
    for (const NewsBackend::NewsCountry& country : NewsBackend::builtInCountries())
    {
        QStringList examples;
        int count = 0;
        for (const auto& ch : builtIns)
        {
            if (ch.countryCode == country.code && !ch.isAudio)
            {
                ++count;
                if (examples.size() < 4) examples.append(ch.name);
            }
        }
        auto* rowFrame = new QFrame(countriesTab);
        rowFrame->setStyleSheet(QStringLiteral("border: 1px solid %1; border-radius: 8px; padding: 6px;")
                                    .arg(finderCssColor(m_theme.divider)));
        auto* rfLay = new QVBoxLayout(rowFrame);
        rfLay->setSpacing(2);
        auto* cb = new QCheckBox(QStringLiteral("%1 (%2) \u2014 %3 sources").arg(country.name, country.code).arg(count),
            rowFrame);
        QFont cbf = cb->font();
        cbf.setBold(true);
        cb->setFont(cbf);
        cb->setChecked(m_store->isCountryEnabled(country.code));
        connect(cb, &QCheckBox::toggled, &dlg, [this, code = country.code, &dirty](bool on) {
            m_store->setCountryEnabled(code, on);
            dirty = true;
        });
        rfLay->addWidget(cb);

        auto* exLbl = new QLabel(examples.join(QStringLiteral(", ")), rowFrame);
        exLbl->setTextFormat(Qt::PlainText);
        exLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; border: none; padding-left: 22px;")
                                 .arg(finderCssColor(m_theme.mutedText)));
        rfLay->addWidget(exLbl);
        cLay->addWidget(rowFrame);
    }
    cLay->addStretch(1);
    tabs->addTab(countriesTab, QStringLiteral("Countries"));

    // --- Tab 2: Channels & Custom Feeds ---
    auto* channelsTab = new QWidget(tabs);
    auto* chLay = new QVBoxLayout(channelsTab);
    chLay->setContentsMargins(14, 14, 14, 14);
    chLay->setSpacing(10);

    auto* filterRow = new QHBoxLayout();
    filterRow->addWidget(new QLabel(QStringLiteral("Filter country:"), channelsTab));
    auto* filterCombo = new QComboBox(channelsTab);
    filterCombo->addItem(QStringLiteral("All Countries"), QString());
    for (const auto& c : NewsBackend::builtInCountries())
    {
        filterCombo->addItem(QStringLiteral("%1 (%2)").arg(c.name, c.code), c.code);
    }
    applyFinderComboPalette(filterCombo, m_theme);
    filterRow->addWidget(filterCombo);
    filterRow->addStretch(1);
    chLay->addLayout(filterRow);

    auto* chScroll = new QScrollArea(channelsTab);
    chScroll->setWidgetResizable(true);
    chScroll->setFrameShape(QFrame::NoFrame);
    auto* chListHost = new QWidget(chScroll);
    auto* chListLay = new QVBoxLayout(chListHost);
    chListLay->setSpacing(6);
    chScroll->setWidget(chListHost);
    chLay->addWidget(chScroll, 1);

    auto rebuildChannelRows = [this, &dlg, chListHost, chListLay, filterCombo, &dirty]() {
        clearLayout(chListLay);
        const QString codeFilter = filterCombo->currentData().toString();
        for (const auto& ch : m_store->allChannels())
        {
            if (!codeFilter.isEmpty() && ch.countryCode != codeFilter) continue;
            auto* row = new QHBoxLayout();
            auto* cb = new QCheckBox(QStringLiteral("%1  [%2 \u00B7 %3]").arg(ch.name, ch.countryCode, ch.topic), chListHost);
            cb->setChecked(ch.followed);
            connect(cb, &QCheckBox::toggled, &dlg, [this, id = ch.id, &dirty](bool on) {
                m_store->setChannelFollowed(id, on);
                dirty = true;
            });
            row->addWidget(cb, 1);
            if (!ch.builtIn)
            {
                auto* rmBtn = new QPushButton(QStringLiteral("Remove"), chListHost);
                connect(rmBtn, &QPushButton::clicked, &dlg, [this, id = ch.id, &dirty]() {
                    m_store->removeCustomChannel(id);
                    dirty = true;
                });
                row->addWidget(rmBtn);
            }
            chListLay->addLayout(row);
        }
        chListLay->addStretch(1);
    };
    connect(filterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg,
        [rebuildChannelRows](int) { rebuildChannelRows(); });
    rebuildChannelRows();

    // Add custom RSS/Atom feed box
    auto* addBox = new QGroupBox(QStringLiteral("Add Custom RSS / Atom Feed"), channelsTab);
    auto* form = new QFormLayout(addBox);
    auto* nameEdit = new QLineEdit(addBox);
    nameEdit->setPlaceholderText(QStringLiteral("Example: Scoop NZ"));
    auto* urlEdit = new QLineEdit(addBox);
    urlEdit->setPlaceholderText(QStringLiteral("https://example.com/rss.xml"));
    auto* countryCombo = new QComboBox(addBox);
    for (const auto& c : NewsBackend::builtInCountries())
    {
        countryCombo->addItem(QStringLiteral("%1 (%2)").arg(c.name, c.code), c.code);
    }
    applyFinderComboPalette(countryCombo, m_theme);
    auto* topicCombo = new QComboBox(addBox);
    topicCombo->addItem(QStringLiteral("Top Stories"));
    for (const QString& t : NewsBackend::standardTopics()) topicCombo->addItem(t);
    topicCombo->addItem(QStringLiteral("Audio"));
    if (!presetTopic.isEmpty())
    {
        const int idx = topicCombo->findText(presetTopic, Qt::MatchFixedString);
        if (idx >= 0) topicCombo->setCurrentIndex(idx);
    }
    applyFinderComboPalette(topicCombo, m_theme);
    auto* addErr = new QLabel(addBox);
    addErr->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 11px;"));
    auto* addBtn = new QPushButton(QStringLiteral("Add Feed"), addBox);
    connect(addBtn, &QPushButton::clicked, &dlg,
        [this, nameEdit, urlEdit, countryCombo, topicCombo, addErr, rebuildChannelRows, &dirty]() {
            QString err;
            if (!m_store->addCustomChannel(nameEdit->text(), urlEdit->text(),
                    countryCombo->currentData().toString(), topicCombo->currentText(), &err))
            {
                addErr->setText(err);
                return;
            }
            addErr->clear();
            nameEdit->clear();
            urlEdit->clear();
            dirty = true;
            rebuildChannelRows();
        });
    form->addRow(QStringLiteral("Name:"), nameEdit);
    form->addRow(QStringLiteral("Feed URL:"), urlEdit);
    form->addRow(QStringLiteral("Country:"), countryCombo);
    form->addRow(QStringLiteral("Topic:"), topicCombo);
    form->addRow(addErr, addBtn);
    chLay->addWidget(addBox);
    tabs->addTab(channelsTab, QStringLiteral("Channels"));

    // --- Tab 3: Blocked & OPML ---
    auto* advTab = new QWidget(tabs);
    auto* advLay = new QVBoxLayout(advTab);
    advLay->setContentsMargins(14, 14, 14, 14);
    advLay->setSpacing(10);

    auto* blockedBox = new QGroupBox(QStringLiteral("Blocked Channels"), advTab);
    auto* bLay = new QVBoxLayout(blockedBox);
    const QSet<QString> blockedIds = m_store->state().blockedChannelIds;
    if (blockedIds.isEmpty())
    {
        bLay->addWidget(new QLabel(QStringLiteral("No blocked channels."), blockedBox));
    }
    else
    {
        for (const QString& bid : blockedIds)
        {
            QString bname = bid;
            for (const auto& c : m_store->allChannels())
            {
                if (c.id == bid) bname = c.name;
            }
            auto* r = new QHBoxLayout();
            auto* bLbl = new QLabel(bname, blockedBox);
            bLbl->setTextFormat(Qt::PlainText);
            r->addWidget(bLbl, 1);
            auto* ub = new QPushButton(QStringLiteral("Unblock"), blockedBox);
            connect(ub, &QPushButton::clicked, &dlg, [this, bid, ub, &dirty]() {
                m_store->setChannelBlocked(bid, false);
                ub->setEnabled(false);
                ub->setText(QStringLiteral("Unblocked"));
                dirty = true;
            });
            r->addWidget(ub);
            bLay->addLayout(r);
        }
    }
    advLay->addWidget(blockedBox);

    auto* opmlBox = new QGroupBox(QStringLiteral("OPML Subscriptions"), advTab);
    auto* oLay = new QHBoxLayout(opmlBox);
    auto* opmlStatus = new QLabel(advTab);
    opmlStatus->setTextFormat(Qt::PlainText);
    auto* importBtn = new QPushButton(QStringLiteral("Import OPML\u2026"), opmlBox);
    connect(importBtn, &QPushButton::clicked, &dlg, [this, &dlg, opmlStatus, &dirty]() {
        const QString path = QFileDialog::getOpenFileName(&dlg, QStringLiteral("Import OPML"),
            QString(), QStringLiteral("OPML Files (*.opml *.xml);;All Files (*)"));
        if (path.isEmpty()) return;
        constexpr qint64 kMaxOpmlBytes = 2 * 1024 * 1024;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
        {
            opmlStatus->setText(QStringLiteral("Could not open file: %1").arg(f.errorString()));
            return;
        }
        const QByteArray raw = f.read(kMaxOpmlBytes + 1);
        if (raw.size() > kMaxOpmlBytes)
        {
            opmlStatus->setText(QStringLiteral("OPML file exceeds 2 MB limit."));
            return;
        }
        QString err;
        const int added = m_store->importOpmlChannels(raw, &err);
        if (!err.isEmpty())
        {
            opmlStatus->setText(err);
        }
        else
        {
            opmlStatus->setText(QStringLiteral("Imported %1 new feed(s).").arg(added));
            if (added > 0) dirty = true;
        }
    });
    auto* exportBtn = new QPushButton(QStringLiteral("Export OPML\u2026"), opmlBox);
    connect(exportBtn, &QPushButton::clicked, &dlg, [this, &dlg, opmlStatus]() {
        const QString path = QFileDialog::getSaveFileName(&dlg, QStringLiteral("Export OPML"),
            QStringLiteral("mavernix-news-subscriptions.opml"), QStringLiteral("OPML Files (*.opml *.xml)"));
        if (path.isEmpty()) return;
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly))
        {
            opmlStatus->setText(QStringLiteral("Could not write file: %1").arg(f.errorString()));
            return;
        }
        const QByteArray out = NewsBackend::exportOpml(m_store->activeNewsChannels());
        if (f.write(out) != out.size() || !f.commit())
        {
            opmlStatus->setText(QStringLiteral("Could not save file: %1").arg(f.errorString()));
            return;
        }
        opmlStatus->setText(QStringLiteral("Exported OPML to %1.").arg(path));
    });
    oLay->addWidget(importBtn);
    oLay->addWidget(exportBtn);
    oLay->addStretch(1);
    advLay->addWidget(opmlBox);
    advLay->addWidget(opmlStatus);

    auto* resetBtn = new QPushButton(QStringLiteral("Reset Suggest More / Less Weights"), advTab);
    connect(resetBtn, &QPushButton::clicked, &dlg, [this, opmlStatus]() {
        m_store->resetPersonalization();
        opmlStatus->setText(QStringLiteral("Personalization weights reset."));
    });
    advLay->addWidget(resetBtn);
    advLay->addStretch(1);
    tabs->addTab(advTab, QStringLiteral("Blocked && OPML"));

    tabs->setCurrentIndex(qBound(0, initialTab, tabs->count() - 1));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::accept);
    root->addWidget(buttons);

    dlg.exec();
    if (dirty && m_store)
    {
        rebuildSidebar();
        m_store->refreshAll();
    }
}

QWidget* NewsWindow::makeSportsFilterBar(QWidget* parent)
{
    auto* wrap = new QWidget(parent);
    auto* flow = new QGridLayout(wrap);
    flow->setContentsMargins(0, 0, 0, 4);
    flow->setHorizontalSpacing(6);
    flow->setVerticalSpacing(6);

    const bool hasFollowed = m_store && !m_store->state().followedSportsLeagues.isEmpty();
    if (m_sportsFilter == QLatin1String("__my__") && !hasFollowed)
    {
        m_sportsFilter.clear();
    }

    QVector<QPair<QString, QString>> chips;
    chips.append({QStringLiteral("All Sports"), QString()});
    if (hasFollowed)
    {
        chips.append({QStringLiteral("My Sports"), QStringLiteral("__my__")});
    }
    for (const QString& league : NewsBackend::standardSportsLeagues())
    {
        chips.append({league, league});
    }

    const int perRow = qMax(5, (width() - (m_sidebarVisible ? 232 : 0)) / 92);
    for (int i = 0; i < chips.size(); ++i)
    {
        const QString label = chips[i].first;
        const QString key = chips[i].second;
        auto* btn = new QPushButton(label, wrap);
        btn->setObjectName(QStringLiteral("newsChipBtn"));
        btn->setCheckable(true);
        btn->setChecked(m_sportsFilter == key);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, key]() {
            m_sportsFilter = key;
            m_feedShownCount = kFeedPageSize;
            rebuildFeedView();
        });
        flow->addWidget(btn, i / perRow, i % perRow);
    }
    flow->setColumnStretch(perRow, 1);
    return wrap;
}

QWidget* NewsWindow::makeAudioEpisodeCard(const NewsBackend::NewsArticle& episode, QWidget* parent)
{
    const int rad = m_theme.era == FinderEra::LiquidGlass ? 13 : qMax(6, m_theme.controlRadius + 2);
    const bool isPlayingThis = m_hasActiveEpisode && m_activeEpisode.id == episode.id &&
                               m_audioPlayer && m_audioPlayer->playbackState() == QMediaPlayer::PlayingState;
    auto* card = new StoryCardFrame(
        [this, episode]() { playAudioEpisode(episode); },
        [this, episode](const QPoint& globalPos) {
            QMenu menu(this);
            menu.setStyleSheet(finderMenuStylesheet(m_theme));
            menu.addAction(QStringLiteral("Play Episode"), this, [this, episode]() { playAudioEpisode(episode); });
            if (NewsBackend::isSafeHttpUrl(episode.link))
            {
                menu.addAction(QStringLiteral("Open Show Page in Browser"), this,
                    [this, episode]() { openUrlSafely(episode.link); });
            }
            if (!episode.audioUrl.isEmpty())
            {
                menu.addAction(QStringLiteral("Copy Audio URL"), this,
                    [this, episode]() { copyTextToClipboard(episode.audioUrl); });
            }
            menu.exec(globalPos);
        },
        parent);
    card->setObjectName(QStringLiteral("newsAudioCard"));
    card->setStyleSheet(cardStyleSheet(m_theme, QStringLiteral("newsAudioCard"), rad));

    auto* h = new QHBoxLayout(card);
    h->setContentsMargins(12, 12, 12, 12);
    h->setSpacing(12);

    auto* art = new QLabel(card);
    art->setFixedSize(76, 76);
    art->setAlignment(Qt::AlignCenter);
    registerThumbWidget(episode.imageUrl, art, 76, 76, episode.brandColor, episode.channelName, true);
    if (!episode.imageUrl.isEmpty() && m_store)
    {
        const QPixmap cached = m_store->cachedThumbnail(episode.imageUrl);
        if (!cached.isNull())
        {
            applyCroppedPixmap(art, cached, 76, 76, 10, true);
        }
        else
        {
            art->setPixmap(paintPlaceholderBanner(episode.channelName, episode.brandColor, 76, 76, 10, true));
            m_store->requestThumbnail(episode.imageUrl);
        }
    }
    else
    {
        art->setPixmap(paintPlaceholderBanner(episode.channelName, episode.brandColor, 76, 76, 10, true));
    }
    h->addWidget(art, 0, Qt::AlignTop);

    auto* v = new QVBoxLayout();
    v->setSpacing(4);
    v->addWidget(makePublisherRow(episode, card));

    auto* title = new WrappedCardLabel(episode.title, card);
    QFont tf = title->font();
    tf.setBold(true);
    tf.setPixelSize(14);
    title->setFont(tf);
    v->addWidget(title);

    if (!episode.summary.isEmpty())
    {
        QString snip = episode.summary;
        if (snip.length() > 140) snip = snip.left(137).trimmed() + QStringLiteral("\u2026");
        auto* sum = new WrappedCardLabel(snip, card);
        sum->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(finderCssColor(m_theme.mutedText)));
        v->addWidget(sum);
    }

    v->addStretch(1);
    auto* foot = new QHBoxLayout();
    QStringList meta;
    const QString age = NewsBackend::formatAge(episode.timestamp, QDateTime::currentSecsSinceEpoch());
    if (!age.isEmpty()) meta.append(age);
    if (!episode.duration.isEmpty()) meta.append(episode.duration);
    auto* metaLbl = new ElidedLabel(meta.join(QStringLiteral(" \u00B7 ")), card);
    metaLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(finderCssColor(m_theme.mutedText)));
    foot->addWidget(metaLbl, 1);

    auto* playBtn = new QPushButton(isPlayingThis ? QStringLiteral("Playing") : QStringLiteral("Play"), card);
    playBtn->setObjectName(QStringLiteral("newsPrimaryBtn"));
    playBtn->setEnabled(!episode.audioUrl.isEmpty());
    playBtn->setCursor(Qt::PointingHandCursor);
    connect(playBtn, &QPushButton::clicked, this, [this, episode]() { playAudioEpisode(episode); });
    foot->addWidget(playBtn);
    v->addLayout(foot);

    h->addLayout(v, 1);
    return card;
}

void NewsWindow::ensureAudioPlayer()
{
    if (m_audioPlayer && m_audioOutput)
    {
        return;
    }
    m_audioOutput = new QAudioOutput(this);
    m_audioOutput->setVolume(1.0f);
    m_audioPlayer = new QMediaPlayer(this);
    m_audioPlayer->setAudioOutput(m_audioOutput);

    connect(m_audioPlayer, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState) {
        updateAudioPlayButton();
        if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == ViewKind::Audio)
        {
            rebuildFeedView();
        }
    });
    connect(m_audioPlayer, &QMediaPlayer::positionChanged, this, [this](qint64 pos) {
        if (!m_audioSeeking && m_audioSlider)
        {
            m_audioSlider->setValue(static_cast<int>(qMin<qint64>(pos, m_audioSlider->maximum())));
        }
        updateAudioTimeLabel(pos, m_audioPlayer ? m_audioPlayer->duration() : 0);
    });
    connect(m_audioPlayer, &QMediaPlayer::durationChanged, this, [this](qint64 dur) {
        if (m_audioSlider)
        {
            m_audioSlider->setRange(0, static_cast<int>(qMax<qint64>(0, dur)));
        }
        updateAudioTimeLabel(m_audioPlayer ? m_audioPlayer->position() : 0, dur);
    });
    connect(m_audioPlayer, &QMediaPlayer::errorOccurred, this,
        [this](QMediaPlayer::Error /*err*/, const QString& msg) {
            if (m_audioError)
            {
                m_audioError->setText(msg.isEmpty() ? QStringLiteral("Playback error.") : msg);
                m_audioError->setVisible(true);
            }
        });
}

void NewsWindow::playAudioEpisode(const NewsBackend::NewsArticle& episode)
{
    if (!NewsBackend::isSafeHttpUrl(episode.audioUrl))
    {
        if (m_audioBar && m_audioError)
        {
            m_audioBar->setVisible(true);
            m_audioTitle->setText(episode.title);
            m_audioSubtitle->setText(episode.channelName);
            m_audioError->setText(QStringLiteral("Episode has no valid http/https audio URL."));
            m_audioError->setVisible(true);
        }
        return;
    }

    ensureAudioPlayer();
    const bool sameEpisode = m_hasActiveEpisode && m_activeEpisode.id == episode.id;
    if (sameEpisode)
    {
        if (m_audioPlayer->playbackState() == QMediaPlayer::PlayingState)
        {
            m_audioPlayer->pause();
        }
        else
        {
            m_audioPlayer->play();
        }
        return;
    }

    m_activeEpisode = episode;
    m_hasActiveEpisode = true;
    m_audioBar->setVisible(true);
    m_audioTitle->setText(episode.title);
    m_audioSubtitle->setText(QStringLiteral("%1 \u00B7 %2").arg(episode.channelName, episode.countryCode));
    m_audioError->clear();
    m_audioError->setVisible(false);

    if (m_store && !episode.imageUrl.isEmpty())
    {
        const QPixmap cached = m_store->cachedThumbnail(episode.imageUrl);
        if (!cached.isNull())
        {
            applyCroppedPixmap(m_audioArt, cached, 40, 40, 6, true);
        }
        else
        {
            m_audioArt->setPixmap(paintPlaceholderBanner(episode.channelName, episode.brandColor, 40, 40, 6, true));
            m_store->requestThumbnail(episode.imageUrl);
        }
    }
    else
    {
        m_audioArt->setPixmap(paintPlaceholderBanner(episode.channelName, episode.brandColor, 40, 40, 6, true));
    }

    m_audioSlider->setRange(0, 0);
    m_audioSlider->setValue(0);
    updateAudioTimeLabel(0, 0);
    if (!m_store)
    {
        return;
    }
    const QString requestedId = episode.id;
    QPointer<NewsWindow> self(this);
    m_store->resolvePublicMediaUrl(QUrl(episode.audioUrl), [self, requestedId](const QUrl& resolved, const QString& err) {
        if (!self || !self->m_hasActiveEpisode || self->m_activeEpisode.id != requestedId)
        {
            return;
        }
        if (!resolved.isValid() || !NewsBackend::isSafeHttpUrl(resolved.toString(QUrl::FullyEncoded)))
        {
            if (self->m_audioError)
            {
                self->m_audioError->setText(err.isEmpty() ? QStringLiteral("Blocked unsafe audio URL.") : err);
                self->m_audioError->setVisible(true);
            }
            return;
        }
        const QUrl proxyUrl = self->m_store ? self->m_store->createAudioProxyUrl(resolved) : QUrl();
        if (!proxyUrl.isValid())
        {
            if (self->m_audioError)
            {
                self->m_audioError->setText(QStringLiteral("Could not initialize local audio proxy."));
                self->m_audioError->setVisible(true);
            }
            return;
        }
        self->m_audioPlayer->setSource(proxyUrl);
        self->m_audioPlayer->play();
        self->updateAudioPlayButton();
    });
}

void NewsWindow::stopAndHideAudioBar()
{
    if (m_audioPlayer)
    {
        m_audioPlayer->stop();
        m_audioPlayer->setSource(QUrl());
    }
    if (m_store)
    {
        m_store->stopAudioProxy();
    }
    m_hasActiveEpisode = false;
    if (m_audioBar) m_audioBar->setVisible(false);
    if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == ViewKind::Audio)
    {
        rebuildFeedView();
    }
}

void NewsWindow::updateAudioPlayButton()
{
    if (!m_audioPlayBtn || !m_audioPlayer) return;
    m_audioPlayBtn->setText(
        m_audioPlayer->playbackState() == QMediaPlayer::PlayingState
            ? QStringLiteral("Pause")
            : QStringLiteral("Play"));
}

void NewsWindow::updateAudioTimeLabel(qint64 posMs, qint64 durMs)
{
    if (!m_audioTime) return;
    m_audioTime->setText(QStringLiteral("%1 / %2").arg(formatDurationMs(posMs), formatDurationMs(durMs)));
}

void NewsWindow::cycleAudioSpeed()
{
    static const qreal kSpeeds[] = {1.0, 1.25, 1.5, 2.0};
    m_audioSpeedIdx = (m_audioSpeedIdx + 1) % 4;
    const qreal rate = kSpeeds[m_audioSpeedIdx];
    if (m_audioPlayer)
    {
        m_audioPlayer->setPlaybackRate(rate);
    }
    if (m_audioSpeedBtn)
    {
        m_audioSpeedBtn->setText(QStringLiteral("%1\u00D7").arg(rate));
    }
}

void NewsWindow::openNotificationsDialog()
{
    if (!m_store) return;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Notifications"));
    dlg.resize(520, 520);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme) + finderScrollBarStylesheet(m_theme));

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(10);

    auto* hdr = new QLabel(
        QStringLiteral("Choose which channels send desktop notifications when new headlines arrive (checked every 15 minutes while News is open)."),
        &dlg);
    hdr->setWordWrap(true);
    hdr->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(finderCssColor(m_theme.mutedText)));
    root->addWidget(hdr);

    auto* scroll = new QScrollArea(&dlg);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* host = new QWidget(scroll);
    auto* listLay = new QVBoxLayout(host);
    listLay->setContentsMargins(2, 2, 2, 2);
    listLay->setSpacing(6);

    auto addSectionHeader = [&](const QString& text) {
        auto* lbl = new QLabel(text, host);
        QFont f = lbl->font();
        f.setBold(true);
        f.setPixelSize(12);
        lbl->setFont(f);
        lbl->setStyleSheet(QStringLiteral("padding-top: 6px;"));
        listLay->addWidget(lbl);
    };

    auto addChannelRow = [&](const NewsBackend::NewsChannel& ch) {
        auto* row = new QHBoxLayout();
        row->setSpacing(10);
        auto* badge = new QLabel(host);
        badge->setPixmap(paintChannelBadge(ch.name, ch.brandColor, 22));
        badge->setFixedSize(22, 22);
        row->addWidget(badge);

        auto* nameLbl = new QLabel(QStringLiteral("%1  (%2)").arg(ch.name, ch.countryCode), host);
        row->addWidget(nameLbl, 1);

        auto* cb = new QCheckBox(QStringLiteral("Notify"), host);
        cb->setChecked(m_store->isChannelNotifyEnabled(ch.id));
        connect(cb, &QCheckBox::toggled, &dlg, [this, id = ch.id](bool on) {
            m_store->setChannelNotifyEnabled(id, on);
        });
        row->addWidget(cb);
        listLay->addLayout(row);
    };

    QVector<NewsBackend::NewsChannel> followed;
    QVector<NewsBackend::NewsChannel> others;
    for (const auto& ch : m_store->allChannels())
    {
        if (ch.isAudio) continue;
        if (ch.followed) followed.append(ch);
        else others.append(ch);
    }

    if (!followed.isEmpty())
    {
        addSectionHeader(QStringLiteral("Channels You Follow"));
        for (const auto& ch : followed) addChannelRow(ch);
    }
    if (!others.isEmpty())
    {
        addSectionHeader(QStringLiteral("More Channels"));
        for (const auto& ch : others) addChannelRow(ch);
    }
    listLay->addStretch(1);
    scroll->setWidget(host);
    root->addWidget(scroll, 1);

    auto* statusLbl = new QLabel(&dlg);
    statusLbl->setWordWrap(true);
    statusLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(finderCssColor(m_theme.mutedText)));
    root->addWidget(statusLbl);

    auto* foot = new QHBoxLayout();
    auto* testBtn = new QPushButton(QStringLiteral("Send Test Notification"), &dlg);
    connect(testBtn, &QPushButton::clicked, &dlg, [statusLbl]() {
        const bool ok = NewsBackend::sendDesktopNotification(
            QStringLiteral("Mavernix News"),
            QStringLiteral("Desktop notifications are enabled for selected channels."));
        statusLbl->setText(ok ? QStringLiteral("Test notification sent.")
                              : QStringLiteral("Notification daemon (org.freedesktop.Notifications) is unavailable."));
    });
    foot->addWidget(testBtn);
    foot->addStretch(1);
    auto* doneBtn = new QPushButton(QStringLiteral("Done"), &dlg);
    doneBtn->setObjectName(QStringLiteral("newsPrimaryBtn"));
    connect(doneBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    foot->addWidget(doneBtn);
    root->addLayout(foot);

    dlg.exec();
}

void NewsWindow::openSportsLeaguesDialog()
{
    if (!m_store) return;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Follow Sports Leagues"));
    dlg.resize(380, 420);
    dlg.setStyleSheet(finderDialogStylesheet(m_theme) + finderScrollBarStylesheet(m_theme));

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(10);

    auto* info = new QLabel(
        QStringLiteral("Select leagues or sports to include in your My Sports filter."),
        &dlg);
    info->setWordWrap(true);
    info->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(finderCssColor(m_theme.mutedText)));
    root->addWidget(info);

    for (const QString& league : NewsBackend::standardSportsLeagues())
    {
        auto* cb = new QCheckBox(league, &dlg);
        cb->setChecked(m_store->isSportsLeagueFollowed(league));
        connect(cb, &QCheckBox::toggled, &dlg, [this, league](bool on) {
            m_store->setSportsLeagueFollowed(league, on);
        });
        root->addWidget(cb);
    }
    root->addStretch(1);

    auto* doneBtn = new QPushButton(QStringLiteral("Done"), &dlg);
    doneBtn->setObjectName(QStringLiteral("newsPrimaryBtn"));
    connect(doneBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    root->addWidget(doneBtn, 0, Qt::AlignRight);

    dlg.exec();
    if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == ViewKind::Sports)
    {
        rebuildFeedView();
    }
}
