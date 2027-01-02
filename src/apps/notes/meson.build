# Native Notes app (Markdown notes synced via Google Drive).

moc_sources = qt.compile_moc(
    headers: [
        '../common/google-token.hpp',
        '../common/app-theme.hpp',
        '../common/unified-chrome.hpp',
        'notes-store.hpp',
        'notes-editor.hpp',
        'notes-media-dialogs.hpp',
        'notes-window.hpp',
    ],
    dependencies: qt_widgets,
)

executable(
    'mavernix-notes',
    [
        'main.cpp',
        '../common/oauth-common.cpp',
        '../common/google-token.cpp',
        '../common/secret-store.cpp',
        '../common/window-state.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        'notes-store.cpp',
        'notes-keep-import.cpp',
        'notes-crypto.cpp',
        'notes-attachments.cpp',
        'notes-math.cpp',
        'notes-format.cpp',
        'notes-editor.cpp',
        'notes-media-dialogs.cpp',
        'notes-window.cpp',
        moc_sources,
        mavernix_controls_res,
    ],
    include_directories: include_directories('../common', '../finder'),
    dependencies: [qt_widgets, qt_notes_media, libsecret, libsodium, libarchive],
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
