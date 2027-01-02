#include "theme-pane.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QConicalGradient>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimeEdit>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

#include "choices.hpp"
#include "icon-theme-names.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

static const QString switch_command = QStringLiteral("mavernix-switch");
static const QString reconfigure_command = QStringLiteral("mavernix-reconfigure");
static const QString installer_command = QStringLiteral("mavernix-theme-installer");

static QString chosen_desktop(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return QString();
    }
    return QString::fromUtf8(file.readLine()).trimmed();
}

static QString readable_name(const QString& name)
{
    QStringList words = name.split(QLatin1Char('-'), Qt::SkipEmptyParts);
    for (QString& word : words)
    {
        word[0] = word[0].toUpper();
    }
    return words.join(QLatin1Char(' '));
}

static QString user_layout_override(const Choices& choices)
{
    QFile file(choices.userChoicesFile());
    if (!file.open(QIODevice::ReadOnly))
    {
        return QString();
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject settings = root.value(QStringLiteral("settings")).toObject();
    if (!settings.contains(QStringLiteral("layout")))
    {
        return QString();
    }
    return settings.value(QStringLiteral("layout")).toString();
}

namespace
{

struct AccentDef
{
    const char* id;
    const char* label;
    QColor light;
    QColor dark;
};

const AccentDef kAccents[] = {
    {"default", "Default", QColor(0x00, 0x7a, 0xff), QColor(0x0a, 0x84, 0xff)},
    {"blue", "Blue", QColor(0x00, 0x7a, 0xff), QColor(0x0a, 0x84, 0xff)},
    {"purple", "Purple", QColor(0x95, 0x3d, 0x96), QColor(0xbf, 0x5a, 0xf2)},
    {"pink", "Pink", QColor(0xf7, 0x4f, 0x9e), QColor(0xff, 0x37, 0x5f)},
    {"red", "Red", QColor(0xe0, 0x38, 0x3e), QColor(0xff, 0x45, 0x3a)},
    {"orange", "Orange", QColor(0xf7, 0x82, 0x1b), QColor(0xff, 0x9f, 0x0a)},
    {"yellow", "Yellow", QColor(0xd6, 0x98, 0x00), QColor(0xe0, 0xa8, 0x00)},
    {"green", "Green", QColor(0x62, 0xba, 0x46), QColor(0x30, 0xd1, 0x58)},
    {"graphite", "Graphite", QColor(0x8e, 0x8e, 0x93), QColor(0x98, 0x98, 0x9d)},
};
constexpr int kAccentCount = static_cast<int>(sizeof(kAccents) / sizeof(kAccents[0]));

QColor resolveAccentColor(const QString& accentId, bool dark, const QPalette& pal)
{
    const QString key = accentId.trimmed().toLower();
    for (int i = 0; i < kAccentCount; ++i)
    {
        if (key == QLatin1String(kAccents[i].id) && key != QLatin1String("default"))
        {
            return dark ? kAccents[i].dark : kAccents[i].light;
        }
    }
    return pal.color(QPalette::Highlight);
}

bool resolveIconToneDark(const QString& style, const QString& tone, bool desktopIsDark)
{
    const QString t = tone.trimmed().toLower();
    if (t == QLatin1String("dark"))
    {
        return true;
    }
    if (t == QLatin1String("light"))
    {
        return false;
    }
    if (t == QLatin1String("auto"))
    {
        return desktopIsDark;
    }
    if (style == QLatin1String("dark") || style == QLatin1String("tinted"))
    {
        return true;
    }
    return desktopIsDark;
}

QStringList sortDesktopsByRelease(QStringList list)
{
    struct ReleaseRank
    {
        const char* slug;
        int major;
        int minor;
    };
    static const ReleaseRank kRanks[] = {
        {"golden-gate", 27, 0},
        {"tahoe", 26, 0},
        {"sequoia", 15, 0},
        {"sonoma", 14, 0},
        {"ventura", 13, 0},
        {"monterey", 12, 0},
        {"big-sur", 11, 0},
        {"catalina", 10, 15},
        {"mojave", 10, 14},
        {"high-sierra", 10, 13},
        {"sierra", 10, 12},
        {"el-capitan", 10, 11},
        {"yosemite", 10, 10},
        {"mavericks", 10, 9},
        {"sea-lion", 10, 9},
        {"mountain-lion", 10, 8},
        {"lion", 10, 7},
        {"snow-leopard", 10, 6},
        {"leopard", 10, 5},
        {"tiger-metal", 10, 4},
        {"tiger", 10, 4},
        {"panther", 10, 3},
        {"jaguar", 10, 2},
        {"puma", 10, 1},
        {"cheetah", 10, 0},
        {"plain", -1, 0},
    };
    const auto keyOf = [](const QString& name) {
        const QString lower = name.toLower();
        const bool isDark = lower.endsWith(QLatin1String("-dark"));
        const QString base = isDark ? lower.left(lower.size() - 5) : lower;
        int major = 0;
        int minor = 0;
        for (const auto& entry : kRanks)
        {
            if (base == QLatin1String(entry.slug))
            {
                major = entry.major;
                minor = entry.minor;
                break;
            }
        }
        return std::make_tuple(major, minor, isDark, lower);
    };
    std::sort(list.begin(), list.end(), [&keyOf](const QString& a, const QString& b) {
        const auto ka = keyOf(a);
        const auto kb = keyOf(b);
        if (std::get<0>(ka) != std::get<0>(kb))
        {
            return std::get<0>(ka) > std::get<0>(kb);
        }
        if (std::get<1>(ka) != std::get<1>(kb))
        {
            return std::get<1>(ka) > std::get<1>(kb);
        }
        if (std::get<2>(ka) != std::get<2>(kb))
        {
            return !std::get<2>(ka);
        }
        return std::get<3>(ka) < std::get<3>(kb);
    });
    return list;
}

class ThemePreviewCard : public QPushButton
{
  public:
    ThemePreviewCard(const QString& desktopName, const QString& label, QWidget* parent = nullptr)
        : QPushButton(parent), desktop_name(desktopName), card_label(label)
    {
        setCheckable(true);
        setFixedSize(142, 88);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
        setProperty("modernCustom", true);
        setToolTip(label);
    }

    QSize sizeHint() const override { return QSize(142, 88); }
    QSize minimumSizeHint() const override { return QSize(142, 88); }

    QString desktopName() const { return desktop_name; }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF preview(5.0, 5.0, width() - 10.0, 62.0);
        const bool selected = isChecked();
        const bool isDark = desktop_name.endsWith(QLatin1String("-dark"));
        const bool isCheetah = desktop_name.startsWith(QLatin1String("cheetah"));
        const bool isTigerMetal = (desktop_name == QLatin1String("tiger-metal"));
        const bool isTiger = desktop_name.startsWith(QLatin1String("tiger"));
        const bool isSnowLeopard = desktop_name.startsWith(QLatin1String("snow-leopard"));
        const bool isMountainLion = desktop_name.startsWith(QLatin1String("mountain-lion"));
        const bool isYosemite = desktop_name.startsWith(QLatin1String("yosemite"));
        const bool isElCapitan = desktop_name.startsWith(QLatin1String("el-capitan"));
        const bool isSierra = desktop_name.startsWith(QLatin1String("sierra"));
        const bool isHighSierra = desktop_name.startsWith(QLatin1String("high-sierra"));
        const bool isBigSur = desktop_name.startsWith(QLatin1String("big-sur"));
        const bool isMonterey = desktop_name.startsWith(QLatin1String("monterey"));
        const bool isSonoma = desktop_name.startsWith(QLatin1String("sonoma"));
        const bool isSequoia = desktop_name.startsWith(QLatin1String("sequoia"));
        const bool isTahoe = desktop_name.startsWith(QLatin1String("tahoe"));
        const bool isGoldenGate = desktop_name.startsWith(QLatin1String("golden-gate"));
        const bool isMojave = desktop_name.startsWith(QLatin1String("mojave"));
        const bool isCatalina = desktop_name.startsWith(QLatin1String("catalina"));
        const bool isSeaLion = desktop_name.startsWith(QLatin1String("sea-lion"));
        const bool isFloatingDock = isBigSur || isMonterey || isSonoma || isSequoia || isTahoe || isGoldenGate;
        const bool isFlushFlatDock = isYosemite || isElCapitan || isSierra || isHighSierra || isMojave || isCatalina;
        const bool isSlabDock = isSeaLion || isSnowLeopard || isMountainLion;
        const bool isClassic2DDock = isCheetah || isTiger;

        if (selected)
        {
            p.setPen(QPen(palette().color(QPalette::Highlight), 2.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(preview.adjusted(-2.5, -2.5, 2.5, 2.5), 8.5, 8.5);
        }

        QPainterPath clip;
        clip.addRoundedRect(preview, 6.0, 6.0);
        p.save();
        p.setClipPath(clip);

        // Wallpaper gradient matched to desktop family.
        QLinearGradient wall(preview.topLeft(), preview.bottomRight());
        if (isYosemite && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x1e, 0x6f, 0xd9));
            wall.setColorAt(0.55, QColor(0x56, 0xa7, 0xf2));
            wall.setColorAt(1.0, QColor(0x8c, 0xa2, 0xbf));
        }
        else if (isYosemite && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0b, 0x14, 0x2c));
            wall.setColorAt(0.55, QColor(0x22, 0x2a, 0x5c));
            wall.setColorAt(1.0, QColor(0x9e, 0x6d, 0x7d));
        }
        else if (isElCapitan && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x2b, 0x4c, 0x8c));
            wall.setColorAt(0.52, QColor(0x7d, 0x8f, 0xb8));
            wall.setColorAt(1.0, QColor(0xe6, 0x9b, 0x7a));
        }
        else if (isElCapitan && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0d, 0x13, 0x26));
            wall.setColorAt(0.55, QColor(0x2d, 0x33, 0x57));
            wall.setColorAt(1.0, QColor(0x6e, 0x48, 0x5e));
        }
        else if (isSierra && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x4a, 0x7d, 0xb8));
            wall.setColorAt(0.55, QColor(0xc4, 0x94, 0xa8));
            wall.setColorAt(1.0, QColor(0x8c, 0x4f, 0x4a));
        }
        else if (isSierra && isDark)
        {
            wall.setColorAt(0.0, QColor(0x13, 0x18, 0x2e));
            wall.setColorAt(0.55, QColor(0x4d, 0x31, 0x4d));
            wall.setColorAt(1.0, QColor(0x26, 0x1d, 0x28));
        }
        else if (isHighSierra && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x3b, 0x74, 0xb8));
            wall.setColorAt(0.52, QColor(0x8a, 0xa6, 0xc2));
            wall.setColorAt(1.0, QColor(0x3f, 0x62, 0x4e));
        }
        else if (isHighSierra && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0b, 0x17, 0x29));
            wall.setColorAt(0.55, QColor(0x25, 0x3b, 0x4a));
            wall.setColorAt(1.0, QColor(0x15, 0x24, 0x21));
        }
        else if (isCatalina && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x2d, 0x76, 0xb8));
            wall.setColorAt(0.52, QColor(0x52, 0xa2, 0x9e));
            wall.setColorAt(1.0, QColor(0xc9, 0xa4, 0x78));
        }
        else if (isCatalina && isDark)
        {
            wall.setColorAt(0.0, QColor(0x08, 0x14, 0x26));
            wall.setColorAt(0.55, QColor(0x18, 0x3c, 0x52));
            wall.setColorAt(1.0, QColor(0x1b, 0x20, 0x30));
        }
        else if (isBigSur && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x1b, 0x67, 0xd1));
            wall.setColorAt(0.5, QColor(0xc8, 0x50, 0xc0));
            wall.setColorAt(1.0, QColor(0xf7, 0x79, 0x7d));
        }
        else if (isBigSur && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0b, 0x10, 0x26));
            wall.setColorAt(0.55, QColor(0x5a, 0x18, 0x9a));
            wall.setColorAt(1.0, QColor(0xc9, 0x18, 0x4a));
        }
        else if (isMonterey && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x3a, 0x0c, 0xa3));
            wall.setColorAt(0.5, QColor(0x72, 0x09, 0xb7));
            wall.setColorAt(1.0, QColor(0xf7, 0x25, 0x85));
        }
        else if (isMonterey && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0e, 0x06, 0x20));
            wall.setColorAt(0.55, QColor(0x3c, 0x09, 0x6c));
            wall.setColorAt(1.0, QColor(0xa1, 0x1d, 0x72));
        }
        else if (isSonoma && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x1d, 0x70, 0xb8));
            wall.setColorAt(0.52, QColor(0x52, 0xb7, 0x88));
            wall.setColorAt(1.0, QColor(0xe9, 0xb4, 0x4c));
        }
        else if (isSonoma && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0b, 0x15, 0x26));
            wall.setColorAt(0.52, QColor(0x1a, 0x5e, 0x63));
            wall.setColorAt(1.0, QColor(0x5c, 0x2a, 0x5d));
        }
        else if (isSequoia && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x2b, 0x6c, 0xb0));
            wall.setColorAt(0.55, QColor(0x40, 0x91, 0x6c));
            wall.setColorAt(1.0, QColor(0xf4, 0xb8, 0x60));
        }
        else if (isSequoia && isDark)
        {
            wall.setColorAt(0.0, QColor(0x09, 0x13, 0x1c));
            wall.setColorAt(0.55, QColor(0x16, 0x3a, 0x37));
            wall.setColorAt(1.0, QColor(0x2c, 0x23, 0x38));
        }
        else if (isTahoe && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x0b, 0x64, 0xb8));
            wall.setColorAt(0.52, QColor(0x56, 0xc7, 0xd9));
            wall.setColorAt(1.0, QColor(0x0c, 0x4c, 0x78));
        }
        else if (isTahoe && isDark)
        {
            wall.setColorAt(0.0, QColor(0x05, 0x0b, 0x18));
            wall.setColorAt(0.52, QColor(0x15, 0x4d, 0x70));
            wall.setColorAt(1.0, QColor(0x04, 0x12, 0x24));
        }
        else if (isGoldenGate && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x3b, 0x5b, 0x9e));
            wall.setColorAt(0.50, QColor(0xf2, 0x9f, 0x6d));
            wall.setColorAt(1.0, QColor(0xb5, 0x5d, 0x6e));
        }
        else if (isGoldenGate && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0b, 0x0d, 0x1f));
            wall.setColorAt(0.52, QColor(0x6e, 0x30, 0x44));
            wall.setColorAt(1.0, QColor(0xc4, 0x6b, 0x47));
        }
        else if (isMojave && !isDark)
        {
            wall.setColorAt(0.0, QColor(0x56, 0x98, 0xd0));
            wall.setColorAt(0.6, QColor(0xe6, 0xb8, 0x7d));
            wall.setColorAt(1.0, QColor(0xb8, 0x6b, 0x3b));
        }
        else if (isMojave && isDark)
        {
            wall.setColorAt(0.0, QColor(0x0d, 0x1b, 0x3a));
            wall.setColorAt(0.6, QColor(0x3a, 0x2c, 0x4f));
            wall.setColorAt(1.0, QColor(0x1f, 0x19, 0x26));
        }
        else if (isCheetah)
        {
            wall.setColorAt(0.0, QColor(0x0c, 0x4d, 0xa2));
            wall.setColorAt(0.5, QColor(0x2b, 0x8c, 0xf0));
            wall.setColorAt(1.0, QColor(0x0d, 0x5f, 0xc4));
        }
        else if (isTiger)
        {
            wall.setColorAt(0.0, QColor(0x0a, 0x2b, 0x6e));
            wall.setColorAt(0.5, QColor(0x1b, 0x6b, 0xc2));
            wall.setColorAt(1.0, QColor(0x0a, 0x3a, 0x82));
        }
        else if (isSnowLeopard)
        {
            wall.setColorAt(0.0, QColor(0x13, 0x11, 0x38));
            wall.setColorAt(0.5, QColor(0x8a, 0x2b, 0xe2));
            wall.setColorAt(1.0, QColor(0x22, 0x55, 0xa4));
        }
        else if (isMountainLion)
        {
            wall.setColorAt(0.0, QColor(0x0b, 0x0d, 0x24));
            wall.setColorAt(0.5, QColor(0x3a, 0x2d, 0x6b));
            wall.setColorAt(1.0, QColor(0x1c, 0x4a, 0x7a));
        }
        else if (isSeaLion)
        {
            wall.setColorAt(0.0, isDark ? QColor(0x10, 0x28, 0x38) : QColor(0x1e, 0x6d, 0x8c));
            wall.setColorAt(0.5, isDark ? QColor(0x1d, 0x4e, 0x5c) : QColor(0x43, 0xaa, 0x8b));
            wall.setColorAt(1.0, isDark ? QColor(0x0e, 0x22, 0x2c) : QColor(0x27, 0x7d, 0xa1));
        }
        else
        {
            wall.setColorAt(0.0, QColor(0x5b, 0x6f, 0x82));
            wall.setColorAt(1.0, QColor(0x34, 0x42, 0x4f));
        }
        p.fillRect(preview, wall);

        // Mini menu bar strip.
        const int barAlpha = isTahoe ? 45 : (isGoldenGate ? 145 : (isCheetah || isTiger ? 242 : (isDark ? 200 : 205)));
        const QRectF barRect(preview.left(), preview.top(), preview.width(), 8.0);
        p.fillRect(barRect, isDark ? QColor(28, 28, 32, barAlpha) : QColor(255, 255, 255, barAlpha));
        if (isCheetah)
        {
            p.setPen(QPen(QColor(178, 192, 214, 120), 0.75));
            for (double y = barRect.top() + 1.5; y < barRect.bottom(); y += 2.0)
            {
                p.drawLine(QPointF(barRect.left(), y), QPointF(barRect.right(), y));
            }
        }

        // Mini app window.
        const QRectF win(preview.left() + 24.0, preview.top() + 16.0, 84.0, 34.0);
        const double winRadius = isTahoe ? 6.0 : (isGoldenGate ? 5.0 : (isFloatingDock ? 4.5 : (isTigerMetal ? 3.5 : 2.5)));
        if (isTigerMetal)
        {
            QLinearGradient metalBody(win.topLeft(), win.topRight());
            metalBody.setColorAt(0.0, QColor(0xa0, 0xa0, 0xa0));
            metalBody.setColorAt(0.5, QColor(0xdc, 0xdc, 0xdc));
            metalBody.setColorAt(1.0, QColor(0xa0, 0xa0, 0xa0));
            p.setPen(QPen(QColor(0x54, 0x54, 0x54), 0.75));
            p.setBrush(metalBody);
            p.drawRoundedRect(win, winRadius, winRadius);

            QPainterPath metalClip;
            metalClip.addRoundedRect(win, winRadius, winRadius);
            p.save();
            p.setClipPath(metalClip);
            p.setPen(QPen(QColor(255, 255, 255, 42), 0.5));
            for (double y = win.top() + 2.0; y < win.bottom(); y += 2.0)
            {
                p.drawLine(QPointF(win.left(), y), QPointF(win.right(), y));
            }
            // Crisp white inner content pane inset inside brushed aluminum frame.
            const QRectF pane(win.left() + 5.0, win.top() + 10.5, win.width() - 10.0, win.height() - 14.5);
            p.setPen(QPen(QColor(0x6e, 0x6e, 0x6e), 0.6));
            p.setBrush(QColor(0xff, 0xff, 0xff));
            p.drawRect(pane);
            // Tiny Aqua selection pill inside the pane.
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0x26, 0x72, 0xe0));
            p.drawRoundedRect(QRectF(pane.left() + 3.0, pane.top() + 3.0, 26.0, 4.0), 1.5, 1.5);
            p.restore();
        }
        else
        {
            p.setPen(QPen(isDark ? QColor(255, 255, 255, 45) : QColor(0, 0, 0, 40), 0.75));
            p.setBrush(isDark ? QColor(42, 42, 46, 238) : QColor(246, 246, 248, 240));
            p.drawRoundedRect(win, winRadius, winRadius);
        }

        // Classic OS X mini titlebar band.
        if (isCheetah || isTiger)
        {
            QPainterPath winClip;
            winClip.addRoundedRect(win, winRadius, winRadius);
            p.save();
            p.setClipPath(winClip);
            const QRectF tbar(win.left(), win.top(), win.width(), 9.0);
            if (isCheetah)
            {
                p.fillRect(tbar, QColor(242, 244, 248, 245));
                p.setPen(QPen(QColor(186, 198, 218, 130), 0.75));
                for (double y = tbar.top() + 1.5; y < tbar.bottom(); y += 2.0)
                {
                    p.drawLine(QPointF(tbar.left(), y), QPointF(tbar.right(), y));
                }
            }
            else if (isTigerMetal)
            {
                QLinearGradient metal(tbar.topLeft(), tbar.topRight());
                metal.setColorAt(0.0, QColor(0xa6, 0xa6, 0xa6));
                metal.setColorAt(0.5, QColor(0xe0, 0xe0, 0xe0));
                metal.setColorAt(1.0, QColor(0xa6, 0xa6, 0xa6));
                p.fillRect(tbar, metal);
            }
            else
            {
                QLinearGradient metal(tbar.topLeft(), tbar.bottomLeft());
                metal.setColorAt(0.0, QColor(0xd8, 0xd8, 0xd8));
                metal.setColorAt(1.0, QColor(0xb2, 0xb2, 0xb2));
                p.fillRect(tbar, metal);
            }
            p.setPen(QPen(QColor(0, 0, 0, isTigerMetal ? 92 : 68), 0.6));
            p.drawLine(QPointF(tbar.left(), tbar.bottom()), QPointF(tbar.right(), tbar.bottom()));
            p.restore();
        }

        // Traffic light dots.
        const QColor dots[3] = {QColor(0xff, 0x5f, 0x57), QColor(0xff, 0xbd, 0x2e), QColor(0x28, 0xc9, 0x40)};
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 3; i++)
        {
            p.setBrush(dots[i]);
            p.drawEllipse(QPointF(win.left() + 5.5 + i * 5.0, win.top() + 4.5), 1.5, 1.5);
        }

        // Mini Dock style.
        if (isFloatingDock)
        {
            const QRectF dock(preview.center().x() - 32.0, preview.bottom() - 9.0, 64.0, 6.5);
            p.setBrush(isDark ? QColor(30, 30, 36, 185) : QColor(242, 242, 247, 195));
            p.setPen(QPen(isDark ? QColor(255, 255, 255, 65) : QColor(255, 255, 255, 175), 0.6));
            p.drawRoundedRect(dock, 3.0, 3.0);
        }
        else if (isFlushFlatDock)
        {
            const QRectF dock(preview.center().x() - 34.0, preview.bottom() - 6.0, 68.0, 6.0);
            p.setBrush(isDark ? QColor(28, 30, 36, 195) : QColor(240, 240, 245, 195));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(dock, (isYosemite || isElCapitan) ? 1.0 : 2.0, (isYosemite || isElCapitan) ? 1.0 : 2.0);
        }
        else if (isClassic2DDock)
        {
            const QRectF dock(preview.center().x() - 36.0, preview.bottom() - 6.5, 72.0, 6.5);
            p.setBrush(isCheetah ? QColor(240, 246, 255, 190) : QColor(240, 242, 246, 185));
            p.setPen(QPen(QColor(255, 255, 255, 210), 0.6));
            p.drawRect(dock);
            // Tiny classic black triangle indicators.
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(20, 22, 26, 230));
            for (int i = -1; i <= 1; i++)
            {
                const double cx = dock.center().x() + i * 16.0;
                QPolygonF tri;
                tri << QPointF(cx, dock.bottom() - 2.6)
                    << QPointF(cx - 1.6, dock.bottom() - 0.5)
                    << QPointF(cx + 1.6, dock.bottom() - 0.5);
                p.drawPolygon(tri);
            }
        }
        else if (isSlabDock)
        {
            QPolygonF slab;
            slab << QPointF(preview.center().x() - 34.0, preview.bottom() - 5.5)
                 << QPointF(preview.center().x() + 34.0, preview.bottom() - 5.5)
                 << QPointF(preview.center().x() + 40.0, preview.bottom())
                 << QPointF(preview.center().x() - 40.0, preview.bottom());
            p.setBrush(QColor(220, 226, 234, 175));
            p.setPen(QPen(QColor(255, 255, 255, 145), 0.5));
            p.drawPolygon(slab);
            if (isSnowLeopard || isMountainLion)
            {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(186, 232, 255, 235));
                for (int i = -1; i <= 1; i++)
                {
                    p.drawEllipse(QPointF(preview.center().x() + i * 16.0, preview.bottom() - 1.6), 1.3, 0.9);
                }
            }
        }

        p.restore();

        if (!selected)
        {
            p.setPen(QPen(QColor(0, 0, 0, 58), 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(preview, 6.0, 6.0);
        }

        QFont f = font();
        f.setBold(selected);
        f = scaled_font(f, small_words_scale);
        p.setFont(f);
        p.setPen(selected ? palette().color(QPalette::Highlight) : palette().color(QPalette::Text));
        const QString elided = p.fontMetrics().elidedText(card_label, Qt::ElideRight, width() - 4);
        p.drawText(QRectF(2.0, 70.0, width() - 4.0, 17.0), Qt::AlignCenter, elided);
    }

  private:
    QString desktop_name;
    QString card_label;
};

class AccentSwatchButton : public QPushButton
{
  public:
    AccentSwatchButton(const QString& id, const QString& label, const QColor& color, bool isDefault,
        QWidget* parent = nullptr)
        : QPushButton(parent), accent_id(id), swatch_color(color), is_default(isDefault)
    {
        setCheckable(true);
        setFixedSize(26, 26);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
        setProperty("modernCustom", true);
        setToolTip(label);
    }

    QSize sizeHint() const override { return QSize(26, 26); }
    QSize minimumSizeHint() const override { return QSize(26, 26); }

    QString accentId() const { return accent_id; }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF circle(3.0, 3.0, width() - 6.0, height() - 6.0);
        if (is_default)
        {
            QConicalGradient rainbow(circle.center(), 90.0);
            rainbow.setColorAt(0.0, QColor(0x00, 0x7a, 0xff));
            rainbow.setColorAt(0.18, QColor(0xaf, 0x52, 0xde));
            rainbow.setColorAt(0.36, QColor(0xff, 0x37, 0x5f));
            rainbow.setColorAt(0.54, QColor(0xff, 0x9f, 0x0a));
            rainbow.setColorAt(0.72, QColor(0x34, 0xc7, 0x59));
            rainbow.setColorAt(1.0, QColor(0x00, 0x7a, 0xff));
            p.setBrush(rainbow);
        }
        else
        {
            QLinearGradient grad(circle.topLeft(), circle.bottomLeft());
            grad.setColorAt(0.0, swatch_color.lighter(115));
            grad.setColorAt(1.0, swatch_color.darker(108));
            p.setBrush(grad);
        }
        p.setPen(QPen(QColor(0, 0, 0, 46), 1.0));
        p.drawEllipse(circle);

        if (isChecked())
        {
            p.setBrush(Qt::white);
            p.setPen(Qt::NoPen);
            p.drawEllipse(circle.center(), 4.2, 4.2);

            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(is_default ? QColor(0x00, 0x7a, 0xff) : swatch_color, 1.5));
            p.drawEllipse(QRectF(1.0, 1.0, width() - 2.0, height() - 2.0));
        }
    }

  private:
    QString accent_id;
    QColor swatch_color;
    bool is_default = false;
};

class AppearanceModeCard : public QPushButton
{
  public:
    enum Mode
    {
        Light,
        Dark,
        Auto,
    };

    AppearanceModeCard(Mode mode, const QString& label, QWidget* parent = nullptr)
        : QPushButton(parent), card_mode(mode), card_label(label)
    {
        setCheckable(true);
        setFixedSize(88, 76);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
        setProperty("modernCustom", true);
    }

    QSize sizeHint() const override { return QSize(88, 76); }
    QSize minimumSizeHint() const override { return QSize(88, 76); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF preview(5.0, 4.0, width() - 10.0, 50.0);
        const bool selected = isChecked();

        if (selected)
        {
            p.setPen(QPen(palette().color(QPalette::Highlight), 2.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(preview.adjusted(-2.5, -2.5, 2.5, 2.5), 9.0, 9.0);
        }

        const auto drawHalf = [&](const QRectF& clipRect, bool darkSide) {
            p.save();
            p.setClipRect(clipRect);
            QLinearGradient wall(preview.topLeft(), preview.bottomRight());
            if (darkSide)
            {
                wall.setColorAt(0.0, QColor(0x16, 0x2b, 0x5c));
                wall.setColorAt(0.55, QColor(0x28, 0x1c, 0x45));
                wall.setColorAt(1.0, QColor(0x0b, 0x14, 0x26));
            }
            else
            {
                wall.setColorAt(0.0, QColor(0x2d, 0x82, 0xe0));
                wall.setColorAt(0.55, QColor(0x63, 0xc3, 0xda));
                wall.setColorAt(1.0, QColor(0xf2, 0xb8, 0x80));
            }
            p.fillRect(preview, wall);

            // Mini menu bar.
            p.fillRect(QRectF(preview.left(), preview.top(), preview.width(), 6.5),
                darkSide ? QColor(20, 20, 26, 175) : QColor(255, 255, 255, 190));

            // Mini window.
            const QRectF win(preview.left() + 12.0, preview.top() + 14.0, preview.width() - 24.0, 29.0);
            p.setPen(QPen(darkSide ? QColor(255, 255, 255, 42) : QColor(0, 0, 0, 32), 0.75));
            p.setBrush(darkSide ? QColor(36, 36, 40, 240) : QColor(248, 248, 250, 242));
            p.drawRoundedRect(win, 4.5, 4.5);

            // Traffic dots.
            const QColor dots[3] = {QColor(0xff, 0x5f, 0x57), QColor(0xff, 0xbd, 0x2e), QColor(0x28, 0xc9, 0x40)};
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 3; i++)
            {
                p.setBrush(dots[i]);
                p.drawEllipse(QPointF(win.left() + 6.0 + i * 5.0, win.top() + 5.0), 1.5, 1.5);
            }
            // Mini sidebar bar.
            p.setBrush(darkSide ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 18));
            p.drawRoundedRect(QRectF(win.left() + 3.5, win.top() + 10.0, 12.0, win.height() - 13.0), 2.0, 2.0);
            // Mini accent highlight row.
            p.setBrush(palette().color(QPalette::Highlight));
            p.drawRoundedRect(QRectF(win.left() + 4.5, win.top() + 13.0, 10.0, 3.0), 1.0, 1.0);
            p.restore();
        };

        QPainterPath clip;
        clip.addRoundedRect(preview, 6.5, 6.5);
        p.save();
        p.setClipPath(clip);
        if (card_mode == Light)
        {
            drawHalf(preview, false);
        }
        else if (card_mode == Dark)
        {
            drawHalf(preview, true);
        }
        else
        {
            const qreal mid = preview.left() + preview.width() / 2.0;
            drawHalf(QRectF(preview.left(), preview.top(), preview.width() / 2.0, preview.height()), false);
            drawHalf(QRectF(mid, preview.top(), preview.width() / 2.0, preview.height()), true);
            p.setPen(QPen(QColor(255, 255, 255, 120), 1.0));
            p.drawLine(QPointF(mid, preview.top()), QPointF(mid, preview.bottom()));
        }
        p.restore();

        if (!selected)
        {
            p.setPen(QPen(QColor(0, 0, 0, 50), 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(preview, 6.5, 6.5);
        }

        QFont f = font();
        f.setBold(selected);
        f = scaled_font(f, small_words_scale);
        p.setFont(f);
        p.setPen(selected ? palette().color(QPalette::Text) : SettingsUI::mutedTextColor(palette()));
        p.drawText(QRectF(0.0, 58.0, width(), 16.0), Qt::AlignCenter, card_label);
    }

  private:
    Mode card_mode;
    QString card_label;
};

class LiquidGlassPreviewWidget : public QWidget
{
  public:
    explicit LiquidGlassPreviewWidget(double opacity, bool dark, QWidget* parent = nullptr)
        : QWidget(parent), glass_opacity(qBound(0.0, opacity, 1.0)), is_dark(dark)
    {
        setFixedSize(316, 122);
    }

    void setGlassOpacity(double opacity)
    {
        glass_opacity = qBound(0.0, opacity, 1.0);
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF bounds(0.5, 0.5, width() - 1.0, height() - 1.0);
        QPainterPath clip;
        clip.addRoundedRect(bounds, 11.0, 11.0);
        p.save();
        p.setClipPath(clip);

        // Coastal sunlit backdrop (Golden Gate tones).
        QLinearGradient sky(bounds.topLeft(), QPointF(bounds.left(), bounds.bottom() - 28.0));
        if (is_dark)
        {
            sky.setColorAt(0.0, QColor(0x13, 0x22, 0x3f));
            sky.setColorAt(0.55, QColor(0x52, 0x35, 0x4d));
            sky.setColorAt(1.0, QColor(0xb8, 0x6a, 0x4a));
        }
        else
        {
            sky.setColorAt(0.0, QColor(0x3a, 0x7d, 0xc8));
            sky.setColorAt(0.55, QColor(0x88, 0xbe, 0xe8));
            sky.setColorAt(1.0, QColor(0xf2, 0xd1, 0xa8));
        }
        p.fillRect(bounds, sky);

        // Soft distant hillside layers.
        QPainterPath hill1;
        hill1.moveTo(bounds.left(), bounds.bottom());
        hill1.lineTo(bounds.left(), bounds.bottom() - 56.0);
        hill1.cubicTo(bounds.left() + 85.0, bounds.bottom() - 82.0, bounds.left() + 185.0, bounds.bottom() - 40.0,
            bounds.right(), bounds.bottom() - 62.0);
        hill1.lineTo(bounds.right(), bounds.bottom());
        hill1.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(is_dark ? QColor(0x1f, 0x2d, 0x3d) : QColor(0x2d, 0x5c, 0x4a));
        p.drawPath(hill1);

        // Stylised curved white architectural pavilion on the right.
        QPainterPath arch;
        arch.moveTo(bounds.left() + 172.0, bounds.bottom() - 28.0);
        arch.cubicTo(bounds.left() + 190.0, bounds.top() + 34.0, bounds.left() + 258.0, bounds.top() + 18.0,
            bounds.right(), bounds.top() + 22.0);
        arch.lineTo(bounds.right(), bounds.bottom() - 28.0);
        arch.closeSubpath();
        QLinearGradient bldg(bounds.left() + 172.0, bounds.top() + 20.0, bounds.right(), bounds.bottom() - 28.0);
        bldg.setColorAt(0.0, is_dark ? QColor(0x8c, 0x93, 0x9e) : QColor(0xee, 0xf0, 0xf4));
        bldg.setColorAt(1.0, is_dark ? QColor(0x4a, 0x50, 0x5c) : QColor(0xc2, 0xc9, 0xd4));
        p.setBrush(bldg);
        p.drawPath(arch);

        // Horizontal window stripes on pavilion.
        p.setPen(QPen(is_dark ? QColor(20, 26, 38, 175) : QColor(70, 95, 125, 130), 2.5));
        for (int i = 0; i < 3; ++i)
        {
            const qreal yy = bounds.top() + 42.0 + i * 16.0;
            p.drawArc(QRectF(bounds.left() + 186.0, yy, 180.0, 48.0), 100 * 16, 75 * 16);
        }

        // Bottom caption strip responding to glass_opacity.
        const int stripAlpha = qRound(60 + glass_opacity * 190);
        const QColor stripBg = is_dark ? QColor(34, 34, 38, stripAlpha) : QColor(246, 244, 240, stripAlpha);
        p.setPen(Qt::NoPen);
        p.setBrush(stripBg);
        p.drawRect(QRectF(bounds.left(), bounds.bottom() - 29.0, bounds.width(), 29.0));

        QFont capFont = font();
        capFont.setBold(true);
        capFont.setPixelSize(13);
        p.setFont(capFont);
        p.setPen(is_dark ? QColor(255, 255, 255, 235) : QColor(28, 28, 30, 235));
        p.drawText(QRectF(bounds.left() + 12.0, bounds.bottom() - 29.0, bounds.width() - 24.0, 29.0),
            Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Welcome to Liquid Glass"));

        // Floating frosted toolbar pills whose opacity tracks the slider live.
        const int pillAlpha = qRound(52 + glass_opacity * 186);
        const QColor pillBg = is_dark ? QColor(42, 42, 48, pillAlpha) : QColor(255, 255, 255, pillAlpha);
        const QColor pillBorder = is_dark ? QColor(255, 255, 255, qRound(70 + glass_opacity * 45))
                                          : QColor(255, 255, 255, qRound(140 + glass_opacity * 80));
        const QColor pillFg = is_dark ? QColor(255, 255, 255, 230) : QColor(36, 36, 38, 225);

        const auto drawPill = [&](const QRectF& r) {
            p.setPen(QPen(pillBorder, 1.0));
            p.setBrush(pillBg);
            p.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);
        };

        const QRectF actionPill(12.0, 12.0, 62.0, 28.0);
        drawPill(actionPill);
        p.setPen(QPen(pillFg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        // Share arrow glyph.
        p.drawRoundedRect(QRectF(23.0, 24.0, 9.0, 7.0), 1.5, 1.5);
        p.drawLine(QPointF(27.5, 26.0), QPointF(27.5, 19.0));
        p.drawLine(QPointF(24.8, 21.8), QPointF(27.5, 19.0));
        p.drawLine(QPointF(30.2, 21.8), QPointF(27.5, 19.0));
        // Ellipsis dots.
        p.setPen(Qt::NoPen);
        p.setBrush(pillFg);
        for (int i = 0; i < 3; ++i)
        {
            p.drawEllipse(QPointF(48.0 + i * 6.0, 26.0), 1.4, 1.4);
        }

        const QRectF copyPill(82.0, 12.0, 32.0, 28.0);
        drawPill(copyPill);
        p.setPen(QPen(pillFg, 1.35));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(92.0, 20.0, 8.5, 8.5), 2.0, 2.0);
        p.drawRoundedRect(QRectF(96.0, 23.5, 8.5, 8.5), 2.0, 2.0);

        const QRectF searchPill(122.0, 12.0, 182.0, 28.0);
        drawPill(searchPill);
        p.setPen(QPen(pillFg, 1.5, Qt::SolidLine, Qt::RoundCap));
        p.drawEllipse(QRectF(133.0, 21.0, 7.5, 7.5));
        p.drawLine(QPointF(139.5, 27.5), QPointF(142.5, 30.5));

        QFont sf = font();
        sf.setPixelSize(12);
        p.setFont(sf);
        p.setPen(QColor(pillFg.red(), pillFg.green(), pillFg.blue(), 190));
        p.drawText(QRectF(149.0, 12.0, 140.0, 28.0), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Search"));

        p.restore();
        p.setPen(QPen(SettingsUI::cardBorderColor(palette()), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(bounds, 11.0, 11.0);
    }

  private:
    double glass_opacity = 0.55;
    bool is_dark = false;
};

class IconStyleTile : public QPushButton
{
  public:
    IconStyleTile(const QString& value, const QString& label, const QColor& accent, QWidget* parent = nullptr)
        : QPushButton(parent), style_value(value), tile_label(label), tint_accent(accent)
    {
        setCheckable(true);
        setFixedSize(62, 68);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
        setProperty("modernCustom", true);
    }

    QSize sizeHint() const override { return QSize(62, 68); }
    QSize minimumSizeHint() const override { return QSize(62, 68); }

    QString styleValue() const { return style_value; }

    void setTintAccent(const QColor& c)
    {
        tint_accent = c;
        update();
    }

    void setDarkTone(bool dark)
    {
        dark_tone = dark;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF box(9.0, 4.0, 44.0, 44.0);
        const bool selected = isChecked();
        if (selected)
        {
            p.setPen(QPen(palette().color(QPalette::Highlight), 2.0));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(box.adjusted(-3.0, -3.0, 3.0, 3.0), 12.0, 12.0);
        }

        const bool isDarkStyle = (style_value == QLatin1String("dark"));
        const bool isClear = (style_value == QLatin1String("clear"));
        const bool isTinted = (style_value == QLatin1String("tinted"));

        QLinearGradient bg(box.topLeft(), box.bottomLeft());
        QColor borderColor(0, 0, 0, 35);
        QColor sunColor(0xff, 0xc8, 0x2c);
        QColor cloudColor(255, 255, 255, 248);

        if (isDarkStyle)
        {
            bg.setColorAt(0.0, QColor(0x2b, 0x2d, 0x34));
            bg.setColorAt(1.0, QColor(0x16, 0x17, 0x1c));
            borderColor = QColor(255, 255, 255, 50);
            cloudColor = QColor(240, 242, 248, 240);
        }
        else if (isClear)
        {
            if (dark_tone)
            {
                bg.setColorAt(0.0, QColor(0x36, 0x38, 0x40, 220));
                bg.setColorAt(1.0, QColor(0x1c, 0x1d, 0x22, 235));
                borderColor = QColor(255, 255, 255, 110);
                sunColor = QColor(255, 255, 255, 185);
                cloudColor = QColor(255, 255, 255, 215);
            }
            else
            {
                bg.setColorAt(0.0, QColor(0x9e, 0xa2, 0xaa, 195));
                bg.setColorAt(1.0, QColor(0x72, 0x76, 0x7e, 215));
                borderColor = QColor(255, 255, 255, 165);
                sunColor = QColor(255, 255, 255, 200);
                cloudColor = QColor(255, 255, 255, 235);
            }
        }
        else if (isTinted)
        {
            if (dark_tone)
            {
                bg.setColorAt(0.0, tint_accent.darker(260));
                bg.setColorAt(1.0, tint_accent.darker(380));
                borderColor = tint_accent.lighter(115);
                borderColor.setAlpha(165);
                sunColor = tint_accent.lighter(135);
                cloudColor = tint_accent.lighter(145);
            }
            else
            {
                bg.setColorAt(0.0, tint_accent.lighter(132));
                bg.setColorAt(1.0, tint_accent.darker(105));
                borderColor = QColor(255, 255, 255, 145);
                sunColor = QColor(255, 255, 255, 225);
                cloudColor = QColor(255, 255, 255, 248);
            }
        }
        else
        {
            bg.setColorAt(0.0, QColor(0x47, 0xa8, 0xff));
            bg.setColorAt(1.0, QColor(0x0b, 0x6b, 0xd8));
        }
        p.setPen(QPen(borderColor, 1.0));
        p.setBrush(bg);
        p.drawRoundedRect(box, 10.0, 10.0);

        // Mini sun + cloud weather icon glyph.
        p.setPen(Qt::NoPen);
        p.setBrush(sunColor);
        p.drawEllipse(QPointF(box.left() + 26.0, box.top() + 18.0), 7.5, 7.5);

        p.setBrush(cloudColor);
        p.drawEllipse(QRectF(box.left() + 10.0, box.top() + 20.0, 15.0, 13.0));
        p.drawEllipse(QRectF(box.left() + 18.0, box.top() + 17.0, 14.0, 15.0));
        p.drawRoundedRect(QRectF(box.left() + 12.0, box.top() + 25.0, 20.0, 9.0), 4.5, 4.5);

        QFont f = font();
        f.setBold(selected);
        f = scaled_font(f, small_words_scale);
        p.setFont(f);
        p.setPen(selected ? palette().color(QPalette::Text) : SettingsUI::mutedTextColor(palette()));
        p.drawText(QRectF(0.0, 52.0, width(), 15.0), Qt::AlignCenter, tile_label);
    }

  private:
    QString style_value;
    QString tile_label;
    QColor tint_accent;
    bool dark_tone = true;
};

} // namespace

ThemePane::ThemePane(Choices& choices, QWidget* parent) : QWidget(parent)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    const QString choice_file = choices.defaultDesktopFile();
    QString current = choices.runningDesktop();
    if (current.isEmpty())
    {
        current = chosen_desktop(choice_file);
    }

    const QString schedule = QStringLiteral("theme_schedule");
    const auto scheduled = [&choices, schedule](const char* key, const QVariant& fallback) {
        const QVariant value = choices.value(schedule, QLatin1String(key));
        return value.isValid() ? value : fallback;
    };

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);
    setFixedWidth(intro_width_px);

    auto* problem = new QLabel;
    problem->setWordWrap(true);
    problem->setFont(scaled_font(problem->font(), small_words_scale));

    const auto save_schedule = [&choices, schedule, problem](const char* key, const QVariant& value) {
        problem->setText(choices.set(schedule, QLatin1String(key), value));
    };

    const QStringList desktops = sortDesktopsByRelease(choices.desktops());
    const bool is_dark_now = current.endsWith(QLatin1String("-dark"));
    const QString base_family = is_dark_now ? current.left(current.size() - 5) : current;
    const QString light_variant = base_family;
    const QString dark_variant = base_family + QStringLiteral("-dark");
    const bool has_dark_pair = desktops.contains(light_variant) && desktops.contains(dark_variant);

    const auto switch_to_desktop = [&choices, choice_file, problem, scheduled, save_schedule](const QString& name) {
        if (scheduled("enabled", false).toBool() && name != scheduled("night", QString()).toString() &&
            choices.desktopsSharingChoices().contains(name))
        {
            save_schedule("day", name);
        }
        if (QProcess::startDetached(switch_command, {name}))
        {
            problem->clear();
            return;
        }
        QDir().mkpath(QFileInfo(choice_file).path());
        QFile file(choice_file);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            file.write(name.toUtf8() + '\n');
            problem->clear();
        }
        else
        {
            problem->setText(QStringLiteral("Could not write %1: %2").arg(choice_file, file.errorString()));
        }
    };

    // Declare pointers shared across cards.
    auto* card_group = new QButtonGroup(this);
    card_group->setExclusive(true);
    auto at_night_switch_ref = std::make_shared<QPointer<SettingsUI::ToggleSwitch>>();

    // --- Card 1: Appearance Mode + Live Liquid Glass Preview ----------------
    auto* top_card = new SettingsUI::SettingsCard(this);

    if (has_dark_pair)
    {
        auto* mode_host = new QWidget;
        auto* mode_row = new QHBoxLayout(mode_host);
        mode_row->setContentsMargins(0, 0, 0, 0);
        mode_row->setSpacing(6);

        auto* mode_group = new QButtonGroup(this);
        mode_group->setExclusive(true);
        auto* light_card = new AppearanceModeCard(AppearanceModeCard::Light, word("appearance_light", "Light"));
        auto* dark_card = new AppearanceModeCard(AppearanceModeCard::Dark, word("appearance_dark", "Dark"));
        auto* auto_card = new AppearanceModeCard(AppearanceModeCard::Auto, word("appearance_auto", "Auto"));

        const bool schedule_on = scheduled("enabled", false).toBool();
        if (schedule_on)
        {
            auto_card->setChecked(true);
        }
        else if (is_dark_now)
        {
            dark_card->setChecked(true);
        }
        else
        {
            light_card->setChecked(true);
        }

        mode_group->addButton(light_card, 0);
        mode_group->addButton(dark_card, 1);
        mode_group->addButton(auto_card, 2);
        mode_row->addWidget(light_card);
        mode_row->addWidget(dark_card);
        mode_row->addWidget(auto_card);

        connect(mode_group, &QButtonGroup::idClicked, this,
            [&choices, light_variant, dark_variant, switch_to_desktop, save_schedule, at_night_switch_ref](int id) {
            SettingsUI::ToggleSwitch* sw = at_night_switch_ref->data();
            if (id == 0)
            {
                save_schedule("enabled", false);
                if (sw != nullptr)
                {
                    const QSignalBlocker block(sw);
                    sw->setChecked(false);
                }
                switch_to_desktop(light_variant);
            }
            else if (id == 1)
            {
                save_schedule("enabled", false);
                if (sw != nullptr)
                {
                    const QSignalBlocker block(sw);
                    sw->setChecked(false);
                }
                switch_to_desktop(dark_variant);
            }
            else if (id == 2)
            {
                save_schedule("day", light_variant);
                save_schedule("night", dark_variant);
                const bool has_coords =
                    choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_latitude")).isValid() &&
                    choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_longitude")).isValid();
                save_schedule("mode", has_coords ? QStringLiteral("solar") : QStringLiteral("custom"));
                save_schedule("enabled", true);
                if (sw != nullptr)
                {
                    const QSignalBlocker block(sw);
                    sw->setChecked(true);
                }
            }
        });

        top_card->addRow(word("appearance_mode", "Appearance"), mode_host);
    }

    // Live Liquid Glass preview + slider.
    const QVariant config_glass = choices.defaultConfigValue(QStringLiteral("appearance"), QStringLiteral("glass_opacity"));
    const int default_glass = (config_glass.isValid() && !config_glass.isNull())
                                  ? std::clamp(static_cast<int>(std::lround(config_glass.toDouble() * 100.0)), 0, 100)
                                  : (current.startsWith(QLatin1String("tahoe"))
                                         ? 30
                                         : (current.startsWith(QLatin1String("golden-gate")) ? 55 : 70));
    const QVariant saved_glass = choices.current(QStringLiteral("appearance"), QStringLiteral("glass_opacity"));
    const bool has_glass_override = saved_glass.isValid() && !saved_glass.isNull();
    const int initial_glass = has_glass_override
                                  ? std::clamp(static_cast<int>(std::lround(saved_glass.toDouble() * 100.0)), 0, 100)
                                  : default_glass;

    auto* glass_col_host = new QWidget;
    auto* glass_col = new QVBoxLayout(glass_col_host);
    glass_col->setContentsMargins(0, 0, 0, 0);
    glass_col->setSpacing(8);

    auto* glass_preview = new LiquidGlassPreviewWidget(initial_glass / 100.0, is_dark_now);
    glass_col->addWidget(glass_preview, 0, Qt::AlignRight);

    auto* glass_slider = new QSlider(Qt::Horizontal);
    glass_slider->setRange(0, 100);
    glass_slider->setValue(initial_glass);
    glass_slider->setFixedWidth(186);

    auto* glass_value = new QLabel(has_glass_override ? QStringLiteral("%1%").arg(initial_glass)
                                                      : word("appearance_glass_auto", "Auto"));
    glass_value->setFixedWidth(36);
    glass_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    glass_value->setFont(scaled_font(glass_value->font(), small_words_scale));

    auto* glass_auto_btn = new QPushButton(word("appearance_glass_reset", "Auto"));
    glass_auto_btn->setEnabled(has_glass_override);

    auto* glass_row = new QHBoxLayout;
    glass_row->setContentsMargins(0, 0, 0, 0);
    glass_row->setSpacing(6);
    auto* clear_lbl = new QLabel(word("appearance_glass_clear", "Clear"));
    clear_lbl->setFont(scaled_font(clear_lbl->font(), 0.85));
    auto* solid_lbl = new QLabel(word("appearance_glass_solid", "Solid"));
    solid_lbl->setFont(scaled_font(solid_lbl->font(), 0.85));
    glass_row->addWidget(clear_lbl);
    glass_row->addWidget(glass_slider, 1);
    glass_row->addWidget(solid_lbl);
    glass_row->addWidget(glass_value);
    glass_row->addWidget(glass_auto_btn);
    glass_col->addLayout(glass_row);

    connect(glass_slider, &QSlider::valueChanged, this,
        [&choices, glass_preview, glass_value, glass_auto_btn, problem](int val) {
        glass_preview->setGlassOpacity(val / 100.0);
        const QString err = choices.set(QStringLiteral("appearance"), QStringLiteral("glass_opacity"), val / 100.0);
        problem->setText(err);
        glass_value->setText(QStringLiteral("%1%").arg(val));
        glass_auto_btn->setEnabled(true);
    });
    connect(glass_auto_btn, &QPushButton::clicked, this,
        [&choices, glass_preview, glass_slider, glass_value, glass_auto_btn, default_glass, problem]() {
        const QString err = choices.remove({{QStringLiteral("appearance"), QStringLiteral("glass_opacity")}});
        problem->setText(err);
        const QSignalBlocker block(glass_slider);
        glass_slider->setValue(default_glass);
        glass_preview->setGlassOpacity(default_glass / 100.0);
        glass_value->setText(QStringLiteral("Auto"));
        glass_auto_btn->setEnabled(false);
    });

    top_card->addRow(word("appearance_glass", "Liquid Glass"), glass_col_host,
        word("appearance_glass_note", "Adjusts menu bar, Dock, Control Center, and widget translucency live."));
    root->addWidget(top_card);

    // --- Section: Theme (Color, Font, Layout) -------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("appearance_theme_heading", "Theme")));
    auto* theme_card = new SettingsUI::SettingsCard(this);

    const QString current_accent =
        choices.current(QStringLiteral("appearance"), QStringLiteral("accent")).toString().trimmed().toLower();
    const QString active_accent = current_accent.isEmpty() ? QStringLiteral("default") : current_accent;

    auto* accent_wrap = new QWidget;
    auto* accent_col = new QVBoxLayout(accent_wrap);
    accent_col->setContentsMargins(0, 0, 0, 0);
    accent_col->setSpacing(4);
    auto* swatch_row = new QHBoxLayout;
    swatch_row->setContentsMargins(0, 0, 0, 0);
    swatch_row->setSpacing(5);
    auto* accent_group = new QButtonGroup(this);
    accent_group->setExclusive(true);
    QString active_accent_label = QStringLiteral("Multicolor");
    for (int i = 0; i < kAccentCount; i++)
    {
        const AccentDef& def = kAccents[i];
        const QString id = QLatin1String(def.id);
        const QString label = (i == 0) ? QStringLiteral("Multicolor") : QLatin1String(def.label);
        auto* btn = new AccentSwatchButton(id, label, is_dark_now ? def.dark : def.light, i == 0);
        btn->setChecked(active_accent == id);
        if (active_accent == id)
        {
            active_accent_label = label;
        }
        accent_group->addButton(btn, i);
        swatch_row->addWidget(btn);
    }
    accent_col->addLayout(swatch_row);
    auto* accent_name_lbl = new QLabel(active_accent_label);
    accent_name_lbl->setAlignment(Qt::AlignRight);
    accent_name_lbl->setFont(scaled_font(accent_name_lbl->font(), small_words_scale));
    accent_name_lbl->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    accent_col->addWidget(accent_name_lbl);

    auto notify_accent_change = std::make_shared<std::function<void(const QString&)>>();

    connect(accent_group, &QButtonGroup::idClicked, this,
        [&choices, card_group, accent_group, accent_name_lbl, current, problem, notify_accent_change](int id) {
        auto* btn = static_cast<AccentSwatchButton*>(accent_group->button(id));
        if (btn == nullptr)
        {
            return;
        }
        accent_name_lbl->setText(btn->toolTip());
        const QString chosen_id = btn->accentId();
        QString err;
        if (chosen_id == QLatin1String("default"))
        {
            err = choices.remove({{QStringLiteral("appearance"), QStringLiteral("accent")}});
        }
        else
        {
            err = choices.set(QStringLiteral("appearance"), QStringLiteral("accent"), chosen_id);
        }
        if (!err.isEmpty())
        {
            problem->setText(err);
            return;
        }

        if (*notify_accent_change)
        {
            (*notify_accent_change)(chosen_id);
        }

        if (!QProcess::startDetached(reconfigure_command, {QStringLiteral("--appearance")}))
        {
            QString target = current;
            if (auto* checkedCard = static_cast<ThemePreviewCard*>(card_group->checkedButton()))
            {
                target = checkedCard->desktopName();
            }
            if (!target.isEmpty())
            {
                QProcess::startDetached(switch_command, {target});
            }
        }
        problem->clear();
    });

    theme_card->addRow(word("appearance_accent", "Color"), accent_wrap,
        word("appearance_accent_note", "Applies to menus, Control Center, selections, and newly opened apps."));

    // Shared debounce timer for live appearance changes.
    constexpr int mix_rest_ms = 700;
    const auto apply_appearance_switch = [problem]() {
        QProcess::startDetached(reconfigure_command, {QStringLiteral("--appearance")});
        problem->clear();
    };
    auto* mix_rest = new QTimer(this);
    mix_rest->setSingleShot(true);
    mix_rest->setInterval(mix_rest_ms);
    connect(mix_rest, &QTimer::timeout, this, apply_appearance_switch);
    connect(qApp, &QCoreApplication::aboutToQuit, mix_rest, [mix_rest, apply_appearance_switch]() {
        if (mix_rest->isActive())
        {
            mix_rest->stop();
            apply_appearance_switch();
        }
    });

    // --- System font picker -------------------------------------------------
    auto* font_combo = new QComboBox;
    font_combo->setMinimumContentsLength(22);
    font_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    font_combo->setMaxVisibleItems(16);
    const QString own_font = choices.themeFontFamily();
    font_combo->addItem(
        own_font.isEmpty() ? word("appearance_font_default", "Theme Default")
                           : QStringLiteral("%1 (%2)").arg(word("appearance_font_default", "Theme Default"), own_font),
        QString());
    font_combo->insertSeparator(1);
    QStringList families = QFontDatabase::families(QFontDatabase::Latin);
    families.sort(Qt::CaseInsensitive);
    const int combo_pt = font_combo->font().pointSize();
    for (const QString& family : families)
    {
        const int row = font_combo->count();
        font_combo->addItem(family, family);
        if (combo_pt > 0)
        {
            font_combo->setItemData(row, QFont(family, combo_pt), Qt::FontRole);
        }
    }
    const QString picked_font =
        choices.current(QStringLiteral("appearance"), QStringLiteral("font")).toString().trimmed();
    if (!picked_font.isEmpty() && font_combo->findData(picked_font) < 0)
    {
        font_combo->addItem(picked_font, picked_font);
    }
    font_combo->setCurrentIndex(std::max(0, font_combo->findData(picked_font)));
    connect(font_combo, &QComboBox::activated, this, [&choices, font_combo, mix_rest, problem](int index) {
        const QString family = font_combo->itemData(index).toString();
        QString err;
        if (family.isEmpty())
        {
            err = choices.remove({{QStringLiteral("appearance"), QStringLiteral("font")}});
        }
        else
        {
            err = choices.set(QStringLiteral("appearance"), QStringLiteral("font"), family);
        }
        if (!err.isEmpty())
        {
            problem->setText(err);
            return;
        }
        mix_rest->start();
    });
    theme_card->addRow(word("appearance_font", "System font"), font_combo,
        word("appearance_font_note", "Applies to menu bar, Dock, window titles, and newly opened apps."));

    // --- Settings layout picker ---------------------------------------------
    auto* layout_combo = new QComboBox;
    layout_combo->addItem(word("settings_layout_auto", "Automatic (Follow Theme)"), QString());
    layout_combo->addItem(word("settings_layout_sidebar", "Sidebar (Ventura–Golden Gate)"), QStringLiteral("sidebar"));
    layout_combo->addItem(word("settings_layout_grid", "Icon Grid (Mojave–Big Sur)"), QStringLiteral("grid"));
    const QString override_layout = user_layout_override(choices);
    const int layout_idx = layout_combo->findData(override_layout);
    layout_combo->setCurrentIndex(layout_idx >= 0 ? layout_idx : 0);
    connect(layout_combo, &QComboBox::activated, this, [&choices, layout_combo, problem](int index) {
        const QString val = layout_combo->itemData(index).toString();
        QString err;
        if (val.isEmpty())
        {
            const QList<Choices::Key> keys = {{QStringLiteral("settings"), QStringLiteral("layout")}};
            err = choices.remove(keys);
        }
        else
        {
            err = choices.set(QStringLiteral("settings"), QStringLiteral("layout"), val);
        }
        problem->setText(err);
    });
    theme_card->addRow(word("settings_layout", "Settings layout"), layout_combo,
        word("settings_layout_note", "Takes effect the next time System Settings opens."));

    // --- Folder colour picker -----------------------------------------------
    auto* folder_combo = new QComboBox;
    folder_combo->setMaximumWidth(230);
    folder_combo->addItem(word("appearance_folder_default", "Default (Follow Theme)"), QString());
    folder_combo->addItem(word("appearance_folder_accent", "Match Accent"), QStringLiteral("accent"));
    for (int i = 1; i < kAccentCount; ++i)
    {
        folder_combo->addItem(QLatin1String(kAccents[i].label), QLatin1String(kAccents[i].id));
    }
    const QString saved_folder =
        choices.current(QStringLiteral("appearance"), QStringLiteral("folder_color")).toString().trimmed().toLower();
    const int folder_idx = folder_combo->findData(saved_folder == QLatin1String("default") ? QString() : saved_folder);
    folder_combo->setCurrentIndex(folder_idx >= 0 ? folder_idx : 0);
    connect(folder_combo, &QComboBox::activated, this, [&choices, folder_combo, mix_rest, problem](int index) {
        const QString val = folder_combo->itemData(index).toString();
        QString err;
        if (val.isEmpty())
        {
            const QList<Choices::Key> keys = {{QStringLiteral("appearance"), QStringLiteral("folder_color")}};
            err = choices.remove(keys);
        }
        else
        {
            err = choices.set(QStringLiteral("appearance"), QStringLiteral("folder_color"), val);
        }
        problem->setText(err);
        if (err.isEmpty())
        {
            mix_rest->start();
        }
    });
    theme_card->addRow(word("appearance_folder_color", "Folder color"), folder_combo,
        word("appearance_folder_color_note", "Tints folders on Desktop and Finder."));

    // --- Window chrome style override ---------------------------------------
    auto* chrome_combo = new QComboBox;
    chrome_combo->setMaximumWidth(230);
    chrome_combo->addItem(word("window_chrome_auto", "Automatic (Follow Theme)"), QStringLiteral("auto"));
    chrome_combo->addItem(word("window_chrome_unified", "Unified Sidebar"), QStringLiteral("unified"));
    chrome_combo->addItem(word("window_chrome_separate", "Separate Title Bar"), QStringLiteral("separate"));
    const QString saved_chrome =
        choices.current(QStringLiteral("window"), QStringLiteral("chrome_style")).toString().trimmed().toLower();
    const int chrome_idx = chrome_combo->findData(saved_chrome.isEmpty() ? QStringLiteral("auto") : saved_chrome);
    chrome_combo->setCurrentIndex(chrome_idx >= 0 ? chrome_idx : 0);
    connect(chrome_combo, &QComboBox::activated, this, [&choices, chrome_combo, problem](int index) {
        const QString val = chrome_combo->itemData(index).toString();
        QString err;
        if (val == QLatin1String("auto"))
        {
            const QList<Choices::Key> keys = {{QStringLiteral("window"), QStringLiteral("chrome_style")}};
            err = choices.remove(keys);
        }
        else
        {
            err = choices.set(QStringLiteral("window"), QStringLiteral("chrome_style"), val);
        }
        problem->setText(err);
        if (err.isEmpty())
        {
            QProcess::startDetached(reconfigure_command, {QStringLiteral("--appearance")});
        }
    });
    theme_card->addRow(word("window_chrome_style", "Window chrome"), chrome_combo,
        word("window_chrome_style_note", "Unified sidebars or separate title bars."));

    // --- Sidebar icon size & Show scroll bars -------------------------------
    auto* sb_size_combo = new QComboBox;
    sb_size_combo->setMaximumWidth(230);
    sb_size_combo->addItem(QStringLiteral("Small"), QStringLiteral("small"));
    sb_size_combo->addItem(QStringLiteral("Medium"), QStringLiteral("medium"));
    sb_size_combo->addItem(QStringLiteral("Large"), QStringLiteral("large"));
    const QString cur_sb = choices.value(QStringLiteral("appearance"), QStringLiteral("sidebar_icon_size")).toString();
    sb_size_combo->setCurrentIndex(qMax(0, sb_size_combo->findData(cur_sb.isEmpty() ? QStringLiteral("medium") : cur_sb)));
    connect(sb_size_combo, &QComboBox::activated, this, [&choices, sb_size_combo, problem]() {
        problem->setText(choices.set(QStringLiteral("appearance"), QStringLiteral("sidebar_icon_size"),
            sb_size_combo->currentData().toString()));
    });
    theme_card->addRow(QStringLiteral("Sidebar icon size"), sb_size_combo);

    auto* scroll_combo = new QComboBox;
    scroll_combo->setMaximumWidth(230);
    scroll_combo->addItem(QStringLiteral("Automatically based on mouse or trackpad"), QStringLiteral("auto"));
    scroll_combo->addItem(QStringLiteral("When scrolling"), QStringLiteral("scrolling"));
    scroll_combo->addItem(QStringLiteral("Always"), QStringLiteral("always"));
    const QString cur_sc = choices.value(QStringLiteral("appearance"), QStringLiteral("scroll_bars")).toString();
    scroll_combo->setCurrentIndex(qMax(0, scroll_combo->findData(cur_sc.isEmpty() ? QStringLiteral("auto") : cur_sc)));
    connect(scroll_combo, &QComboBox::activated, this, [&choices, scroll_combo, problem]() {
        problem->setText(choices.set(QStringLiteral("appearance"), QStringLiteral("scroll_bars"),
            scroll_combo->currentData().toString()));
    });
    theme_card->addRow(QStringLiteral("Show scroll bars"), scroll_combo);

    // --- Translucent app sidebars -------------------------------------------
    const bool app_blur_on = choices.value(QStringLiteral("blur"), QStringLiteral("app_windows")).toBool();
    auto* app_blur_sw = theme_card->addToggleRow(
        word("blur_app_windows", "Translucent app sidebars"), app_blur_on,
        word("blur_app_windows_note", "Blur behind unified sidebars and toolbars."));
    connect(app_blur_sw, &QAbstractButton::toggled, this, [&choices, problem](bool checked) {
        const QString err = choices.set(QStringLiteral("blur"), QStringLiteral("app_windows"), checked);
        problem->setText(err);
        if (err.isEmpty())
        {
            QProcess::startDetached(reconfigure_command, {QStringLiteral("--appearance")});
        }
    });
    root->addWidget(theme_card);

    // --- Card 3: Icon & Widget Style + Icon Theme ---------------------------
    auto* icons_card = new SettingsUI::SettingsCard(this);

    const QString saved_style =
        choices.current(QStringLiteral("appearance"), QStringLiteral("icon_style")).toString().trimmed().toLower();
    const QString saved_tone =
        choices.current(QStringLiteral("appearance"), QStringLiteral("icon_style_tone")).toString().trimmed().toLower();
    auto state_accent = std::make_shared<QString>(active_accent);
    auto state_style = std::make_shared<QString>(saved_style);
    auto state_tone = std::make_shared<QString>(saved_tone);

    auto* style_col_host = new QWidget;
    auto* style_col = new QVBoxLayout(style_col_host);
    style_col->setContentsMargins(0, 0, 0, 0);
    style_col->setSpacing(6);

    auto* style_tiles_row = new QHBoxLayout;
    style_tiles_row->setContentsMargins(0, 0, 0, 0);
    style_tiles_row->setSpacing(6);
    auto* style_group = new QButtonGroup(this);
    style_group->setExclusive(true);

    const bool initial_dark_tone = resolveIconToneDark(saved_style, saved_tone, is_dark_now);
    const QColor active_tint = resolveAccentColor(active_accent, initial_dark_tone || is_dark_now, palette());
    auto* default_tile = new IconStyleTile(QString(), word("appearance_icon_style_default_short", "Default"), active_tint);
    auto* dark_tile = new IconStyleTile(QStringLiteral("dark"), word("appearance_icon_style_dark_short", "Dark"), active_tint);
    auto* clear_tile = new IconStyleTile(QStringLiteral("clear"), word("appearance_icon_style_clear_short", "Clear"), active_tint);
    auto* tinted_tile = new IconStyleTile(QStringLiteral("tinted"), word("appearance_icon_style_tinted_short", "Tinted"), active_tint);
    clear_tile->setDarkTone(initial_dark_tone);
    tinted_tile->setDarkTone(initial_dark_tone);
    default_tile->setChecked(saved_style.isEmpty() || (saved_style != QLatin1String("dark") &&
                                                       saved_style != QLatin1String("clear") &&
                                                       saved_style != QLatin1String("tinted")));
    dark_tile->setChecked(saved_style == QLatin1String("dark"));
    clear_tile->setChecked(saved_style == QLatin1String("clear"));
    tinted_tile->setChecked(saved_style == QLatin1String("tinted"));
    style_group->addButton(default_tile, 0);
    style_group->addButton(dark_tile, 1);
    style_group->addButton(clear_tile, 2);
    style_group->addButton(tinted_tile, 3);
    style_tiles_row->addWidget(default_tile);
    style_tiles_row->addWidget(dark_tile);
    style_tiles_row->addWidget(clear_tile);
    style_tiles_row->addWidget(tinted_tile);
    style_col->addLayout(style_tiles_row);

    auto* tone_row_host = new QWidget;
    auto* tone_row = new QHBoxLayout(tone_row_host);
    tone_row->setContentsMargins(0, 0, 0, 0);
    tone_row->setSpacing(12);
    tone_row->addStretch(1);
    auto* tone_light = new QRadioButton(word("appearance_icon_tone_light", "Light"));
    auto* tone_dark = new QRadioButton(word("appearance_icon_tone_dark", "Dark"));
    auto* tone_auto = new QRadioButton(word("appearance_icon_tone_auto", "Auto"));
    auto* tone_group = new QButtonGroup(this);
    tone_group->setExclusive(true);
    tone_group->addButton(tone_light, 0);
    tone_group->addButton(tone_dark, 1);
    tone_group->addButton(tone_auto, 2);
    tone_row->addWidget(tone_light);
    tone_row->addWidget(tone_dark);
    tone_row->addWidget(tone_auto);
    style_col->addWidget(tone_row_host);

    const auto syncToneControls = [this, tone_row_host, tone_light, tone_dark, tone_auto, tone_group, clear_tile,
                                      tinted_tile, state_accent, is_dark_now](const QString& style, const QString& tone) {
        const QSignalBlocker block(tone_group);
        const bool isDefault = style.isEmpty();
        const bool isDarkStyle = (style == QLatin1String("dark"));
        tone_row_host->setVisible(!isDefault);
        if (!isDefault)
        {
            tone_light->setVisible(!isDarkStyle);
            tone_dark->setText(isDarkStyle ? QStringLiteral("Always") : QStringLiteral("Dark"));
            if (isDarkStyle)
            {
                if (tone == QLatin1String("auto"))
                {
                    tone_auto->setChecked(true);
                }
                else
                {
                    tone_dark->setChecked(true);
                }
            }
            else if (tone == QLatin1String("light"))
            {
                tone_light->setChecked(true);
            }
            else if (tone == QLatin1String("dark"))
            {
                tone_dark->setChecked(true);
            }
            else if (tone == QLatin1String("auto"))
            {
                tone_auto->setChecked(true);
            }
            else if (style == QLatin1String("tinted"))
            {
                tone_dark->setChecked(true);
            }
            else
            {
                tone_auto->setChecked(true);
            }
        }
        const bool darkTone = resolveIconToneDark(style, tone, is_dark_now);
        const QColor resolved = resolveAccentColor(*state_accent, darkTone || is_dark_now, palette());
        clear_tile->setDarkTone(darkTone);
        tinted_tile->setDarkTone(darkTone);
        tinted_tile->setTintAccent(resolved);
    };
    syncToneControls(*state_style, *state_tone);

    *notify_accent_change = [this, state_accent, state_style, state_tone, tinted_tile, is_dark_now](const QString& id) {
        *state_accent = id;
        const bool darkTone = resolveIconToneDark(*state_style, *state_tone, is_dark_now);
        const QColor resolved = resolveAccentColor(id, darkTone || is_dark_now, palette());
        tinted_tile->setTintAccent(resolved);
        emit iconStyleChanged(*state_style, *state_tone, resolved);
    };

    connect(style_group, &QButtonGroup::idClicked, this,
        [this, &choices, style_group, problem, state_accent, state_style, state_tone, syncToneControls,
            is_dark_now](int id) {
        auto* tile = static_cast<IconStyleTile*>(style_group->button(id));
        if (tile == nullptr)
        {
            return;
        }
        const QString val = tile->styleValue();
        QString err;
        if (val.isEmpty())
        {
            err = choices.remove({{QStringLiteral("appearance"), QStringLiteral("icon_style")}});
        }
        else
        {
            err = choices.set(QStringLiteral("appearance"), QStringLiteral("icon_style"), val);
        }
        problem->setText(err);
        *state_style = val;
        syncToneControls(*state_style, *state_tone);
        const bool darkTone = resolveIconToneDark(*state_style, *state_tone, is_dark_now);
        emit iconStyleChanged(*state_style, *state_tone, resolveAccentColor(*state_accent, darkTone || is_dark_now, palette()));
    });

    connect(tone_group, &QButtonGroup::idClicked, this,
        [this, &choices, problem, state_accent, state_style, state_tone, syncToneControls, is_dark_now](int id) {
        const QString tone = (id == 0) ? QStringLiteral("light")
                             : (id == 1) ? QStringLiteral("dark")
                                         : QStringLiteral("auto");
        const QString err = choices.set(QStringLiteral("appearance"), QStringLiteral("icon_style_tone"), tone);
        problem->setText(err);
        *state_tone = tone;
        syncToneControls(*state_style, *state_tone);
        const bool darkTone = resolveIconToneDark(*state_style, *state_tone, is_dark_now);
        emit iconStyleChanged(*state_style, *state_tone, resolveAccentColor(*state_accent, darkTone || is_dark_now, palette()));
    });

    icons_card->addRow(word("appearance_icon_style", "Icon & widget style"), style_col_host,
        word("appearance_icon_style_note",
            "Switches Dock icons, Settings badges, and desktop widgets between Default, Dark, Clear, and Tinted live."));

    auto* icon_combo = new QComboBox;
    icon_combo->setMinimumContentsLength(22);
    icon_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    const QString own_icons = choices.themeIconTheme();
    icon_combo->addItem(
        own_icons.isEmpty() ? word("appearance_icons_default", "Theme Default")
                            : QStringLiteral("%1 (%2)").arg(word("appearance_icons_default", "Theme Default"), own_icons),
        QString());
    icon_combo->insertSeparator(1);
    for (const InstalledIconTheme& it : installed_icon_themes())
    {
        icon_combo->addItem(it.name, it.folder);
    }
    const QString prog_icons = choices.current(QStringLiteral("icons"), QStringLiteral("programs")).toString();
    const QString desk_icons = choices.current(QStringLiteral("icons"), QStringLiteral("dock_and_menu_bar")).toString();
    if (prog_icons != desk_icons)
    {
        const QString custom_sentinel = QStringLiteral("__custom__");
        icon_combo->addItem(word("appearance_icons_custom", "Custom (App Style)"), custom_sentinel);
        icon_combo->setCurrentIndex(icon_combo->findData(custom_sentinel));
    }
    else
    {
        if (!prog_icons.isEmpty() && icon_combo->findData(prog_icons) < 0)
        {
            icon_combo->addItem(prog_icons, prog_icons);
        }
        icon_combo->setCurrentIndex(std::max(0, icon_combo->findData(prog_icons)));
    }
    connect(icon_combo, &QComboBox::activated, this, [&choices, icon_combo, mix_rest, problem](int index) {
        const QString folder = icon_combo->itemData(index).toString();
        if (folder == QLatin1String("__custom__"))
        {
            return;
        }
        QString err;
        if (folder.isEmpty())
        {
            err = choices.remove({{QStringLiteral("icons"), QStringLiteral("programs")},
                {QStringLiteral("icons"), QStringLiteral("dock_and_menu_bar")}});
        }
        else
        {
            err = choices.set(QStringLiteral("icons"), QStringLiteral("programs"), folder);
            if (err.isEmpty())
            {
                err = choices.set(QStringLiteral("icons"), QStringLiteral("dock_and_menu_bar"), folder);
            }
        }
        if (!err.isEmpty())
        {
            problem->setText(err);
            return;
        }
        mix_rest->start();
    });
    icons_card->addRow(word("appearance_icons", "Icon theme"), icon_combo,
        word("appearance_icons_note",
            "Applies to Dock, menu bar, and newly opened apps. Use App Style to set them separately."));
    root->addWidget(icons_card);

    // --- Section: Desktop Themes Gallery ------------------------------------
    auto* gallery_header = new QHBoxLayout;
    gallery_header->setContentsMargins(4, 4, 0, 0);
    auto* gallery_heading = new QLabel(word("theme_choice", "Desktop Themes"));
    QFont ghf = gallery_heading->font();
    ghf.setBold(true);
    gallery_heading->setFont(ghf);
    gallery_header->addWidget(gallery_heading);
    gallery_header->addStretch();
    auto* more = new QPushButton(word("theme_more", "Get More Themes…"));
    connect(more, &QPushButton::clicked, this, []() { QProcess::startDetached(installer_command, {}); });
    gallery_header->addWidget(more);
    root->addLayout(gallery_header);

    auto* gallery_card = new SettingsUI::SettingsCard(this);
    auto* card_grid_host = new QWidget;
    auto* card_grid = new QGridLayout(card_grid_host);
    card_grid->setContentsMargins(0, 0, 0, 0);
    card_grid->setHorizontalSpacing(6);
    card_grid->setVerticalSpacing(8);

    for (int i = 0; i < desktops.size(); i++)
    {
        const QString name = desktops[i];
        auto* card = new ThemePreviewCard(name, readable_name(name));
        card->setChecked(name == current);
        card_group->addButton(card, i);
        card_grid->addWidget(card, i / 4, i % 4);
    }

    if (desktops.size() > 8)
    {
        auto* scroll = new QScrollArea;
        scroll->setWidget(card_grid_host);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->viewport()->setAutoFillBackground(false);
        card_grid_host->setAutoFillBackground(false);
        scroll->setFixedHeight(204);
        gallery_card->addCustomWidget(scroll, 12, 12);
    }
    else
    {
        gallery_card->addCustomWidget(card_grid_host, 12, 12);
    }

    connect(card_group, &QButtonGroup::idClicked, this, [card_group, switch_to_desktop](int id) {
        if (auto* card = static_cast<ThemePreviewCard*>(card_group->button(id)))
        {
            switch_to_desktop(card->desktopName());
        }
    });
    root->addWidget(gallery_card);

    auto* note = new QLabel(
        word("desktop_note",
            "The desktop changes at once; windows that are open keep their look until they are opened again."));
    note->setWordWrap(true);
    note->setContentsMargins(4, 0, 4, 0);
    note->setFont(scaled_font(note->font(), small_words_scale));
    note->setStyleSheet(QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    root->addWidget(note);

    // --- Section: Night Schedule --------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("theme_schedule", "Night Schedule")));
    auto* sched_card = new SettingsUI::SettingsCard(this);

    const bool on = scheduled("enabled", false).toBool();
    auto* at_night_switch = sched_card->addToggleRow(word("theme_night", "Switch automatically at night"), on,
        word("theme_night_note",
            "A banner says so a few minutes before. A theme you pick in between stays until the next change."));
    *at_night_switch_ref = at_night_switch;

    auto* night = new QComboBox;
    QString night_name = scheduled("night", QString()).toString();
    if (night_name.isEmpty())
    {
        night_name = choices.desktopsSharingChoices().contains(current + QStringLiteral("-dark"))
                         ? current + QStringLiteral("-dark")
                         : QString();
    }
    for (const QString& name : sortDesktopsByRelease(choices.desktopsSharingChoices()))
    {
        night->addItem(readable_name(name), name);
        if (night_name.isEmpty() && name != current)
        {
            night_name = name;
        }
    }
    night->setCurrentIndex(std::max(0, night->findData(night_name)));
    auto* night_theme_row = sched_card->addRow(word("theme_night_theme", "Night theme"), night);

    auto* mode_combo = new QComboBox;
    mode_combo->setMaximumWidth(230);
    mode_combo->addItem(word("theme_schedule_solar", "Sunset to Sunrise"), QStringLiteral("solar"));
    mode_combo->addItem(word("theme_schedule_custom", "Custom Schedule"), QStringLiteral("custom"));
    const QString saved_sched_mode = scheduled("mode", QStringLiteral("custom")).toString().trimmed().toLower();
    mode_combo->setCurrentIndex(saved_sched_mode == QLatin1String("solar") ? 0 : 1);
    auto* mode_entry_row = sched_card->addRow(word("theme_schedule_mode", "Schedule"), mode_combo);

    const QString time_format = QStringLiteral("HH:mm");
    const auto time_box = [&](const char* key, const char* fallback) {
        auto* box =
            new QTimeEdit(QTime::fromString(scheduled(key, QString::fromUtf8(fallback)).toString(), time_format));
        box->setDisplayFormat(time_format);
        if (!box->time().isValid())
        {
            box->setTime(QTime::fromString(QString::fromUtf8(fallback), time_format));
        }
        return box;
    };
    auto* night_from = time_box("night_from", "19:00");
    auto* day_from = time_box("day_from", "07:00");
    auto* hours_host = new QWidget;
    auto* hours_row = new QHBoxLayout(hours_host);
    hours_row->setContentsMargins(0, 0, 0, 0);
    hours_row->setSpacing(6);
    hours_row->addWidget(new QLabel(word("theme_night_from", "From")));
    hours_row->addWidget(night_from);
    hours_row->addWidget(new QLabel(word("theme_night_until", "until")));
    hours_row->addWidget(day_from);
    auto* hours_entry_row = sched_card->addRow(word("theme_night_hours", "Schedule hours"), hours_host);

    const auto show_on = [night, mode_combo, mode_entry_row, night_from, day_from, night_theme_row, hours_entry_row](bool enabled) {
        const bool is_custom = mode_combo->currentData().toString() != QLatin1String("solar");
        night->setEnabled(enabled);
        mode_combo->setEnabled(enabled);
        mode_entry_row->setEnabled(enabled);
        night_theme_row->setEnabled(enabled);
        night_from->setEnabled(enabled && is_custom);
        day_from->setEnabled(enabled && is_custom);
        hours_entry_row->setEnabled(enabled && is_custom);
    };
    show_on(on);

    connect(mode_combo, &QComboBox::currentIndexChanged, this, [=](int index) {
        save_schedule("mode", mode_combo->itemData(index).toString());
        show_on(at_night_switch->isChecked());
    });

    connect(at_night_switch, &QAbstractButton::toggled, this, [=](bool enabled) {
        show_on(enabled);
        if (enabled)
        {
            QString day_name = current;
            if (auto* checkedCard = static_cast<ThemePreviewCard*>(card_group->checkedButton()))
            {
                day_name = checkedCard->desktopName();
            }
            save_schedule("day", day_name);
            save_schedule("night", night->currentData().toString());
            save_schedule("night_from", night_from->time().toString(time_format));
            save_schedule("day_from", day_from->time().toString(time_format));
        }
        save_schedule("enabled", enabled);
    });
    connect(night, &QComboBox::currentIndexChanged, this,
        [=](int index) { save_schedule("night", night->itemData(index).toString()); });
    connect(night_from, &QTimeEdit::timeChanged, this,
        [=](const QTime& time) { save_schedule("night_from", time.toString(time_format)); });
    connect(day_from, &QTimeEdit::timeChanged, this,
        [=](const QTime& time) { save_schedule("day_from", time.toString(time_format)); });

    root->addWidget(sched_card);
    root->addWidget(problem);
}
