moc_sources = qt.compile_moc(
    headers: [
        '../common/app-theme.hpp',
        '../common/unified-chrome.hpp',
        'preview-window.hpp',
    ],
    dependencies: qt_widgets,
)

executable(
    'mavernix-preview',
    [
        'main.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        'preview-doc.cpp',
        'preview-window.cpp',
        moc_sources,
        mavernix_controls_res,
    ],
    include_directories: include_directories('../common'),
    dependencies: [qt_widgets, qt_notes_media],
    install: true,
    install_dir: mavernix_bindir,
)

desktop_conf = configuration_data()
desktop_conf.set('BINDIR', get_option('prefix') / mavernix_bindir)
configure_file(
    input: 'mavernix-preview.desktop.in',
    output: 'mavernix-preview.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
