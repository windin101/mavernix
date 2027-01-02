# The tests: the logic that needs no screen, one file per subject.
#
#   meson test -C build

test_sources = '..' / 'src'

tests = {
    'snap-keys': {
        'sources': [test_sources / 'compositor/snap-keys/snap-steps.cpp'],
        'include': test_sources / 'compositor/snap-keys',
        'dependencies': [],
    },
    'shared-edges': {
        'sources': [test_sources / 'compositor/shared-edges/seam-math.cpp'],
        'include': test_sources / 'compositor/shared-edges',
        'dependencies': [],
    },
    'shake-to-find': {
        'sources': [test_sources / 'compositor/shake-to-find/shake-detect.cpp'],
        'include': test_sources / 'compositor/shake-to-find',
        'dependencies': [],
    },
    'theme-file': {
        'sources': [test_sources / 'compositor/decoration/theme-file.cpp'],
        'include': test_sources / 'compositor/decoration',
        'dependencies': [tomlplusplus],
    },
    'keyboard': {
        'sources': [
            test_sources / 'apps/settings/shortcut-keys.cpp',
            test_sources / 'apps/settings/keyboard-layouts.cpp',
        ],
        'include': test_sources / 'apps/settings',
        'dependencies': [qt_widgets],
    },
    'panel-modes': {
        'sources': [test_sources / 'apps/settings/panel-modes.cpp'],
        'include': test_sources / 'apps/settings',
        'dependencies': [],
    },
    'icon-theme-names': {
        'sources': [test_sources / 'apps/settings/icon-theme-names.cpp'],
        'include': test_sources / 'apps/settings',
        'dependencies': [qt_widgets],
    },
    'clock-format': {
        'sources': [test_sources / 'apps/settings/clock-format.cpp'],
        'include': test_sources / 'apps/settings',
        'dependencies': [qt_widgets],
    },
    'screen-layout': {
        'sources': [test_sources / 'apps/settings/screen-layout.cpp'],
        'include': test_sources / 'apps/settings',
        'dependencies': [],
    },
    'window-tile': {
        'sources': [test_sources / 'shell/native/window-tile-math.cpp'],
        'include': test_sources / 'shell/native',
        'dependencies': [],
    },
    'window-memory': {
        'sources': [test_sources / 'compositor/window-memory/window-memory-logic.cpp'],
        'include': test_sources / 'compositor/window-memory',
        'dependencies': [],
    },
    'window-state': {
        'sources': [test_sources / 'apps/common/window-state.cpp'],
        'include': test_sources / 'apps/common',
        'dependencies': [qt_widgets],
    },
    'network-ip-utils': {
        'sources': [test_sources / 'apps/settings/network-ip-utils.cpp'],
        'include': test_sources / 'apps/settings',
        'dependencies': [qt_widgets],
    },
    'system-stats': {
        'sources': [
            test_sources / 'shell/native/system-stats.cpp',
            qt.compile_moc(headers: test_sources / 'shell/native/system-stats.hpp', dependencies: qt_widgets),
        ],
        'include': test_sources / 'shell/native',
        'dependencies': [qt_widgets],
    },
    'screen-time': {
        'sources': [
            test_sources / 'shell/native/screen-time.cpp',
            qt.compile_moc(headers: test_sources / 'shell/native/screen-time.hpp', dependencies: qt_widgets),
        ],
        'include': test_sources / 'shell/native',
        'dependencies': [qt_widgets],
    },
    'feed-reader': {
        'sources': [
            test_sources / 'shell/native/feed-reader.cpp',
            qt.compile_moc(headers: test_sources / 'shell/native/feed-reader.hpp', dependencies: qt_widgets),
        ],
        'include': test_sources / 'shell/native',
        'dependencies': [qt_widgets],
    },
    'map-tile-cache': {
        'sources': [
            test_sources / 'shell/native/map-tile-cache.cpp',
            qt.compile_moc(headers: test_sources / 'shell/native/map-tile-cache.hpp', dependencies: qt_widgets),
        ],
        'include': test_sources / 'shell/native',
        'dependencies': [qt_widgets],
    },
    'oauth-common': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/common/google-token.cpp',
            test_sources / 'apps/common/microsoft-token.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'apps/common/google-token.hpp',
                    test_sources / 'apps/common/microsoft-token.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': [test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'google-account': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/settings/google-account.cpp',
            qt.compile_moc(headers: test_sources / 'apps/settings/google-account.hpp', dependencies: qt_widgets),
        ],
        'include': [test_sources / 'apps/settings', test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'microsoft-account': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/common/microsoft-token.cpp',
            test_sources / 'apps/settings/microsoft-account.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'apps/common/microsoft-token.hpp',
                    test_sources / 'apps/settings/microsoft-account.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': [test_sources / 'apps/settings', test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'google-calendar': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/common/google-token.cpp',
            test_sources / 'apps/common/microsoft-token.cpp',
            test_sources / 'shell/native/google-calendar.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'shell/native/google-calendar.hpp',
                    test_sources / 'apps/common/google-token.hpp',
                    test_sources / 'apps/common/microsoft-token.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': [test_sources / 'shell/native', test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'google-workspace': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/common/google-token.cpp',
            test_sources / 'apps/common/microsoft-token.cpp',
            test_sources / 'shell/native/google-workspace.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'shell/native/google-workspace.hpp',
                    test_sources / 'apps/common/google-token.hpp',
                    test_sources / 'apps/common/microsoft-token.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': [test_sources / 'shell/native', test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'launcher-badges': {
        'sources': [
            test_sources / 'shell/native/launcher-badges.cpp',
            qt.compile_moc(headers: test_sources / 'shell/native/launcher-badges.hpp', dependencies: qt_widgets),
        ],
        'include': test_sources / 'shell/native',
        'dependencies': [qt_widgets],
    },
    'desktop-volumes': {
        'sources': [
            test_sources / 'shell/native/desktop-volumes.cpp',
            qt.compile_moc(headers: test_sources / 'shell/native/desktop-volumes.hpp', dependencies: qt_widgets),
        ],
        'include': test_sources / 'shell/native',
        'dependencies': [qt_widgets],
    },
    'reminders-api': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/google-token.cpp',
            test_sources / 'apps/common/microsoft-token.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/reminders/reminders-api.cpp',
            test_sources / 'apps/reminders/reminders-store.cpp',
            test_sources / 'apps/reminders/reminders-alerts.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'apps/common/google-token.hpp',
                    test_sources / 'apps/common/microsoft-token.hpp',
                    test_sources / 'apps/reminders/reminders-api.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': [test_sources / 'apps/reminders', test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'contacts-api': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/google-token.cpp',
            test_sources / 'apps/common/microsoft-token.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/contacts/contacts-api.cpp',
            test_sources / 'apps/contacts/contacts-store.cpp',
            test_sources / 'apps/contacts/contacts-vcard.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'apps/common/google-token.hpp',
                    test_sources / 'apps/common/microsoft-token.hpp',
                    test_sources / 'apps/contacts/contacts-api.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': [test_sources / 'apps/contacts', test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'calendar-api': {
        'sources': [
            test_sources / 'apps/common/oauth-common.cpp',
            test_sources / 'apps/common/google-token.cpp',
            test_sources / 'apps/common/microsoft-token.cpp',
            test_sources / 'apps/common/secret-store.cpp',
            test_sources / 'apps/calendar/calendar-alerts.cpp',
            test_sources / 'apps/calendar/calendar-api.cpp',
            test_sources / 'apps/calendar/calendar-prefs.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'apps/common/google-token.hpp',
                    test_sources / 'apps/common/microsoft-token.hpp',
                    test_sources / 'apps/calendar/calendar-api.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': [test_sources / 'apps/calendar', test_sources / 'apps/common'],
        'dependencies': [qt_widgets, libsecret],
    },
    'live-calendar-icon': {
        'sources': [
            test_sources / 'shell/native/live-calendar-icon.cpp',
        ],
        'include': test_sources / 'shell/native',
        'dependencies': [qt_quick],
    },
    'news-store': {
        'sources': [
            test_sources / 'apps/news/news-store.cpp',
            qt.compile_moc(
                headers: [test_sources / 'apps/news/news-store.hpp'],
                dependencies: qt_widgets,
            ),
        ],
        'include': test_sources / 'apps/news',
        'dependencies': [qt_widgets],
    },
    'notes-store': {
        'sources': [
            test_sources / 'apps/notes/notes-store.cpp',
            test_sources / 'apps/notes/notes-keep-import.cpp',
            test_sources / 'apps/notes/notes-crypto.cpp',
            test_sources / 'apps/notes/notes-attachments.cpp',
            test_sources / 'apps/notes/notes-format.cpp',
            test_sources / 'apps/notes/notes-math.cpp',
            qt.compile_moc(
                headers: [test_sources / 'apps/notes/notes-store.hpp'],
                dependencies: qt_widgets,
            ),
        ],
        'include': test_sources / 'apps/notes',
        'dependencies': [qt_widgets, qt_notes_media, libsodium, libarchive],
    },
    'setup-state': {
        'sources': [
            test_sources / 'apps/setup/setup-state.cpp',
        ],
        'include': test_sources / 'apps/setup',
        'dependencies': [qt_widgets],
    },
    'secret-store': {
        'sources': [
            test_sources / 'apps/common/secret-store.cpp',
        ],
        'include': test_sources / 'apps/common',
        'dependencies': [qt_widgets, libsecret],
    },
    'machine': {
        'sources': [
            test_sources / 'apps/about/machine.cpp',
            qt.compile_moc(headers: test_sources / 'apps/about/machine.hpp', dependencies: qt_widgets),
        ],
        'include': test_sources / 'apps/about',
        'dependencies': [qt_widgets],
    },
    'dynamic-wallpaper': {
        'sources': [
            test_sources / 'apps/common/dynamic-wallpaper.cpp',
        ],
        'include': test_sources / 'apps/common',
        'dependencies': [qt_widgets],
    },
    'pkg-backend': {
        'sources': [
            test_sources / 'apps/common/pkg-backend.cpp',
            qt.compile_moc(
                headers: [test_sources / 'apps/common/pkg-backend.hpp'],
                dependencies: qt_widgets,
            ),
        ],
        'include': test_sources / 'apps/common',
        'dependencies': [qt_widgets],
    },
    'pkg-catalog': {
        'sources': [
            test_sources / 'apps/common/pkg-backend.cpp',
            test_sources / 'apps/common/pkg-catalog.cpp',
            qt.compile_moc(
                headers: [
                    test_sources / 'apps/common/pkg-backend.hpp',
                    test_sources / 'apps/common/pkg-catalog.hpp',
                ],
                dependencies: qt_widgets,
            ),
        ],
        'include': test_sources / 'apps/common',
        'dependencies': [qt_widgets],
    },
    'users-admin': {
        'sources': [
            test_sources / 'apps/settings/users-admin.cpp',
        ],
        'include': test_sources / 'apps/settings',
        'dependencies': [qt_widgets, meson.get_compiler('cpp').find_library('crypt')],
    },
    'settings-controls': {
        'sources': [
            test_sources / 'apps/settings/pane-parts.cpp',
            test_sources / 'apps/settings/settings-controls.cpp',
            qt.compile_moc(headers: test_sources / 'apps/settings/settings-controls.hpp', dependencies: qt_widgets),
            qt.compile_resources(name: 'test_settings_icons', sources: test_sources / 'apps/settings/icons.qrc'),
        ],
        'include': test_sources / 'apps/settings',
        'dependencies': [qt_widgets],
    },
    'calculator-engine': {
        'sources': [
            test_sources / 'apps/calculator/calculator-engine.cpp',
        ],
        'include': test_sources / 'apps/calculator',
        'dependencies': [qt_widgets],
    },
    'activity-monitor': {
        'sources': [
            test_sources / 'apps/activity-monitor/process-sampler.cpp',
        ],
        'include': test_sources / 'apps/activity-monitor',
        'dependencies': [qt_widgets],
    },
    'preview-doc': {
        'sources': [
            test_sources / 'apps/preview/preview-doc.cpp',
        ],
        'include': test_sources / 'apps/preview',
        'dependencies': [qt_widgets, qt_notes_media],
    },
}

foreach name, test_parts : tests
    test_file = 'test-' + name + '.cpp'
    executable_file = executable(
        'test-' + name,
        [test_file, test_parts['sources'], qt.compile_moc(sources: test_file, dependencies: qt_test)],
        include_directories: include_directories(test_parts['include']),
        dependencies: [qt_test, test_parts['dependencies']],
        # The shipped themes, for the theme file's test.
        cpp_args: ['-DTHEMES_DIR="' + (meson.project_source_root() / 'data' / 'themes') + '"'],
    )
    test(name, executable_file, env: {'MAVERNIX_DISABLE_SECRET_SERVICE': '1'})
endforeach

python = find_program('python3')
test(
    'session-config',
    python,
    args: [files('test_session_config.py')],
    env: {
        'SESSION_SOURCE_DIR': meson.project_source_root() / 'src' / 'session',
        'CONFIG_SOURCE_DIR': meson.project_source_root() / 'data' / 'config',
        'THEMES_SOURCE_DIR': meson.project_source_root() / 'data' / 'themes',
        'THEME_DOCS_DIR': meson.project_source_root() / 'docs' / 'themes',
        'LOOKS_SOURCE_DIR': meson.project_source_root() / 'src' / 'apps' / 'theme-installer' / 'backend' / 'looks',
    },
    timeout: 90,
)

test(
    'app-store',
    python,
    args: [files('test_app_store.py')],
    env: {'APP_STORE_BACKEND_DIR': meson.project_source_root() / 'src' / 'apps' / 'app-store' / 'backend'},
    # It starts a web server per test and takes about half a minute; meson's
    # default is 30 seconds, and the sanitizer builds are slower still.
    timeout: 180,
)
