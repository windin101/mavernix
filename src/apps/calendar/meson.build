# Native Calendar app backed by Google Calendar API v3.

moc_sources = qt.compile_moc(
    headers: ['../common/google-token.hpp', 'calendar-api.hpp', 'calendar-window.hpp'],
    dependencies: qt_widgets,
)

executable(
    'mavernix-calendar',
    [
        'main.cpp',
        '../common/google-token.cpp',
        '../common/secret-store.cpp',
        'calendar-api.cpp',
        'calendar-window.cpp',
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
    input: 'mavernix-calendar.desktop.in',
    output: 'mavernix-calendar.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
