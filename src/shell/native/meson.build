# The shell's native QML module, "Shell.Native": the few things the shell
# needs that QML cannot do by itself.

# Private headers: icon-files.cpp uses Qt's internal icon lookup.
qt_native = dependency('qt6', modules: ['Core', 'DBus', 'Gui', 'Network', 'Qml', 'Quick'],
    private_headers: true)

moc_sources = qt.compile_moc(
    headers: [
        'active-window.hpp',
        'application-menu.hpp',
        'bluetooth-agent.hpp',
        'compositor-socket.hpp',
        'desktop-aside.hpp',
        'desktops.hpp',
        'feed-reader.hpp',
        'file-kind.hpp',
        'file-moment.hpp',
        'folder-contents.hpp',
        'folder-watch.hpp',
        'google-calendar.hpp',
        'google-workspace.hpp',
        'held-keys.hpp',
        'icon-files.hpp',
        'lid-watch.hpp',
        'main-screen.hpp',
        'map-tile-cache.hpp',
        'menu-registrar.hpp',
        'overview-gesture.hpp',
        'plugin.hpp',
        'recent-items.hpp',
        'running-apps.hpp',
        'screen-time.hpp',
        'session-watch.hpp',
        'shortcut-pause.hpp',
        'sound-pack.hpp',
        'system-stats.hpp',
        'window-attention.hpp',
        'window-pictures.hpp',
    ],
    dependencies: qt_native,
)

module_dir = mavernix_libdir / 'qml' / 'Shell' / 'Native'

shared_module(
    'shellnative',
    [
        'active-window.cpp',
        'application-menu.cpp',
        'bluetooth-agent.cpp',
        'compositor-socket.cpp',
        'desktop-aside.cpp',
        'desktops.cpp',
        'feed-reader.cpp',
        'file-kind.cpp',
        'file-moment.cpp',
        'folder-contents.cpp',
        'folder-watch.cpp',
        'google-calendar.cpp',
        'google-workspace.cpp',
        'held-keys.cpp',
        'icon-files.cpp',
        'lid-watch.cpp',
        'main-screen.cpp',
        'map-tile-cache.cpp',
        'menu-registrar.cpp',
        'overview-gesture.cpp',
        'plugin.cpp',
        'recent-items.cpp',
        'running-apps.cpp',
        'screen-time.cpp',
        'session-watch.cpp',
        'shortcut-pause.cpp',
        'sound-pack.cpp',
        'system-stats.cpp',
        'window-attention.cpp',
        'window-picture-provider.cpp',
        'window-pictures.cpp',
        'window-tile-math.cpp',
        moc_sources,
    ],
    dependencies: [qt_native, librsvg],
    install: true,
    install_dir: module_dir,
)

install_data('qmldir', install_dir: module_dir)
