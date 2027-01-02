# Native Contacts app backed by Google People API.

moc_sources = qt.compile_moc(
    headers: ['../common/google-token.hpp', '../common/microsoft-token.hpp', '../common/app-theme.hpp', '../common/unified-chrome.hpp', 'contacts-api.hpp', 'contacts-window.hpp'],
    dependencies: qt_widgets,
)

executable(
    'mavernix-contacts',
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
        'contacts-api.cpp',
        'contacts-store.cpp',
        'contacts-vcard.cpp',
        'contacts-window.cpp',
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
    input: 'mavernix-contacts.desktop.in',
    output: 'mavernix-contacts.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
