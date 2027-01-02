moc_sources = qt.compile_moc(
    headers: [
        '../common/app-theme.hpp',
        '../common/unified-chrome.hpp',
        'calculator-window.hpp',
    ],
    dependencies: qt_widgets,
)

executable(
    'mavernix-calculator',
    [
        'main.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        'calculator-engine.cpp',
        'calculator-window.cpp',
        moc_sources,
        mavernix_controls_res,
    ],
    include_directories: include_directories('../common'),
    dependencies: [qt_widgets],
    install: true,
    install_dir: mavernix_bindir,
)

desktop_conf = configuration_data()
desktop_conf.set('BINDIR', get_option('prefix') / mavernix_bindir)
configure_file(
    input: 'mavernix-calculator.desktop.in',
    output: 'mavernix-calculator.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
