#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"
#include "app-store-window.hpp"

#include "store.hpp"
#include "window-state.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace
{

QString detectDistroRepoName()
{
    QFile file(QStringLiteral("/etc/os-release"));
    if (file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QString id;
        QString name;
        while (!file.atEnd())
        {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.startsWith(QLatin1String("ID=")))
            {
                id = line.mid(3).remove(QLatin1Char('"')).remove(QLatin1Char('\'')).trimmed().toLower();
            }
            else if (line.startsWith(QLatin1String("NAME=")))
            {
                name = line.mid(5).remove(QLatin1Char('"')).remove(QLatin1Char('\'')).trimmed();
            }
        }
        if (id == QLatin1String("manjaro")) return QStringLiteral("Manjaro");
        if (id == QLatin1String("arch")) return QStringLiteral("Arch");
        if (id == QLatin1String("endeavouros")) return QStringLiteral("EndeavourOS");
        if (id == QLatin1String("cachyos")) return QStringLiteral("CachyOS");
        if (!name.isEmpty())
        {
            const QString clean = name.section(QLatin1Char(' '), 0, 0).trimmed();
            if (!clean.isEmpty())
            {
                return clean;
            }
        }
    }
    return QStringLiteral("System");
}

const QString& distroRepoName()
{
    static const QString kName = detectDistroRepoName();
    return kName;
}

constexpr int kRoleKind = Qt::UserRole;
constexpr int kRoleKey = Qt::UserRole + 1;
constexpr int kRoleIconId = Qt::UserRole + 2;

constexpr int kItemHeader = 0;
constexpr int kItemDiscover = 1;
constexpr int kItemCategory = 2;
constexpr int kItemInstalled = 3;
constexpr int kItemUpdates = 4;
constexpr int kItemArtcraft = 5;
constexpr int kItemExtensions = 6;

constexpr int kBrowsePageSize = 60;

QPixmap paintStoreGlyph(const QString& id, const QColor& color, int sizePx = 18)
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
    else if (id == QLatin1String("discover"))
    {
        // Filled 5-point star
        QPainterPath star;
        const qreal cx = 9.0, cy = 9.2;
        const qreal rOuter = 7.4, rInner = 3.2;
        for (int i = 0; i < 10; ++i)
        {
            const qreal r = (i % 2 == 0) ? rOuter : rInner;
            const qreal ang = (-90.0 + i * 36.0) * 3.14159265358979323846 / 180.0;
            const QPointF pt(cx + r * std::cos(ang), cy + r * std::sin(ang));
            if (i == 0) star.moveTo(pt);
            else star.lineTo(pt);
        }
        star.closeSubpath();
        p.setPen(QPen(color, 0.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(color);
        p.drawPath(star);
    }
    else if (id == QLatin1String("installed"))
    {
        // 2x2 rounded square grid (matches macOS Categories/Apps glyph)
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2.4, 2.4, 5.7, 5.7), 1.6, 1.6);
        p.drawRoundedRect(QRectF(9.9, 2.4, 5.7, 5.7), 1.6, 1.6);
        p.drawRoundedRect(QRectF(2.4, 9.9, 5.7, 5.7), 1.6, 1.6);
        p.drawRoundedRect(QRectF(9.9, 9.9, 5.7, 5.7), 1.6, 1.6);
    }
    else if (id == QLatin1String("updates"))
    {
        // Dual circular sync arrows
        p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        const QRectF arcRect(3.2, 3.2, 11.6, 11.6);
        p.drawArc(arcRect, 30 * 16, 130 * 16);
        p.drawArc(arcRect, 210 * 16, 130 * 16);
        // Arrowheads
        p.drawLine(QPointF(14.0, 6.2), QPointF(14.5, 3.3));
        p.drawLine(QPointF(14.0, 6.2), QPointF(11.3, 5.3));
        p.drawLine(QPointF(4.0, 11.8), QPointF(3.5, 14.7));
        p.drawLine(QPointF(4.0, 11.8), QPointF(6.7, 12.7));
    }
    else if (id == QLatin1String("artcraft"))
    {
        // Stylized 4-point sparkle / creative diamond glyph
        QPainterPath sparkle;
        const qreal cx = 9.0, cy = 9.0;
        sparkle.moveTo(cx, 2.0);
        sparkle.quadTo(cx + 1.4, cy - 1.4, 16.0, cy);
        sparkle.quadTo(cx + 1.4, cy + 1.4, cx, 16.0);
        sparkle.quadTo(cx - 1.4, cy + 1.4, 2.0, cy);
        sparkle.quadTo(cx - 1.4, cy - 1.4, cx, 2.0);
        sparkle.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(sparkle);
        // Small secondary star top-right
        QPainterPath dot;
        dot.moveTo(14.3, 2.0);
        dot.quadTo(14.8, 3.2, 16.0, 3.7);
        dot.quadTo(14.8, 4.2, 14.3, 5.4);
        dot.quadTo(13.8, 4.2, 12.6, 3.7);
        dot.quadTo(13.8, 3.2, 14.3, 2.0);
        dot.closeSubpath();
        p.drawPath(dot);
    }
    else if (id == QLatin1String("extensions"))
    {
        // Puzzle / modular blocks glyph
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2.5, 5.5, 8.2, 8.2), 1.8, 1.8);
        p.drawEllipse(QRectF(4.9, 2.9, 3.6, 3.6));
        p.drawEllipse(QRectF(9.2, 7.8, 3.6, 3.6));
        p.drawRoundedRect(QRectF(11.8, 3.0, 3.6, 3.6), 1.0, 1.0);
        p.setBrush(QColor(0, 0, 0, 0));
    }
    else if (id == QLatin1String("AudioVideo"))
    {
        // Beamed eighth notes (Music)
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QRectF(2.2, 11.4, 4.6, 3.6));
        p.drawEllipse(QRectF(10.0, 10.2, 4.6, 3.6));
        p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(6.2, 12.9), QPointF(6.2, 4.6));
        p.drawLine(QPointF(14.0, 11.7), QPointF(14.0, 3.4));
        QPainterPath beam;
        beam.moveTo(6.2, 4.2);
        beam.lineTo(14.0, 3.0);
        beam.lineTo(14.0, 5.2);
        beam.lineTo(6.2, 6.4);
        beam.closeSubpath();
        p.setPen(Qt::NoPen);
        p.drawPath(beam);
    }
    else if (id == QLatin1String("Development"))
    {
        // Angled hammer (Develop)
        p.save();
        p.translate(9.0, 9.0);
        p.rotate(-45.0);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(-1.4, -2.5, 2.8, 9.6), 1.1, 1.1);
        QPainterPath head;
        head.moveTo(-5.2, -5.8);
        head.lineTo(2.4, -5.8);
        head.quadTo(5.6, -5.8, 6.0, -3.4);
        head.lineTo(4.0, -3.4);
        head.quadTo(3.4, -3.6, 2.2, -3.0);
        head.lineTo(2.2, -2.2);
        head.lineTo(-4.0, -2.2);
        head.lineTo(-5.2, -3.2);
        head.closeSubpath();
        p.drawPath(head);
        p.restore();
    }
    else if (id == QLatin1String("Games"))
    {
        // Angled rocket ship (Games / Play)
        p.save();
        p.translate(9.0, 9.0);
        p.rotate(42.0);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPainterPath body;
        body.moveTo(0.0, -7.2);
        body.quadTo(3.6, -3.0, 3.2, 3.6);
        body.lineTo(-3.2, 3.6);
        body.quadTo(-3.6, -3.0, 0.0, -7.2);
        body.closeSubpath();
        p.drawPath(body);
        // Side fins
        QPainterPath lfin;
        lfin.moveTo(-3.0, 0.6);
        lfin.lineTo(-5.6, 3.8);
        lfin.lineTo(-3.0, 3.6);
        lfin.closeSubpath();
        p.drawPath(lfin);
        QPainterPath rfin;
        rfin.moveTo(3.0, 0.6);
        rfin.lineTo(5.6, 3.8);
        rfin.lineTo(3.0, 3.6);
        rfin.closeSubpath();
        p.drawPath(rfin);
        // Exhaust flame
        QPainterPath flame;
        flame.moveTo(-1.5, 4.2);
        flame.lineTo(0.0, 7.2);
        flame.lineTo(1.5, 4.2);
        flame.closeSubpath();
        p.drawPath(flame);
        // Porthole window cutout
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.drawEllipse(QRectF(-1.3, -2.6, 2.6, 2.6));
        p.restore();
    }
    else if (id == QLatin1String("Graphics"))
    {
        // Angled paintbrush (Create)
        p.save();
        p.translate(9.0, 9.0);
        p.rotate(45.0);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        // Handle
        p.drawRoundedRect(QRectF(-1.5, -7.4, 3.0, 7.2), 1.3, 1.3);
        // Ferrule
        p.drawRoundedRect(QRectF(-3.4, -0.4, 6.8, 2.6), 0.7, 0.7);
        // Bristles
        QPainterPath bristles;
        bristles.moveTo(-3.4, 2.6);
        bristles.lineTo(3.4, 2.6);
        bristles.lineTo(4.0, 6.8);
        bristles.quadTo(0.0, 7.6, -4.0, 6.8);
        bristles.closeSubpath();
        p.drawPath(bristles);
        // Bristle notch lines
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.setPen(QPen(Qt::transparent, 0.9, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(-1.2, 4.5), QPointF(-1.3, 7.2));
        p.drawLine(QPointF(1.2, 4.5), QPointF(1.3, 7.2));
        p.restore();
    }
    else if (id == QLatin1String("Network"))
    {
        // Overlapping chat bubbles (Social / Internet)
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QRectF(2.0, 3.6, 9.6, 7.4));
        QPainterPath t1;
        t1.moveTo(3.6, 9.6);
        t1.lineTo(2.4, 12.6);
        t1.lineTo(6.2, 10.6);
        t1.closeSubpath();
        p.drawPath(t1);
        // Front bubble outline gap
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.drawEllipse(QRectF(5.8, 6.4, 10.8, 8.2));
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setBrush(color);
        p.drawEllipse(QRectF(6.8, 7.2, 9.0, 6.8));
        QPainterPath t2;
        t2.moveTo(14.2, 12.8);
        t2.lineTo(15.6, 15.2);
        t2.lineTo(11.8, 13.4);
        t2.closeSubpath();
        p.drawPath(t2);
    }
    else if (id == QLatin1String("Office"))
    {
        // Briefcase (Business / Office)
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2.2, 5.4, 13.6, 9.8), 2.0, 2.0);
        p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(6.3, 3.2, 5.4, 3.2), 1.0, 1.0);
        // Mid flap line & clasp cutout
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.setPen(QPen(Qt::transparent, 0.9));
        p.drawLine(QPointF(2.2, 9.4), QPointF(15.8, 9.4));
        p.setBrush(Qt::transparent);
        p.drawRoundedRect(QRectF(7.8, 8.5, 2.4, 2.0), 0.5, 0.5);
    }
    else if (id == QLatin1String("System"))
    {
        // 8-tooth gear
        p.save();
        p.translate(9.0, 9.0);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        for (int i = 0; i < 8; ++i)
        {
            p.save();
            p.rotate(i * 45.0);
            p.drawRoundedRect(QRectF(-1.45, -7.2, 2.9, 3.4), 0.7, 0.7);
            p.restore();
        }
        p.drawEllipse(QRectF(-5.1, -5.1, 10.2, 10.2));
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.drawEllipse(QRectF(-2.2, -2.2, 4.4, 4.4));
        p.restore();
    }
    else if (id == QLatin1String("Utility"))
    {
        // Pocket calculator (Utilities)
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(3.6, 2.0, 10.8, 14.0), 2.1, 2.1);
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        // Screen
        p.drawRoundedRect(QRectF(5.2, 3.6, 7.6, 3.2), 0.7, 0.7);
        // 3x3 key dots
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 3; ++c)
            {
                p.drawEllipse(QRectF(5.3 + c * 2.85, 8.2 + r * 2.35, 1.7, 1.7));
            }
        }
    }
    else if (id == QLatin1String("Education"))
    {
        // Graduation mortarboard cap
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPainterPath diamond;
        diamond.moveTo(9.0, 3.4);
        diamond.lineTo(16.4, 6.8);
        diamond.lineTo(9.0, 10.2);
        diamond.lineTo(1.6, 6.8);
        diamond.closeSubpath();
        p.drawPath(diamond);
        // Cap base
        QPainterPath base;
        base.moveTo(4.6, 9.5);
        base.lineTo(9.0, 11.4);
        base.lineTo(13.4, 9.5);
        base.lineTo(13.4, 12.6);
        base.quadTo(9.0, 15.0, 4.6, 12.6);
        base.closeSubpath();
        p.drawPath(base);
        // Tassel
        p.setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(15.2, 7.4), QPointF(15.2, 12.2));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QRectF(14.3, 11.8, 1.8, 1.8));
    }
    else if (id == QLatin1String("Science"))
    {
        // Erlenmeyer flask
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(6.2, 2.2, 5.6, 1.5), 0.7, 0.7);
        QPainterPath flask;
        flask.moveTo(7.2, 3.5);
        flask.lineTo(10.8, 3.5);
        flask.lineTo(10.8, 7.4);
        flask.lineTo(15.0, 13.8);
        flask.quadTo(15.5, 15.4, 13.8, 15.4);
        flask.lineTo(4.2, 15.4);
        flask.quadTo(2.5, 15.4, 3.0, 13.8);
        flask.lineTo(7.2, 7.4);
        flask.closeSubpath();
        p.drawPath(flask);
        // Upper air cutout to emphasize liquid level
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        QPainterPath neck;
        neck.moveTo(8.1, 4.4);
        neck.lineTo(9.9, 4.4);
        neck.lineTo(9.9, 7.6);
        neck.lineTo(11.7, 10.4);
        neck.lineTo(6.3, 10.4);
        neck.lineTo(8.1, 7.6);
        neck.closeSubpath();
        p.drawPath(neck);
    }
    else
    {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(3.5, 3.5, 11.0, 11.0), 3.0, 3.0);
    }

    p.end();
    return pm;
}

QIcon makeStoreSidebarIcon(const QString& id, const QColor& normalColor, const QColor& selectedColor, int sizePx = 18)
{
    QIcon ic;
    const QPixmap normal = paintStoreGlyph(id, normalColor, sizePx);
    const QPixmap selected = paintStoreGlyph(id, selectedColor, sizePx);
    ic.addPixmap(normal, QIcon::Normal, QIcon::Off);
    ic.addPixmap(selected, QIcon::Selected, QIcon::Off);
    ic.addPixmap(selected, QIcon::Selected, QIcon::On);
    ic.addPixmap(selected, QIcon::Active, QIcon::On);
    return ic;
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

QColor monogramHue(const QString& text)
{
    static const QColor palette[] = {
        QColor(0x0a, 0x84, 0xff), QColor(0x5e, 0x5c, 0xe6), QColor(0xbf, 0x5a, 0xf2),
        QColor(0xff, 0x37, 0x5f), QColor(0xff, 0x9f, 0x0a), QColor(0x30, 0xd1, 0x58),
        QColor(0x64, 0xd2, 0xff), QColor(0x00, 0x7a, 0xff),
    };
    const uint h = qHash(text.toLower());
    return palette[h % (sizeof(palette) / sizeof(palette[0]))];
}

bool isSafeHttpUrl(const QString& raw)
{
    const QUrl u(raw.trimmed(), QUrl::StrictMode);
    if (!u.isValid() || u.host().isEmpty())
    {
        return false;
    }
    const QString s = u.scheme().toLower();
    return s == QLatin1String("https") || s == QLatin1String("http");
}

QString formatLastChecked(qint64 epoch)
{
    if (epoch <= 0)
    {
        return QStringLiteral("Never checked");
    }
    const qint64 ago = QDateTime::currentSecsSinceEpoch() - epoch;
    if (ago < 60) return QStringLiteral("Just now");
    if (ago < 3600) return QStringLiteral("%1m ago").arg(ago / 60);
    const QDateTime dt = QDateTime::fromSecsSinceEpoch(epoch);
    if (dt.date() == QDate::currentDate())
    {
        return QStringLiteral("Today at %1").arg(dt.toString(QStringLiteral("h:mm AP")));
    }
    return dt.toString(QStringLiteral("MMM d, h:mm AP"));
}

QStringList featuredAppQueries()
{
    return {
        QStringLiteral("firefox"),
        QStringLiteral("gimp"),
        QStringLiteral("blender"),
        QStringLiteral("vlc"),
        QStringLiteral("obs studio"),
        QStringLiteral("libreoffice"),
        QStringLiteral("inkscape"),
        QStringLiteral("krita"),
        QStringLiteral("audacity"),
        QStringLiteral("steam"),
        QStringLiteral("discord"),
        QStringLiteral("visual studio code"),
        QStringLiteral("thunderbird"),
        QStringLiteral("kdenlive"),
        QStringLiteral("darktable"),
        QStringLiteral("prism launcher"),
        QStringLiteral("bottles"),
        QStringLiteral("heroic"),
    };
}

bool matchesAppSearch(const PkgBackend::CatalogApp& app, const QString& needleLower)
{
    return app.name.toLower().contains(needleLower) || app.summary.toLower().contains(needleLower) ||
           app.repoPkgName.toLower().contains(needleLower) || app.flatpakId.toLower().contains(needleLower) ||
           app.aurPkgName.toLower().contains(needleLower);
}

QFrame* makeCardFrame(const FinderThemeSpec& theme, QWidget* parent)
{
    auto* frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("storeCard"));
    const bool isGlass = (theme.era == FinderEra::LiquidGlass);
    const int rad = isGlass ? 14 : qMax(6, theme.controlRadius + 3);
    const QColor bg = theme.dark ? QColor(255, 255, 255, isGlass ? 18 : 14)
                                 : (isGlass ? QColor(255, 255, 255, 225) : theme.windowBg.lighter(102));
    const QColor border = theme.dark ? QColor(255, 255, 255, isGlass ? 26 : 22)
                                     : QColor(0, 0, 0, isGlass ? 18 : 26);
    frame->setStyleSheet(QStringLiteral("QFrame#storeCard { background-color: %1; border: 1px solid %2; border-radius: %3px; }")
                             .arg(finderCssColor(bg), finderCssColor(border))
                             .arg(rad));
    return frame;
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

class ClickableCardFrame : public QFrame
{
  public:
    explicit ClickableCardFrame(std::function<void()> onClick, QWidget* parent = nullptr)
        : QFrame(parent), m_onClick(std::move(onClick))
    {
        setCursor(Qt::PointingHandCursor);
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
        QFrame::mousePressEvent(event);
    }

  private:
    std::function<void()> m_onClick;
};

} // namespace

AppStoreWindow::AppStoreWindow(Store* mavernixStore, const QString& initialPage, const QString& initialQuery,
    QWidget* parent)
    : QMainWindow(parent), m_mavernixStore(mavernixStore), m_themeEngine(this), m_catalogMgr(this), m_updateMgr(this)
{
    setWindowTitle(QStringLiteral("App Store"));
    setMinimumSize(820, 560);
    MavernixWindowState::restoreAndAttachWindowState(this, QStringLiteral("mavernix-app-store"), QSize(1120, 740));

    m_theme = m_themeEngine.spec();
    m_updatePrefs = PkgBackend::loadUpdatePrefs();
    m_lastUpdateResult = PkgBackend::loadCachedUpdateStatus();

    m_searchDebounce = new QTimer(this);
    m_searchDebounce->setSingleShot(true);
    m_searchDebounce->setInterval(260);
    connect(m_searchDebounce, &QTimer::timeout, this, [this]() {
        const QString q = m_searchEdit->text().trimmed();
        m_activeSearchQuery = q;
        if (q.isEmpty())
        {
            m_aurResults.clear();
            m_catalogMgr.cancelAurSearch();
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Search)
            {
                navigateTo({PageKind::Discover, QString()}, true);
            }
            return;
        }
        if (m_aurCheck->isChecked())
        {
            m_catalogMgr.searchAur(q);
        }
        else
        {
            m_aurResults.clear();
            m_catalogMgr.cancelAurSearch();
        }
        navigateTo({PageKind::Search, q}, true);
    });

    buildUi();
    buildMenuBar();
    wireBackendSignals();
    applyTheme(m_theme);
    connect(&m_themeEngine, &FinderThemeEngine::themeChanged, this, &AppStoreWindow::applyTheme);

    updateSidebarBadges();

    // Honor optional CLI launch argument.
    const QString pageLower = initialPage.trimmed().toLower();
    if (pageLower == QLatin1String("updates"))
    {
        navigateTo({PageKind::Updates, QString()}, true);
    }
    else if (pageLower == QLatin1String("artcraft"))
    {
        navigateTo({PageKind::Artcraft, QString()}, true);
    }
    else if (pageLower == QLatin1String("installed"))
    {
        navigateTo({PageKind::Installed, QString()}, true);
    }
    else if (pageLower == QLatin1String("extensions"))
    {
        navigateTo({PageKind::Extensions, QString()}, true);
    }
    else if (pageLower == QLatin1String("search") && !initialQuery.trimmed().isEmpty())
    {
        m_searchEdit->setText(initialQuery.trimmed());
        m_activeSearchQuery = initialQuery.trimmed();
        navigateTo({PageKind::Search, m_activeSearchQuery}, true);
    }
    else
    {
        navigateTo({PageKind::Discover, QString()}, true);
    }

    // Kick off non-blocking catalog index + ArtCraft OCI index + update check.
    m_catalogMgr.loadCatalogAsync(false);
    m_catalogMgr.loadArtcraftCatalogAsync(false);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (m_lastUpdateResult.checkedEpoch <= 0 ||
        (m_updatePrefs.autoCheck && (now - m_lastUpdateResult.checkedEpoch) > m_updatePrefs.checkIntervalHours * 3600LL))
    {
        QTimer::singleShot(350, this, [this]() {
            if (!m_updateMgr.isBusy())
            {
                m_updateMgr.checkForUpdates(m_updatePrefs);
            }
        });
    }
}

void AppStoreWindow::buildMenuBar()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    AppMenuBuilder::addAppMenu(bar, this, {
        QStringLiteral("App Store"),
        QStringLiteral("App Store — Install system packages, Flatpaks, ArtCraft Suite, and Mavernix extensions."),
        m_theme.era,
        {},
        {},
        QString(),
    });

    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    auto* closeAct = fileMenu->addAction(QStringLiteral("Close Window"));
    closeAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+W")));
    connect(closeAct, &QAction::triggered, this, &QWidget::close);

    auto* editMenu = bar->addMenu(QStringLiteral("&Edit"));
    auto* findAct = editMenu->addAction(QStringLiteral("Find…"));
    findAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+F")));
    connect(findAct, &QAction::triggered, this, [this]() {
        if (m_searchEdit)
        {
            m_searchEdit->setFocus();
            m_searchEdit->selectAll();
        }
    });

    auto* storeMenu = bar->addMenu(QStringLiteral("&Store"));
    storeMenu->addAction(QStringLiteral("Discover"), this, [this]() { navigateTo({PageKind::Discover, QString()}); });
    storeMenu->addAction(QStringLiteral("Installed"), this, [this]() { navigateTo({PageKind::Installed, QString()}); });
    storeMenu->addAction(QStringLiteral("Updates"), this, [this]() { navigateTo({PageKind::Updates, QString()}); });
    storeMenu->addSeparator();
    auto* reloadAct = storeMenu->addAction(QStringLiteral("Reload Catalog"));
    reloadAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    connect(reloadAct, &QAction::triggered, this, [this]() {
        m_catalogMgr.loadCatalogAsync(true);
        m_catalogMgr.loadArtcraftCatalogAsync(true);
    });

    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    viewMenu->addAction(QStringLiteral("Back"), this, [this]() { stepHistory(-1); });
    viewMenu->addAction(QStringLiteral("Forward"), this, [this]() { stepHistory(1); });

    auto* winMenu = bar->addMenu(QStringLiteral("&Window"));
    winMenu->addAction(QStringLiteral("Minimize"), QKeySequence(QStringLiteral("Ctrl+M")), this, &QWidget::showMinimized);

    AppMenuBuilder::addHelpMenu(bar, this, QStringLiteral("App Store"),
                                QStringLiteral("Use Cmd+F to search apps and Cmd+R to reload package catalogs."));
}

void AppStoreWindow::buildUi()
{
    auto* central = new QWidget(this);
    setCentralWidget(central);
    auto* rootH = new QHBoxLayout(central);
    rootH->setContentsMargins(0, 0, 0, 0);
    rootH->setSpacing(0);

    // --- Left Sidebar ---
    m_sidebarCard = new QFrame(central);
    m_sidebarCard->setObjectName(QStringLiteral("storeSidebar"));
    m_sidebarCard->setFixedWidth(220);
    auto* sbLay = new QVBoxLayout(m_sidebarCard);
    sbLay->setContentsMargins(10, 12, 10, 10);
    sbLay->setSpacing(8);

    auto* trafficRow = new QWidget(m_sidebarCard);
    auto* trLay = new QHBoxLayout(trafficRow);
    trLay->setContentsMargins(0, 0, 0, 0);
    auto* storeLights = new UnifiedChrome::TrafficLightsWidget(trafficRow);
    storeLights->setObjectName(QStringLiteral("unifiedTrafficLights"));
    trLay->addWidget(storeLights);
    trLay->addStretch(1);
    trafficRow->setVisible(false);
    sbLay->addWidget(trafficRow);
    new UnifiedChrome::UnifiedTitleDragFilter(trafficRow, this);

    m_searchEdit = new QLineEdit(m_sidebarCard);
    m_searchEdit->setObjectName(QStringLiteral("storeSearch"));
    m_searchEdit->setPlaceholderText(QStringLiteral("Search apps\u2026"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchIconAction = m_searchEdit->addAction(QIcon(), QLineEdit::LeadingPosition);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() { m_searchDebounce->start(); });
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() {
        m_searchDebounce->stop();
        const QString q = m_searchEdit->text().trimmed();
        m_activeSearchQuery = q;
        if (!q.isEmpty())
        {
            if (m_aurCheck->isChecked())
            {
                m_catalogMgr.searchAur(q);
            }
            navigateTo({PageKind::Search, q}, true);
        }
    });
    sbLay->addWidget(m_searchEdit);

    m_aurCheck = new QCheckBox(QStringLiteral("Include AUR"), m_sidebarCard);
    m_aurCheck->setChecked(false);
    m_aurCheck->setToolTip(
        QStringLiteral("Include community-maintained Arch User Repository packages when searching. "
                       "AUR packages compile from source and are not verified by %1.").arg(distroRepoName()));
    connect(m_aurCheck, &QCheckBox::toggled, this, [this](bool on) {
        const QString q = m_searchEdit->text().trimmed();
        if (!on)
        {
            m_aurResults.clear();
            m_catalogMgr.cancelAurSearch();
        }
        else if (!q.isEmpty())
        {
            m_catalogMgr.searchAur(q);
        }
        if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Search)
        {
            refreshCurrentPage();
        }
    });
    sbLay->addWidget(m_aurCheck);

    m_sidebarList = new QListWidget(m_sidebarCard);
    m_sidebarList->setObjectName(QStringLiteral("storeSidebarList"));
    m_sidebarList->setFrameShape(QFrame::NoFrame);
    m_sidebarList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sidebarList->setFocusPolicy(Qt::NoFocus);
    m_sidebarList->setIconSize(QSize(18, 18));

    auto addNavItem = [this](const QString& label, int kind, const QString& iconId, const QString& key = QString()) {
        auto* item = new QListWidgetItem(label, m_sidebarList);
        item->setData(kRoleKind, kind);
        item->setData(kRoleKey, key);
        item->setData(kRoleIconId, iconId);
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

    addNavItem(QStringLiteral("Discover"), kItemDiscover, QStringLiteral("discover"));
    addNavItem(QStringLiteral("Installed"), kItemInstalled, QStringLiteral("installed"));
    addNavItem(QStringLiteral("Updates"), kItemUpdates, QStringLiteral("updates"));
    addNavItem(QStringLiteral("ArtCraft Suite"), kItemArtcraft, QStringLiteral("artcraft"));
    addNavItem(QStringLiteral("Mavernix Extensions"), kItemExtensions, QStringLiteral("extensions"));
    addNavItem(m_theme.uppercaseSidebarHeaders ? QStringLiteral("CATEGORIES") : QStringLiteral("Categories"),
        kItemHeader, QString());
    for (const QString& cat : PkgBackend::standardStoreCategories())
    {
        addNavItem(PkgBackend::categoryDisplayName(cat), kItemCategory, cat, cat);
    }

    connect(m_sidebarList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const int kind = item->data(kRoleKind).toInt();
        const QString key = item->data(kRoleKey).toString();
        if (kind == kItemDiscover) navigateTo({PageKind::Discover, QString()});
        else if (kind == kItemCategory) navigateTo({PageKind::Category, key});
        else if (kind == kItemInstalled) navigateTo({PageKind::Installed, QString()});
        else if (kind == kItemUpdates) navigateTo({PageKind::Updates, QString()});
        else if (kind == kItemArtcraft) navigateTo({PageKind::Artcraft, QString()});
        else if (kind == kItemExtensions) navigateTo({PageKind::Extensions, QString()});
    });
    sbLay->addWidget(m_sidebarList, 1);

    m_sidebarStatus = new QLabel(QStringLiteral("Loading catalog\u2026"), m_sidebarCard);
    m_sidebarStatus->setWordWrap(true);
    m_sidebarStatus->setStyleSheet(QStringLiteral("font-size: 11px; padding: 2px 4px;"));
    sbLay->addWidget(m_sidebarStatus);

    rootH->addWidget(m_sidebarCard);

    // --- Right Column (Toolbar + Banners + Pages) ---
    auto* rightCol = new QWidget(central);
    rightCol->setObjectName(QStringLiteral("storeRightCol"));
    auto* rightV = new QVBoxLayout(rightCol);
    rightV->setContentsMargins(0, 0, 0, 0);
    rightV->setSpacing(0);

    m_toolbar = new QWidget(rightCol);
    m_toolbar->setObjectName(QStringLiteral("storeToolbar"));
    m_toolbar->setFixedHeight(48);
    new UnifiedChrome::UnifiedTitleDragFilter(m_toolbar, this);
    auto* tbLay = new QHBoxLayout(m_toolbar);
    tbLay->setContentsMargins(16, 6, 16, 6);
    tbLay->setSpacing(8);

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

    m_toolbarTitle = new QLabel(QStringLiteral("Discover"), m_toolbar);
    m_toolbarTitle->setTextFormat(Qt::PlainText);
    QFont ttf = m_toolbarTitle->font();
    ttf.setBold(true);
    ttf.setPixelSize(16);
    m_toolbarTitle->setFont(ttf);
    tbLay->addWidget(m_toolbarTitle);
    tbLay->addStretch(1);

    m_filterAllBtn = new QPushButton(QStringLiteral("All"), m_toolbar);
    m_filterRepoBtn = new QPushButton(distroRepoName(), m_toolbar);
    m_filterFlatpakBtn = new QPushButton(QStringLiteral("Flatpak"), m_toolbar);
    for (QPushButton* b : {m_filterAllBtn, m_filterRepoBtn, m_filterFlatpakBtn})
    {
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        tbLay->addWidget(b);
    }
    connect(m_filterAllBtn, &QPushButton::clicked, this, [this]() {
        m_sourceFilter = SourceFilter::All;
        updateSourceFilterButtons();
        refreshCurrentPage();
    });
    connect(m_filterRepoBtn, &QPushButton::clicked, this, [this]() {
        m_sourceFilter = SourceFilter::Repo;
        updateSourceFilterButtons();
        refreshCurrentPage();
    });
    connect(m_filterFlatpakBtn, &QPushButton::clicked, this, [this]() {
        m_sourceFilter = SourceFilter::Flatpak;
        updateSourceFilterButtons();
        refreshCurrentPage();
    });
    updateSourceFilterButtons();

    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), m_toolbar);
    m_refreshBtn->setCursor(Qt::PointingHandCursor);
    connect(m_refreshBtn, &QPushButton::clicked, this, [this]() {
        m_catalogMgr.loadCatalogAsync(true);
        m_catalogMgr.loadArtcraftCatalogAsync(true);
        if (!m_updateMgr.isBusy())
        {
            m_updatePrefs = PkgBackend::loadUpdatePrefs();
            m_updateMgr.checkForUpdates(m_updatePrefs);
        }
        if (m_mavernixStore)
        {
            m_mavernixStore->refresh();
        }
    });
    tbLay->addWidget(m_refreshBtn);

    rightV->addWidget(m_toolbar);

    // Banner container above stacked pages
    auto* bannerWrap = new QWidget(rightCol);
    auto* bannerLay = new QVBoxLayout(bannerWrap);
    bannerLay->setContentsMargins(16, 10, 16, 0);
    bannerLay->setSpacing(8);

    // Indexing bar
    m_indexingBar = new QFrame(bannerWrap);
    m_indexingBar->setObjectName(QStringLiteral("storeInfoBar"));
    auto* idxLay = new QHBoxLayout(m_indexingBar);
    idxLay->setContentsMargins(12, 8, 12, 8);
    idxLay->setSpacing(10);
    m_indexingLabel = new QLabel(QStringLiteral("Indexing %1 & Flathub AppStream catalogs\u2026").arg(distroRepoName()), m_indexingBar);
    idxLay->addWidget(m_indexingLabel, 1);
    m_indexingProgress = new QProgressBar(m_indexingBar);
    m_indexingProgress->setRange(0, 0);
    m_indexingProgress->setFixedSize(120, 6);
    m_indexingProgress->setTextVisible(false);
    idxLay->addWidget(m_indexingProgress);
    m_indexingBar->setVisible(false);
    bannerLay->addWidget(m_indexingBar);

    // Active Operation Banner (Install / Remove / Update)
    m_opBanner = new QFrame(bannerWrap);
    m_opBanner->setObjectName(QStringLiteral("storeOpBanner"));
    auto* opLay = new QVBoxLayout(m_opBanner);
    opLay->setContentsMargins(14, 10, 14, 10);
    opLay->setSpacing(6);
    auto* opTop = new QHBoxLayout();
    m_opPhase = new QLabel(QStringLiteral("Working\u2026"), m_opBanner);
    m_opPhase->setTextFormat(Qt::PlainText);
    QFont opf = m_opPhase->font();
    opf.setBold(true);
    m_opPhase->setFont(opf);
    opTop->addWidget(m_opPhase, 1);
    m_opLogToggleBtn = new QPushButton(QStringLiteral("Show Log"), m_opBanner);
    connect(m_opLogToggleBtn, &QPushButton::clicked, this, [this]() {
        m_opLogExpanded = !m_opLogExpanded;
        m_opLogEdit->setVisible(m_opLogExpanded);
        m_opLogToggleBtn->setText(m_opLogExpanded ? QStringLiteral("Hide Log") : QStringLiteral("Show Log"));
    });
    opTop->addWidget(m_opLogToggleBtn);
    m_opCancelBtn = new QPushButton(QStringLiteral("Cancel"), m_opBanner);
    connect(m_opCancelBtn, &QPushButton::clicked, this, [this]() {
        m_catalogMgr.cancelOperation();
        m_updateMgr.cancelOperation();
    });
    opTop->addWidget(m_opCancelBtn);
    opLay->addLayout(opTop);

    m_opProgress = new QProgressBar(m_opBanner);
    m_opProgress->setFixedHeight(7);
    m_opProgress->setTextVisible(false);
    opLay->addWidget(m_opProgress);

    m_opLogEdit = new QPlainTextEdit(m_opBanner);
    m_opLogEdit->setReadOnly(true);
    m_opLogEdit->setMaximumBlockCount(5000);
    m_opLogEdit->setMinimumHeight(110);
    m_opLogEdit->setMaximumHeight(190);
    m_opLogEdit->setFont(QFont(QStringLiteral("monospace"), 9));
    m_opLogEdit->setVisible(false);
    opLay->addWidget(m_opLogEdit);
    m_opBanner->setVisible(false);
    bannerLay->addWidget(m_opBanner);

    // Prominent Auto-Expanded Fault-Finding Error Card
    m_errorCard = new QFrame(bannerWrap);
    m_errorCard->setObjectName(QStringLiteral("storeErrorCard"));
    auto* errLay = new QVBoxLayout(m_errorCard);
    errLay->setContentsMargins(14, 12, 14, 12);
    errLay->setSpacing(6);

    m_errorTitle = new QLabel(m_errorCard);
    m_errorTitle->setTextFormat(Qt::PlainText);
    m_errorTitle->setWordWrap(true);
    QFont ef = m_errorTitle->font();
    ef.setBold(true);
    m_errorTitle->setFont(ef);
    m_errorTitle->setStyleSheet(QStringLiteral("color: #ff3b30; background: transparent; border: none;"));
    errLay->addWidget(m_errorTitle);

    m_errorCmd = new QLabel(m_errorCard);
    m_errorCmd->setTextFormat(Qt::PlainText);
    m_errorCmd->setWordWrap(true);
    m_errorCmd->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_errorCmd->setFont(QFont(QStringLiteral("monospace"), 9));
    errLay->addWidget(m_errorCmd);

    m_errorOutput = new QPlainTextEdit(m_errorCard);
    m_errorOutput->setReadOnly(true);
    m_errorOutput->setMinimumHeight(110);
    m_errorOutput->setMaximumHeight(220);
    m_errorOutput->setFont(QFont(QStringLiteral("monospace"), 9));
    errLay->addWidget(m_errorOutput);

    auto* errBtns = new QHBoxLayout();
    auto* copyBtn = new QPushButton(QStringLiteral("Copy Error Report"), m_errorCard);
    m_copyErrorBtn = copyBtn;
    connect(copyBtn, &QPushButton::clicked, this, &AppStoreWindow::copyErrorsToClipboard);
    errBtns->addWidget(copyBtn);

    auto* retryBtn = new QPushButton(QStringLiteral("Retry"), m_errorCard);
    connect(retryBtn, &QPushButton::clicked, this, &AppStoreWindow::retryLastFailedAction);
    errBtns->addWidget(retryBtn);

    errBtns->addStretch(1);
    auto* dismissBtn = new QPushButton(QStringLiteral("Dismiss"), m_errorCard);
    connect(dismissBtn, &QPushButton::clicked, this, &AppStoreWindow::hideErrorBanner);
    errBtns->addWidget(dismissBtn);
    errLay->addLayout(errBtns);
    m_errorCard->setVisible(false);
    bannerLay->addWidget(m_errorCard);

    rightV->addWidget(bannerWrap);

    // --- Stacked Content Pages ---
    m_stack = new QStackedWidget(rightCol);

    auto makeScrollPage = [this](QVBoxLayout*& outLayout) -> QScrollArea* {
        auto* scroll = new QScrollArea(m_stack);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* host = new QWidget(scroll);
        host->setObjectName(QStringLiteral("storePageHost"));
        outLayout = new QVBoxLayout(host);
        outLayout->setContentsMargins(18, 14, 18, 22);
        outLayout->setSpacing(14);
        scroll->setWidget(host);
        return scroll;
    };

    m_discoverScroll = makeScrollPage(m_discoverLayout);
    m_browseScroll = makeScrollPage(m_browseLayout);
    m_detailScroll = makeScrollPage(m_detailLayout);
    m_updatesScroll = makeScrollPage(m_updatesLayout);
    m_artcraftScroll = makeScrollPage(m_artcraftLayout);
    m_extScroll = makeScrollPage(m_extLayout);

    m_stack->addWidget(m_discoverScroll);
    m_stack->addWidget(m_browseScroll);
    m_stack->addWidget(m_detailScroll);
    m_stack->addWidget(m_updatesScroll);
    m_stack->addWidget(m_artcraftScroll);
    m_stack->addWidget(m_extScroll);

    rightV->addWidget(m_stack, 1);
    rootH->addWidget(rightCol, 1);
}

void AppStoreWindow::wireBackendSignals()
{
    // Catalog signals
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::catalogLoadStarted, this, [this]() {
        m_indexingLabel->setText(QStringLiteral("Indexing %1 & Flathub AppStream catalogs\u2026").arg(distroRepoName()));
        m_indexingBar->setVisible(true);
    });
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::catalogLoaded, this,
        [this](const PkgBackend::CatalogLoadResult& result) {
            m_indexingBar->setVisible(false);
            m_catalogLoadedOnce = true;
            m_catalogApps = result.apps;
            m_catalogIndexById.clear();
            for (int i = 0; i < m_catalogApps.size(); ++i)
            {
                m_catalogIndexById.insert(m_catalogApps[i].id.toLower(), i);
                if (!m_catalogApps[i].flatpakId.isEmpty())
                {
                    m_catalogIndexById.insert(m_catalogApps[i].flatpakId.toLower(), i);
                }
                if (!m_catalogApps[i].repoPkgName.isEmpty())
                {
                    m_catalogIndexById.insert(QStringLiteral("repo:") + m_catalogApps[i].repoPkgName.toLower(), i);
                }
            }
            if (!result.errors.isEmpty())
            {
                m_lastErrorWasCatalog = true;
                m_lastErrorWasUpdates = false;
                showErrorBanner(QStringLiteral("Catalog indexing reported errors"), result.errors);
            }
            updateSidebarBadges();
            refreshCurrentPage();
        });

    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::artcraftCatalogLoadStarted, this, [this]() {
        m_artcraftLoading = true;
        if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Artcraft)
        {
            rebuildArtcraftPage();
        }
    });
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::artcraftCatalogLoaded, this,
        [this](const QVector<PkgBackend::CatalogApp>& apps, const PkgBackend::PkgErrorInfo& err) {
            m_artcraftLoading = false;
            m_artcraftLoadedOnce = true;
            if (!apps.isEmpty())
            {
                m_artcraftApps = apps;
            }
            if (err.failed)
            {
                m_lastErrorWasArtcraft = true;
                m_lastErrorWasCatalog = false;
                m_lastErrorWasUpdates = false;
                showErrorBanner(err.title.isEmpty() ? QStringLiteral("ArtCraft catalog error") : err.title, {err});
            }
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Artcraft)
            {
                rebuildArtcraftPage();
            }
        });

    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::installedStateRefreshed, this,
        [this](const QSet<QString>& repoPkgs, const QVector<PkgBackend::InstalledFlatpakInfo>& flatpaks,
            const QVector<PkgBackend::PkgErrorInfo>& errors) {
            if (!errors.isEmpty())
            {
                m_lastErrorWasCatalog = true;
                m_lastErrorWasUpdates = false;
                showErrorBanner(QStringLiteral("Failed to refresh installed applications"), errors);
            }
            applyInstalledState(repoPkgs, flatpaks);
            updateSidebarBadges();
            refreshCurrentPage();
        });

    // AUR search signals
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::aurSearchStarted, this, [this]() {
        m_aurSearching = true;
        if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Search)
        {
            refreshCurrentPage();
        }
    });
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::aurSearchFinished, this,
        [this](const QVector<PkgBackend::CatalogApp>& results, const PkgBackend::PkgErrorInfo& err) {
            m_aurSearching = false;
            if (err.failed)
            {
                m_lastErrorWasCatalog = false;
                m_lastErrorWasUpdates = false;
                showErrorBanner(err.title.isEmpty() ? QStringLiteral("AUR search failed") : err.title, {err});
            }
            else
            {
                m_aurResults = results;
            }
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Search)
            {
                refreshCurrentPage();
            }
        });

    // Package install/remove signals
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::operationStarted, this, &AppStoreWindow::startOperationBanner);
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::operationProgress, this,
        [this](const QString& phase, int percent) {
            m_opPhase->setText(phase);
            if (percent < 0)
            {
                m_opProgress->setRange(0, 0);
            }
            else
            {
                m_opProgress->setRange(0, 100);
                m_opProgress->setValue(percent);
            }
        });
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::operationOutput, this, &AppStoreWindow::appendOperationLog);
    connect(&m_catalogMgr, &PkgBackend::PkgCatalogManager::operationFinished, this,
        [this](bool ok, const PkgBackend::PkgErrorInfo& err) {
            hideOperationBanner();
            if (!ok)
            {
                m_lastErrorWasCatalog = false;
                m_lastErrorWasUpdates = false;
                showErrorBanner(err.title.isEmpty() ? QStringLiteral("Package operation failed") : err.title, {err});
            }
            else
            {
                hideErrorBanner();
            }
        });

    // Updates backend signals
    connect(&m_updateMgr, &PkgBackend::PkgUpdateManager::checkStarted, this, [this]() {
        m_checkingUpdates = true;
        if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Updates)
        {
            rebuildUpdatesPage();
        }
    });
    connect(&m_updateMgr, &PkgBackend::PkgUpdateManager::checkFinished, this,
        [this](const PkgBackend::UpdateCheckResult& res) {
            m_checkingUpdates = false;
            m_lastUpdateResult = res;
            if (!res.errors.isEmpty())
            {
                m_lastErrorWasUpdates = true;
                m_lastErrorWasCatalog = false;
                if (m_preserveUpdateErrorOnCheck && !m_activeErrors.isEmpty())
                {
                    QVector<PkgBackend::PkgErrorInfo> combined = m_activeErrors;
                    combined += res.errors;
                    showErrorBanner(QStringLiteral("Update finished with errors"), combined);
                }
                else
                {
                    showErrorBanner(QStringLiteral("Update check reported errors"), res.errors);
                }
            }
            m_preserveUpdateErrorOnCheck = false;
            updateSidebarBadges();
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Updates)
            {
                rebuildUpdatesPage();
            }
        });
    connect(&m_updateMgr, &PkgBackend::PkgUpdateManager::operationStarted, this, &AppStoreWindow::startOperationBanner);
    connect(&m_updateMgr, &PkgBackend::PkgUpdateManager::operationProgress, this,
        [this](const QString& phase, int percent) {
            m_opPhase->setText(phase);
            if (percent < 0)
            {
                m_opProgress->setRange(0, 0);
            }
            else
            {
                m_opProgress->setRange(0, 100);
                m_opProgress->setValue(percent);
            }
        });
    connect(&m_updateMgr, &PkgBackend::PkgUpdateManager::operationOutput, this, &AppStoreWindow::appendOperationLog);
    connect(&m_updateMgr, &PkgBackend::PkgUpdateManager::operationFinished, this,
        [this](bool ok, const PkgBackend::PkgErrorInfo& err, bool /*reboot*/) {
            hideOperationBanner();
            if (!ok)
            {
                m_lastErrorWasUpdates = true;
                m_lastErrorWasCatalog = false;
                QVector<PkgBackend::PkgErrorInfo> errs = m_updateMgr.lastOperationErrors();
                if (errs.isEmpty())
                {
                    errs.push_back(err);
                }
                showErrorBanner(err.title.isEmpty() ? QStringLiteral("Update failed") : err.title, errs);
                if (m_updateMgr.lastOperationHadPartialSuccess())
                {
                    m_preserveUpdateErrorOnCheck = true;
                    m_updatePrefs = PkgBackend::loadUpdatePrefs();
                    m_updateMgr.checkForUpdates(m_updatePrefs);
                }
                return;
            }
            m_preserveUpdateErrorOnCheck = false;
            m_updatePrefs = PkgBackend::loadUpdatePrefs();
            m_updateMgr.checkForUpdates(m_updatePrefs);
        });

    // Mavernix GitHub Store signals
    if (m_mavernixStore)
    {
        connect(m_mavernixStore, &Store::appsChanged, this, [this]() {
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Extensions)
            {
                rebuildExtensionsPage();
            }
        });
        connect(m_mavernixStore, &Store::loadingChanged, this, [this]() {
            const QString prob = m_mavernixStore->problem().trimmed();
            if (!prob.isEmpty() && m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Extensions)
            {
                PkgBackend::PkgErrorInfo err;
                err.failed = true;
                err.title = QStringLiteral("Mavernix Extensions catalog error");
                err.command = QStringLiteral("python3 app_store.py catalog");
                err.exitCode = -1;
                err.stderrText = prob;
                err.timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
                showErrorBanner(err.title, {err});
            }
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Extensions)
            {
                rebuildExtensionsPage();
            }
        });
        connect(m_mavernixStore, &Store::jobsChanged, this, [this]() {
            const QVariantMap fails = m_mavernixStore->failures();
            if (!fails.isEmpty() && m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Extensions)
            {
                QVector<PkgBackend::PkgErrorInfo> errs;
                for (auto it = fails.cbegin(); it != fails.cend(); ++it)
                {
                    PkgBackend::PkgErrorInfo e;
                    e.failed = true;
                    e.title = QStringLiteral("Extension '%1' failed").arg(it.key());
                    e.command = QStringLiteral("python3 app_store.py ") + it.key();
                    e.exitCode = -1;
                    e.stderrText = it.value().toString();
                    e.timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
                    errs.append(e);
                }
                showErrorBanner(QStringLiteral("Mavernix Extension operation failed"), errs);
            }
            if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Extensions)
            {
                rebuildExtensionsPage();
            }
        });
    }
}

void AppStoreWindow::paintEvent(QPaintEvent* event)
{
    if (!m_theme.windowTexture.isNull())
    {
        QPainter p(this);
        p.drawTiledPixmap(rect(), m_theme.windowTexture);
    }
    QMainWindow::paintEvent(event);
}

void AppStoreWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
}

void AppStoreWindow::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    if (qApp)
    {
        applyAppPalette(*qApp, spec);
    }
    UnifiedChrome::configureUnifiedSurface(this, spec);
    for (auto* lights : findChildren<UnifiedChrome::TrafficLightsWidget*>(QStringLiteral("unifiedTrafficLights")))
    {
        lights->setTheme(spec);
        if (lights->parentWidget())
        {
            lights->parentWidget()->setVisible(spec.unifiedChrome);
        }
    }
    for (auto* df : findChildren<UnifiedChrome::UnifiedTitleDragFilter*>())
    {
        df->setEnabled(spec.unifiedChrome);
        df->setDoubleClickAction(spec.titleDoubleClick);
    }
    const bool isGlass = (spec.era == FinderEra::LiquidGlass);
    const QString scrollCss = finderScrollBarStylesheet(spec);
    const QString comboCss = finderComboStylesheet(spec);
    const QString menuCss = finderMenuStylesheet(spec);

    const QString sbBg = spec.windowTexture.isNull()
                             ? finderCssColor(isGlass ? (spec.dark ? QColor(36, 36, 40, 210) : QColor(246, 246, 248, 225))
                                                      : spec.sidebarBg)
                             : QStringLiteral("transparent");
    const QString winBg = spec.windowTexture.isNull() ? finderCssColor(spec.contentBg) : QStringLiteral("transparent");
    const QString divCss = finderCssColor(spec.divider);
    const QString textCss = finderCssColor(spec.textColor);
    const QString mutedCss = finderCssColor(spec.mutedText);
    const QString accentCss = spec.accent.name(QColor::HexRgb);
    const QString accentTextCss = spec.highlightText.name(QColor::HexRgb);
    const QString btnBgCss = finderCssColor(spec.buttonBg);
    const QString btnHoverCss = finderCssColor(spec.buttonHover);
    const QString btnBorderCss = finderCssColor(spec.buttonBorder);

    const int inset = isGlass ? spec.sidebarCardInset : 0;
    const int sbRad = isGlass ? spec.sidebarCardRadius : 0;
    if (auto* rootH = qobject_cast<QHBoxLayout*>(centralWidget()->layout()))
    {
        rootH->setContentsMargins(inset, inset, 0, inset);
    }

    const bool isModernPill = (spec.era == FinderEra::LiquidGlass || spec.era == FinderEra::BigSur);
    const QString selBgCss = isModernPill
                                 ? finderCssColor(spec.dark ? QColor(255, 255, 255, 36) : QColor(0, 0, 0, 20))
                                 : accentCss;
    const QString selTextCss = isModernPill ? textCss : accentTextCss;
    const QString selWeightCss = isModernPill ? QStringLiteral("font-weight: 600;") : QString();

    const QString globalCss =
        QStringLiteral(
            "QMainWindow, QWidget#storeRightCol, QWidget#storePageHost { background-color: %1; color: %2; }"
            "QFrame#storeSidebar { background-color: %3; border-right: %4; border-radius: %5px; }"
            "QWidget#storeToolbar { background-color: %6; border-bottom: 1px solid %7; }"
            "QListWidget#storeSidebarList { background: transparent; border: none; outline: none; color: %2; }"
            "QListWidget#storeSidebarList::item { padding: 4px 10px; border-radius: %8px; margin: 1px 0; }"
            "QListWidget#storeSidebarList::item:selected { background-color: %24; color: %25; %26 }"
            "QListWidget#storeSidebarList::item:hover:!selected { background-color: %11; }"
            "QLineEdit#storeSearch { background-color: %12; color: %2; border: 1px solid %13;"
            "  border-radius: %14px; padding: 4px 10px; }"
            "QLineEdit#storeSearch:focus { border-color: %9; }"
            "QCheckBox { color: %15; spacing: 6px; font-size: 12px; }"
            "QPushButton { background-color: %16; color: %2; border: 1px solid %17;"
            "  border-radius: %18px; padding: 4px 12px; }"
            "QPushButton:hover { background-color: %19; }"
            "QPushButton:checked { background-color: %9; color: %10; border-color: %9; }"
            "QPushButton:disabled { color: %15; }"
            "QPushButton#storePrimaryBtn { background-color: %9; color: %10; border: none; font-weight: 600; }"
            "QPushButton#storePrimaryBtn:hover { background-color: %20; }"
            "QPushButton#storeDangerBtn { background-color: transparent; color: #ff3b30; border: 1px solid rgba(255,59,48,0.5); }"
            "QFrame#storeInfoBar, QFrame#storeOpBanner { background-color: %21; border: 1px solid %7; border-radius: 10px; }"
            "QFrame#storeErrorCard { background-color: %22; border: 1px solid #ff3b30; border-radius: 10px; }"
            "QPlainTextEdit { background-color: %23; color: %2; border: 1px solid %7; border-radius: 6px; padding: 6px; }"
            "QProgressBar { background-color: %11; border: none; border-radius: 3px; }"
            "QProgressBar::chunk { background-color: %9; border-radius: 3px; }"
            "QScrollArea { background: transparent; border: none; }")
            .arg(winBg, textCss, sbBg, QStringLiteral("1px solid %1").arg(divCss))
            .arg(sbRad)
            .arg(isGlass ? QStringLiteral("transparent") : finderCssColor(spec.toolbarTop), divCss)
            .arg(qMax(6, spec.selectionRadius))
            .arg(accentCss, accentTextCss,
                finderCssColor(spec.dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 14)),
                finderCssColor(spec.searchBg), finderCssColor(spec.searchBorder),
                QString::number(isGlass ? 13 : 6))
            .arg(mutedCss, btnBgCss, btnBorderCss, QString::number(qMax(5, spec.controlRadius)), btnHoverCss,
                spec.accent.lighter(112).name(QColor::HexRgb),
                finderCssColor(spec.dark ? QColor(255, 255, 255, 16) : QColor(0, 0, 0, 8)),
                spec.dark ? QStringLiteral("rgba(255,59,48,0.12)") : QStringLiteral("rgba(255,59,48,0.08)"),
                spec.dark ? QStringLiteral("#1a1a1d") : QStringLiteral("#f5f5f7"))
            .arg(selBgCss, selTextCss, selWeightCss);

    setStyleSheet(globalCss + scrollCss + comboCss + menuCss);
    if (m_sidebarStatus)
    {
        m_sidebarStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; padding: 2px 4px;").arg(mutedCss));
    }
    if (m_errorCmd)
    {
        m_errorCmd->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;").arg(mutedCss));
    }

    refreshSidebarIcons();
    refreshCurrentPage();
    update();
}

void AppStoreWindow::refreshSidebarIcons()
{
    const bool isModernPill = (m_theme.era == FinderEra::LiquidGlass || m_theme.era == FinderEra::BigSur);
    const bool isGreyEra = (m_theme.era == FinderEra::MountainLion || m_theme.era == FinderEra::Yosemite);
    const QColor normalCol = isGreyEra ? m_theme.sidebarMuted : m_theme.accent;
    const QColor selectedCol = isModernPill ? m_theme.accent : m_theme.highlightText;

    if (m_searchIconAction)
    {
        m_searchIconAction->setIcon(QIcon(paintStoreGlyph(QStringLiteral("search"), normalCol, 15)));
    }
    if (!m_sidebarList)
    {
        return;
    }
    for (int i = 0; i < m_sidebarList->count(); ++i)
    {
        QListWidgetItem* item = m_sidebarList->item(i);
        const int kind = item->data(kRoleKind).toInt();
        if (kind == kItemHeader)
        {
            item->setText(m_theme.uppercaseSidebarHeaders ? QStringLiteral("CATEGORIES") : QStringLiteral("Categories"));
            item->setForeground(m_theme.sidebarMuted);
            continue;
        }
        const QString iconId = item->data(kRoleIconId).toString();
        if (!iconId.isEmpty())
        {
            item->setIcon(makeStoreSidebarIcon(iconId, normalCol, selectedCol, 18));
        }
    }
}

void AppStoreWindow::navigateTo(const NavState& state, bool recordHistory)
{
    if (recordHistory)
    {
        if (m_historyIndex < 0 || !(m_history[m_historyIndex] == state))
        {
            while (m_history.size() > m_historyIndex + 1)
            {
                m_history.removeLast();
            }
            m_history.append(state);
            m_historyIndex = m_history.size() - 1;
        }
    }
    updateHistoryButtons();

    // Sync sidebar selection
    QSignalBlocker blocker(m_sidebarList);
    for (int i = 0; i < m_sidebarList->count(); ++i)
    {
        QListWidgetItem* it = m_sidebarList->item(i);
        const int kind = it->data(kRoleKind).toInt();
        const QString key = it->data(kRoleKey).toString();
        bool match = false;
        if (state.kind == PageKind::Discover && kind == kItemDiscover) match = true;
        else if (state.kind == PageKind::Installed && kind == kItemInstalled) match = true;
        else if (state.kind == PageKind::Updates && kind == kItemUpdates) match = true;
        else if (state.kind == PageKind::Artcraft && kind == kItemArtcraft) match = true;
        else if (state.kind == PageKind::Extensions && kind == kItemExtensions) match = true;
        else if (state.kind == PageKind::Category && kind == kItemCategory && key == state.key) match = true;
        if (match)
        {
            m_sidebarList->setCurrentItem(it);
            break;
        }
    }

    refreshCurrentPage();
}

void AppStoreWindow::stepHistory(int delta)
{
    const int next = m_historyIndex + delta;
    if (next < 0 || next >= m_history.size())
    {
        return;
    }
    m_historyIndex = next;
    navigateTo(m_history[m_historyIndex], false);
}

void AppStoreWindow::updateHistoryButtons()
{
    if (m_backBtn) m_backBtn->setEnabled(m_historyIndex > 0);
    if (m_fwdBtn) m_fwdBtn->setEnabled(m_historyIndex >= 0 && m_historyIndex + 1 < m_history.size());
}

void AppStoreWindow::updateSourceFilterButtons()
{
    if (m_filterAllBtn) m_filterAllBtn->setChecked(m_sourceFilter == SourceFilter::All);
    if (m_filterRepoBtn) m_filterRepoBtn->setChecked(m_sourceFilter == SourceFilter::Repo);
    if (m_filterFlatpakBtn) m_filterFlatpakBtn->setChecked(m_sourceFilter == SourceFilter::Flatpak);
}

void AppStoreWindow::updateSidebarBadges()
{
    int repoCount = 0;
    int fpCount = 0;
    int installedCount = 0;
    for (const auto& a : m_catalogApps)
    {
        if (a.hasRepo()) repoCount++;
        if (a.hasFlatpak()) fpCount++;
        if (a.isInstalled()) installedCount++;
    }
    const int updCount = m_lastUpdateResult.items.size();

    for (int i = 0; i < m_sidebarList->count(); ++i)
    {
        QListWidgetItem* it = m_sidebarList->item(i);
        const int kind = it->data(kRoleKind).toInt();
        if (kind == kItemInstalled)
        {
            it->setText(installedCount > 0 ? QStringLiteral("Installed (%1)").arg(installedCount)
                                           : QStringLiteral("Installed"));
        }
        else if (kind == kItemUpdates)
        {
            it->setText(updCount > 0 ? QStringLiteral("Updates (%1)").arg(updCount)
                                     : QStringLiteral("Updates"));
        }
    }

    if (m_sidebarStatus)
    {
        if (!m_catalogLoadedOnce)
        {
            m_sidebarStatus->setText(QStringLiteral("Loading catalog\u2026"));
        }
        else
        {
            m_sidebarStatus->setText(QStringLiteral("%1 %2 \u00B7 %3 Flathub").arg(repoCount).arg(distroRepoName()).arg(fpCount));
        }
    }
}

void AppStoreWindow::refreshCurrentPage()
{
    if (m_historyIndex < 0 || m_historyIndex >= m_history.size())
    {
        return;
    }
    const NavState st = m_history[m_historyIndex];
    const bool showFilterPills = (st.kind == PageKind::Discover || st.kind == PageKind::Category ||
                                  st.kind == PageKind::Search || st.kind == PageKind::Installed);
    m_filterAllBtn->setVisible(showFilterPills);
    m_filterRepoBtn->setVisible(showFilterPills);
    m_filterFlatpakBtn->setVisible(showFilterPills);

    switch (st.kind)
    {
    case PageKind::Discover:
        m_toolbarTitle->setText(QStringLiteral("Discover"));
        m_stack->setCurrentWidget(m_discoverScroll);
        rebuildDiscoverPage();
        break;
    case PageKind::Category:
        m_toolbarTitle->setText(PkgBackend::categoryDisplayName(st.key));
        m_stack->setCurrentWidget(m_browseScroll);
        rebuildBrowsePage(PkgBackend::categoryDisplayName(st.key),
            QStringLiteral("Browse %1 applications from %2 repositories and Flathub.")
                .arg(PkgBackend::categoryDisplayName(st.key).toLower(), distroRepoName()),
            filteredAppsForCurrentState());
        break;
    case PageKind::Search:
    {
        m_toolbarTitle->setText(QStringLiteral("Search: %1").arg(st.key));
        m_stack->setCurrentWidget(m_browseScroll);
        QString sub = m_aurSearching
                          ? QStringLiteral("Searching %1, Flathub, and querying AUR\u2026").arg(distroRepoName())
                          : QStringLiteral("Matching results across enabled sources.");
        rebuildBrowsePage(QStringLiteral("Results for \u201C%1\u201D").arg(st.key), sub,
            filteredAppsForCurrentState());
        break;
    }
    case PageKind::Installed:
        m_toolbarTitle->setText(QStringLiteral("Installed"));
        m_stack->setCurrentWidget(m_browseScroll);
        rebuildBrowsePage(QStringLiteral("Installed Applications"),
            QStringLiteral("Desktop apps installed via %1 repositories and Flatpak.").arg(distroRepoName()),
            filteredAppsForCurrentState());
        break;
    case PageKind::Updates:
        m_toolbarTitle->setText(QStringLiteral("Updates"));
        m_stack->setCurrentWidget(m_updatesScroll);
        rebuildUpdatesPage();
        break;
    case PageKind::Artcraft:
        m_toolbarTitle->setText(QStringLiteral("ArtCraft Suite"));
        m_stack->setCurrentWidget(m_artcraftScroll);
        rebuildArtcraftPage();
        break;
    case PageKind::Extensions:
        m_toolbarTitle->setText(QStringLiteral("Mavernix Extensions"));
        m_stack->setCurrentWidget(m_extScroll);
        rebuildExtensionsPage();
        break;
    case PageKind::Detail:
        if (m_hasDetailApp)
        {
            if (const auto* updated = findCatalogApp(st.key))
            {
                m_detailApp = *updated;
            }
            m_toolbarTitle->setText(m_detailApp.name);
            m_stack->setCurrentWidget(m_detailScroll);
            rebuildDetailPage(m_detailApp);
        }
        break;
    }
}

QVector<PkgBackend::CatalogApp> AppStoreWindow::filteredAppsForCurrentState() const
{
    QVector<PkgBackend::CatalogApp> out;
    if (m_historyIndex < 0) return out;
    const NavState st = m_history[m_historyIndex];

    auto passesSource = [this](const PkgBackend::CatalogApp& a) {
        if (m_sourceFilter == SourceFilter::Repo) return a.hasRepo();
        if (m_sourceFilter == SourceFilter::Flatpak) return a.hasFlatpak();
        return true;
    };

    if (st.kind == PageKind::Category)
    {
        for (const auto& a : m_catalogApps)
        {
            if (passesSource(a) && a.categories.contains(st.key))
            {
                out.append(a);
            }
        }
    }
    else if (st.kind == PageKind::Installed)
    {
        for (const auto& a : m_catalogApps)
        {
            if (!a.isInstalled()) continue;
            if (m_sourceFilter == SourceFilter::Repo && !a.installedRepo) continue;
            if (m_sourceFilter == SourceFilter::Flatpak && !a.installedFlatpak) continue;
            out.append(a);
        }
    }
    else if (st.kind == PageKind::Search)
    {
        const QString needle = st.key.toLower();
        QVector<PkgBackend::CatalogApp> exact;
        QVector<PkgBackend::CatalogApp> partial;
        for (const auto& a : m_catalogApps)
        {
            if (!passesSource(a)) continue;
            if (matchesAppSearch(a, needle))
            {
                if (a.name.compare(st.key, Qt::CaseInsensitive) == 0 ||
                    a.repoPkgName.compare(st.key, Qt::CaseInsensitive) == 0)
                {
                    exact.append(a);
                }
                else
                {
                    partial.append(a);
                }
            }
        }
        out = exact + partial;
        if (m_aurCheck->isChecked() && m_sourceFilter == SourceFilter::All)
        {
            QSet<QString> seenNames;
            for (const auto& a : out)
            {
                seenNames.insert(a.repoPkgName.toLower());
                seenNames.insert(a.name.toLower());
            }
            for (const auto& aur : m_aurResults)
            {
                if (!seenNames.contains(aur.aurPkgName.toLower()))
                {
                    out.append(aur);
                }
            }
        }
    }
    return out;
}

const PkgBackend::CatalogApp* AppStoreWindow::findCatalogApp(const QString& key) const
{
    const auto it = m_catalogIndexById.constFind(key.toLower());
    if (it != m_catalogIndexById.cend() && *it >= 0 && *it < m_catalogApps.size())
    {
        return &m_catalogApps[*it];
    }
    for (const auto& ac : m_artcraftApps)
    {
        if (ac.id.compare(key, Qt::CaseInsensitive) == 0 || ac.flatpakId.compare(key, Qt::CaseInsensitive) == 0)
        {
            return &ac;
        }
    }
    for (const auto& aur : m_aurResults)
    {
        if (aur.id.compare(key, Qt::CaseInsensitive) == 0 || aur.aurPkgName.compare(key, Qt::CaseInsensitive) == 0)
        {
            return &aur;
        }
    }
    return nullptr;
}

PkgBackend::CatalogApp* AppStoreWindow::findCatalogAppMutable(const QString& key)
{
    const auto it = m_catalogIndexById.constFind(key.toLower());
    if (it != m_catalogIndexById.cend() && *it >= 0 && *it < m_catalogApps.size())
    {
        return &m_catalogApps[*it];
    }
    return nullptr;
}

void AppStoreWindow::rebuildDiscoverPage()
{
    clearLayout(m_discoverLayout);

    // Hero Banner Card
    auto* hero = new QFrame(m_discoverScroll->widget());
    hero->setObjectName(QStringLiteral("storeHero"));
    QLinearGradient unused;
    const QColor c1 = m_theme.accent.darker(115);
    const QColor c2 = QColor(0x5e, 0x5c, 0xe6);
    hero->setStyleSheet(
        QStringLiteral("QFrame#storeHero { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 %1, stop:1 %2);"
                       " border-radius: 14px; border: none; }")
            .arg(c1.name(QColor::HexRgb), c2.name(QColor::HexRgb)));
    auto* hLay = new QVBoxLayout(hero);
    hLay->setContentsMargins(24, 22, 24, 22);
    hLay->setSpacing(6);

    auto* eyebrow = new QLabel(QStringLiteral("MANJARO REPOSITORIES  \u00B7  FLATHUB"), hero);
    eyebrow->setStyleSheet(QStringLiteral("color: rgba(255,255,255,0.82); font-size: 11px; font-weight: 700; border: none; background: transparent;"));
    hLay->addWidget(eyebrow);

    auto* hTitle = new QLabel(QStringLiteral("Discover Apps for Your Desktop"), hero);
    hTitle->setStyleSheet(QStringLiteral("color: #ffffff; font-size: 22px; font-weight: 700; border: none; background: transparent;"));
    hLay->addWidget(hTitle);

    auto* hSub = new QLabel(
        QStringLiteral("Install software from official %1 repositories or sandboxed Flathub Flatpaks. "
                       "Enable AUR in the sidebar to search community packages.").arg(distroRepoName()),
        hero);
    hSub->setWordWrap(true);
    hSub->setStyleSheet(QStringLiteral("color: rgba(255,255,255,0.90); font-size: 13px; border: none; background: transparent;"));
    hLay->addWidget(hSub);
    m_discoverLayout->addWidget(hero);

    // Quick category chips
    auto* chipRow = new QHBoxLayout();
    chipRow->setSpacing(8);
    for (const QString& cat : {QStringLiteral("AudioVideo"), QStringLiteral("Development"),
             QStringLiteral("Games"), QStringLiteral("Graphics"), QStringLiteral("Network"),
             QStringLiteral("Office")})
    {
        QString label = PkgBackend::categoryDisplayName(cat);
        label.replace(QLatin1Char('&'), QStringLiteral("&&"));
        auto* btn = new QPushButton(label, m_discoverScroll->widget());
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, cat]() { navigateTo({PageKind::Category, cat}); });
        chipRow->addWidget(btn);
    }
    chipRow->addStretch(1);
    m_discoverLayout->addLayout(chipRow);

    // Curated popular apps actually present in the catalog
    auto* secTitle = new QLabel(QStringLiteral("Popular Desktop Apps"), m_discoverScroll->widget());
    QFont sf = secTitle->font();
    sf.setBold(true);
    sf.setPixelSize(15);
    secTitle->setFont(sf);
    m_discoverLayout->addWidget(secTitle);

    QVector<PkgBackend::CatalogApp> featured;
    QSet<QString> seen;
    for (const QString& query : featuredAppQueries())
    {
        for (const auto& a : m_catalogApps)
        {
            if (m_sourceFilter == SourceFilter::Repo && !a.hasRepo()) continue;
            if (m_sourceFilter == SourceFilter::Flatpak && !a.hasFlatpak()) continue;
            if (seen.contains(a.id)) continue;
            if (a.name.compare(query, Qt::CaseInsensitive) == 0 ||
                a.repoPkgName.compare(query, Qt::CaseInsensitive) == 0 ||
                a.name.toLower().startsWith(query))
            {
                featured.append(a);
                seen.insert(a.id);
                break;
            }
        }
        if (featured.size() >= 12) break;
    }

    if (featured.isEmpty() && !m_catalogLoadedOnce)
    {
        auto* waitLbl = new QLabel(QStringLiteral("Loading popular apps from AppStream catalog\u2026"),
            m_discoverScroll->widget());
        waitLbl->setStyleSheet(QStringLiteral("color: %1; padding: 12px 0;").arg(finderCssColor(m_theme.mutedText)));
        m_discoverLayout->addWidget(waitLbl);
    }
    else if (featured.isEmpty())
    {
        // Fall back to first 12 apps in catalog
        for (int i = 0; i < m_catalogApps.size() && featured.size() < 12; ++i)
        {
            const auto& a = m_catalogApps[i];
            if (m_sourceFilter == SourceFilter::Repo && !a.hasRepo()) continue;
            if (m_sourceFilter == SourceFilter::Flatpak && !a.hasFlatpak()) continue;
            featured.append(a);
        }
    }

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    for (int i = 0; i < featured.size(); ++i)
    {
        grid->addWidget(makeAppCard(featured[i], m_discoverScroll->widget()), i / 2, i % 2);
    }
    if (featured.size() == 1)
    {
        grid->addWidget(new QWidget(m_discoverScroll->widget()), 0, 1);
    }
    m_discoverLayout->addLayout(grid);
    m_discoverLayout->addStretch(1);
}

void AppStoreWindow::rebuildBrowsePage(const QString& title, const QString& subtitle,
    const QVector<PkgBackend::CatalogApp>& items, bool appendMore)
{
    if (!appendMore)
    {
        m_currentBrowseList = items;
        m_browseShownCount = 0;
    }
    clearLayout(m_browseLayout);

    auto* hdr = new QLabel(QStringLiteral("%1 (%2)").arg(title).arg(m_currentBrowseList.size()),
        m_browseScroll->widget());
    hdr->setTextFormat(Qt::PlainText);
    QFont hf = hdr->font();
    hf.setBold(true);
    hf.setPixelSize(16);
    hdr->setFont(hf);
    m_browseLayout->addWidget(hdr);

    if (!subtitle.isEmpty())
    {
        auto* sub = new QLabel(subtitle, m_browseScroll->widget());
        sub->setWordWrap(true);
        sub->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(finderCssColor(m_theme.mutedText)));
        m_browseLayout->addWidget(sub);
    }

    if (m_currentBrowseList.isEmpty())
    {
        auto* empty = new QLabel(m_catalogLoadedOnce ? QStringLiteral("No matching applications found.")
                                                     : QStringLiteral("Indexing catalog\u2026"),
            m_browseScroll->widget());
        empty->setStyleSheet(QStringLiteral("color: %1; padding: 24px 0;").arg(finderCssColor(m_theme.mutedText)));
        m_browseLayout->addWidget(empty);
        m_browseLayout->addStretch(1);
        return;
    }

    m_browseShownCount = qMin(m_currentBrowseList.size(),
        appendMore ? m_browseShownCount + kBrowsePageSize : kBrowsePageSize);

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    for (int i = 0; i < m_browseShownCount; ++i)
    {
        grid->addWidget(makeAppCard(m_currentBrowseList[i], m_browseScroll->widget()), i / 2, i % 2);
    }
    if (m_browseShownCount == 1)
    {
        grid->addWidget(new QWidget(m_browseScroll->widget()), 0, 1);
    }
    m_browseLayout->addLayout(grid);

    if (m_browseShownCount < m_currentBrowseList.size())
    {
        const int remaining = m_currentBrowseList.size() - m_browseShownCount;
        auto* moreBtn = new QPushButton(QStringLiteral("Show More (%1 remaining)\u2026").arg(remaining),
            m_browseScroll->widget());
        moreBtn->setCursor(Qt::PointingHandCursor);
        connect(moreBtn, &QPushButton::clicked, this, [this, title, subtitle]() {
            rebuildBrowsePage(title, subtitle, m_currentBrowseList, true);
        });
        m_browseLayout->addWidget(moreBtn, 0, Qt::AlignHCenter);
    }
    m_browseLayout->addStretch(1);
}

QWidget* AppStoreWindow::makeSourcePill(const QString& text, const QColor& bg, const QColor& fg, QWidget* parent) const
{
    auto* pill = new QLabel(text, parent);
    pill->setStyleSheet(QStringLiteral("QLabel { background-color: %1; color: %2; border-radius: 4px;"
                                       " font-size: 10px; font-weight: 700; padding: 1px 6px; border: none; }")
                            .arg(finderCssColor(bg), fg.name(QColor::HexRgb)));
    return pill;
}

QWidget* AppStoreWindow::makeAppCard(const PkgBackend::CatalogApp& app, QWidget* parent)
{
    const bool isGlass = (m_theme.era == FinderEra::LiquidGlass);
    const int rad = isGlass ? 12 : qMax(6, m_theme.controlRadius + 2);
    const QColor bg = m_theme.dark ? QColor(255, 255, 255, isGlass ? 18 : 13)
                                   : (isGlass ? QColor(255, 255, 255, 220) : m_theme.windowBg.lighter(103));
    const QColor border = m_theme.dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 22);

    auto* card = new ClickableCardFrame([this, app]() {
        m_detailApp = app;
        m_hasDetailApp = true;
        navigateTo({PageKind::Detail, app.id}, true);
    }, parent);
    card->setObjectName(QStringLiteral("storeAppCard"));
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    card->setMinimumWidth(0);
    card->setStyleSheet(
        QStringLiteral("QFrame#storeAppCard { background-color: %1; border: 1px solid %2; border-radius: %3px; }"
                       "QFrame#storeAppCard QLabel { border: none; background: transparent; }")
            .arg(finderCssColor(bg), finderCssColor(border))
            .arg(rad));

    auto* row = new QHBoxLayout(card);
    row->setContentsMargins(12, 10, 12, 10);
    row->setSpacing(12);

    auto* iconLbl = new QLabel(card);
    iconLbl->setFixedSize(48, 48);
    iconLbl->setPixmap(appIconPixmap(app, 48));
    row->addWidget(iconLbl, 0, Qt::AlignVCenter);

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);

    auto* nameLbl = new ElidedLabel(app.name, card);
    QFont nf = nameLbl->font();
    nf.setBold(true);
    nf.setPixelSize(13);
    nameLbl->setFont(nf);
    textCol->addWidget(nameLbl);

    QString summaryText = app.summary;
    if (summaryText.isEmpty())
    {
        summaryText = app.hasAur() ? QStringLiteral("AUR package") : QStringLiteral("Desktop application");
    }
    auto* sumLbl = new ElidedLabel(summaryText, card);
    sumLbl->setMaximumHeight(20);
    QPalette sp = sumLbl->palette();
    sp.setColor(QPalette::WindowText, m_theme.mutedText);
    sumLbl->setPalette(sp);
    sumLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(finderCssColor(m_theme.mutedText)));
    textCol->addWidget(sumLbl);

    auto* pillsRow = new QHBoxLayout();
    pillsRow->setSpacing(4);
    if (app.hasRepo())
    {
        pillsRow->addWidget(makeSourcePill(distroRepoName(), QColor(52, 199, 89, 45),
            m_theme.dark ? QColor(0x6e, 0xe7, 0x87) : QColor(0x16, 0x7c, 0x35), card));
    }
    if (app.isArtcraft)
    {
        pillsRow->addWidget(makeSourcePill(QStringLiteral("ArtCraft"), QColor(147, 51, 234, 48),
            m_theme.dark ? QColor(0xc0, 0x84, 0xfc) : QColor(0x6b, 0x21, 0xa8), card));
        if (app.hasLocalBin && !app.installedFlatpak)
        {
            pillsRow->addWidget(makeSourcePill(QStringLiteral("Local"), QColor(255, 149, 0, 48),
                m_theme.dark ? QColor(0xff, 0xc4, 0x6b) : QColor(0x9a, 0x52, 0x00), card));
        }
    }
    else if (app.hasFlatpak())
    {
        pillsRow->addWidget(makeSourcePill(QStringLiteral("Flathub"), QColor(10, 132, 255, 45),
            m_theme.dark ? QColor(0x70, 0xb8, 0xff) : QColor(0x00, 0x56, 0xb3), card));
    }
    if (app.hasAur())
    {
        pillsRow->addWidget(makeSourcePill(QStringLiteral("AUR"), QColor(255, 149, 0, 50),
            m_theme.dark ? QColor(0xff, 0xc4, 0x6b) : QColor(0x9a, 0x52, 0x00), card));
    }
    pillsRow->addStretch(1);
    textCol->addLayout(pillsRow);
    row->addLayout(textCol, 1);

    const PkgBackend::PkgSource preferredSrc = app.installedFlatpak ? PkgBackend::PkgSource::Flatpak
                                             : app.installedRepo  ? PkgBackend::PkgSource::Repo
                                             : app.hasRepo()      ? PkgBackend::PkgSource::Repo
                                             : app.hasFlatpak()   ? PkgBackend::PkgSource::Flatpak
                                                                  : PkgBackend::PkgSource::Aur;
    auto* actionBtn = new QPushButton(app.isInstalled() ? QStringLiteral("Open") : QStringLiteral("Get"), card);
    actionBtn->setObjectName(app.isInstalled() ? QString() : QStringLiteral("storePrimaryBtn"));
    actionBtn->setMinimumWidth(62);
    actionBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    actionBtn->setCursor(Qt::PointingHandCursor);
    actionBtn->setEnabled(!m_catalogMgr.isBusy());
    connect(actionBtn, &QPushButton::clicked, this, [this, app, preferredSrc]() {
        handlePrimaryInstallOrOpen(app, preferredSrc);
    });
    row->addWidget(actionBtn, 0, Qt::AlignVCenter);

    return card;
}

void AppStoreWindow::rebuildDetailPage(const PkgBackend::CatalogApp& app)
{
    clearLayout(m_detailLayout);

    auto* host = m_detailScroll->widget();
    auto* heroCard = makeCardFrame(m_theme, host);
    auto* hLay = new QHBoxLayout(heroCard);
    hLay->setContentsMargins(20, 18, 20, 18);
    hLay->setSpacing(18);

    auto* iconLbl = new QLabel(heroCard);
    iconLbl->setFixedSize(80, 80);
    iconLbl->setPixmap(appIconPixmap(app, 80));
    hLay->addWidget(iconLbl, 0, Qt::AlignTop);

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(4);
    auto* nameLbl = new QLabel(app.name, heroCard);
    nameLbl->setTextFormat(Qt::PlainText);
    QFont nf = nameLbl->font();
    nf.setBold(true);
    nf.setPixelSize(22);
    nameLbl->setFont(nf);
    infoCol->addWidget(nameLbl);

    QStringList metaParts;
    if (!app.developer.isEmpty()) metaParts.append(app.developer);
    if (!app.license.isEmpty()) metaParts.append(app.license);
    if (!metaParts.isEmpty())
    {
        auto* metaLbl = new QLabel(metaParts.join(QStringLiteral(" \u00B7 ")), heroCard);
        metaLbl->setTextFormat(Qt::PlainText);
        metaLbl->setStyleSheet(QStringLiteral("font-size: 12px; color: %1;").arg(finderCssColor(m_theme.mutedText)));
        infoCol->addWidget(metaLbl);
    }

    if (!app.summary.isEmpty())
    {
        auto* sumLbl = new QLabel(app.summary, heroCard);
        sumLbl->setTextFormat(Qt::PlainText);
        sumLbl->setWordWrap(true);
        sumLbl->setStyleSheet(QStringLiteral("font-size: 13px; padding-top: 4px;"));
        infoCol->addWidget(sumLbl);
    }

    auto* actionsRow = new QHBoxLayout();
    actionsRow->setSpacing(8);
    actionsRow->setContentsMargins(0, 8, 0, 0);

    // Source selector combo when multiple sources exist
    QComboBox* srcCombo = new QComboBox(heroCard);
    if (app.hasRepo())
    {
        const QString lbl = app.installedRepo
            ? QStringLiteral("%1 Repo (Installed)").arg(distroRepoName())
            : QStringLiteral("%1 Repo").arg(distroRepoName());
        srcCombo->addItem(lbl, static_cast<int>(PkgBackend::PkgSource::Repo));
    }
    if (app.hasFlatpak())
    {
        const QString lbl = app.installedFlatpak ? QStringLiteral("Flathub Flatpak (Installed)") : QStringLiteral("Flathub Flatpak");
        srcCombo->addItem(lbl, static_cast<int>(PkgBackend::PkgSource::Flatpak));
    }
    if (app.hasAur())
    {
        const QString lbl = app.installedAur ? QStringLiteral("AUR (Installed)") : QStringLiteral("AUR (Community)");
        srcCombo->addItem(lbl, static_cast<int>(PkgBackend::PkgSource::Aur));
    }
    applyFinderComboPalette(srcCombo, m_theme);
    srcCombo->setVisible(srcCombo->count() > 1);
    actionsRow->addWidget(srcCombo);

    auto* primaryBtn = new QPushButton(heroCard);
    primaryBtn->setObjectName(QStringLiteral("storePrimaryBtn"));
    primaryBtn->setCursor(Qt::PointingHandCursor);
    auto* removeBtn = new QPushButton(QStringLiteral("Remove"), heroCard);
    removeBtn->setObjectName(QStringLiteral("storeDangerBtn"));
    removeBtn->setCursor(Qt::PointingHandCursor);

    auto syncActionButtons = [app, srcCombo, primaryBtn, removeBtn, this]() {
        const auto src = static_cast<PkgBackend::PkgSource>(srcCombo->currentData().toInt());
        const bool instForSrc = (src == PkgBackend::PkgSource::Repo && app.installedRepo) ||
                                (src == PkgBackend::PkgSource::Flatpak && app.installedFlatpak) ||
                                (src == PkgBackend::PkgSource::Aur && app.installedAur);
        primaryBtn->setText(instForSrc ? QStringLiteral("Open") : (src == PkgBackend::PkgSource::Aur ? QStringLiteral("Build & Install") : QStringLiteral("Install")));
        primaryBtn->setEnabled(!m_catalogMgr.isBusy());
        removeBtn->setVisible(instForSrc);
        removeBtn->setEnabled(!m_catalogMgr.isBusy());
    };
    syncActionButtons();
    connect(srcCombo, qOverload<int>(&QComboBox::currentIndexChanged), heroCard, syncActionButtons);
    connect(primaryBtn, &QPushButton::clicked, this, [this, app, srcCombo]() {
        const auto src = static_cast<PkgBackend::PkgSource>(srcCombo->currentData().toInt());
        handlePrimaryInstallOrOpen(app, src);
    });
    connect(removeBtn, &QPushButton::clicked, this, [this, app, srcCombo]() {
        const auto src = static_cast<PkgBackend::PkgSource>(srcCombo->currentData().toInt());
        QMessageBox box(this);
        box.setIcon(QMessageBox::Question);
        box.setTextFormat(Qt::PlainText);
        box.setWindowTitle(QStringLiteral("Remove %1").arg(app.name));
        box.setText(QStringLiteral("Remove %1 from this computer?").arg(app.name));
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() == QMessageBox::Yes)
        {
            m_catalogMgr.removeApp(app, src);
        }
    });

    actionsRow->addWidget(primaryBtn);
    actionsRow->addWidget(removeBtn);
    actionsRow->addStretch(1);
    infoCol->addLayout(actionsRow);
    hLay->addLayout(infoCol, 1);
    m_detailLayout->addWidget(heroCard);

    if (app.isArtcraft && app.hasLocalBin && !app.installedFlatpak)
    {
        auto* note = new QFrame(host);
        note->setStyleSheet(QStringLiteral("QFrame { background-color: rgba(255,149,0,0.12);"
                                           " border: 1px solid rgba(255,149,0,0.45); border-radius: 10px; }"));
        auto* nl = new QVBoxLayout(note);
        nl->setContentsMargins(14, 10, 14, 10);
        auto* nt = new QLabel(
            QStringLiteral("<b>Local Install Detected:</b> A copy is already installed in <code>~/.local/bin</code>. "
                           "Installing the ArtCraft Flatpak runs alongside it as a sandboxed user app."),
            note);
        nt->setWordWrap(true);
        nt->setStyleSheet(QStringLiteral("border: none; background: transparent; font-size: 12px;"));
        nl->addWidget(nt);
        m_detailLayout->addWidget(note);
    }

    if (app.hasAur() && !app.hasRepo() && !app.hasFlatpak())
    {
        auto* warn = new QFrame(host);
        warn->setStyleSheet(QStringLiteral("QFrame { background-color: rgba(255,149,0,0.12);"
                                           " border: 1px solid rgba(255,149,0,0.5); border-radius: 10px; }"));
        auto* wl = new QVBoxLayout(warn);
        wl->setContentsMargins(14, 10, 14, 10);
        auto* wt = new QLabel(
            QStringLiteral("<b>AUR Community Package:</b> Maintained by volunteers, not %1. "
                           "Builds locally via <code>pamac build</code> and may fail if upstream sources or dependencies change.").arg(distroRepoName()),
            warn);
        wt->setWordWrap(true);
        wt->setStyleSheet(QStringLiteral("border: none; background: transparent; font-size: 12px;"));
        wl->addWidget(wt);
        m_detailLayout->addWidget(warn);
    }

    // Description Card
    if (!app.description.isEmpty())
    {
        auto* descCard = makeCardFrame(m_theme, host);
        auto* dl = new QVBoxLayout(descCard);
        dl->setContentsMargins(18, 14, 18, 14);
        dl->setSpacing(6);
        auto* dHdr = new QLabel(QStringLiteral("About"), descCard);
        QFont df = dHdr->font();
        df.setBold(true);
        dHdr->setFont(df);
        dl->addWidget(dHdr);

        auto* dBody = new QLabel(app.description, descCard);
        dBody->setTextFormat(Qt::PlainText);
        dBody->setWordWrap(true);
        dBody->setTextInteractionFlags(Qt::TextSelectableByMouse);
        dBody->setStyleSheet(QStringLiteral("font-size: 13px; line-height: 1.4; border: none; background: transparent;"));
        dl->addWidget(dBody);
        m_detailLayout->addWidget(descCard);
    }

    // Metadata Card
    auto* metaCard = makeCardFrame(m_theme, host);
    auto* ml = new QGridLayout(metaCard);
    ml->setContentsMargins(18, 14, 18, 14);
    ml->setHorizontalSpacing(18);
    ml->setVerticalSpacing(6);
    int r = 0;
    auto addMetaRow = [&](const QString& label, const QString& val, bool isLink = false) {
        if (val.isEmpty()) return;
        auto* k = new QLabel(label, metaCard);
        k->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; border: none; background: transparent;")
                             .arg(finderCssColor(m_theme.mutedText)));
        ml->addWidget(k, r, 0, Qt::AlignLeft | Qt::AlignTop);
        if (isLink && isSafeHttpUrl(val))
        {
            auto* linkBtn = new QPushButton(val, metaCard);
            linkBtn->setFlat(true);
            linkBtn->setCursor(Qt::PointingHandCursor);
            linkBtn->setStyleSheet(QStringLiteral("QPushButton { color: %1; border: none; background: transparent; text-align: left; padding: 0; }")
                                       .arg(m_theme.accent.name(QColor::HexRgb)));
            connect(linkBtn, &QPushButton::clicked, this, [val]() { QDesktopServices::openUrl(QUrl(val)); });
            ml->addWidget(linkBtn, r, 1, Qt::AlignLeft);
        }
        else
        {
            auto* v = new QLabel(val, metaCard);
            v->setTextFormat(Qt::PlainText);
            v->setTextInteractionFlags(Qt::TextSelectableByMouse);
            v->setStyleSheet(QStringLiteral("font-size: 12px; border: none; background: transparent;"));
            ml->addWidget(v, r, 1, Qt::AlignLeft);
        }
        r++;
    };
    addMetaRow(QStringLiteral("%1 Package").arg(distroRepoName()), app.repoPkgName);
    addMetaRow(QStringLiteral("Repository"), app.repoOrigin);
    addMetaRow(QStringLiteral("Flatpak ID"), app.flatpakId);
    addMetaRow(QStringLiteral("Flatpak Remote"), app.flatpakOrigin);
    addMetaRow(QStringLiteral("AUR Package"), app.aurPkgName);
    addMetaRow(QStringLiteral("Version"), app.version);
    addMetaRow(QStringLiteral("Download Size"),
        app.downloadBytes > 0 ? PkgBackend::formatByteSize(app.downloadBytes) : QString());
    addMetaRow(QStringLiteral("Homepage"), app.homepage, true);
    ml->setColumnStretch(1, 1);
    m_detailLayout->addWidget(metaCard);
    m_detailLayout->addStretch(1);
}

void AppStoreWindow::rebuildUpdatesPage()
{
    clearLayout(m_updatesLayout);
    auto* host = m_updatesScroll->widget();

    auto* hero = makeCardFrame(m_theme, host);
    auto* hLay = new QVBoxLayout(hero);
    hLay->setContentsMargins(18, 16, 18, 16);
    hLay->setSpacing(10);

    auto* topRow = new QHBoxLayout();
    auto* col = new QVBoxLayout();
    const int count = m_lastUpdateResult.items.size();
    auto* title = new QLabel(
        m_checkingUpdates ? QStringLiteral("Checking for Updates\u2026")
        : count > 0       ? QStringLiteral("%1 Update%2 Available").arg(count).arg(count == 1 ? QString() : QStringLiteral("s"))
                          : QStringLiteral("Everything is Up to Date"),
        hero);
    QFont tf = title->font();
    tf.setBold(true);
    tf.setPixelSize(18);
    title->setFont(tf);
    col->addWidget(title);

    auto* sub = new QLabel(QStringLiteral("Last checked: %1 \u00B7 Backend: %2")
                               .arg(formatLastChecked(m_lastUpdateResult.checkedEpoch),
                                   m_lastUpdateResult.backendName.isEmpty()
                                       ? PkgBackend::detectAvailableBackendName()
                                       : m_lastUpdateResult.backendName),
        hero);
    sub->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; border: none; background: transparent;")
                           .arg(finderCssColor(m_theme.mutedText)));
    col->addWidget(sub);
    topRow->addLayout(col, 1);

    auto* settingsBtn = new QPushButton(QStringLiteral("Open in System Settings\u2026"), hero);
    connect(settingsBtn, &QPushButton::clicked, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("updates")});
    });
    topRow->addWidget(settingsBtn);

    auto* checkBtn = new QPushButton(QStringLiteral("Check Now"), hero);
    checkBtn->setEnabled(!m_checkingUpdates && !m_updateMgr.isBusy());
    connect(checkBtn, &QPushButton::clicked, this, [this]() {
        m_updatePrefs = PkgBackend::loadUpdatePrefs();
        m_updateMgr.checkForUpdates(m_updatePrefs);
    });
    topRow->addWidget(checkBtn);

    if (count > 0)
    {
        auto* updateBtn = new QPushButton(QStringLiteral("Update All"), hero);
        updateBtn->setObjectName(QStringLiteral("storePrimaryBtn"));
        updateBtn->setEnabled(!m_checkingUpdates && !m_updateMgr.isBusy() && !m_catalogMgr.isBusy());
        connect(updateBtn, &QPushButton::clicked, this, [this]() {
            m_updatePrefs = PkgBackend::loadUpdatePrefs();
            m_updateMgr.runAllUpdates(m_lastUpdateResult, m_updatePrefs.includeAur);
        });
        topRow->addWidget(updateBtn);
    }
    hLay->addLayout(topRow);
    m_updatesLayout->addWidget(hero);

    if (m_lastUpdateResult.rebootRequired || PkgBackend::detectRunningKernelMismatch())
    {
        auto* rb = makeCardFrame(m_theme, host);
        auto* rbl = new QHBoxLayout(rb);
        rbl->setContentsMargins(16, 10, 16, 10);
        rbl->addWidget(new QLabel(QStringLiteral("<b>Restart Required:</b> A new Linux kernel was installed."), rb), 1);
        auto* rbBtn = new QPushButton(QStringLiteral("Restart\u2026"), rb);
        connect(rbBtn, &QPushButton::clicked, this, [this]() {
            if (QMessageBox::question(this, QStringLiteral("Restart"),
                    QStringLiteral("Restart now to load the updated kernel?"),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes)
            {
                QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
            }
        });
        rbl->addWidget(rbBtn);
        m_updatesLayout->addWidget(rb);
    }

    if (count > 0)
    {
        auto* listCard = makeCardFrame(m_theme, host);
        auto* ll = new QVBoxLayout(listCard);
        ll->setContentsMargins(16, 12, 16, 12);
        ll->setSpacing(6);

        const int showLimit = 80;
        for (int i = 0; i < count && i < showLimit; ++i)
        {
            const auto& item = m_lastUpdateResult.items[i];
            auto* row = new QHBoxLayout();
            auto* tCol = new QVBoxLayout();
            tCol->setSpacing(1);
            auto* nm = new QLabel(item.displayName + (item.isKernel ? QStringLiteral("  [Restart required]") : QString()), listCard);
            nm->setTextFormat(Qt::PlainText);
            QFont nf = nm->font();
            nf.setBold(item.isKernel || item.source == PkgBackend::PkgSource::Flatpak);
            nm->setFont(nf);
            tCol->addWidget(nm);

            QString meta = PkgBackend::sourceToString(item.source);
            if (!item.currentVersion.isEmpty() && !item.newVersion.isEmpty())
            {
                meta += QStringLiteral(" \u00B7 %1 \u2192 %2").arg(item.currentVersion, item.newVersion);
            }
            else if (!item.newVersion.isEmpty())
            {
                meta += QStringLiteral(" \u00B7 %1").arg(item.newVersion);
            }
            if (item.downloadBytes > 0)
            {
                meta += QStringLiteral(" \u00B7 %1").arg(PkgBackend::formatByteSize(item.downloadBytes));
            }
            auto* ml = new QLabel(meta, listCard);
            ml->setTextFormat(Qt::PlainText);
            ml->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; border: none; background: transparent;")
                                  .arg(finderCssColor(m_theme.mutedText)));
            tCol->addWidget(ml);
            row->addLayout(tCol, 1);

            if (item.source == PkgBackend::PkgSource::Flatpak)
            {
                auto* btn = new QPushButton(QStringLiteral("Update"), listCard);
                btn->setEnabled(!m_updateMgr.isBusy() && !m_catalogMgr.isBusy());
                const QString fpId = item.id;
                const bool isUser = item.isUserFlatpak;
                connect(btn, &QPushButton::clicked, this, [this, fpId, isUser]() {
                    m_updateMgr.runSingleFlatpakUpdate(fpId, isUser);
                });
                row->addWidget(btn);
            }
            else if (item.source == PkgBackend::PkgSource::Aur)
            {
                auto* btn = new QPushButton(QStringLiteral("Update"), listCard);
                btn->setEnabled(!m_updateMgr.isBusy() && !m_catalogMgr.isBusy());
                const QString pkgName = item.id;
                connect(btn, &QPushButton::clicked, this, [this, pkgName]() {
                    m_updateMgr.runSingleAurUpdate(pkgName);
                });
                row->addWidget(btn);
            }
            ll->addLayout(row);
        }
        if (count > showLimit)
        {
            ll->addWidget(new QLabel(QStringLiteral("\u2026and %1 more").arg(count - showLimit), listCard));
        }
        m_updatesLayout->addWidget(listCard);
    }

    m_updatesLayout->addStretch(1);
}

void AppStoreWindow::rebuildArtcraftPage()
{
    clearLayout(m_artcraftLayout);
    auto* host = m_artcraftScroll->widget();

    auto* hero = new QFrame(host);
    hero->setObjectName(QStringLiteral("artcraftHero"));
    hero->setStyleSheet(
        QStringLiteral("QFrame#artcraftHero { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #5b21b6, stop:1 #9333ea);"
                       " border-radius: 14px; border: none; }"));
    auto* hLay = new QVBoxLayout(hero);
    hLay->setContentsMargins(24, 20, 24, 20);
    hLay->setSpacing(6);

    auto* eyebrow = new QLabel(QStringLiteral("GETARTCRAFT.COM  \u00B7  OFFICIAL OCI FLATPAK REMOTE"), hero);
    eyebrow->setStyleSheet(QStringLiteral("color: rgba(255,255,255,0.82); font-size: 11px; font-weight: 700; border: none; background: transparent;"));
    hLay->addWidget(eyebrow);

    auto* hTitle = new QLabel(QStringLiteral("ArtCraft Creative Suite"), hero);
    hTitle->setStyleSheet(QStringLiteral("color: #ffffff; font-size: 20px; font-weight: 700; border: none; background: transparent;"));
    hLay->addWidget(hTitle);

    auto* hSub = new QLabel(
        QStringLiteral("GPG-signed open-source creative apps installed as user Flatpaks. "
                       "Updates automatically appear in Software Update and the Updates tab."),
        hero);
    hSub->setWordWrap(true);
    hSub->setStyleSheet(QStringLiteral("color: rgba(255,255,255,0.90); font-size: 12px; border: none; background: transparent;"));
    hLay->addWidget(hSub);
    m_artcraftLayout->addWidget(hero);

    if (m_artcraftLoading && m_artcraftApps.isEmpty())
    {
        auto* lbl = new QLabel(QStringLiteral("Fetching ArtCraft catalog from getartcraft.com\u2026"), host);
        lbl->setStyleSheet(QStringLiteral("color: %1; padding: 16px 0;").arg(finderCssColor(m_theme.mutedText)));
        m_artcraftLayout->addWidget(lbl);
        m_artcraftLayout->addStretch(1);
        return;
    }

    if (m_artcraftApps.isEmpty())
    {
        auto* lbl = new QLabel(m_artcraftLoadedOnce ? QStringLiteral("No ArtCraft apps available. Click Refresh to retry.")
                                                    : QStringLiteral("Loading ArtCraft catalog\u2026"),
            host);
        lbl->setStyleSheet(QStringLiteral("color: %1; padding: 16px 0;").arg(finderCssColor(m_theme.mutedText)));
        m_artcraftLayout->addWidget(lbl);
        m_artcraftLayout->addStretch(1);
        return;
    }

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    for (int i = 0; i < m_artcraftApps.size(); ++i)
    {
        grid->addWidget(makeAppCard(m_artcraftApps[i], host), i / 2, i % 2);
    }
    if (m_artcraftApps.size() == 1)
    {
        grid->addWidget(new QWidget(host), 0, 1);
    }
    m_artcraftLayout->addLayout(grid);
    m_artcraftLayout->addStretch(1);
}

void AppStoreWindow::rebuildExtensionsPage()
{
    clearLayout(m_extLayout);
    auto* host = m_extScroll->widget();

    auto* hdr = new QLabel(QStringLiteral("Mavernix Apps & Extensions"), host);
    QFont hf = hdr->font();
    hf.setBold(true);
    hf.setPixelSize(16);
    hdr->setFont(hf);
    m_extLayout->addWidget(hdr);

    if (!m_mavernixStore)
    {
        m_extLayout->addWidget(new QLabel(QStringLiteral("Mavernix extensions backend is unavailable."), host));
        m_extLayout->addStretch(1);
        return;
    }

    const QVariantList apps = m_mavernixStore->apps();
    const QVariantMap jobs = m_mavernixStore->jobs();

    if (m_mavernixStore->loading() && apps.isEmpty())
    {
        m_extLayout->addWidget(new QLabel(QStringLiteral("Fetching Mavernix extensions from GitHub\u2026"), host));
        m_extLayout->addStretch(1);
        return;
    }
    if (apps.isEmpty())
    {
        auto* empty = new QLabel(QStringLiteral("No Mavernix extensions or GitHub apps are currently listed."), host);
        empty->setStyleSheet(QStringLiteral("color: %1;").arg(finderCssColor(m_theme.mutedText)));
        m_extLayout->addWidget(empty);
        m_extLayout->addStretch(1);
        return;
    }

    for (const QVariant& entry : apps)
    {
        const QVariantMap m = entry.toMap();
        const QString name = m.value(QStringLiteral("name")).toString();
        const QString title = m.value(QStringLiteral("title"), name).toString();
        const QString summary = m.value(QStringLiteral("summary")).toString();
        const QString version = m.value(QStringLiteral("version")).toString();
        const QString installedVer = m.value(QStringLiteral("installed_version")).toString();
        const QString kind = m.value(QStringLiteral("kind")).toString();

        auto* card = makeCardFrame(m_theme, host);
        auto* row = new QHBoxLayout(card);
        row->setContentsMargins(14, 10, 14, 10);
        row->setSpacing(12);

        auto* iconLbl = new QLabel(card);
        iconLbl->setFixedSize(44, 44);
        iconLbl->setPixmap(monogramPixmap(title, 44));
        row->addWidget(iconLbl);

        auto* col = new QVBoxLayout();
        col->setSpacing(2);
        auto* t = new QLabel(title, card);
        t->setTextFormat(Qt::PlainText);
        QFont tf = t->font();
        tf.setBold(true);
        t->setFont(tf);
        col->addWidget(t);
        auto* s = new QLabel(summary, card);
        s->setTextFormat(Qt::PlainText);
        s->setWordWrap(true);
        s->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; border: none; background: transparent;")
                             .arg(finderCssColor(m_theme.mutedText)));
        col->addWidget(s);
        row->addLayout(col, 1);

        if (jobs.contains(name))
        {
            const QString state = jobs.value(name).toMap().value(QStringLiteral("state")).toString();
            row->addWidget(new QLabel(state + QStringLiteral("\u2026"), card));
        }
        else if (!installedVer.isEmpty())
        {
            if (!version.isEmpty() && installedVer != version)
            {
                auto* updBtn = new QPushButton(QStringLiteral("Update"), card);
                updBtn->setObjectName(QStringLiteral("storePrimaryBtn"));
                connect(updBtn, &QPushButton::clicked, this, [this, name]() { m_mavernixStore->install(name); });
                row->addWidget(updBtn);
            }
            else if (kind != QLatin1String("extension"))
            {
                auto* openBtn = new QPushButton(QStringLiteral("Open"), card);
                connect(openBtn, &QPushButton::clicked, this, [this, name]() { m_mavernixStore->open(name); });
                row->addWidget(openBtn);
            }
            auto* remBtn = new QPushButton(QStringLiteral("Remove"), card);
            remBtn->setObjectName(QStringLiteral("storeDangerBtn"));
            connect(remBtn, &QPushButton::clicked, this, [this, name]() { m_mavernixStore->remove(name); });
            row->addWidget(remBtn);
        }
        else
        {
            auto* getBtn = new QPushButton(QStringLiteral("Install"), card);
            getBtn->setObjectName(QStringLiteral("storePrimaryBtn"));
            connect(getBtn, &QPushButton::clicked, this, [this, name]() { m_mavernixStore->install(name); });
            row->addWidget(getBtn);
        }

        m_extLayout->addWidget(card);
    }
    m_extLayout->addStretch(1);
}

QPixmap AppStoreWindow::appIconPixmap(const PkgBackend::CatalogApp& app, int sizePx)
{
    const QString cacheKey = QStringLiteral("%1|%2|%3|%4").arg(app.id, app.iconPath, app.iconName).arg(sizePx);
    const auto it = m_iconCache.constFind(cacheKey);
    if (it != m_iconCache.cend())
    {
        return *it;
    }

    QPixmap pm;
    if (!app.iconPath.isEmpty())
    {
        QPixmap loaded(app.iconPath);
        if (!loaded.isNull())
        {
            pm = loaded.scaled(sizePx * 2, sizePx * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            pm.setDevicePixelRatio(2.0);
        }
    }
    if (pm.isNull() && !app.iconName.isEmpty())
    {
        const QIcon ic = QIcon::fromTheme(app.iconName);
        if (!ic.isNull())
        {
            pm = ic.pixmap(QSize(sizePx, sizePx));
        }
    }
    if (pm.isNull())
    {
        pm = monogramPixmap(app.name, sizePx);
    }
    m_iconCache.insert(cacheKey, pm);
    return pm;
}

QPixmap AppStoreWindow::monogramPixmap(const QString& title, int sizePx) const
{
    const int dpr = 2;
    QPixmap pm(sizePx * dpr, sizePx * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor base = monogramHue(title);
    QLinearGradient grad(0, 0, sizePx, sizePx);
    grad.setColorAt(0.0, base.lighter(118));
    grad.setColorAt(1.0, base.darker(118));
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawRoundedRect(QRectF(0, 0, sizePx, sizePx), sizePx * 0.22, sizePx * 0.22);

    const QString ch = title.trimmed().left(1).toUpper();
    QFont f = font();
    f.setBold(true);
    f.setPixelSize(qMax(12, static_cast<int>(sizePx * 0.48)));
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRectF(0, 0, sizePx, sizePx), Qt::AlignCenter, ch.isEmpty() ? QStringLiteral("?") : ch);
    p.end();
    return pm;
}

void AppStoreWindow::handlePrimaryInstallOrOpen(const PkgBackend::CatalogApp& app, PkgBackend::PkgSource source)
{
    const bool installedForSrc = (source == PkgBackend::PkgSource::Repo && app.installedRepo) ||
                                 (source == PkgBackend::PkgSource::Flatpak && app.installedFlatpak) ||
                                 (source == PkgBackend::PkgSource::Aur && app.installedAur);
    if (installedForSrc)
    {
        PkgBackend::PkgErrorInfo err;
        if (!m_catalogMgr.launchApp(app, source, &err))
        {
            showErrorBanner(err.title.isEmpty() ? QStringLiteral("Launch failed") : err.title, {err});
        }
        return;
    }
    hideErrorBanner();
    if (source == PkgBackend::PkgSource::Flatpak &&
        (app.isArtcraft || app.flatpakOrigin == QLatin1String("artcraft-oci")))
    {
        bool hasRemote = false;
        const QString flatpakBin = PkgBackend::findTrustedSystemBinary(QStringLiteral("flatpak"));
        if (!flatpakBin.isEmpty())
        {
            QProcess rp;
            rp.start(flatpakBin, {QStringLiteral("remotes"), QStringLiteral("--user"), QStringLiteral("--columns=name")});
            if (rp.waitForFinished(5000) && rp.exitStatus() == QProcess::NormalExit && rp.exitCode() == 0)
            {
                const QStringList remotes = QString::fromUtf8(rp.readAllStandardOutput())
                                                .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                for (const QString& r : remotes)
                {
                    if (r.trimmed() == QLatin1String("artcraft-oci"))
                    {
                        hasRemote = true;
                        break;
                    }
                }
            }
        }
        if (!hasRemote)
        {
            QMessageBox confirm(this);
            confirm.setIcon(QMessageBox::Question);
            confirm.setTextFormat(Qt::PlainText);
            confirm.setWindowTitle(QStringLiteral("Add ArtCraft Flatpak Remote"));
            confirm.setText(QStringLiteral(
                "Installing %1 requires adding the third-party user Flatpak remote:\n\n"
                "https://getartcraft.com/artcraft-oci.flatpakrepo\n\n"
                "Continue and add this remote?").arg(app.name));
            confirm.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
            confirm.setDefaultButton(QMessageBox::Cancel);
            if (confirm.exec() != QMessageBox::Yes)
            {
                return;
            }
        }
    }
    m_catalogMgr.installApp(app, source);
}

void AppStoreWindow::applyInstalledState(const QSet<QString>& repoPkgs,
    const QVector<PkgBackend::InstalledFlatpakInfo>& flatpaks)
{
    QHash<QString, PkgBackend::InstalledFlatpakInfo> fpMap;
    for (const auto& fp : flatpaks)
    {
        fpMap.insert(fp.appId.toLower(), fp);
    }
    for (auto& a : m_catalogApps)
    {
        a.installedRepo = !a.repoPkgName.isEmpty() && repoPkgs.contains(a.repoPkgName);
        if (!a.flatpakId.isEmpty())
        {
            const auto it = fpMap.constFind(a.flatpakId.toLower());
            a.installedFlatpak = (it != fpMap.cend());
            if (a.installedFlatpak)
            {
                a.flatpakIsUser = it->isUser;
            }
        }
    }
    for (auto& ac : m_artcraftApps)
    {
        const auto it = fpMap.constFind(ac.flatpakId.toLower());
        ac.installedFlatpak = (it != fpMap.cend());
        if (ac.installedFlatpak)
        {
            ac.flatpakIsUser = it->isUser;
        }
    }
    for (auto& aur : m_aurResults)
    {
        aur.installedAur = !aur.aurPkgName.isEmpty() && repoPkgs.contains(aur.aurPkgName);
    }
    if (m_hasDetailApp)
    {
        if (const auto* updated = findCatalogApp(m_detailApp.id))
        {
            m_detailApp = *updated;
        }
    }
}

void AppStoreWindow::showErrorBanner(const QString& title, const QVector<PkgBackend::PkgErrorInfo>& errors)
{
    m_activeErrors = errors;
    m_errorTitle->setText(title);

    QStringList cmds;
    QStringList details;
    for (const auto& e : errors)
    {
        if (!e.command.isEmpty())
        {
            cmds.append(QStringLiteral("$ %1  (exit %2)").arg(e.command).arg(e.exitCode));
        }
        QString block = QStringLiteral("[%1] %2 (exit code %3)")
                            .arg(e.timestamp.isEmpty() ? QStringLiteral("error") : e.timestamp, e.title)
                            .arg(e.exitCode);
        if (!e.stderrText.isEmpty())
        {
            block += QStringLiteral("\nstderr:\n") + e.stderrText;
        }
        if (!e.stdoutText.isEmpty())
        {
            block += QStringLiteral("\nstdout:\n") + e.stdoutText;
        }
        details.append(block);
    }
    m_errorCmd->setText(cmds.join(QLatin1Char('\n')));
    m_errorCmd->setVisible(!cmds.isEmpty());
    m_errorOutput->setPlainText(details.join(QStringLiteral("\n\n---\n\n")));
    m_errorCard->setVisible(true);
}

void AppStoreWindow::hideErrorBanner()
{
    m_activeErrors.clear();
    if (m_errorCard) m_errorCard->setVisible(false);
}

void AppStoreWindow::copyErrorsToClipboard()
{
    if (m_activeErrors.isEmpty()) return;
    QApplication::clipboard()->setText(PkgBackend::formatMultiDiagnosticReport(m_activeErrors, osSummary()));
    if (m_copyErrorBtn)
    {
        m_copyErrorBtn->setText(QStringLiteral("Copied!"));
        QTimer::singleShot(1500, this, [this]() {
            if (m_copyErrorBtn) m_copyErrorBtn->setText(QStringLiteral("Copy Error Report"));
        });
    }
}

void AppStoreWindow::retryLastFailedAction()
{
    hideErrorBanner();
    if (m_lastErrorWasUpdates)
    {
        m_updateMgr.checkForUpdates(m_updatePrefs);
    }
    else if (m_lastErrorWasArtcraft)
    {
        m_catalogMgr.loadArtcraftCatalogAsync(true);
    }
    else if (m_lastErrorWasCatalog)
    {
        m_catalogMgr.loadCatalogAsync(true);
    }
    else if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Search && m_aurCheck->isChecked())
    {
        m_catalogMgr.searchAur(m_history[m_historyIndex].key);
    }
    else if (m_historyIndex >= 0 && m_history[m_historyIndex].kind == PageKind::Extensions && m_mavernixStore)
    {
        m_mavernixStore->refresh();
    }
}

void AppStoreWindow::startOperationBanner(const QString& title)
{
    m_opLogEdit->clear();
    m_opPhase->setText(title);
    m_opProgress->setRange(0, 0);
    m_opBanner->setVisible(true);
    refreshCurrentPage();
}

void AppStoreWindow::appendOperationLog(const QString& line, bool isError)
{
    m_opLogEdit->appendPlainText(isError ? (QStringLiteral("[stderr] ") + line) : line);
}

void AppStoreWindow::hideOperationBanner()
{
    m_opBanner->setVisible(false);
    refreshCurrentPage();
}

QString AppStoreWindow::osSummary() const
{
    return QStringLiteral("%1 (%2, Kernel %3)")
        .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(), QSysInfo::kernelVersion());
}
