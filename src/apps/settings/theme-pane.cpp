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
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimeEdit>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "choices.hpp"
#include "icon-theme-names.hpp"
#include "pane-parts.hpp"

static const QString switch_command = QStringLiteral("mavernix-switch");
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

class ThemePreviewCard : public QPushButton
{
  public:
    ThemePreviewCard(const QString& desktopName, const QString& label, QWidget* parent = nullptr)
        : QPushButton(parent), desktop_name(desktopName), card_label(label)
    {
        setCheckable(true);
        setFixedSize(142, 88);
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
        setToolTip(label);
    }

    QString desktopName() const { return desktop_name; }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF preview(5.0, 5.0, width() - 10.0, 62.0);
        const bool selected = isChecked();
        const bool isDark = desktop_name.endsWith(QLatin1String("-dark"));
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
        const int barAlpha = isTahoe ? 45 : (isGoldenGate ? 145 : (isDark ? 200 : 205));
        p.fillRect(QRectF(preview.left(), preview.top(), preview.width(), 8.0),
            isDark ? QColor(28, 28, 32, barAlpha) : QColor(255, 255, 255, barAlpha));

        // Mini app window.
        const QRectF win(preview.left() + 24.0, preview.top() + 16.0, 84.0, 34.0);
        const double winRadius = isTahoe ? 6.0 : (isGoldenGate ? 5.0 : (isFloatingDock ? 4.5 : 2.5));
        p.setPen(QPen(isDark ? QColor(255, 255, 255, 45) : QColor(0, 0, 0, 40), 0.75));
        p.setBrush(isDark ? QColor(42, 42, 46, 238) : QColor(246, 246, 248, 240));
        p.drawRoundedRect(win, winRadius, winRadius);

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
        else if (isSeaLion)
        {
            QPolygonF slab;
            slab << QPointF(preview.center().x() - 34.0, preview.bottom() - 5.5)
                 << QPointF(preview.center().x() + 34.0, preview.bottom() - 5.5)
                 << QPointF(preview.center().x() + 40.0, preview.bottom())
                 << QPointF(preview.center().x() - 40.0, preview.bottom());
            p.setBrush(QColor(215, 220, 225, 165));
            p.setPen(Qt::NoPen);
            p.drawPolygon(slab);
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
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
        setToolTip(label);
    }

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
    root->setSpacing(14);
    setMaximumWidth(intro_width_px);

    auto* problem = new QLabel;
    problem->setWordWrap(true);
    problem->setFont(scaled_font(problem->font(), small_words_scale));

    const auto save_schedule = [&choices, schedule, problem](const char* key, const QVariant& value) {
        problem->setText(choices.set(schedule, QLatin1String(key), value));
    };

    // --- Header + Visual Theme Cards ----------------------------------------
    auto* header = new QHBoxLayout;
    auto* heading = new QLabel(word("theme_choice", "Theme:"));
    QFont headingFont = heading->font();
    headingFont.setBold(true);
    heading->setFont(headingFont);
    header->addWidget(heading);
    header->addStretch();

    auto* more = new QPushButton(word("theme_more", "Get More Themes…"));
    connect(more, &QPushButton::clicked, this, []() { QProcess::startDetached(installer_command, {}); });
    header->addWidget(more);
    root->addLayout(header);

    auto* card_grid_host = new QWidget;
    auto* card_grid = new QGridLayout(card_grid_host);
    card_grid->setContentsMargins(0, 0, 0, 0);
    card_grid->setHorizontalSpacing(10);
    card_grid->setVerticalSpacing(8);

    auto* card_group = new QButtonGroup(this);
    card_group->setExclusive(true);

    const QStringList desktops = choices.desktops();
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
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        card_grid_host->setAutoFillBackground(false);
        scroll->setFixedHeight(200);
        root->addWidget(scroll);
    }
    else
    {
        root->addWidget(card_grid_host);
    }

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

    connect(card_group, &QButtonGroup::idClicked, this, [card_group, switch_to_desktop](int id) {
        if (auto* card = static_cast<ThemePreviewCard*>(card_group->button(id)))
        {
            switch_to_desktop(card->desktopName());
        }
    });

    auto* note = new QLabel(
        word("desktop_note",
            "The desktop changes at once; windows that are open keep their look until they are opened again."));
    note->setWordWrap(true);
    note->setFont(scaled_font(note->font(), small_words_scale));
    note->setEnabled(false);
    root->addWidget(note);

    // --- Accent color & Settings layout form --------------------------------
    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->setVerticalSpacing(12);
    form->setHorizontalSpacing(12);

    const QString current_accent =
        choices.current(QStringLiteral("appearance"), QStringLiteral("accent")).toString().trimmed().toLower();
    const QString active_accent = current_accent.isEmpty() ? QStringLiteral("default") : current_accent;
    const bool is_dark_now = current.endsWith(QLatin1String("-dark"));

    auto* swatch_row = new QHBoxLayout;
    swatch_row->setContentsMargins(0, 0, 0, 0);
    swatch_row->setSpacing(6);
    auto* accent_group = new QButtonGroup(this);
    accent_group->setExclusive(true);
    for (int i = 0; i < kAccentCount; i++)
    {
        const AccentDef& def = kAccents[i];
        const QString id = QLatin1String(def.id);
        auto* btn = new AccentSwatchButton(
            id, QLatin1String(def.label), is_dark_now ? def.dark : def.light, i == 0);
        btn->setChecked(active_accent == id);
        accent_group->addButton(btn, i);
        swatch_row->addWidget(btn);
    }
    swatch_row->addStretch();

    connect(accent_group, &QButtonGroup::idClicked, this,
        [&choices, card_group, accent_group, current, problem](int id) {
        auto* btn = static_cast<AccentSwatchButton*>(accent_group->button(id));
        if (btn == nullptr)
        {
            return;
        }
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

        QString target = current;
        if (auto* checkedCard = static_cast<ThemePreviewCard*>(card_group->checkedButton()))
        {
            target = checkedCard->desktopName();
        }
        if (!target.isEmpty())
        {
            QProcess::startDetached(switch_command, {target});
        }
        problem->clear();
    });

    auto* swatch_wrap = new QWidget;
    swatch_wrap->setLayout(swatch_row);
    form->addRow(word("appearance_accent", "Accent color:"),
        with_note_under(swatch_wrap,
            word("appearance_accent_note", "Applies to menus, Control Center, selections, and newly opened apps."), 0));

    // --- Liquid Glass transparency slider (live, no restart) ----------------
    auto* glass_slider = new QSlider(Qt::Horizontal);
    glass_slider->setRange(0, 100);
    const QVariant saved_glass = choices.current(QStringLiteral("appearance"), QStringLiteral("glass_opacity"));
    const bool has_glass_override = saved_glass.isValid() && !saved_glass.isNull();
    const int initial_glass = has_glass_override
                                  ? std::clamp(static_cast<int>(std::lround(saved_glass.toDouble() * 100.0)), 0, 100)
                                  : (current.startsWith(QLatin1String("tahoe"))
                                         ? 25
                                         : (current.startsWith(QLatin1String("golden-gate")) ? 55 : 70));
    glass_slider->setValue(initial_glass);

    auto* glass_value = new QLabel(has_glass_override ? QStringLiteral("%1%").arg(initial_glass)
                                                      : word("appearance_glass_auto", "Auto"));
    glass_value->setMinimumWidth(42);
    glass_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto* glass_auto_btn = new QPushButton(word("appearance_glass_reset", "Auto"));
    glass_auto_btn->setEnabled(has_glass_override);

    auto* glass_row = new QHBoxLayout;
    glass_row->setContentsMargins(0, 0, 0, 0);
    glass_row->setSpacing(8);
    glass_row->addWidget(new QLabel(word("appearance_glass_clear", "Clear")));
    glass_row->addWidget(glass_slider, 1);
    glass_row->addWidget(new QLabel(word("appearance_glass_solid", "Solid")));
    glass_row->addWidget(glass_value);
    glass_row->addWidget(glass_auto_btn);

    connect(glass_slider, &QSlider::valueChanged, this,
        [&choices, glass_value, glass_auto_btn, problem](int val) {
        const QString err = choices.set(QStringLiteral("appearance"), QStringLiteral("glass_opacity"), val / 100.0);
        problem->setText(err);
        glass_value->setText(QStringLiteral("%1%").arg(val));
        glass_auto_btn->setEnabled(true);
    });
    connect(glass_auto_btn, &QPushButton::clicked, this,
        [&choices, glass_slider, glass_value, glass_auto_btn, current, problem]() {
        const QString err = choices.remove({{QStringLiteral("appearance"), QStringLiteral("glass_opacity")}});
        problem->setText(err);
        const int fallback = current.startsWith(QLatin1String("tahoe"))
                                 ? 25
                                 : (current.startsWith(QLatin1String("golden-gate")) ? 55 : 70);
        const QSignalBlocker block(glass_slider);
        glass_slider->setValue(fallback);
        glass_value->setText(QStringLiteral("Auto"));
        glass_auto_btn->setEnabled(false);
    });

    auto* glass_wrap = new QWidget;
    glass_wrap->setLayout(glass_row);
    form->addRow(word("appearance_glass", "Liquid Glass:"),
        with_note_under(glass_wrap,
            word("appearance_glass_note", "Adjusts menu bar, Dock, Control Center, and widget translucency live."), 0));

    // --- Icon & Widget style (live, no restart) -----------------------------
    auto* icon_style_combo = new QComboBox;
    icon_style_combo->addItem(word("appearance_icon_style_default", "Default (Full Color)"), QString());
    icon_style_combo->addItem(word("appearance_icon_style_clear", "Clear (Liquid Glass)"), QStringLiteral("clear"));
    icon_style_combo->addItem(word("appearance_icon_style_tinted", "Tinted (Accent Color)"), QStringLiteral("tinted"));
    const QString saved_style =
        choices.current(QStringLiteral("appearance"), QStringLiteral("icon_style")).toString().trimmed().toLower();
    const int style_idx = icon_style_combo->findData(saved_style);
    icon_style_combo->setCurrentIndex(style_idx >= 0 ? style_idx : 0);

    connect(icon_style_combo, &QComboBox::activated, this, [&choices, icon_style_combo, problem](int index) {
        const QString val = icon_style_combo->itemData(index).toString();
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
    });
    form->addRow(word("appearance_icon_style", "Icons & widgets:"),
        with_note_under(icon_style_combo,
            word("appearance_icon_style_note", "Switches Dock icons and desktop widgets between Full Color, Clear, and Tinted live."),
            0));

    // Shared debounce timer for Icons & System font pickers so scrolling
    // through a dropdown does not restart the shell on every step.
    constexpr int mix_rest_ms = 700;
    const auto apply_appearance_switch = [card_group, current, problem]() {
        QString target = current;
        if (auto* checkedCard = static_cast<ThemePreviewCard*>(card_group->checkedButton()))
        {
            target = checkedCard->desktopName();
        }
        if (!target.isEmpty())
        {
            QProcess::startDetached(switch_command, {target});
        }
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

    // --- Icon theme (mix and match across all themes) -----------------------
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
    form->addRow(word("appearance_icons", "Icons:"),
        with_note_under(icon_combo,
            word("appearance_icons_note",
                "Applies to Dock, menu bar, and newly opened apps. Use App Style to set them separately."),
            0));

    // --- System font (mix and match) ----------------------------------------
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
    form->addRow(word("appearance_font", "System font:"),
        with_note_under(font_combo,
            word("appearance_font_note", "Applies to menu bar, Dock, window titles, and newly opened apps."), 0));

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
    form->addRow(word("settings_layout", "Settings layout:"),
        with_note_under(layout_combo,
            word("settings_layout_note", "Takes effect the next time System Settings opens."), 0));

    root->addLayout(form);

    // --- Night schedule -----------------------------------------------------
    auto* sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setFrameShadow(QFrame::Sunken);
    root->addWidget(sep);

    auto* schedule_form = new QFormLayout;
    schedule_form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    schedule_form->setVerticalSpacing(10);
    schedule_form->setHorizontalSpacing(12);

    auto* at_night = new QCheckBox(word("theme_night", "At night, use"));
    auto* night = new QComboBox;
    QString night_name = scheduled("night", QString()).toString();
    if (night_name.isEmpty())
    {
        night_name = choices.desktopsSharingChoices().contains(current + QStringLiteral("-dark"))
                         ? current + QStringLiteral("-dark")
                         : QString();
    }
    for (const QString& name : choices.desktopsSharingChoices())
    {
        night->addItem(readable_name(name), name);
        if (night_name.isEmpty() && name != current)
        {
            night_name = name;
        }
    }
    night->setCurrentIndex(std::max(0, night->findData(night_name)));
    auto* night_row = new QHBoxLayout;
    night_row->addWidget(at_night);
    night_row->addWidget(night);
    night_row->addStretch();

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
    auto* hours_row = new QHBoxLayout;
    hours_row->setSpacing(6);
    hours_row->addWidget(new QLabel(word("theme_night_from", "from")));
    hours_row->addWidget(night_from);
    hours_row->addWidget(new QLabel(word("theme_night_until", "until")));
    hours_row->addWidget(day_from);
    hours_row->addStretch();

    auto* night_note = new QLabel(word("theme_night_note",
        "A banner says so a few minutes before. A theme you pick in between stays until the next change."));
    night_note->setWordWrap(true);
    night_note->setFont(scaled_font(night_note->font(), small_words_scale));
    night_note->setEnabled(false);

    const auto show_on = [night, night_from, day_from, night_note](bool on) {
        for (QWidget* part : std::initializer_list<QWidget*>{night, night_from, day_from, night_note})
        {
            part->setEnabled(on);
        }
    };
    const bool on = scheduled("enabled", false).toBool();
    at_night->setChecked(on);
    show_on(on);

    connect(at_night, &QCheckBox::toggled, this, [=](bool enabled) {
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

    schedule_form->addRow(word("theme_schedule", "Schedule:"), night_row);
    schedule_form->addRow(QString(), hours_row);
    schedule_form->addRow(QString(), night_note);
    root->addLayout(schedule_form);
    root->addWidget(problem);
}
