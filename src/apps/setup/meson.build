# Apple-style First-Login Setup Assistant for Mavernix.

moc_sources = qt.compile_moc(
    headers: [
        '../common/app-theme.hpp',
        '../common/google-token.hpp',
        '../settings/google-account.hpp',
        'mailcraft-installer.hpp',
        'setup-window.hpp',
    ],
    dependencies: qt_widgets,
)

executable(
    'mavernix-setup',
    [
        'main.cpp',
        '../common/app-theme.cpp',
        '../common/oauth-common.cpp',
        '../common/google-token.cpp',
        '../common/secret-store.cpp',
        '../settings/google-account.cpp',
        'setup-state.cpp',
        'mailcraft-installer.cpp',
        'setup-window.cpp',
        moc_sources,
    ],
    include_directories: include_directories('../common', '../settings'),
    dependencies: [qt_widgets, libsecret],
    install: true,
    install_dir: mavernix_bindir,
)

desktop_conf = configuration_data()
desktop_conf.set('BINDIR', get_option('prefix') / mavernix_bindir)
configure_file(
    input: 'mavernix-setup.desktop.in',
    output: 'mavernix-setup.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
