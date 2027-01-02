#include "app-theme.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPalette>
#include <QPixmapCache>
#include <QScreen>
#include <QStandardPaths>

namespace
{

QColor parseHexColor(const QString& text, const QColor& fallback)
{
    const QColor c(text.trimmed());
    return c.isValid() ? c : fallback;
}

QColor accentColorForName(const QString& name, bool dark)
{
    const QString key = name.trimmed().toLower();
    if (key == QLatin1String("purple")) return dark ? QColor(0xbf, 0x5a, 0xf2) : QColor(0x95, 0x3d, 0x96);
    if (key == QLatin1String("pink")) return dark ? QColor(0xff, 0x37, 0x5f) : QColor(0xf7, 0x4f, 0x9e);
    if (key == QLatin1String("red")) return dark ? QColor(0xff, 0x45, 0x3a) : QColor(0xe0, 0x38, 0x3e);
    if (key == QLatin1String("orange")) return dark ? QColor(0xff, 0x9f, 0x0a) : QColor(0xf7, 0x82, 0x1b);
    if (key == QLatin1String("yellow")) return dark ? QColor(0xe0, 0xa8, 0x00) : QColor(0xd6, 0x98, 0x00);
    if (key == QLatin1String("green")) return dark ? QColor(0x30, 0xd1, 0x58) : QColor(0x62, 0xba, 0x46);
    if (key == QLatin1String("graphite")) return dark ? QColor(0x98, 0x98, 0x9d) : QColor(0x8e, 0x8e, 0x93);
    if (key == QLatin1String("blue")) return dark ? QColor(0x0a, 0x84, 0xff) : QColor(0x00, 0x7a, 0xff);
    return QColor();
}

QPixmap loadTexture(const QString& themeDir, const QString& relativePath)
{
    if (themeDir.isEmpty() || relativePath.isEmpty())
    {
        return {};
    }

    const QString basePath = QDir(themeDir).filePath(relativePath);
    qreal dpr = 1.0;
    if (auto* screen = QGuiApplication::primaryScreen())
    {
        dpr = screen->devicePixelRatio();
    }

    if (dpr >= 1.5)
    {
        const QFileInfo fi(basePath);
        const QString hiPath = fi.dir().filePath(fi.completeBaseName() + QStringLiteral("@2x.") + fi.suffix());
        if (QFileInfo::exists(hiPath))
        {
            QPixmap pm(hiPath);
            if (!pm.isNull())
            {
                pm.setDevicePixelRatio(2.0);
                return pm;
            }
        }
    }

    QPixmap pm(basePath);
    if (!pm.isNull())
    {
        pm.setDevicePixelRatio(1.0);
    }
    return pm;
}

} // namespace

FinderEra eraForDesktop(const QString& desktop, bool hasWindowTexture)
{
    const QString d = desktop.trimmed().toLower();
    if (hasWindowTexture || d.startsWith(QLatin1String("tiger-metal")))
    {
        return FinderEra::TigerMetal;
    }
    if (d.startsWith(QLatin1String("cheetah")))
    {
        return FinderEra::Cheetah;
    }
    if (d.startsWith(QLatin1String("tiger")))
    {
        return FinderEra::TigerAqua;
    }
    if (d.startsWith(QLatin1String("snow-leopard")))
    {
        return FinderEra::SnowLeopard;
    }
    if (d.startsWith(QLatin1String("mountain-lion")) ||
        d.startsWith(QLatin1String("mavericks")) ||
        d.startsWith(QLatin1String("sea-lion")))
    {
        return FinderEra::MountainLion;
    }
    if (d.startsWith(QLatin1String("tahoe")) ||
        d.startsWith(QLatin1String("golden-gate")))
    {
        return FinderEra::LiquidGlass;
    }
    if (d.startsWith(QLatin1String("big-sur")) ||
        d.startsWith(QLatin1String("monterey")) ||
        d.startsWith(QLatin1String("ventura")) ||
        d.startsWith(QLatin1String("sonoma")) ||
        d.startsWith(QLatin1String("sequoia")))
    {
        return FinderEra::BigSur;
    }
    return FinderEra::Yosemite;
}

QString finderEraLabel(FinderEra era)
{
    switch (era)
    {
      case FinderEra::Cheetah:     return QStringLiteral("Cheetah");
      case FinderEra::TigerMetal:  return QStringLiteral("Tiger (Brushed Metal)");
      case FinderEra::TigerAqua:   return QStringLiteral("Tiger");
      case FinderEra::SnowLeopard:  return QStringLiteral("Snow Leopard");
      case FinderEra::MountainLion: return QStringLiteral("Mountain Lion");
      case FinderEra::Yosemite:     return QStringLiteral("Yosemite");
      case FinderEra::BigSur:      return QStringLiteral("Big Sur");
      case FinderEra::LiquidGlass: return QStringLiteral("Liquid Glass");
    }
    return QStringLiteral("Classic");
}

void applyFinderIconTheme(const QString& iconThemeName)
{
    QStringList ordered;
    auto addUnique = [&ordered](const QString& path) {
        if (path.isEmpty())
        {
            return;
        }
        const QString cleaned = QDir::cleanPath(path);
        if (!ordered.contains(cleaned))
        {
            ordered.append(cleaned);
        }
    };

    addUnique(QDir::homePath() + QStringLiteral("/.local/share/icons"));
    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtimeDir.isEmpty())
    {
        addUnique(QDir(runtimeDir).filePath(QStringLiteral("mavernix/theme-share/icons")));
    }
    addUnique(QDir::homePath() + QStringLiteral("/.icons"));
    for (const QString& p : QIcon::themeSearchPaths())
    {
        addUnique(p);
    }

    QIcon::setThemeSearchPaths(ordered);
    if (!iconThemeName.isEmpty() && QIcon::themeName() != iconThemeName)
    {
        QIcon::setThemeName(iconThemeName);
    }
    QPixmapCache::clear();
}

void applyAppInterfaceFont(QApplication& app, const AppThemeSpec& spec)
{
    if (spec.fontFamily.isEmpty())
    {
        return;
    }
    QFont font(spec.fontFamily);
    font.setPixelSize(spec.fontPixelSize);
    app.setFont(font);
}

void applyAppPalette(QApplication& app, const AppThemeSpec& spec)
{
    QPalette pal = app.palette();
    if (spec.windowBg.isValid())
    {
        pal.setColor(QPalette::Window, spec.windowBg);
    }
    if (spec.contentBg.isValid())
    {
        pal.setColor(QPalette::Base, spec.contentBg);
    }
    if (spec.altRowBg.isValid())
    {
        pal.setColor(QPalette::AlternateBase, spec.altRowBg);
    }
    if (spec.textColor.isValid())
    {
        pal.setColor(QPalette::WindowText, spec.textColor);
        pal.setColor(QPalette::Text, spec.textColor);
        pal.setColor(QPalette::ButtonText, spec.textColor);
    }
    if (spec.mutedText.isValid())
    {
        pal.setColor(QPalette::PlaceholderText, spec.mutedText);
        pal.setColor(QPalette::Disabled, QPalette::Text, spec.mutedText);
        pal.setColor(QPalette::Disabled, QPalette::WindowText, spec.mutedText);
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, spec.mutedText);
    }
    if (spec.buttonBg.isValid())
    {
        pal.setColor(QPalette::Button, spec.buttonBg);
    }
    if (spec.accent.isValid())
    {
        pal.setColor(QPalette::Highlight, spec.accent);
        pal.setColor(QPalette::Link, spec.accent);
    }
    if (spec.highlightText.isValid())
    {
        pal.setColor(QPalette::HighlightedText, spec.highlightText);
    }
    app.setPalette(pal);
}

FinderThemeEngine::FinderThemeEngine(QObject* parent)
    : QObject(parent),
      m_settingsPath(resolveShellSettingsPath())
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(150);
    connect(&m_debounce, &QTimer::timeout, this, &FinderThemeEngine::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString&) {
        m_debounce.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        m_debounce.start();
    });

    m_spec = loadSpec();
    ensureWatched();
}

QString FinderThemeEngine::resolveShellSettingsPath()
{
    const QString fromEnv = qEnvironmentVariable("DESKTOP_SHELL_SETTINGS").trimmed();
    if (!fromEnv.isEmpty())
    {
        return fromEnv;
    }
    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtimeDir.isEmpty())
    {
        return QDir(runtimeDir).filePath(QStringLiteral("mavernix/shell.json"));
    }
    return {};
}

void FinderThemeEngine::ensureWatched()
{
    const QStringList existingFiles = m_watcher.files();
    if (!existingFiles.isEmpty())
    {
        m_watcher.removePaths(existingFiles);
    }
    const QStringList existingDirs = m_watcher.directories();
    if (!existingDirs.isEmpty())
    {
        m_watcher.removePaths(existingDirs);
    }
    if (m_settingsPath.isEmpty())
    {
        return;
    }
    const QFileInfo fi(m_settingsPath);
    if (fi.dir().exists())
    {
        m_watcher.addPath(fi.dir().absolutePath());
    }
    if (fi.exists())
    {
        m_watcher.addPath(fi.absoluteFilePath());
    }
}

void FinderThemeEngine::reload()
{
    m_spec = loadSpec();
    ensureWatched();
    emit themeChanged(m_spec);
}

FinderThemeSpec FinderThemeEngine::loadSpec() const
{
    FinderThemeSpec spec;
    QString desktop = QStringLiteral("plain");
    QString themeDir;
    QJsonObject controls;
    QJsonObject menu;
    QJsonObject fonts;
    QJsonObject appearance;
    QJsonObject apps;
    QJsonObject materials;
    QJsonObject windowCfg;
    QJsonObject blurCfg;
    QJsonObject windowButtonsTheme;
    QJsonObject desktopFolderStyle;
    QJsonObject finderTheme;
    QJsonObject quickLookTheme;

    if (!m_settingsPath.isEmpty())
    {
        QFile file(m_settingsPath);
        if (file.open(QIODevice::ReadOnly))
        {
            const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
            desktop = root.value(QStringLiteral("desktop")).toString(desktop);
            themeDir = root.value(QStringLiteral("theme_directory")).toString();
            const QJsonObject theme = root.value(QStringLiteral("theme")).toObject();
            controls = theme.value(QStringLiteral("controls")).toObject();
            menu = theme.value(QStringLiteral("menu")).toObject();
            fonts = theme.value(QStringLiteral("fonts")).toObject();
            apps = theme.value(QStringLiteral("apps")).toObject();
            materials = theme.value(QStringLiteral("materials")).toObject();
            windowButtonsTheme = theme.value(QStringLiteral("window")).toObject().value(QStringLiteral("buttons")).toObject();
            desktopFolderStyle = theme.value(QStringLiteral("desktop")).toObject().value(QStringLiteral("folder_style")).toObject();
            finderTheme = theme.value(QStringLiteral("finder")).toObject();
            quickLookTheme = theme.value(QStringLiteral("quicklook")).toObject();
            const QJsonObject icons = theme.value(QStringLiteral("icons")).toObject();
            spec.iconTheme = icons.value(QStringLiteral("theme")).toString();
            if (spec.iconTheme.isEmpty())
            {
                spec.iconTheme = root.value(QStringLiteral("theme_icon_theme")).toString();
            }
            if (spec.iconTheme.isEmpty())
            {
                spec.iconTheme = root.value(QStringLiteral("shell_icon_theme")).toString();
            }
            const QJsonObject config = root.value(QStringLiteral("config")).toObject();
            appearance = config.value(QStringLiteral("appearance")).toObject();
            windowCfg = config.value(QStringLiteral("window")).toObject();
            blurCfg = config.value(QStringLiteral("blur")).toObject();
        }
    }

    const QString texRel = controls.value(QStringLiteral("window_texture")).toString();
    const QPixmap tex = loadTexture(themeDir, texRel);
    const bool hasTex = !tex.isNull();

    spec.desktopName = desktop;
    spec.era = eraForDesktop(desktop, hasTex);
    spec.dark = controls.value(QStringLiteral("dark")).toBool(false) ||
                desktop.toLower().contains(QLatin1String("dark"));

    const QJsonObject ifaceFont = fonts.value(QStringLiteral("interface")).toObject();
    spec.fontFamily = ifaceFont.value(QStringLiteral("family")).toString();
    spec.fontPixelSize = ifaceFont.value(QStringLiteral("size")).toInt(13);
    if (spec.fontPixelSize < 9 || spec.fontPixelSize > 24)
    {
        spec.fontPixelSize = 13;
    }

    const QColor themeAccent = parseHexColor(
        controls.value(QStringLiteral("highlight_color")).toString(),
        spec.dark ? QColor(0x0a, 0x84, 0xff) : QColor(0x00, 0x7a, 0xff));
    const QColor pickedAccent = accentColorForName(appearance.value(QStringLiteral("accent")).toString(), spec.dark);
    spec.accent = pickedAccent.isValid() ? pickedAccent : themeAccent;
    spec.highlightText = parseHexColor(
        controls.value(QStringLiteral("highlight_text_color")).toString(),
        QColor(0xff, 0xff, 0xff));

    switch (spec.era)
    {
      case FinderEra::Cheetah:
        spec.dark = false;
        spec.windowBg = QColor(0xe8, 0xe8, 0xec);
        spec.contentBg = QColor(0xff, 0xff, 0xff);
        spec.altRowBg = QColor(0xf2, 0xf6, 0xfc);
        spec.sidebarBg = QColor(0xf7, 0xf8, 0xfa);
        spec.sidebarText = QColor(0x14, 0x14, 0x18);
        spec.sidebarMuted = QColor(0x5d, 0x62, 0x6e);
        spec.toolbarTop = QColor(0xf4, 0xf4, 0xf6);
        spec.toolbarBottom = QColor(0xe2, 0xe2, 0xe6);
        spec.toolbarBorder = QColor(0x9a, 0x9c, 0xa2);
        spec.divider = QColor(0xb4, 0xb6, 0xbc);
        spec.textColor = QColor(0x10, 0x10, 0x14);
        spec.mutedText = QColor(0x5a, 0x5d, 0x64);
        spec.buttonBg = QColor(0xfb, 0xfb, 0xfd);
        spec.buttonHover = QColor(0xee, 0xf2, 0xf8);
        spec.buttonActive = QColor(0xd0, 0xd9, 0xe8);
        spec.buttonBorder = QColor(0x8c, 0x90, 0x98);
        spec.searchBg = QColor(0xff, 0xff, 0xff);
        spec.searchBorder = QColor(0x92, 0x96, 0x9e);
        spec.selectionRadius = 3;
        spec.controlRadius = 8;
        spec.hasSidebar = false;
        spec.recessedBoxes = true;
        spec.pinstripeToolbar = true;
        spec.glossySelection = true;
        spec.sidebarIconMode = SidebarIconMode::ColorTheme;
        spec.toolbarHeight = 64;
        spec.showToolbarTitle = false;
        break;

      case FinderEra::TigerMetal:
        spec.dark = false;
        spec.windowTexture = tex;
        spec.windowBg = parseHexColor(controls.value(QStringLiteral("window_color")).toString(), QColor(0xcc, 0xcd, 0xcf));
        spec.contentBg = QColor(0xff, 0xff, 0xff);
        spec.altRowBg = QColor(0xf3, 0xf6, 0xfb);
        spec.sidebarBg = QColor(0xff, 0xff, 0xff);
        spec.sidebarText = QColor(0x14, 0x14, 0x16);
        spec.sidebarMuted = QColor(0x5e, 0x60, 0x66);
        spec.toolbarTop = QColor(0xd2, 0xd3, 0xd6);
        spec.toolbarBottom = QColor(0xb8, 0xb9, 0xbd);
        spec.toolbarBorder = QColor(0x70, 0x72, 0x76);
        spec.divider = QColor(0x7a, 0x7c, 0x82);
        spec.textColor = QColor(0x12, 0x12, 0x12);
        spec.mutedText = QColor(0x58, 0x5a, 0x60);
        spec.buttonBg = QColor(0xe4, 0xe6, 0xea);
        spec.buttonHover = QColor(0xee, 0xf0, 0xf4);
        spec.buttonActive = QColor(0xb6, 0xba, 0xc0);
        spec.buttonBorder = QColor(0x6c, 0x70, 0x76);
        spec.searchBg = QColor(0xff, 0xff, 0xff);
        spec.searchBorder = QColor(0x74, 0x76, 0x7c);
        spec.selectionRadius = 3;
        spec.controlRadius = 4;
        spec.recessedBoxes = true;
        spec.showSidebarHeaders = false;
        spec.sidebarDevicesFirst = true;
        spec.sidebarIconMode = SidebarIconMode::ColorTheme;
        spec.sidebarIconSize = 22;
        spec.glossySelection = true;
        spec.toolbarHeight = 38;
        spec.showToolbarTitle = false;
        break;

      case FinderEra::TigerAqua:
        spec.dark = false;
        spec.windowBg = QColor(0xd6, 0xd8, 0xdc);
        spec.contentBg = QColor(0xff, 0xff, 0xff);
        spec.altRowBg = QColor(0xf2, 0xf6, 0xfc);
        spec.sidebarBg = QColor(0xee, 0xf2, 0xf7);
        spec.sidebarText = QColor(0x18, 0x1c, 0x24);
        spec.sidebarMuted = QColor(0x5c, 0x64, 0x72);
        spec.toolbarTop = QColor(0xdc, 0xdd, 0xe0);
        spec.toolbarBottom = QColor(0xc2, 0xc4, 0xc8);
        spec.toolbarBorder = QColor(0x88, 0x8a, 0x90);
        spec.divider = QColor(0xb8, 0xbc, 0xc4);
        spec.textColor = QColor(0x14, 0x14, 0x16);
        spec.mutedText = QColor(0x5c, 0x60, 0x68);
        spec.buttonBg = QColor(0xf7, 0xf8, 0xfa);
        spec.buttonHover = QColor(0xff, 0xff, 0xff);
        spec.buttonActive = QColor(0xc8, 0xcd, 0xd6);
        spec.buttonBorder = QColor(0x8a, 0x8e, 0x96);
        spec.searchBg = QColor(0xff, 0xff, 0xff);
        spec.searchBorder = QColor(0x8d, 0x92, 0x9a);
        spec.selectionRadius = 3;
        spec.controlRadius = 4;
        spec.showSidebarHeaders = false;
        spec.sidebarDevicesFirst = true;
        spec.sidebarIconMode = SidebarIconMode::ColorTheme;
        spec.sidebarIconSize = 22;
        spec.glossySelection = true;
        spec.toolbarHeight = 38;
        spec.showToolbarTitle = false;
        break;

      case FinderEra::SnowLeopard:
        spec.dark = false;
        spec.windowBg = QColor(0xd1, 0xd3, 0xd8);
        spec.contentBg = QColor(0xff, 0xff, 0xff);
        spec.altRowBg = QColor(0xf2, 0xf5, 0xfa);
        spec.sidebarBg = QColor(0xd6, 0xdd, 0xe6);
        spec.sidebarText = QColor(0x1e, 0x24, 0x30);
        spec.sidebarMuted = QColor(0x58, 0x64, 0x74);
        spec.toolbarTop = QColor(0xda, 0xdc, 0xe0);
        spec.toolbarBottom = QColor(0xb9, 0xbc, 0xc2);
        spec.toolbarBorder = QColor(0x80, 0x84, 0x8c);
        spec.divider = QColor(0xaa, 0xb0, 0xb8);
        spec.textColor = QColor(0x14, 0x16, 0x1a);
        spec.mutedText = QColor(0x5a, 0x5f, 0x66);
        spec.buttonBg = QColor(0xf5, 0xf6, 0xf8);
        spec.buttonHover = QColor(0xff, 0xff, 0xff);
        spec.buttonActive = QColor(0xc2, 0xc6, 0xd0);
        spec.buttonBorder = QColor(0x82, 0x86, 0x8e);
        spec.searchBg = QColor(0xff, 0xff, 0xff);
        spec.searchBorder = QColor(0x8a, 0x8e, 0x96);
        spec.selectionRadius = 3;
        spec.controlRadius = 4;
        spec.sidebarDevicesFirst = true;
        spec.sidebarDisclosureTriangles = true;
        spec.uppercaseSidebarHeaders = true;
        spec.sidebarIconMode = SidebarIconMode::ColorTheme;
        spec.sidebarIconSize = 16;
        spec.glossySelection = true;
        spec.darkActiveViewSegment = true;
        spec.toolbarHeight = 38;
        spec.showToolbarTitle = false;
        if (!pickedAccent.isValid())
        {
            spec.accent = QColor(0x28, 0x74, 0xdc);
        }
        break;

      case FinderEra::MountainLion:
        spec.dark = false;
        spec.windowBg = QColor(0xd5, 0xd7, 0xdc);
        spec.contentBg = QColor(0xff, 0xff, 0xff);
        spec.altRowBg = QColor(0xf4, 0xf6, 0xf9);
        spec.sidebarBg = QColor(0xde, 0xe2, 0xe8);
        spec.sidebarText = QColor(0x1e, 0x22, 0x2a);
        spec.sidebarMuted = QColor(0x62, 0x6c, 0x7a);
        spec.toolbarTop = QColor(0xe3, 0xe4, 0xe6);
        spec.toolbarBottom = QColor(0xc6, 0xc7, 0xca);
        spec.toolbarBorder = QColor(0x8a, 0x8d, 0x94);
        spec.divider = QColor(0xb2, 0xb6, 0xbe);
        spec.textColor = QColor(0x18, 0x1a, 0x1e);
        spec.mutedText = QColor(0x5c, 0x62, 0x6c);
        spec.buttonBg = QColor(0xf6, 0xf7, 0xf8);
        spec.buttonHover = QColor(0xff, 0xff, 0xff);
        spec.buttonActive = QColor(0x62, 0x64, 0x68);
        spec.buttonBorder = QColor(0x8c, 0x90, 0x96);
        spec.searchBg = QColor(0xff, 0xff, 0xff);
        spec.searchBorder = QColor(0x90, 0x94, 0x9a);
        spec.selectionRadius = 3;
        spec.controlRadius = 4;
        spec.uppercaseSidebarHeaders = true;
        spec.sidebarIconMode = SidebarIconMode::EtchedGrey;
        spec.sidebarIconSize = 16;
        spec.glossySelection = true;
        spec.darkActiveViewSegment = true;
        spec.toolbarHeight = 38;
        spec.showToolbarTitle = false;
        if (!pickedAccent.isValid())
        {
            spec.accent = QColor(0x58, 0x7c, 0xa3);
        }
        break;

      case FinderEra::BigSur:
        spec.fullHeightSidebar = true;
        spec.showToolbarTitle = true;
        spec.toolbarHeight = 48;
        spec.sidebarIconMode = SidebarIconMode::AccentOutline;
        spec.sidebarIconSize = 16;
        spec.selectionRadius = 6;
        spec.controlRadius = 6;
        if (spec.dark)
        {
            spec.windowBg = QColor(0x24, 0x24, 0x26);
            spec.contentBg = QColor(0x1e, 0x1e, 0x1e);
            spec.altRowBg = QColor(0x25, 0x25, 0x27);
            spec.sidebarBg = QColor(0x26, 0x26, 0x28);
            spec.sidebarText = QColor(0xee, 0xee, 0xf0);
            spec.sidebarMuted = QColor(0x98, 0x98, 0x9d);
            spec.toolbarTop = QColor(0x2b, 0x2b, 0x2d);
            spec.toolbarBottom = QColor(0x2b, 0x2b, 0x2d);
            spec.toolbarBorder = QColor(0x3f, 0x3f, 0x42);
            spec.divider = QColor(0x3b, 0x3b, 0x3e);
            spec.textColor = QColor(0xf0, 0xf0, 0xf2);
            spec.mutedText = QColor(0x98, 0x98, 0x9e);
            spec.buttonBg = QColor(0x36, 0x36, 0x39);
            spec.buttonHover = QColor(0x42, 0x42, 0x46);
            spec.buttonActive = QColor(0x4e, 0x4e, 0x52);
            spec.buttonBorder = QColor(0x4a, 0x4a, 0x4e);
            spec.searchBg = QColor(0x34, 0x34, 0x37);
            spec.searchBorder = QColor(0x4a, 0x4a, 0x4e);
        }
        else
        {
            spec.windowBg = QColor(0xf7, 0xf7, 0xf9);
            spec.contentBg = QColor(0xff, 0xff, 0xff);
            spec.altRowBg = QColor(0xf6, 0xf6, 0xf8);
            spec.sidebarBg = QColor(0xef, 0xef, 0xf2);
            spec.sidebarText = QColor(0x1d, 0x1d, 0x1f);
            spec.sidebarMuted = QColor(0x6e, 0x6e, 0x73);
            spec.toolbarTop = QColor(0xf7, 0xf7, 0xf9);
            spec.toolbarBottom = QColor(0xf7, 0xf7, 0xf9);
            spec.toolbarBorder = QColor(0xdc, 0xdc, 0xe0);
            spec.divider = QColor(0xdc, 0xdc, 0xe0);
            spec.textColor = QColor(0x1d, 0x1d, 0x1f);
            spec.mutedText = QColor(0x6e, 0x6e, 0x73);
            spec.buttonBg = QColor(0xff, 0xff, 0xff);
            spec.buttonHover = QColor(0xeb, 0xeb, 0xee);
            spec.buttonActive = QColor(0xdc, 0xdc, 0xe0);
            spec.buttonBorder = QColor(0xd0, 0xd0, 0xd5);
            spec.searchBg = QColor(0xe8, 0xe8, 0xec);
            spec.searchBorder = QColor(0xd6, 0xd6, 0xdc);
        }
        break;

      case FinderEra::LiquidGlass:
        spec.fullHeightSidebar = true;
        spec.showToolbarTitle = true;
        spec.toolbarHeight = 52;
        spec.sidebarIconMode = SidebarIconMode::MonoAdaptive;
        spec.sidebarIconSize = 16;
        spec.selectionRadius = 8;
        spec.controlRadius = 13;
        spec.sidebarCardInset = 8;
        spec.sidebarCardRadius = 12;
        if (spec.dark)
        {
            spec.windowBg = QColor(0x1a, 0x1b, 0x1f);
            spec.contentBg = QColor(0x22, 0x23, 0x28);
            spec.altRowBg = QColor(0x28, 0x2a, 0x30);
            spec.sidebarBg = QColor(0x2a, 0x2c, 0x34);
            spec.sidebarText = QColor(0xf2, 0xf2, 0xf7);
            spec.sidebarMuted = QColor(0x9a, 0x9c, 0xa6);
            spec.toolbarTop = QColor(0x22, 0x23, 0x28);
            spec.toolbarBottom = QColor(0x22, 0x23, 0x28);
            spec.toolbarBorder = QColor(255, 255, 255, 18);
            spec.divider = QColor(255, 255, 255, 24);
            spec.textColor = QColor(0xf2, 0xf2, 0xf7);
            spec.mutedText = QColor(0x9a, 0x9c, 0xa6);
            spec.buttonBg = QColor(255, 255, 255, 22);
            spec.buttonHover = QColor(255, 255, 255, 36);
            spec.buttonActive = QColor(255, 255, 255, 52);
            spec.buttonBorder = QColor(255, 255, 255, 30);
            spec.searchBg = QColor(255, 255, 255, 16);
            spec.searchBorder = QColor(255, 255, 255, 26);
        }
        else
        {
            spec.windowBg = QColor(0xf2, 0xf3, 0xf7);
            spec.contentBg = QColor(0xff, 0xff, 0xff);
            spec.altRowBg = QColor(0xf5, 0xf6, 0xfa);
            spec.sidebarBg = QColor(0xf7, 0xf8, 0xfb);
            spec.sidebarText = QColor(0x1c, 0x1c, 0x1e);
            spec.sidebarMuted = QColor(0x6e, 0x6e, 0x76);
            spec.toolbarTop = QColor(0xff, 0xff, 0xff);
            spec.toolbarBottom = QColor(0xff, 0xff, 0xff);
            spec.toolbarBorder = QColor(0, 0, 0, 14);
            spec.divider = QColor(0, 0, 0, 20);
            spec.textColor = QColor(0x1c, 0x1c, 0x1e);
            spec.mutedText = QColor(0x6e, 0x6e, 0x76);
            spec.buttonBg = QColor(255, 255, 255, 230);
            spec.buttonHover = QColor(0, 0, 0, 12);
            spec.buttonActive = QColor(0, 0, 0, 22);
            spec.buttonBorder = QColor(0, 0, 0, 22);
            spec.searchBg = QColor(0, 0, 0, 10);
            spec.searchBorder = QColor(0, 0, 0, 18);
        }
        break;

      case FinderEra::Yosemite:
      default:
        spec.selectionRadius = 4;
        spec.controlRadius = 5;
        spec.sidebarIconMode = SidebarIconMode::FlatGrey;
        spec.sidebarIconSize = 16;
        spec.darkActiveViewSegment = true;
        spec.toolbarHeight = 38;
        spec.showToolbarTitle = false;
        if (spec.dark)
        {
            spec.windowBg = QColor(0x28, 0x28, 0x2a);
            spec.contentBg = QColor(0x1f, 0x1f, 0x21);
            spec.altRowBg = QColor(0x26, 0x26, 0x29);
            spec.sidebarBg = QColor(0x28, 0x28, 0x2a);
            spec.sidebarText = QColor(0xec, 0xec, 0xee);
            spec.sidebarMuted = QColor(0x98, 0x98, 0x9d);
            spec.toolbarTop = QColor(0x36, 0x36, 0x38);
            spec.toolbarBottom = QColor(0x2e, 0x2e, 0x30);
            spec.toolbarBorder = QColor(0x46, 0x46, 0x49);
            spec.divider = QColor(0x40, 0x40, 0x43);
            spec.textColor = QColor(0xec, 0xec, 0xee);
            spec.mutedText = QColor(0x98, 0x98, 0x9d);
            spec.buttonBg = QColor(0x42, 0x42, 0x45);
            spec.buttonHover = QColor(0x4d, 0x4d, 0x51);
            spec.buttonActive = QColor(0x62, 0x64, 0x6a);
            spec.buttonBorder = QColor(0x56, 0x56, 0x5a);
            spec.searchBg = QColor(0x38, 0x38, 0x3b);
            spec.searchBorder = QColor(0x52, 0x52, 0x56);
        }
        else
        {
            spec.windowBg = QColor(0xec, 0xec, 0xed);
            spec.contentBg = QColor(0xff, 0xff, 0xff);
            spec.altRowBg = QColor(0xf6, 0xf6, 0xf8);
            spec.sidebarBg = QColor(0xf2, 0xf2, 0xf3);
            spec.sidebarText = QColor(0x20, 0x20, 0x22);
            spec.sidebarMuted = QColor(0x6c, 0x6c, 0x70);
            spec.toolbarTop = QColor(0xf0, 0xf0, 0xf1);
            spec.toolbarBottom = QColor(0xe2, 0xe2, 0xe4);
            spec.toolbarBorder = QColor(0xc8, 0xc8, 0xcc);
            spec.divider = QColor(0xcf, 0xcf, 0xd4);
            spec.textColor = QColor(0x1e, 0x1e, 0x20);
            spec.mutedText = QColor(0x6c, 0x6c, 0x70);
            spec.buttonBg = QColor(0xfd, 0xfd, 0xfe);
            spec.buttonHover = QColor(0xee, 0xee, 0xf0);
            spec.buttonActive = QColor(0x5c, 0x5e, 0x62);
            spec.buttonBorder = QColor(0xc2, 0xc2, 0xc6);
            spec.searchBg = QColor(0xff, 0xff, 0xff);
            spec.searchBorder = QColor(0xc4, 0xc4, 0xc8);
            if (!pickedAccent.isValid())
            {
                spec.accent = QColor(0x3b, 0x8c, 0xff);
            }
        }
        break;
    }

    const QColor defaultMenuBg = spec.dark ? QColor(38, 38, 42) : QColor(246, 246, 248);
    spec.menuBg = parseCssHexColor(menu.value(QStringLiteral("background")).toString(), defaultMenuBg);
    spec.menuBg.setAlpha(255); // Keep opaque so Kvantum/Wayfire never turn menus translucent black.
    spec.menuBorder = parseCssHexColor(menu.value(QStringLiteral("rim")).toString(), spec.divider);
    spec.menuText = parseCssHexColor(menu.value(QStringLiteral("text_color")).toString(), spec.textColor);
    spec.menuDisabledText = parseCssHexColor(menu.value(QStringLiteral("disabled_text_color")).toString(), spec.mutedText);
    spec.menuSeparator = parseCssHexColor(menu.value(QStringLiteral("separator_color")).toString(), spec.divider);
    spec.menuHighlightBg = spec.accent;
    spec.menuHighlightText = parseCssHexColor(menu.value(QStringLiteral("highlight_text_color")).toString(), spec.highlightText);
    spec.menuRadius = qBound(3, menu.value(QStringLiteral("corner_radius")).toInt(spec.era == FinderEra::LiquidGlass ? 10 : 6), 12);

    // Apply shared cross-era [apps] overrides from theme.toml / shell.json.
    auto overrideColor = [&apps](const char* key, QColor& dst) {
        const QString raw = apps.value(QLatin1String(key)).toString();
        if (!raw.isEmpty())
        {
            dst = parseCssHexColor(raw, dst);
        }
    };
    const QString chromeStyle = apps.value(QStringLiteral("chrome_style")).toString().trimmed().toLower();
    if (chromeStyle == QLatin1String("separate") || chromeStyle == QLatin1String("unified"))
    {
        spec.chromeStyle = chromeStyle;
    }
    overrideColor("window_bg", spec.windowBg);
    overrideColor("content_bg", spec.contentBg);
    overrideColor("alt_row_bg", spec.altRowBg);
    overrideColor("sidebar_bg", spec.sidebarBg);
    overrideColor("sidebar_text", spec.sidebarText);
    overrideColor("sidebar_muted", spec.sidebarMuted);
    overrideColor("toolbar_top", spec.toolbarTop);
    overrideColor("toolbar_bottom", spec.toolbarBottom);
    overrideColor("toolbar_border", spec.toolbarBorder);
    overrideColor("divider", spec.divider);
    overrideColor("text_color", spec.textColor);
    overrideColor("muted_text", spec.mutedText);
    overrideColor("button_bg", spec.buttonBg);
    overrideColor("button_hover", spec.buttonHover);
    overrideColor("button_active", spec.buttonActive);
    overrideColor("button_border", spec.buttonBorder);
    overrideColor("search_bg", spec.searchBg);
    overrideColor("search_border", spec.searchBorder);
    if (apps.contains(QStringLiteral("menu_radius")))
    {
        spec.menuRadius = qBound(0, apps.value(QStringLiteral("menu_radius")).toInt(spec.menuRadius), 16);
    }
    if (apps.contains(QStringLiteral("sidebar_icon_size")))
    {
        spec.sidebarIconSize = qBound(12, apps.value(QStringLiteral("sidebar_icon_size")).toInt(spec.sidebarIconSize), 32);
    }
    if (apps.contains(QStringLiteral("toolbar_height")))
    {
        spec.toolbarHeight = qBound(28, apps.value(QStringLiteral("toolbar_height")).toInt(spec.toolbarHeight), 80);
    }

    // Apply Phase 4 user appearance overrides (override theme defaults).
    const QString userSidebarSize = appearance.value(QStringLiteral("sidebar_icon_size")).toString().trimmed().toLower();
    if (userSidebarSize == QLatin1String("small")) spec.sidebarIconSize = 14;
    else if (userSidebarSize == QLatin1String("medium")) spec.sidebarIconSize = 16;
    else if (userSidebarSize == QLatin1String("large")) spec.sidebarIconSize = 20;

    const QString userScrollBars = appearance.value(QStringLiteral("scroll_bars")).toString().trimmed().toLower();
    if (userScrollBars == QLatin1String("always") ||
        userScrollBars == QLatin1String("when_scrolling") ||
        userScrollBars == QLatin1String("auto"))
    {
        spec.scrollBarMode = userScrollBars;
    }

    // Phase 5 Finder views, Quick Look & companion popover tokens.
    const QJsonObject galleryObj = finderTheme.value(QStringLiteral("gallery")).toObject();
    spec.galleryBg = parseCssHexColor(galleryObj.value(QStringLiteral("background")).toString(), spec.windowBg);
    spec.galleryStripBg = parseCssHexColor(galleryObj.value(QStringLiteral("strip_bg")).toString(), spec.sidebarBg);
    spec.galleryStripBorder = parseCssHexColor(galleryObj.value(QStringLiteral("strip_border")).toString(), spec.divider);
    spec.galleryPreviewBg = parseCssHexColor(galleryObj.value(QStringLiteral("preview_bg")).toString(), spec.contentBg);
    spec.galleryInspectorBg = parseCssHexColor(galleryObj.value(QStringLiteral("inspector_bg")).toString(), spec.sidebarBg);
    spec.galleryThumbSize = qBound(36, galleryObj.value(QStringLiteral("thumb_size")).toInt(56), 120);

    const QJsonObject viewOptsObj = finderTheme.value(QStringLiteral("view_options")).toObject();
    spec.viewOptionsBg = parseCssHexColor(viewOptsObj.value(QStringLiteral("background")).toString(), spec.windowBg);
    spec.viewOptionsBorder = parseCssHexColor(viewOptsObj.value(QStringLiteral("border")).toString(), spec.divider);
    spec.viewOptionsSectionText = parseCssHexColor(viewOptsObj.value(QStringLiteral("section_text")).toString(), spec.mutedText);
    spec.viewOptionsRadius = qBound(0, viewOptsObj.value(QStringLiteral("corner_radius")).toInt(10), 20);

    const QJsonObject getInfoObj = finderTheme.value(QStringLiteral("get_info")).toObject();
    spec.getInfoCardBg = parseCssHexColor(getInfoObj.value(QStringLiteral("card_bg")).toString(), spec.contentBg);
    spec.getInfoCardBorder = parseCssHexColor(getInfoObj.value(QStringLiteral("card_border")).toString(), spec.divider);
    spec.getInfoHeaderText = parseCssHexColor(getInfoObj.value(QStringLiteral("header_text")).toString(), spec.textColor);
    spec.getInfoCardRadius = qBound(0, getInfoObj.value(QStringLiteral("card_radius")).toInt(qMax(4, spec.controlRadius)), 18);

    spec.quickLookBg = parseCssHexColor(quickLookTheme.value(QStringLiteral("background")).toString(), spec.contentBg);
    spec.quickLookHeaderBg = parseCssHexColor(quickLookTheme.value(QStringLiteral("header_bg")).toString(), spec.toolbarBottom);
    spec.quickLookBorder = parseCssHexColor(quickLookTheme.value(QStringLiteral("border")).toString(), spec.divider);
    spec.quickLookMetaText = parseCssHexColor(quickLookTheme.value(QStringLiteral("meta_text")).toString(), spec.mutedText);
    spec.quickLookRadius = qBound(0, quickLookTheme.value(QStringLiteral("corner_radius")).toInt(10), 22);

    const QJsonObject popoverObj = apps.value(QStringLiteral("popover")).toObject();
    spec.popoverBg = parseCssHexColor(popoverObj.value(QStringLiteral("background")).toString(), spec.windowBg);
    spec.popoverBorder = parseCssHexColor(popoverObj.value(QStringLiteral("border")).toString(), spec.divider);
    spec.popoverText = parseCssHexColor(popoverObj.value(QStringLiteral("text_color")).toString(), spec.textColor);
    spec.popoverMutedText = parseCssHexColor(popoverObj.value(QStringLiteral("muted_text")).toString(), spec.mutedText);
    spec.popoverRadius = qBound(0, popoverObj.value(QStringLiteral("corner_radius")).toInt(10), 22);

    const QJsonObject calcObj = apps.value(QStringLiteral("calculator")).toObject();
    spec.calcDisplayBg = parseCssHexColor(calcObj.value(QStringLiteral("display_bg")).toString(), spec.dark ? QColor(0x1c, 0x1c, 0x1e) : QColor(0x20, 0x20, 0x20));
    spec.calcDisplayText = parseCssHexColor(calcObj.value(QStringLiteral("display_text")).toString(), QColor(0xff, 0xff, 0xff));
    spec.calcDigitBg = parseCssHexColor(calcObj.value(QStringLiteral("digit_bg")).toString(), spec.dark ? QColor(0x33, 0x33, 0x36) : QColor(0x50, 0x50, 0x50));
    spec.calcDigitText = parseCssHexColor(calcObj.value(QStringLiteral("digit_text")).toString(), QColor(0xff, 0xff, 0xff));
    spec.calcOpBg = parseCssHexColor(calcObj.value(QStringLiteral("op_bg")).toString(), spec.accent.isValid() ? spec.accent : QColor(0xff, 0x9f, 0x0a));
    spec.calcOpText = parseCssHexColor(calcObj.value(QStringLiteral("op_text")).toString(), QColor(0xff, 0xff, 0xff));
    spec.calcFnBg = parseCssHexColor(calcObj.value(QStringLiteral("fn_bg")).toString(), spec.dark ? QColor(0x63, 0x63, 0x66) : QColor(0xa5, 0xa5, 0xa5));
    spec.calcFnText = parseCssHexColor(calcObj.value(QStringLiteral("fn_text")).toString(), spec.dark ? QColor(0xff, 0xff, 0xff) : QColor(0x00, 0x00, 0x00));
    spec.calcButtonRadius = qBound(0, calcObj.value(QStringLiteral("button_radius")).toInt(8), 28);

    // Resolve unified chrome override (config.window.chrome_style wins over theme.apps.chrome_style).
    const QString cfgChrome = windowCfg.value(QStringLiteral("chrome_style")).toString().trimmed().toLower();
    if (cfgChrome == QLatin1String("unified"))
    {
        spec.unifiedChrome = true;
    }
    else if (cfgChrome == QLatin1String("separate"))
    {
        spec.unifiedChrome = false;
    }
    else
    {
        spec.unifiedChrome = (spec.chromeStyle == QLatin1String("unified"));
    }

    const QString btnSide = windowCfg.value(QStringLiteral("button_side")).toString().trimmed().toLower();
    if (btnSide == QLatin1String("left") || btnSide == QLatin1String("right"))
    {
        spec.buttonSide = btnSide;
    }
    const QJsonArray btnOrder = windowCfg.value(QStringLiteral("button_order")).toArray();
    if (!btnOrder.isEmpty())
    {
        QStringList order;
        for (const QJsonValue& v : btnOrder)
        {
            const QString name = v.toString().trimmed().toLower();
            if (name == QLatin1String("close") || name == QLatin1String("minimize") || name == QLatin1String("maximize"))
            {
                order.append(name);
            }
        }
        if (!order.isEmpty())
        {
            spec.buttonOrder = order;
        }
    }
    const QString greenMode = windowCfg.value(QStringLiteral("green_button")).toString().trimmed().toLower();
    if (greenMode == QLatin1String("fullscreen") || greenMode == QLatin1String("zoom"))
    {
        spec.greenButtonMode = greenMode;
    }
    const QString dblClick = windowCfg.value(QStringLiteral("title_double_click")).toString().trimmed().toLower();
    if (dblClick == QLatin1String("maximize") || dblClick == QLatin1String("minimize") || dblClick == QLatin1String("none"))
    {
        spec.titleDoubleClick = dblClick;
    }

    auto readBtnFillColor = [&windowButtonsTheme](const char* btnName, const char* stateName, const QColor& fallback) {
        const QString raw = windowButtonsTheme.value(QLatin1String(btnName)).toObject()
                                .value(QLatin1String(stateName)).toObject()
                                .value(QStringLiteral("color")).toString();
        return raw.isEmpty() ? fallback : parseCssHexColor(raw, fallback);
    };
    spec.closeBtnColor = readBtnFillColor("close", "normal", spec.closeBtnColor);
    spec.minBtnColor = readBtnFillColor("minimize", "normal", spec.minBtnColor);
    spec.maxBtnColor = readBtnFillColor("maximize", "normal", spec.maxBtnColor);
    spec.inactiveBtnColor = readBtnFillColor("close", "inactive", spec.dark ? QColor(0x52, 0x52, 0x58) : QColor(0xc8, 0xc8, 0xcd));

    // Resolve [materials] translucency & Liquid Glass rim hints.
    const bool reduceTransparency = appearance.value(QStringLiteral("reduce_transparency")).toBool(false);
    const bool appWindowsBlur = blurCfg.value(QStringLiteral("app_windows")).toBool(false);
    const bool hasGlassOpacity = appearance.contains(QStringLiteral("glass_opacity")) &&
                                 appearance.value(QStringLiteral("glass_opacity")).isDouble();
    const double glassOpacityPref = hasGlassOpacity
                                        ? qBound(0.15, appearance.value(QStringLiteral("glass_opacity")).toDouble(1.0), 1.0)
                                        : 1.0;

    const QJsonObject sidebarMat = materials.value(QStringLiteral("sidebar")).toObject();
    spec.sidebarOpacity = qBound(0.25, sidebarMat.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
    spec.sidebarTranslucent = sidebarMat.value(QStringLiteral("translucent")).toBool(false) &&
                              appWindowsBlur && !reduceTransparency;
    Q_UNUSED(hasGlassOpacity);
    Q_UNUSED(glassOpacityPref);
    if (spec.sidebarBg.isValid())
    {
        spec.sidebarBg.setAlpha(255);
    }

    const QJsonObject toolbarMat = materials.value(QStringLiteral("toolbar")).toObject();
    spec.toolbarOpacity = qBound(0.25, toolbarMat.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
    spec.toolbarTranslucent = toolbarMat.value(QStringLiteral("translucent")).toBool(false) &&
                              appWindowsBlur && !reduceTransparency;
    if (spec.toolbarTop.isValid()) spec.toolbarTop.setAlpha(255);
    if (spec.toolbarBottom.isValid()) spec.toolbarBottom.setAlpha(255);

    const QJsonObject glassMat = materials.value(QStringLiteral("glass")).toObject();
    spec.glassRimEnabled = glassMat.value(QStringLiteral("enabled")).toBool(false) && !reduceTransparency;
    spec.glassRimWidth = qBound(1, glassMat.value(QStringLiteral("specular_rim_width")).toInt(1), 3);
    spec.glassRimColor = parseCssHexColor(glassMat.value(QStringLiteral("specular_rim_color")).toString(),
                                          spec.dark ? QColor(255, 255, 255, 56) : QColor(255, 255, 255, 110));
    spec.glassTopHighlight = parseCssHexColor(glassMat.value(QStringLiteral("top_highlight_color")).toString(),
                                              spec.dark ? QColor(255, 255, 255, 42) : QColor(255, 255, 255, 128));
    spec.glassBottomRim = parseCssHexColor(glassMat.value(QStringLiteral("bottom_rim_color")).toString(),
                                           spec.dark ? QColor(0, 0, 0, 80) : QColor(0, 0, 0, 32));
    spec.glassRefractionTint = parseCssHexColor(glassMat.value(QStringLiteral("refraction_tint")).toString(),
                                                QColor(255, 255, 255, 24));
    spec.glassRefractionOpacity = qBound(0.0, glassMat.value(QStringLiteral("refraction_opacity")).toDouble(0.0), 0.6);

    // Resolve folder tint from user appearance.folder_color or theme.desktop.folder_style.
    const QString userFolderColor = appearance.value(QStringLiteral("folder_color")).toString().trimmed().toLower();
    if (userFolderColor == QLatin1String("accent"))
    {
        spec.folderTintColor = spec.accent;
        spec.folderTintStrength = 0.42;
    }
    else if (!userFolderColor.isEmpty() && userFolderColor != QLatin1String("default"))
    {
        const QColor named = accentColorForName(userFolderColor, spec.dark);
        if (named.isValid())
        {
            spec.folderTintColor = named;
            spec.folderTintStrength = 0.45;
        }
        else if (userFolderColor.startsWith(QLatin1Char('#')))
        {
            const QColor parsed = parseCssHexColor(userFolderColor, QColor());
            if (parsed.isValid())
            {
                spec.folderTintColor = parsed;
                spec.folderTintStrength = 0.45;
            }
        }
    }
    else
    {
        const double themeStrength = qBound(0.0, desktopFolderStyle.value(QStringLiteral("tint_strength")).toDouble(0.0), 1.0);
        if (themeStrength > 0.01)
        {
            if (desktopFolderStyle.value(QStringLiteral("follow_accent")).toBool(false))
            {
                spec.folderTintColor = spec.accent;
                spec.folderTintStrength = themeStrength;
            }
            else
            {
                const QString rawTint = desktopFolderStyle.value(QStringLiteral("tint_color")).toString();
                const QColor parsed = parseCssHexColor(rawTint, QColor());
                if (parsed.isValid())
                {
                    spec.folderTintColor = parsed;
                    spec.folderTintStrength = themeStrength;
                }
            }
        }
    }

    return spec;
}

QColor parseCssHexColor(const QString& raw, const QColor& fallback)
{
    QString s = raw.trimmed();
    if (!s.startsWith(QLatin1Char('#')))
    {
        return fallback;
    }
    s = s.mid(1);
    bool ok = false;
    if (s.size() == 3)
    {
        const int r = QString(s[0]).repeated(2).toInt(&ok, 16);
        if (!ok) return fallback;
        const int g = QString(s[1]).repeated(2).toInt(&ok, 16);
        if (!ok) return fallback;
        const int b = QString(s[2]).repeated(2).toInt(&ok, 16);
        if (!ok) return fallback;
        return QColor(r, g, b, 255);
    }
    if (s.size() == 6 || s.size() == 8)
    {
        const int r = s.mid(0, 2).toInt(&ok, 16);
        if (!ok) return fallback;
        const int g = s.mid(2, 2).toInt(&ok, 16);
        if (!ok) return fallback;
        const int b = s.mid(4, 2).toInt(&ok, 16);
        if (!ok) return fallback;
        int a = 255;
        if (s.size() == 8)
        {
            a = s.mid(6, 2).toInt(&ok, 16);
            if (!ok) return fallback;
        }
        return QColor(r, g, b, a);
    }
    return fallback;
}

QString finderCssColor(const QColor& c)
{
    if (!c.isValid())
    {
        return QStringLiteral("transparent");
    }
    if (c.alpha() >= 255)
    {
        return c.name(QColor::HexRgb);
    }
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(QString::number(c.alphaF(), 'f', 3));
}

QColor finderScaledAlpha(const QColor& c, double factor)
{
    if (!c.isValid())
    {
        return c;
    }
    QColor out = c;
    out.setAlphaF(qBound(0.0, c.alphaF() * factor, 1.0));
    return out;
}

namespace
{

QString themeRgbaCss(const QColor& c)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(QString::number(c.alphaF(), 'f', 2));
}

struct ResolvedMenuColors
{
    QColor opaqueBg;
    QColor opaqueText;
    QColor opaqueHiBg;
    QColor opaqueHiText;
    QColor menuBorder;
    QColor accent;
    QColor textCol;
    QColor mutedCol;
    QColor btnBg;
    QColor btnHover;
    QColor btnBorder;
    QColor divider;
};

ResolvedMenuColors resolveMenuColors(const FinderThemeSpec& spec)
{
    ResolvedMenuColors r;
    r.opaqueBg = spec.menuBg.isValid()
                     ? QColor(spec.menuBg.red(), spec.menuBg.green(), spec.menuBg.blue(), 255)
                     : (spec.dark ? QColor(38, 38, 42) : QColor(246, 246, 248));
    r.opaqueText = spec.menuText.isValid()
                       ? QColor(spec.menuText.red(), spec.menuText.green(), spec.menuText.blue(), 255)
                       : (spec.dark ? QColor(235, 235, 240) : QColor(20, 20, 24));
    r.accent = spec.accent.isValid()
                   ? QColor(spec.accent.red(), spec.accent.green(), spec.accent.blue(), 255)
                   : (spec.dark ? QColor(10, 132, 255) : QColor(0, 122, 255));
    r.opaqueHiBg = spec.menuHighlightBg.isValid()
                       ? QColor(spec.menuHighlightBg.red(), spec.menuHighlightBg.green(), spec.menuHighlightBg.blue(), 255)
                       : r.accent;
    r.opaqueHiText = spec.menuHighlightText.isValid()
                         ? QColor(spec.menuHighlightText.red(), spec.menuHighlightText.green(), spec.menuHighlightText.blue(), 255)
                         : QColor(255, 255, 255);
    r.divider = spec.divider.isValid() ? spec.divider : (spec.dark ? QColor(72, 72, 78) : QColor(198, 198, 204));
    r.menuBorder = spec.menuBorder.isValid() ? spec.menuBorder : r.divider;
    r.textCol = spec.textColor.isValid() ? spec.textColor : r.opaqueText;
    r.mutedCol = spec.mutedText.isValid() ? spec.mutedText : QColor(142, 142, 147);
    r.btnBg = spec.buttonBg.isValid() ? spec.buttonBg : (spec.dark ? QColor(58, 58, 62) : QColor(255, 255, 255));
    r.btnHover = spec.buttonHover.isValid() ? spec.buttonHover : (spec.dark ? QColor(72, 72, 76) : QColor(242, 242, 247));
    r.btnBorder = spec.buttonBorder.isValid() ? spec.buttonBorder : (spec.dark ? QColor(85, 85, 90) : QColor(198, 198, 204));
    return r;
}

} // namespace

QString finderComboStylesheet(const FinderThemeSpec& spec)
{
    const ResolvedMenuColors c = resolveMenuColors(spec);
    const QString accentHex = c.accent.name(QColor::HexRgb);
    const QString textHex = c.textCol.name(QColor::HexRgb);
    const QString mutedHex = c.mutedCol.name(QColor::HexRgb);
    const QString btnBgCss = themeRgbaCss(c.btnBg);
    const QString btnHoverCss = themeRgbaCss(c.btnHover);
    const QString btnBorderCss = themeRgbaCss(c.btnBorder);
    const QString divCss = themeRgbaCss(c.divider);
    const QString popupBgHex = c.opaqueBg.name(QColor::HexRgb);
    const QString popupTextHex = c.opaqueText.name(QColor::HexRgb);
    const QString hiBgHex = c.opaqueHiBg.name(QColor::HexRgb);
    const QString hiTextHex = c.opaqueHiText.name(QColor::HexRgb);
    const QString menuBorderCss = themeRgbaCss(c.menuBorder);
    const QString disabledDropBg = spec.dark ? QStringLiteral("rgba(255,255,255,0.06)") : QStringLiteral("rgba(0,0,0,0.05)");

    const QString arrowWhite = QStringLiteral(":/mavernix/controls/icons/combo-chevrons-white.svg");
    const QString arrowAdaptive = spec.dark
                                      ? QStringLiteral(":/mavernix/controls/icons/combo-chevrons-dark.svg")
                                      : QStringLiteral(":/mavernix/controls/icons/combo-chevrons-light.svg");

    QString bodyCss;
    switch (spec.era)
    {
      case FinderEra::Cheetah:
      case FinderEra::TigerAqua:
      case FinderEra::TigerMetal:
        bodyCss = QStringLiteral(
                      "QComboBox { combobox-popup: 0; "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                      "stop:0 #ffffff, stop:0.48 #f4f5f7, stop:0.52 #e7e9ee, stop:1 #f6f7f9); "
                      "color: %1; border: 1px solid %2; border-radius: 6px; "
                      "padding: 3px 28px 3px 9px; min-height: 20px; } "
                      "QComboBox:hover { "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                      "stop:0 #ffffff, stop:0.48 #f7f8fa, stop:0.52 #edf0f5, stop:1 #fafbfd); } "
                      "QComboBox::drop-down { subcontrol-origin: border; subcontrol-position: top right; "
                      "width: 22px; border-top-right-radius: 6px; border-bottom-right-radius: 6px; "
                      "border: 1px solid %3; "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                      "stop:0 %4, stop:0.48 %5, stop:0.52 %6, stop:1 %7); } "
                      "QComboBox::drop-down:hover { "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                      "stop:0 %8, stop:0.48 %9, stop:0.52 %10, stop:1 %11); } "
                      "QComboBox::down-arrow { image: url(%12); width: 10px; height: 10px; } ")
                      .arg(textHex, btnBorderCss,
                           c.accent.darker(125).name(QColor::HexRgb),
                           c.accent.lighter(145).name(QColor::HexRgb),
                           c.accent.lighter(112).name(QColor::HexRgb),
                           accentHex,
                           c.accent.lighter(122).name(QColor::HexRgb),
                           c.accent.lighter(155).name(QColor::HexRgb),
                           c.accent.lighter(120).name(QColor::HexRgb),
                           c.accent.lighter(106).name(QColor::HexRgb),
                           c.accent.lighter(130).name(QColor::HexRgb),
                           arrowWhite);
        break;

      case FinderEra::SnowLeopard:
      case FinderEra::MountainLion:
        bodyCss = QStringLiteral(
                      "QComboBox { combobox-popup: 0; "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2); "
                      "color: %3; border: 1px solid %4; border-radius: 4px; "
                      "padding: 3px 28px 3px 9px; min-height: 20px; } "
                      "QComboBox:hover { "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %5, stop:1 %6); } "
                      "QComboBox::drop-down { subcontrol-origin: border; subcontrol-position: top right; "
                      "width: 22px; border-top-right-radius: 4px; border-bottom-right-radius: 4px; "
                      "border: 1px solid %7; "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %8, stop:1 %9); } "
                      "QComboBox::drop-down:hover { "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %10, stop:1 %11); } "
                      "QComboBox::down-arrow { image: url(%12); width: 10px; height: 10px; } ")
                      .arg(spec.dark ? QStringLiteral("#45454a") : QStringLiteral("#ffffff"),
                           spec.dark ? QStringLiteral("#37373c") : QStringLiteral("#ebedf1"),
                           textHex, btnBorderCss,
                           spec.dark ? QStringLiteral("#4e4e54") : QStringLiteral("#ffffff"),
                           spec.dark ? QStringLiteral("#3f3f45") : QStringLiteral("#f1f3f6"),
                           c.accent.darker(120).name(QColor::HexRgb),
                           c.accent.lighter(122).name(QColor::HexRgb),
                           c.accent.darker(108).name(QColor::HexRgb),
                           c.accent.lighter(130).name(QColor::HexRgb),
                           accentHex,
                           arrowWhite);
        break;

      case FinderEra::Yosemite:
        bodyCss = QStringLiteral(
                      "QComboBox { combobox-popup: 0; background-color: %1; color: %2; "
                      "border: 1px solid %3; border-radius: 5px; "
                      "padding: 3px 28px 3px 9px; min-height: 20px; } "
                      "QComboBox:hover { background-color: %4; } "
                      "QComboBox::drop-down { subcontrol-origin: border; subcontrol-position: top right; "
                      "width: 22px; border-top-right-radius: 5px; border-bottom-right-radius: 5px; "
                      "border: 1px solid %5; background-color: %5; } "
                      "QComboBox::drop-down:hover { background-color: %6; } "
                      "QComboBox::down-arrow { image: url(%7); width: 10px; height: 10px; } ")
                      .arg(btnBgCss, textHex, btnBorderCss, btnHoverCss,
                           accentHex, c.accent.lighter(112).name(QColor::HexRgb), arrowWhite);
        break;

      case FinderEra::BigSur:
      {
        const QString dLower = spec.desktopName.trimmed().toLower();
        const bool isEarlyBigSur = dLower.startsWith(QLatin1String("big-sur")) ||
                                   dLower.startsWith(QLatin1String("monterey"));
        const int badgeRadius = isEarlyBigSur ? 4 : 5;
        const QString dropBg = isEarlyBigSur
                                   ? accentHex
                                   : (spec.dark ? QStringLiteral("rgba(255,255,255,0.14)")
                                                : QStringLiteral("rgba(0,0,0,0.08)"));
        const QString dropHover = isEarlyBigSur
                                      ? c.accent.lighter(112).name(QColor::HexRgb)
                                      : (spec.dark ? QStringLiteral("rgba(255,255,255,0.22)")
                                                   : QStringLiteral("rgba(0,0,0,0.14)"));
        const QString arrowPath = isEarlyBigSur ? arrowWhite : arrowAdaptive;
        bodyCss = QStringLiteral(
                      "QComboBox { combobox-popup: 0; background-color: %1; color: %2; "
                      "border: 1px solid %3; border-radius: 6px; "
                      "padding: 3px 28px 3px 9px; min-height: 20px; } "
                      "QComboBox:hover { background-color: %4; } "
                      "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; "
                      "width: 18px; height: 18px; margin-right: 4px; border: none; "
                      "border-radius: %5px; background-color: %6; } "
                      "QComboBox::drop-down:hover { background-color: %7; } "
                      "QComboBox::down-arrow { image: url(%8); width: 10px; height: 10px; } ")
                      .arg(btnBgCss, textHex, btnBorderCss, btnHoverCss)
                      .arg(badgeRadius)
                      .arg(dropBg, dropHover, arrowPath);
        break;
      }

      case FinderEra::LiquidGlass:
        bodyCss = QStringLiteral(
                      "QComboBox { combobox-popup: 0; "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2); "
                      "color: %3; border: 1px solid %4; border-radius: 10px; "
                      "padding: 3px 28px 3px 10px; min-height: 20px; } "
                      "QComboBox:hover { "
                      "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %5, stop:1 %6); } "
                      "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; "
                      "width: 18px; height: 18px; margin-right: 4px; border: none; "
                      "border-radius: 9px; background-color: %7; } "
                      "QComboBox::drop-down:hover { background-color: %8; } "
                      "QComboBox::down-arrow { image: url(%9); width: 10px; height: 10px; } ")
                      .arg(spec.dark ? QStringLiteral("rgba(255,255,255,0.14)") : QStringLiteral("#ffffff"),
                           spec.dark ? QStringLiteral("rgba(255,255,255,0.07)") : QStringLiteral("#f4f5f8"),
                           textHex, btnBorderCss,
                           spec.dark ? QStringLiteral("rgba(255,255,255,0.18)") : QStringLiteral("#ffffff"),
                           spec.dark ? QStringLiteral("rgba(255,255,255,0.11)") : QStringLiteral("#ebedf2"),
                           spec.dark ? QStringLiteral("rgba(255,255,255,0.15)") : QStringLiteral("rgba(0,0,0,0.07)"),
                           spec.dark ? QStringLiteral("rgba(255,255,255,0.24)") : QStringLiteral("rgba(0,0,0,0.13)"),
                           arrowAdaptive);
        break;
    }

    const QString commonCss =
        QStringLiteral(
            "QComboBox:focus, QComboBox:on { border-color: %1; } "
            "QComboBox:disabled { color: %2; border-color: %3; } "
            "QComboBox::drop-down:disabled { background: %4; border-color: %3; } "
            "QComboBox QAbstractItemView { background-color: %5; color: %6; border: 1px solid %7; "
            "border-radius: %8px; padding: 3px; outline: none; "
            "selection-background-color: %9; selection-color: %10; } "
            "QComboBox QAbstractItemView::item { background-color: %5; color: %6; "
            "border-radius: 4px; padding: 4px 8px; min-height: 20px; } "
            "QComboBox QAbstractItemView::item:selected, "
            "QComboBox QAbstractItemView::item:hover { background-color: %9; color: %10; }")
            .arg(accentHex, mutedHex, divCss, disabledDropBg, popupBgHex, popupTextHex, menuBorderCss)
            .arg(spec.menuRadius)
            .arg(hiBgHex, hiTextHex);

    return bodyCss + commonCss;
}

QString finderScrollBarStylesheet(const FinderThemeSpec& spec)
{
    const QString corner = QStringLiteral("QAbstractScrollArea::corner { background: transparent; border: none; } ");
    if (spec.scrollBarMode == QLatin1String("always") &&
        spec.era != FinderEra::Cheetah &&
        spec.era != FinderEra::TigerAqua &&
        spec.era != FinderEra::TigerMetal &&
        spec.era != FinderEra::SnowLeopard)
    {
        const QString track = spec.dark ? QStringLiteral("rgba(255,255,255,0.04)") : QStringLiteral("rgba(0,0,0,0.05)");
        const QString thumb = spec.dark ? QStringLiteral("rgba(255,255,255,0.30)") : QStringLiteral("rgba(0,0,0,0.30)");
        const QString hover = spec.dark ? QStringLiteral("rgba(255,255,255,0.48)") : QStringLiteral("rgba(0,0,0,0.46)");
        const QString press = spec.dark ? QStringLiteral("rgba(255,255,255,0.62)") : QStringLiteral("rgba(0,0,0,0.60)");
        return QStringLiteral(
                   "QScrollBar:vertical { background: %1; border: none; width: 10px; margin: 0px; } "
                   "QScrollBar::handle:vertical { background: %2; border-radius: 4px; min-height: 28px; margin: 2px; } "
                   "QScrollBar::handle:vertical:hover { background: %3; } "
                   "QScrollBar::handle:vertical:pressed { background: %4; } "
                   "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: none; } "
                   "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; } "
                   "QScrollBar:horizontal { background: %1; border: none; height: 10px; margin: 0px; } "
                   "QScrollBar::handle:horizontal { background: %2; border-radius: 4px; min-width: 28px; margin: 2px; } "
                   "QScrollBar::handle:horizontal:hover { background: %3; } "
                   "QScrollBar::handle:horizontal:pressed { background: %4; } "
                   "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; height: 0px; border: none; background: none; } "
                   "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; } ")
                   .arg(track, thumb, hover, press) +
               corner;
    }
    switch (spec.era)
    {
      case FinderEra::Cheetah:
      case FinderEra::TigerAqua:
      case FinderEra::TigerMetal:
      case FinderEra::SnowLeopard:
      {
          const QColor acc = spec.accent.isValid() ? spec.accent : QColor(0x28, 0x74, 0xdc);
          const QString borderCol = acc.darker(128).name(QColor::HexRgb);
          const QString vN0 = acc.lighter(145).name(QColor::HexRgb);
          const QString vN1 = acc.lighter(110).name(QColor::HexRgb);
          const QString vN2 = acc.name(QColor::HexRgb);
          const QString vN3 = acc.lighter(120).name(QColor::HexRgb);
          const QString vH0 = acc.lighter(158).name(QColor::HexRgb);
          const QString vH1 = acc.lighter(118).name(QColor::HexRgb);
          const QString vH2 = acc.lighter(108).name(QColor::HexRgb);
          const QString vH3 = acc.lighter(132).name(QColor::HexRgb);
          const QString vP0 = acc.lighter(125).name(QColor::HexRgb);
          const QString vP1 = acc.darker(108).name(QColor::HexRgb);
          const QString vP2 = acc.darker(118).name(QColor::HexRgb);
          const QString vP3 = acc.name(QColor::HexRgb);

          return QStringLiteral(
                     "QScrollBar:vertical { "
                     "background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #e8eaef, stop:0.5 #f8f9fb, stop:1 #f2f4f8); "
                     "border: 1px solid #c4c7ce; border-radius: 6px; width: 12px; margin: 1px; } "
                     "QScrollBar::handle:vertical { "
                     "background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:0.42 %2, stop:0.55 %3, stop:1 %4); "
                     "border: 1px solid %5; border-radius: 5px; min-height: 30px; margin: 1px; } "
                     "QScrollBar::handle:vertical:hover { "
                     "background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %6, stop:0.42 %7, stop:0.55 %8, stop:1 %9); } "
                     "QScrollBar::handle:vertical:pressed { "
                     "background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %10, stop:0.42 %11, stop:0.55 %12, stop:1 %13); } "
                     "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { "
                     "width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; } "
                     "QScrollBar:horizontal { "
                     "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #e8eaef, stop:0.5 #f8f9fb, stop:1 #f2f4f8); "
                     "border: 1px solid #c4c7ce; border-radius: 6px; height: 12px; margin: 1px; } "
                     "QScrollBar::handle:horizontal { "
                     "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:0.42 %2, stop:0.55 %3, stop:1 %4); "
                     "border: 1px solid %5; border-radius: 5px; min-width: 30px; margin: 1px; } "
                     "QScrollBar::handle:horizontal:hover { "
                     "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %6, stop:0.42 %7, stop:0.55 %8, stop:1 %9); } "
                     "QScrollBar::handle:horizontal:pressed { "
                     "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %10, stop:0.42 %11, stop:0.55 %12, stop:1 %13); } "
                     "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { "
                     "width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; } ")
                     .arg(vN0, vN1, vN2, vN3, borderCol, vH0, vH1, vH2, vH3, vP0, vP1, vP2, vP3) +
                 corner;
      }

      case FinderEra::MountainLion:
          return QStringLiteral(
                     "QScrollBar:vertical { background: transparent; border: none; width: 9px; margin: 2px 1px; } "
                     "QScrollBar::handle:vertical { background: rgba(0,0,0,0.34); border-radius: 4px; min-height: 30px; } "
                     "QScrollBar::handle:vertical:hover { background: rgba(0,0,0,0.52); } "
                     "QScrollBar::handle:vertical:pressed { background: rgba(0,0,0,0.68); } "
                     "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; } "
                     "QScrollBar:horizontal { background: transparent; border: none; height: 9px; margin: 1px 2px; } "
                     "QScrollBar::handle:horizontal { background: rgba(0,0,0,0.34); border-radius: 4px; min-width: 30px; } "
                     "QScrollBar::handle:horizontal:hover { background: rgba(0,0,0,0.52); } "
                     "QScrollBar::handle:horizontal:pressed { background: rgba(0,0,0,0.68); } "
                     "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; } ") +
                 corner;

      case FinderEra::Yosemite:
      {
          const QString thumb = spec.dark ? QStringLiteral("rgba(255,255,255,0.30)") : QStringLiteral("rgba(0,0,0,0.28)");
          const QString hover = spec.dark ? QStringLiteral("rgba(255,255,255,0.48)") : QStringLiteral("rgba(0,0,0,0.46)");
          const QString press = spec.dark ? QStringLiteral("rgba(255,255,255,0.64)") : QStringLiteral("rgba(0,0,0,0.62)");
          return QStringLiteral(
                     "QScrollBar:vertical { background: transparent; border: none; width: 8px; margin: 2px 1px; } "
                     "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 28px; } "
                     "QScrollBar::handle:vertical:hover { background: %2; } "
                     "QScrollBar::handle:vertical:pressed { background: %3; } "
                     "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; } "
                     "QScrollBar:horizontal { background: transparent; border: none; height: 8px; margin: 1px 2px; } "
                     "QScrollBar::handle:horizontal { background: %1; border-radius: 3px; min-width: 28px; } "
                     "QScrollBar::handle:horizontal:hover { background: %2; } "
                     "QScrollBar::handle:horizontal:pressed { background: %3; } "
                     "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; } ")
                     .arg(thumb, hover, press) +
                 corner;
      }

      case FinderEra::BigSur:
      {
          const QString thumb = spec.dark ? QStringLiteral("rgba(255,255,255,0.28)") : QStringLiteral("rgba(0,0,0,0.24)");
          const QString hover = spec.dark ? QStringLiteral("rgba(255,255,255,0.46)") : QStringLiteral("rgba(0,0,0,0.42)");
          const QString press = spec.dark ? QStringLiteral("rgba(255,255,255,0.60)") : QStringLiteral("rgba(0,0,0,0.56)");
          return QStringLiteral(
                     "QScrollBar:vertical { background: transparent; border: none; width: 8px; margin: 2px 1px; } "
                     "QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; } "
                     "QScrollBar::handle:vertical:hover { background: %2; } "
                     "QScrollBar::handle:vertical:pressed { background: %3; } "
                     "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; } "
                     "QScrollBar:horizontal { background: transparent; border: none; height: 8px; margin: 1px 2px; } "
                     "QScrollBar::handle:horizontal { background: %1; border-radius: 4px; min-width: 28px; } "
                     "QScrollBar::handle:horizontal:hover { background: %2; } "
                     "QScrollBar::handle:horizontal:pressed { background: %3; } "
                     "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; } ")
                     .arg(thumb, hover, press) +
                 corner;
      }

      case FinderEra::LiquidGlass:
      default:
      {
          const QString thumb = spec.dark ? QStringLiteral("rgba(255,255,255,0.28)") : QStringLiteral("rgba(0,0,0,0.22)");
          const QString hover = spec.dark ? QStringLiteral("rgba(255,255,255,0.46)") : QStringLiteral("rgba(0,0,0,0.38)");
          const QString press = spec.dark ? QStringLiteral("rgba(255,255,255,0.62)") : QStringLiteral("rgba(0,0,0,0.52)");
          return QStringLiteral(
                     "QScrollBar:vertical { background: transparent; border: none; width: 8px; margin: 2px 1px; } "
                     "QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; } "
                     "QScrollBar::handle:vertical:hover { background: %2; } "
                     "QScrollBar::handle:vertical:pressed { background: %3; } "
                     "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; } "
                     "QScrollBar:horizontal { background: transparent; border: none; height: 8px; margin: 1px 2px; } "
                     "QScrollBar::handle:horizontal { background: %1; border-radius: 4px; min-width: 28px; } "
                     "QScrollBar::handle:horizontal:hover { background: %2; } "
                     "QScrollBar::handle:horizontal:pressed { background: %3; } "
                     "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; height: 0px; border: none; background: none; } "
                     "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; } ")
                     .arg(thumb, hover, press) +
                 corner;
      }
    }
}

QString finderDialogStylesheet(const FinderThemeSpec& spec)
{
    const ResolvedMenuColors c = resolveMenuColors(spec);
    const QColor winBg = spec.windowBg.isValid() ? spec.windowBg : (spec.dark ? QColor(36, 36, 40) : QColor(242, 242, 245));
    const QColor contentBg = spec.contentBg.isValid() ? spec.contentBg : (spec.dark ? QColor(28, 28, 30) : QColor(255, 255, 255));
    const int radius = qMin(spec.controlRadius, 6);

    const QString dlgCss =
        QStringLiteral(
            "QDialog { background-color: %1; color: %2; } "
            "QLabel, QCheckBox { color: %2; background: transparent; } "
            "QLineEdit, QTextEdit, QPlainTextEdit, QDateEdit, QTimeEdit, QSpinBox { "
            "background-color: %3; color: %2; border: 1px solid %4; "
            "border-radius: %5px; padding: 3px 6px; } "
            "QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus, "
            "QDateEdit:focus, QTimeEdit:focus, QSpinBox:focus { border-color: %6; } "
            "QPushButton { background-color: %7; color: %2; border: 1px solid %4; "
            "border-radius: %5px; padding: 4px 12px; } "
            "QPushButton:hover { background-color: %8; } "
            "QPushButton:default { background-color: %6; color: %9; border-color: %6; } "
            "QPushButton:disabled { color: %10; border-color: %11; } ")
            .arg(winBg.name(QColor::HexRgb),
                 c.textCol.name(QColor::HexRgb),
                 contentBg.name(QColor::HexRgb),
                 themeRgbaCss(c.btnBorder))
            .arg(radius)
            .arg(c.accent.name(QColor::HexRgb),
                 themeRgbaCss(c.btnBg),
                 themeRgbaCss(c.btnHover),
                 c.opaqueHiText.name(QColor::HexRgb),
                 c.mutedCol.name(QColor::HexRgb),
                 themeRgbaCss(c.divider));

    return dlgCss + finderComboStylesheet(spec) + finderScrollBarStylesheet(spec);
}

void applyFinderComboPalette(QComboBox* combo, const FinderThemeSpec& spec)
{
    if (!combo || !combo->view())
    {
        return;
    }
    const ResolvedMenuColors c = resolveMenuColors(spec);
    QPalette vp = combo->view()->palette();
    vp.setColor(QPalette::Base, c.opaqueBg);
    vp.setColor(QPalette::Window, c.opaqueBg);
    vp.setColor(QPalette::Text, c.opaqueText);
    vp.setColor(QPalette::WindowText, c.opaqueText);
    vp.setColor(QPalette::Highlight, c.opaqueHiBg);
    vp.setColor(QPalette::HighlightedText, c.opaqueHiText);
    combo->view()->setPalette(vp);
    combo->view()->setAutoFillBackground(true);
    if (QWidget* container = combo->view()->parentWidget())
    {
        container->setPalette(vp);
        container->setAutoFillBackground(true);
    }
}

QString finderMenuStylesheet(const FinderThemeSpec& spec)
{
    const ResolvedMenuColors c = resolveMenuColors(spec);
    const QString bgCss = QStringLiteral("rgb(%1,%2,%3)").arg(c.opaqueBg.red()).arg(c.opaqueBg.green()).arg(c.opaqueBg.blue());
    const QString textCss = themeRgbaCss(spec.menuText);
    const QString disCss = themeRgbaCss(spec.menuDisabledText);
    const QString borderCss = themeRgbaCss(spec.menuBorder);
    const QString sepCss = themeRgbaCss(spec.menuSeparator);
    const QString hiBgCss = themeRgbaCss(spec.menuHighlightBg);
    const QString hiTextCss = themeRgbaCss(spec.menuHighlightText);

    const QColor barBg = spec.toolbarTop.isValid()
                             ? QColor(spec.toolbarTop.red(), spec.toolbarTop.green(), spec.toolbarTop.blue())
                             : (spec.dark ? QColor(0x24, 0x24, 0x26) : QColor(0xf6, 0xf6, 0xf8));
    const QString barBgCss = QStringLiteral("rgb(%1,%2,%3)").arg(barBg.red()).arg(barBg.green()).arg(barBg.blue());
    const QString barBorderCss = (spec.era == FinderEra::LiquidGlass)
                                     ? QStringLiteral("none")
                                     : QStringLiteral("1px solid %1").arg(themeRgbaCss(spec.divider));

    const QString menuCss = QStringLiteral(
                                "QMenu { background-color: %1; color: %2; border: 1px solid %3; "
                                "border-radius: %4px; padding: 4px 0px; } "
                                "QMenu::item { background-color: transparent; color: %2; "
                                "padding: 4px 22px 4px 12px; margin: 0px 4px; border-radius: 4px; } "
                                "QMenu::item:selected { background-color: %5; color: %6; } "
                                "QMenu::item:disabled { color: %7; background-color: transparent; } "
                                "QMenu::separator { height: 1px; background-color: %8; margin: 4px 10px; } "
                                "QMenu::right-arrow { margin-right: 6px; } "
                                "QMenuBar { background-color: %9; color: %2; border: none; border-bottom: %10; } "
                                "QMenuBar::item { background: transparent; color: %2; padding: 3px 8px; border-radius: 4px; } "
                                "QMenuBar::item:selected { background-color: %5; color: %6; } ")
                                .arg(bgCss, textCss, borderCss)
                                .arg(spec.menuRadius)
                                .arg(hiBgCss, hiTextCss, disCss, sepCss, barBgCss, barBorderCss);

    return menuCss + finderComboStylesheet(spec) + finderScrollBarStylesheet(spec);
}
