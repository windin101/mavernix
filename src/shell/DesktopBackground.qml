// The desktop background: a fill (colour, gradient or picture) behind every
// window. On one screen it also shows the files of the Desktop folder.

import QtQuick
import Quickshell
import Quickshell.Wayland
import "widgets" as Widgets

PanelWindow {
    id: background

    required property var settings
    property var fill: settings.theme.desktop.background
    // The fill names a picture that cannot be read.
    signal pictureFailed()
    property bool showsFiles: false
    // The shell's UserChoices, which keep the order of the desktop's files and widgets.
    property var choices: null
    property var extensionHost: null
    property var screenTimeTracker: null
    property var sounds: null
    property var shellRoot: null
    property bool hasActiveWindow: false
    property bool editWidgetsMode: false
    signal editWidgetsRequested()
    signal configureWidgetRequested(string widgetId)

    WlrLayershell.layer: WlrLayer.Background
    exclusionMode: ExclusionMode.Ignore
    anchors {
        top: true
        bottom: true
        left: true
        right: true
    }

    // Always takes the keyboard on a click, files or not: the compositor then
    // leaves no window active (src/compositor/desktop-focus).
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.OnDemand
    WlrLayershell.namespace: "desktop-background"

    // Shown while a picture is still loading, or if a theme gives no fill.
    color: "black"

    Item {
        id: wallpaperHost
        anchors.fill: parent

        property var activeFill: background.fill
        property var incomingFill: null
        readonly property bool reduceMotion: background.choices?.value("window", "reduce_motion") === true

        function sameFill(a, b) {
            return JSON.stringify(a ?? null) === JSON.stringify(b ?? null)
        }

        function transitionTo(newFill) {
            if (sameFill(newFill, activeFill) && incomingFill === null) {
                return
            }
            if (sameFill(newFill, incomingFill)) {
                return
            }
            fadeAnim.stop()
            if (reduceMotion) {
                incomingFill = null
                nextWallpaper.opacity = 0
                activeFill = newFill
                return
            }
            nextWallpaper.opacity = 0
            incomingFill = newFill
            Qt.callLater(() => {
                if (wallpaperHost.sameFill(wallpaperHost.incomingFill, newFill) &&
                    nextWallpaper.ready && !nextWallpaper.failed && !fadeAnim.running) {
                    fadeAnim.start()
                }
            })
        }

        Fill {
            id: currentWallpaper
            anchors.fill: parent
            fill: wallpaperHost.activeFill
            themeDirectory: background.settings.theme_directory
            onFailedChanged: {
                if (failed) {
                    background.pictureFailed()
                }
            }
        }

        Fill {
            id: nextWallpaper
            anchors.fill: parent
            visible: wallpaperHost.incomingFill !== null
            opacity: 0
            fill: wallpaperHost.incomingFill ?? ({})
            themeDirectory: background.settings.theme_directory
            onReadyChanged: {
                if (ready && wallpaperHost.incomingFill !== null && !failed && !fadeAnim.running) {
                    fadeAnim.start()
                }
            }
            onFailedChanged: {
                if (failed && wallpaperHost.incomingFill !== null) {
                    wallpaperHost.incomingFill = null
                    nextWallpaper.opacity = 0
                    background.pictureFailed()
                }
            }
        }

        NumberAnimation {
            id: fadeAnim
            target: nextWallpaper
            property: "opacity"
            from: 0.0
            to: 1.0
            duration: 900
            easing.type: Easing.InOutQuad
            onFinished: {
                if (wallpaperHost.incomingFill !== null) {
                    wallpaperHost.activeFill = wallpaperHost.incomingFill
                    wallpaperHost.incomingFill = null
                    nextWallpaper.opacity = 0
                }
            }
        }
    }

    onFillChanged: wallpaperHost.transitionTo(fill)

    // Fallback bare-desktop right-click menu when desktop icons are hidden or on secondary screens.
    property bool fallbackMenuOpen: false
    property point fallbackMenuAt: Qt.point(0, 0)

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        enabled: !iconsLoader.active || !(iconsLoader.item?.shown ?? false)
        onPressed: mouse => {
            if (mouse.button === Qt.LeftButton) {
                if (background.shellRoot && background.shellRoot.maybeRevealFromWallpaper) {
                    background.shellRoot.maybeRevealFromWallpaper()
                }
                return
            }
            background.fallbackMenuAt = Qt.point(mouse.x, mouse.y)
            background.fallbackMenuOpen = true
        }
    }

    Loader {
        id: iconsLoader
        anchors.fill: parent
        active: background.showsFiles && background.choices !== null
        sourceComponent: DesktopIcons {
            settings: background.settings
            userChoices: background.choices
            screen: background.screen
            sounds: background.sounds
            shellRoot: background.shellRoot
            onEditWidgetsRequested: background.editWidgetsRequested()
        }
    }

    Loader {
        id: widgetsLoader
        anchors.fill: parent
        active: background.choices !== null
        sourceComponent: Widgets.DesktopWidgets {
            settings: background.settings
            userChoices: background.choices
            screen: background.screen
            wallpaperItem: wallpaperHost
            extensions: background.extensionHost
            screenTime: background.screenTimeTracker
            shell: background.shellRoot
            hasActiveWindow: background.hasActiveWindow
            editMode: background.editWidgetsMode
            onEditWidgetsRequested: background.editWidgetsRequested()
            onConfigureWidgetRequested: id => background.configureWidgetRequested(id)
        }
    }

    MenuOverlay {
        screen: background.screen
        settings: background.settings
        open: background.fallbackMenuOpen
        items: [
            { id: 1, label: "Edit Widgets…", separator: false, enabled: true,
              checkable: false, checked: false, shortcut: [], children: [] },
            { id: 2, label: "Change Background…", separator: false, enabled: true,
              checkable: false, checked: false, shortcut: [], children: [] }
        ]
        menuX: Math.max(0, Math.min(background.fallbackMenuAt.x, background.width - menuWidth))
        menuY: Math.max(0, Math.min(background.fallbackMenuAt.y, background.height - menuHeight))
        onChosen: id => {
            background.fallbackMenuOpen = false
            if (id === 1) {
                background.editWidgetsRequested()
            } else if (id === 2) {
                const cmd = background.settings.config.desktop_files?.background_command
                if (Array.isArray(cmd) && cmd.length > 0) {
                    Quickshell.execDetached(cmd)
                }
            }
        }
        onDismissed: background.fallbackMenuOpen = false
    }
}
