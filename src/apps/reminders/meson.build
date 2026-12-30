# Native Reminders app backed by Google Tasks.

moc_sources = qt.compile_moc(
    headers: ['../common/google-token.hpp', 'reminders-api.hpp', 'reminders-window.hpp'],
    dependencies: qt_widgets,
)

executable(
    'mavernix-reminders',
    [
        'main.cpp',
        '../common/google-token.cpp',
        '../common/secret-store.cpp',
        'reminders-api.cpp',
        'reminders-window.cpp',
        moc_sources,
    ],
    include_directories: include_directories('../common'),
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
