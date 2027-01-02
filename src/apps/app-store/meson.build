# The App Store: era-themed Qt6 Widgets frontend over Arch/Manjaro AppStream
# repositories, Flathub Flatpaks, opt-in AUR, Software Updates, and the Python
# back end for Mavernix GitHub apps/extensions.

backend_install_dir = mavernix_libdir / 'app-store'
install_subdir('backend', install_dir: backend_install_dir, strip_directory: true)

moc_sources = qt.compile_moc(
    headers: [
        'store.hpp',
        'app-store-window.hpp',
        '../common/pkg-backend.hpp',
        '../common/pkg-catalog.hpp',
        '../common/app-theme.hpp',
        '../common/unified-chrome.hpp',
    ],
    dependencies: qt_widgets,
)

executable(
    'mavernix-app-store',
    [
        'main.cpp',
        'store.cpp',
        'app-store-window.cpp',
        '../common/pkg-backend.cpp',
        '../common/pkg-catalog.cpp',
        '../common/window-state.cpp',
        '../common/app-theme.cpp',
        '../common/app-menu-builder.cpp',
        '../common/unified-chrome.cpp',
        moc_sources,
        mavernix_controls_res,
    ],
    include_directories: include_directories('../common', '../finder'),
    dependencies: [qt_widgets],
    cpp_args: [
        '-DBACKEND_DIRECTORY="' + (get_option('prefix') / backend_install_dir) + '"',
        '-DSOURCE_BACKEND_DIRECTORY="' + meson.current_source_dir() / 'backend' + '"',
    ],
    install: true,
    install_dir: mavernix_bindir,
)
