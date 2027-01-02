// Makes the module's types known to QML under their QML names.

#include "plugin.hpp"

#include <QFile>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <qqml.h>

#include "active-window.hpp"
#include "application-menu.hpp"
#include "bluetooth-agent.hpp"
#include "clipboard-history.hpp"
#include "desktop-aside.hpp"
#include "desktop-file-ops.hpp"
#include "desktop-volumes.hpp"
#include "desktops.hpp"
#include "dynamic-wallpaper-controller.hpp"
#include "feed-reader.hpp"
#include "file-kind.hpp"
#include "folder-contents.hpp"
#include "folder-watch.hpp"
#include "google-calendar.hpp"
#include "google-workspace.hpp"
#include "held-keys.hpp"
#include "icon-files.hpp"
#include "keyboard-backlight.hpp"
#include "launcher-badges.hpp"
#include "lid-watch.hpp"
#include "live-calendar-icon.hpp"
#include "main-screen.hpp"
#include "map-tile-cache.hpp"
#include "menu-registrar.hpp"
#include "overview-gesture.hpp"
#include "recent-items.hpp"
#include "running-apps.hpp"
#include "screen-time.hpp"
#include "secret-vault.hpp"
#include "session-watch.hpp"
#include "shortcut-pause.hpp"
#include "sound-pack.hpp"
#include "system-stats.hpp"
#include "window-attention.hpp"
#include "window-picture-provider.hpp"
#include "window-pictures.hpp"

// The shell's own icon theme, which the user may pick apart from the
// programs' (Settings, App Style). Set here, inside the shell alone: the
// environment's QT_QPA_SYSTEM_ICON_THEME stays the programs', as the Dock
// hands its environment to every program it starts. This runs as shell.qml
// is read, before any icon is drawn.
static void use_shell_icon_theme()
{
    QFile settings(qEnvironmentVariable("DESKTOP_SHELL_SETTINGS"));
    if (!settings.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QString theme =
        QJsonDocument::fromJson(settings.readAll()).object().value(QStringLiteral("shell_icon_theme")).toString();
    if (!theme.isEmpty())
    {
        QIcon::setThemeName(theme);
    }
}

void ShellNativePlugin::registerTypes(const char* uri)
{
    use_shell_icon_theme();

    const int major_version = 1;
    const int minor_version = 0;

    qmlRegisterType<ActiveWindow>(uri, major_version, minor_version, "ActiveWindow");
    qmlRegisterType<ApplicationMenu>(uri, major_version, minor_version, "ApplicationMenu");
    qmlRegisterType<BluetoothAgent>(uri, major_version, minor_version, "BluetoothAgent");
    qmlRegisterType<ClipboardHistory>(uri, major_version, minor_version, "ClipboardHistory");
    qmlRegisterType<DesktopAside>(uri, major_version, minor_version, "DesktopAside");
    qmlRegisterType<DesktopFileOps>(uri, major_version, minor_version, "DesktopFileOps");
    qmlRegisterType<DesktopVolumes>(uri, major_version, minor_version, "DesktopVolumes");
    qmlRegisterType<Desktops>(uri, major_version, minor_version, "Desktops");
    qmlRegisterType<DynamicWallpaperController>(uri, major_version, minor_version, "DynamicWallpaper");
    qmlRegisterType<FeedReader>(uri, major_version, minor_version, "FeedReader");
    qmlRegisterType<FileKind>(uri, major_version, minor_version, "FileKind");
    qmlRegisterType<FolderContents>(uri, major_version, minor_version, "FolderContents");
    qmlRegisterType<FolderWatch>(uri, major_version, minor_version, "FolderWatch");
    qmlRegisterType<GoogleCalendar>(uri, major_version, minor_version, "GoogleCalendar");
    qmlRegisterType<GoogleWorkspace>(uri, major_version, minor_version, "GoogleWorkspace");
    qmlRegisterType<HeldKeys>(uri, major_version, minor_version, "HeldKeys");
    qmlRegisterType<IconFiles>(uri, major_version, minor_version, "IconFiles");
    qmlRegisterType<KeyboardBacklight>(uri, major_version, minor_version, "KeyboardBacklight");
    qmlRegisterType<LauncherBadges>(uri, major_version, minor_version, "LauncherBadges");
    qmlRegisterType<LidWatch>(uri, major_version, minor_version, "LidWatch");
    qmlRegisterType<MainScreen>(uri, major_version, minor_version, "MainScreen");
    qmlRegisterType<MapTileCache>(uri, major_version, minor_version, "MapTileCache");
    qmlRegisterType<MenuRegistrar>(uri, major_version, minor_version, "MenuRegistrar");
    qmlRegisterType<OverviewGesture>(uri, major_version, minor_version, "OverviewGesture");
    qmlRegisterType<RecentItems>(uri, major_version, minor_version, "RecentItems");
    qmlRegisterType<RunningApps>(uri, major_version, minor_version, "RunningApps");
    qmlRegisterType<ScreenTime>(uri, major_version, minor_version, "ScreenTime");
    qmlRegisterType<SecretVault>(uri, major_version, minor_version, "SecretVault");
    qmlRegisterType<SessionWatch>(uri, major_version, minor_version, "SessionWatch");
    qmlRegisterType<ShortcutPause>(uri, major_version, minor_version, "ShortcutPause");
    qmlRegisterType<SoundPack>(uri, major_version, minor_version, "SoundPack");
    qmlRegisterType<SystemStats>(uri, major_version, minor_version, "SystemStats");
    qmlRegisterType<WindowAttention>(uri, major_version, minor_version, "WindowAttention");
    qmlRegisterType<WindowPictures>(uri, major_version, minor_version, "WindowPictures");
}

void ShellNativePlugin::initializeEngine(QQmlEngine* engine, const char* uri)
{
    Q_UNUSED(uri)
    // The engine takes ownership of the providers.
    engine->addImageProvider(QStringLiteral("window-picture"), new WindowPictureProvider);
    engine->addImageProvider(QStringLiteral("svg-icon"), new SvgIconProvider);
    engine->addImageProvider(QStringLiteral("theme-icon"), new ThemeIconProvider);
    engine->addImageProvider(QStringLiteral("fitted-icon"), new FittedIconProvider);
    engine->addImageProvider(QStringLiteral("live-calendar"), new LiveCalendarIconProvider);
}
