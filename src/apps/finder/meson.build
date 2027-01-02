# Native era-themed macOS Finder clone (Phase 38A).

moc_headers = [
    '../common/app-theme.hpp',
    '../common/unified-chrome.hpp',
    'finder-model.hpp',
    'finder-ops.hpp',
    'finder-tags.hpp',
    'finder-actions.hpp',
    'finder-thumbs.hpp',
    'finder-quicklook.hpp',
    'finder-info.hpp',
    'finder-prefs.hpp',
    'finder-sidebar.hpp',
    'finder-views.hpp',
    'finder-gallery.hpp',
    'finder-view-options.hpp',
    'finder-undo.hpp',
    'finder-connect.hpp',
    'finder-window.hpp',
]

moc_sources = qt.compile_moc(
    headers: moc_headers,
    dependencies: qt_widgets,
)

executable(
    'mavernix-finder',
    [
        'main.cpp',
        '../common/window-state.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        'finder-model.cpp',
        'finder-ops.cpp',
        'finder-tags.cpp',
        'finder-actions.cpp',
        'finder-thumbs.cpp',
        'finder-quicklook.cpp',
        'finder-info.cpp',
        'finder-prefs.cpp',
        'finder-sidebar.cpp',
        'finder-views.cpp',
        'finder-gallery.cpp',
        'finder-view-options.cpp',
        'finder-undo.cpp',
        'finder-connect.cpp',
        'finder-window.cpp',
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
    input: 'mavernix-finder.desktop.in',
    output: 'mavernix-finder.desktop',
    configuration: desktop_conf,
    install_dir: get_option('datadir') / 'applications',
)

finder_test_moc = qt.compile_moc(
    headers: [
        '../common/app-theme.hpp',
        '../common/unified-chrome.hpp',
        'finder-model.hpp',
        'finder-ops.hpp',
        'finder-tags.hpp',
        'finder-actions.hpp',
        'finder-thumbs.hpp',
        'finder-quicklook.hpp',
        'finder-info.hpp',
        'finder-prefs.hpp',
        'finder-sidebar.hpp',
        'finder-views.hpp',
        'finder-gallery.hpp',
        'finder-view-options.hpp',
        'finder-undo.hpp',
        'finder-connect.hpp',
        'finder-window.hpp',
    ],
    sources: ['test-finder-logic.cpp'],
    dependencies: [qt_widgets, qt_notes_media, qt_test],
)

finder_test_exe = executable(
    'test-finder-logic',
    [
        'test-finder-logic.cpp',
        '../common/window-state.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        'finder-model.cpp',
        'finder-ops.cpp',
        'finder-tags.cpp',
        'finder-actions.cpp',
        'finder-thumbs.cpp',
        'finder-quicklook.cpp',
        'finder-info.cpp',
        'finder-prefs.cpp',
        'finder-sidebar.cpp',
        'finder-views.cpp',
        'finder-gallery.cpp',
        'finder-view-options.cpp',
        'finder-undo.cpp',
        'finder-connect.cpp',
        'finder-window.cpp',
        finder_test_moc,
        mavernix_controls_res,
    ],
    include_directories: include_directories('../common'),
    dependencies: [qt_widgets, qt_notes_media, qt_test],
)
test('finder-logic', finder_test_exe)
