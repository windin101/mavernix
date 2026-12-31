#include "finder-theme.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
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
        spec.controlRadius = 15;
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
            spec.toolbarBorder = QColor(255, 255, 255, 28);
            spec.divider = QColor(255, 255, 255, 34);
            spec.textColor = QColor(0xf2, 0xf2, 0xf7);
            spec.mutedText = QColor(0x9a, 0x9c, 0xa6);
            spec.buttonBg = QColor(255, 255, 255, 22);
            spec.buttonHover = QColor(255, 255, 255, 36);
            spec.buttonActive = QColor(255, 255, 255, 50);
            spec.buttonBorder = QColor(255, 255, 255, 42);
            spec.searchBg = QColor(255, 255, 255, 20);
            spec.searchBorder = QColor(255, 255, 255, 38);
        }
        else
        {
            spec.windowBg = QColor(0xf0, 0xf1, 0xf5);
            spec.contentBg = QColor(0xff, 0xff, 0xff);
            spec.altRowBg = QColor(0xf5, 0xf6, 0xfa);
            spec.sidebarBg = QColor(0xf7, 0xf8, 0xfc);
            spec.sidebarText = QColor(0x1c, 0x1c, 0x1e);
            spec.sidebarMuted = QColor(0x6e, 0x6e, 0x76);
            spec.toolbarTop = QColor(0xff, 0xff, 0xff);
            spec.toolbarBottom = QColor(0xff, 0xff, 0xff);
            spec.toolbarBorder = QColor(0x00, 0x00, 0x00, 18);
            spec.divider = QColor(0x00, 0x00, 0x00, 26);
            spec.textColor = QColor(0x1c, 0x1c, 0x1e);
            spec.mutedText = QColor(0x6e, 0x6e, 0x76);
            spec.buttonBg = QColor(255, 255, 255, 225);
            spec.buttonHover = QColor(245, 246, 250, 245);
            spec.buttonActive = QColor(0xe0, 0xe4, 0xec);
            spec.buttonBorder = QColor(0, 0, 0, 30);
            spec.searchBg = QColor(255, 255, 255, 225);
            spec.searchBorder = QColor(0, 0, 0, 28);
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

QString finderMenuStylesheet(const FinderThemeSpec& spec)
{
    auto rgbaCss = [](const QColor& c) {
        return QStringLiteral("rgba(%1,%2,%3,%4)")
            .arg(c.red())
            .arg(c.green())
            .arg(c.blue())
            .arg(QString::number(c.alphaF(), 'f', 2));
    };
    const QColor opaqueBg = spec.menuBg.isValid()
                                ? QColor(spec.menuBg.red(), spec.menuBg.green(), spec.menuBg.blue(), 255)
                                : (spec.dark ? QColor(38, 38, 42) : QColor(246, 246, 248));
    const QColor opaqueText = spec.menuText.isValid()
                                  ? QColor(spec.menuText.red(), spec.menuText.green(), spec.menuText.blue(), 255)
                                  : (spec.dark ? QColor(235, 235, 240) : QColor(20, 20, 24));
    const QColor opaqueHiBg = spec.menuHighlightBg.isValid()
                                  ? QColor(spec.menuHighlightBg.red(), spec.menuHighlightBg.green(), spec.menuHighlightBg.blue(), 255)
                                  : (spec.dark ? QColor(10, 132, 255) : QColor(0, 122, 255));
    const QColor opaqueHiText = spec.menuHighlightText.isValid()
                                    ? QColor(spec.menuHighlightText.red(), spec.menuHighlightText.green(), spec.menuHighlightText.blue(), 255)
                                    : QColor(255, 255, 255);
    const QString bgCss = QStringLiteral("rgb(%1,%2,%3)").arg(opaqueBg.red()).arg(opaqueBg.green()).arg(opaqueBg.blue());
    const QString bgHex = opaqueBg.name(QColor::HexRgb);
    const QString textHex = opaqueText.name(QColor::HexRgb);
    const QString hiBgHex = opaqueHiBg.name(QColor::HexRgb);
    const QString hiTextHex = opaqueHiText.name(QColor::HexRgb);
    const QString textCss = rgbaCss(spec.menuText);
    const QString disCss = rgbaCss(spec.menuDisabledText);
    const QString borderCss = rgbaCss(spec.menuBorder);
    const QString sepCss = rgbaCss(spec.menuSeparator);
    const QString hiBgCss = rgbaCss(spec.menuHighlightBg);
    const QString hiTextCss = rgbaCss(spec.menuHighlightText);

    return QStringLiteral(
               "QMenu { background-color: %1; color: %2; border: 1px solid %3; "
               "border-radius: %4px; padding: 4px 0px; } "
               "QMenu::item { background-color: transparent; color: %2; "
               "padding: 4px 22px 4px 12px; margin: 0px 4px; border-radius: 4px; } "
               "QMenu::item:selected { background-color: %5; color: %6; } "
               "QMenu::item:disabled { color: %7; background-color: transparent; } "
               "QMenu::separator { height: 1px; background-color: %8; margin: 4px 10px; } "
               "QMenu::right-arrow { margin-right: 6px; } "
               "QMenuBar { background-color: transparent; color: %2; border: none; } "
               "QMenuBar::item { background: transparent; color: %2; padding: 3px 8px; border-radius: 4px; } "
               "QMenuBar::item:selected { background-color: %5; color: %6; } "
               "QComboBox { combobox-popup: 0; } "
               "QComboBox QAbstractItemView { background-color: %9; color: %10; border: 1px solid %3; "
               "border-radius: %4px; padding: 3px; outline: none; "
               "selection-background-color: %11; selection-color: %12; } "
               "QComboBox QAbstractItemView::item { background-color: %9; color: %10; "
               "border-radius: 4px; padding: 4px 8px; min-height: 20px; } "
               "QComboBox QAbstractItemView::item:selected, "
               "QComboBox QAbstractItemView::item:hover { background-color: %11; color: %12; }")
        .arg(bgCss, textCss, borderCss)
        .arg(spec.menuRadius)
        .arg(hiBgCss, hiTextCss, disCss, sepCss, bgHex, textHex, hiBgHex, hiTextHex);
}
