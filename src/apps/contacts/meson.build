# Native Contacts app backed by Google People API.

moc_sources = qt.compile_moc(
    headers: ['../common/google-token.hpp', 'contacts-api.hpp', 'contacts-window.hpp'],
    dependencies: qt_widgets,
)

executable(
    'mavernix-contacts',
    [
        'main.cpp',
        '../common/google-token.cpp',
        '../common/secret-store.cpp',
        'contacts-api.cpp',
        'contacts-window.cpp',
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
    input: 'mavernix-contacts.desktop.in',
    output: 'mavernix-contacts.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
