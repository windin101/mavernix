# Native News app: era-themed Qt6 Widgets open news aggregator.

moc_sources = qt.compile_moc(
    headers: [
        'news-store.hpp',
        'news-window.hpp',
        '../common/app-theme.hpp',
        '../common/unified-chrome.hpp',
    ],
    dependencies: qt_widgets,
)

executable(
    'mavernix-news',
    [
        'main.cpp',
        'news-store.cpp',
        'news-window.cpp',
        '../common/window-state.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        moc_sources,
        mavernix_controls_res,
    ],
    include_directories: include_directories('../common', '../finder'),
    dependencies: [qt_widgets, qt_notes_media],
    install: true,
    install_dir: mavernix_bindir,
)

desktop_conf = configuration_data()
desktop_conf.set('BINDIR', get_option('prefix') / mavernix_bindir)
configure_file(
    input: 'mavernix-news.desktop.in',
    output: 'mavernix-news.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)
