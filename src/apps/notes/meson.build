# Native Notes app (Markdown notes synced via Google Drive).

moc_sources = qt.compile_moc(
    headers: ['../common/google-token.hpp', 'notes-store.hpp', 'notes-window.hpp'],
    dependencies: qt_widgets,
)

executable(
    'mavernix-notes',
    [
        'main.cpp',
        '../common/google-token.cpp',
        '../common/secret-store.cpp',
        'notes-store.cpp',
        'notes-window.cpp',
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
    input: 'mavernix-notes.desktop.in',
    output: 'mavernix-notes.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
