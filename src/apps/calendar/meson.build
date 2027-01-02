# Native Calendar app backed by Google Calendar API v3.

moc_sources = qt.compile_moc(
    headers: ['../common/google-token.hpp', '../common/microsoft-token.hpp', '../common/app-theme.hpp', '../common/unified-chrome.hpp', 'calendar-api.hpp', 'calendar-prefs-dialog.hpp', 'calendar-window.hpp'],
    dependencies: qt_widgets,
)

executable(
    'mavernix-calendar',
    [
        'main.cpp',
        '../common/oauth-common.cpp',
        '../common/google-token.cpp',
        '../common/microsoft-token.cpp',
        '../common/secret-store.cpp',
        '../common/window-state.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        'calendar-alerts.cpp',
        'calendar-api.cpp',
        'calendar-prefs.cpp',
        'calendar-prefs-dialog.cpp',
        'calendar-window.cpp',
        moc_sources,
        mavernix_controls_res,
    ],
    include_directories: include_directories('../common', '../finder'),
    dependencies: [qt_widgets, libsecret],
    install: true,
    install_dir: mavernix_bindir,
)

desktop_conf = configuration_data()
desktop_conf.set('BINDIR', get_option('prefix') / mavernix_bindir)
configure_file(
    input: 'mavernix-calendar.desktop.in',
    output: 'mavernix-calendar.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
