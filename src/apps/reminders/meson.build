# Native Reminders app backed by Google Tasks.

moc_sources = qt.compile_moc(
    headers: ['../common/google-token.hpp', '../common/microsoft-token.hpp', '../common/app-theme.hpp', '../common/unified-chrome.hpp', 'reminders-api.hpp', 'reminders-window.hpp'],
    dependencies: qt_widgets,
)

executable(
    'mavernix-reminders',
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
        'reminders-api.cpp',
        'reminders-store.cpp',
        'reminders-alerts.cpp',
        'reminders-window.cpp',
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
    input: 'mavernix-reminders.desktop.in',
    output: 'mavernix-reminders.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
