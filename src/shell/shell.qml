// The desktop shell: everything on the desktop that is not a window. Run by
// Quickshell; DESKTOP_SHELL_SETTINGS names the JSON settings file written
// by src/session/make_shell_config.py.

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Services.Mpris
import Quickshell.Wayland
import Shell.Native
import "widgets" as Widgets

ShellRoot {
    id: shell

    FileView {
        id: settingsFile
        path: Quickshell.env("DESKTOP_SHELL_SETTINGS")
        // Every component needs the settings from its first moment.
        blockLoading: true
        watchChanges: true
        onFileChanged: reload()
        onTextChanged: {
            const raw = text()
            if (!raw) return
            try {
                const parsed = JSON.parse(raw)
                if (parsed && typeof parsed === "object") {
                    shell.settings = parsed
                }
            } catch (e) {
            }
        }
    }

    property var settings: JSON.parse(settingsFile.text())


    // The screen for the panel, dock and overlays: [display] main_screen, else
    // the first one.
    readonly property var mainScreen: {
        // The settings' Display pane may change it while the shell runs.
        const wanted = userChoices.value("display", "main_screen")
        const screens = Quickshell.screens
        return screens.find(screen => screen.name === wanted) ?? screens[0] ?? null
    }

    // X11 programs, games above all, take the main screen for their own.
    MainScreen {
        name: shell.mainScreen ? shell.mainScreen.name : ""
    }

    Variants {
        model: Quickshell.screens
        DesktopBackground {
            required property var modelData
            screen: modelData
            settings: shell.settings
            fill: shell.desktopFill
            onPictureFailed: shell.unreadablePicture = shell.activePicture
            showsFiles: modelData === shell.mainScreen
            // (Not named `userChoices` there, which would shadow this id.)
            choices: userChoices
            extensionHost: extensions
            screenTimeTracker: screenTime
            sounds: sounds
            shellRoot: shell
            hasActiveWindow: activeWindow.appId !== ""
            editWidgetsMode: widgetGallery.open
            onEditWidgetsRequested: widgetGallery.open = true
            onConfigureWidgetRequested: id => widgetConfigDialog.openFor(id)
        }
    }

    IdleMonitor {
        id: screenTimeIdle
        timeout: 120
    }

    ScreenTime {
        id: screenTime
        currentAppId: activeWindow.appId
        paused: lockScreen.locked || screenTimeIdle.isIdle
    }

    GoogleCalendar {
        id: googleCalendar
    }
    readonly property var calendarService: googleCalendar

    GoogleWorkspace {
        id: googleWorkspace
    }
    readonly property var googleService: googleWorkspace

    Widgets.WidgetGallery {
        id: widgetGallery
        screen: shell.mainScreen
        settings: shell.settings
        choices: userChoices
        extensionHost: extensions
        screenTimeTracker: screenTime
        shellRoot: shell
    }

    Widgets.WidgetConfigDialog {
        id: widgetConfigDialog
        screen: shell.mainScreen
        settings: shell.settings
        choices: userChoices
        workspaceService: googleWorkspace
    }

    // Dynamic wallpaper coordinate resolution: explicit dynamic_latitude/longitude
    // first, else the first configured Weather widget, else NaN (clock fallback).
    readonly property var dynamicCoords: {
        const manLat = Number(userChoices.value("desktop", "dynamic_latitude"))
        const manLon = Number(userChoices.value("desktop", "dynamic_longitude"))
        if (userChoices.value("desktop", "dynamic_latitude") !== undefined &&
            userChoices.value("desktop", "dynamic_longitude") !== undefined &&
            isFinite(manLat) && isFinite(manLon) &&
            manLat >= -90 && manLat <= 90 && manLon >= -180 && manLon <= 180) {
            return { lat: manLat, lon: manLon }
        }
        const widgets = userChoices.value("desktop_widgets", "items")
        if (Array.isArray(widgets)) {
            for (const entry of widgets) {
                if (entry?.type !== "weather") {
                    continue
                }
                const cfg = entry.config ?? ({})
                const lat = Number(cfg.latitude)
                const lon = Number(cfg.longitude)
                if (cfg.latitude !== undefined && cfg.longitude !== undefined &&
                    isFinite(lat) && isFinite(lon) &&
                    lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180) {
                    return { lat: lat, lon: lon }
                }
            }
        }
        return { lat: NaN, lon: NaN }
    }

    DynamicWallpaper {
        id: dynamicWallpaper
        source: userChoices.value("desktop", "dynamic_source") ?? ""
        mode: userChoices.value("desktop", "dynamic_mode") ?? "dynamic"
        latitude: shell.dynamicCoords.lat
        longitude: shell.dynamicCoords.lon
        onCurrentImageChanged: {
            if (active && currentImage !== "" && currentImage !== shell.chosenPicture) {
                dynamicSyncTimer.restart()
            }
        }
    }

    Timer {
        id: dynamicSyncTimer
        interval: 500
        repeat: false
        onTriggered: {
            if (dynamicWallpaper.active && dynamicWallpaper.currentImage !== "" &&
                dynamicWallpaper.currentImage !== shell.chosenPicture) {
                userChoices.set("desktop", "picture", dynamicWallpaper.currentImage)
                Quickshell.execDetached(["mavernix-sync-greeter"])
            }
        }
    }

    // [desktop] picture: a full path, or a path inside the theme; empty for the
    // theme's background.
    readonly property string chosenPicture: userChoices.value("desktop", "picture") ?? ""
    readonly property string activePicture: (dynamicWallpaper.active && dynamicWallpaper.currentImage !== "")
        ? dynamicWallpaper.currentImage
        : chosenPicture
    // The desktop's name in the panel while no window is active; Settings,
    // Desktop changes it while the session runs.
    readonly property string desktopName: userChoices.value("desktop_menus", "name") ?? ""
    // A chosen picture that failed to load; the theme's background is shown.
    property string unreadablePicture: ""
    readonly property var desktopFill: {
        if (activePicture === "" || activePicture === unreadablePicture) {
            return settings.theme.desktop.background
        }
        return { image: activePicture, fit: "cover" }
    }

    // Global menus. The registrar's name must be owned before applications
    // start, or they keep their menu bars in their windows.
    MenuRegistrar {}

    ActiveWindow {
        id: activeWindow
    }

    ApplicationMenu {
        id: applicationMenu
        service: activeWindow.menuService
        path: activeWindow.menuPath
    }

    ConfirmDialog {
        screen: shell.mainScreen
        id: confirmDialog
        settings: shell.settings
        onRequestChanged: {
            if (request !== null) {
                sounds.play("dialog-question")
            }
        }
    }

    ConfirmDialog {
        screen: shell.mainScreen
        id: authDialog
        settings: shell.settings
        onRequestChanged: {
            if (request !== null) {
                sounds.play("dialog-question")
            }
        }
    }

    ForceQuitDialog {
        screen: shell.mainScreen
        id: forceQuitDialog
        settings: shell.settings
        choices: userChoices
    }

    Banners {
        id: banners
        screen: shell.mainScreen
        settings: shell.settings
        choices: userChoices
        sounds: sounds
        onMinimizedWindowWanted: window => dock.bringBack(window)
    }

    readonly property bool searchOpen: searchBox.open

    WindowOverview {
        id: windowOverview
        screen: shell.mainScreen
        settings: shell.settings
        desktopFill: shell.desktopFill
        userChoices: userChoices
    }

    ProgramSwitcher {
        id: programSwitcher
        screen: shell.mainScreen
        settings: shell.settings
        choices: userChoices
        shell: shell
        onMinimizedChosen: window => dock.bringBack(window)
    }

    Search {
        id: searchBox
        screen: shell.mainScreen
        settings: shell.settings
        choices: userChoices
        shell: shell
        clipboardHistory: clipboardHistory
    }

    ClipboardHistory {
        id: clipboardHistory
    }

    NotificationList {
        id: notificationList
        screen: shell.mainScreen
        settings: shell.settings
        banners: banners
        choices: userChoices
        shellRoot: shell
        extensionHost: extensions
        screenTimeTracker: screenTime
    }

    UserChoices {
        id: userChoices
        settings: shell.settings
    }

    Extensions {
        id: extensions
        settings: shell.settings
        userChoices: userChoices
        shell: shell
        screen: shell.mainScreen
    }

    Sounds {
        id: sounds
        settings: shell.settings
        choices: userChoices
    }

    OutputVolume {
        id: outputVolume
        sounds: sounds
        playsFeedback: userChoices.value("sounds", "volume_feedback") ?? true
        onChangedHere: volumeDisplay.show()
    }

    Backlight {
        id: backlight
        onChanged: level => volumeDisplay.showBrightness(level)
    }

    VolumeDisplay {
        id: volumeDisplay
        screen: shell.mainScreen
        settings: shell.settings
        outputVolume: outputVolume
    }

    Variants {
        id: panelHost
        readonly property var hostShell: shell
        readonly property var hostApplicationMenu: applicationMenu
        readonly property var hostConfirmDialog: confirmDialog
        readonly property var hostOutputVolume: outputVolume
        readonly property var hostBacklight: backlight
        readonly property var hostExtensions: extensions
        readonly property var hostUserChoices: userChoices
        model: Quickshell.screens
        Panel {
            required property var modelData
            screen: modelData
            settings: panelHost.hostShell.settings
            applicationMenu: panelHost.hostApplicationMenu
            confirmDialog: panelHost.hostConfirmDialog
            outputVolume: panelHost.hostOutputVolume
            backlight: panelHost.hostBacklight
            shell: panelHost.hostShell
            extensions: panelHost.hostExtensions
            choices: panelHost.hostUserChoices
            // Out of sight while a full-screen overlay covers the screen.
            concealed: appGrid.open || windowOverview.showing
        }
    }

    AppGrid {
        screen: shell.mainScreen
        id: appGrid
        settings: shell.settings
        choices: userChoices
        desktopFill: shell.desktopFill
        onDragMoved: (entry, iconSource, screenX, screenY) =>
            dock.dragFromOutside(entry.id, iconSource, screenX, screenY)
        onDragEnded: dock.endDrag()
        onDragGivenUp: dock.giveUpDrag()
        dock: dock
    }

    LockScreen {
        id: lockScreen
        settings: shell.settings
        choices: userChoices
        desktopFill: shell.desktopFill
    }

    ScreenSaver {
        id: screenSaver
        settings: shell.settings
        choices: userChoices
        desktopFill: shell.desktopFill
    }

    ScreenshotToolbar {
        id: screenshotToolbar
        screen: shell.mainScreen
        settings: shell.settings
        choices: userChoices
        sounds: sounds
        screenFlash: screenFlash
        activeWindow: activeWindow
    }

    Variants {
        model: Quickshell.screens
        NightShiftOverlay {
            required property var modelData
            screen: modelData
            choices: userChoices
        }
    }

    Idle {
        choices: userChoices
        lockScreen: lockScreen
        screenSaver: screenSaver
    }

    ThemeSchedule {
        settings: shell.settings
        choices: userChoices
        banners: banners
        coords: shell.dynamicCoords
    }

    Authentication {
        settings: shell.settings
        dialog: authDialog
    }

    BluetoothPairing {
        settings: shell.settings
        dialog: confirmDialog
    }

    // For menus that offer to empty it.
    readonly property bool trashIsEmpty: dock.trashIsEmpty
    readonly property bool doNotDisturbActive: banners.doNotDisturbActive
    readonly property int tileMarginPx:
        (userChoices.value("window", "tile_margins") ?? settings.config.window?.tile_margins ?? false)
        ? Math.max(0, Math.round(userChoices.value("window", "tile_margin_px") ?? settings.config.window?.tile_margin_px ?? 8))
        : 0

    function toggleDoNotDisturb() {
        if (banners.doNotDisturbActive) {
            userChoices.set("notifications", "focus_mode", "")
            userChoices.set("notifications", "do_not_disturb", false)
        } else {
            userChoices.set("notifications", "do_not_disturb", true)
        }
    }

    function tileWindow(preset) {
        activeWindow.tile(preset, tileMarginPx)
    }

    // [sounds] volume_step, a share of the full loudness.
    readonly property real volumeStep: (settings.config.sounds ?? ({})).volume_step ?? 0.05

    // The pointer is on its way to asking for `action`: what takes a moment
    // to build is built now.
    function prepare(action) {
        if (action === "app_grid") {
            appGrid.warmUp()
        }
    }

    function run(action) {
        if (action === "app_grid") {
            appGrid.toggle()
        } else if (action === "volume_up") {
            outputVolume.changeBy(volumeStep)
        } else if (action === "volume_down") {
            outputVolume.changeBy(-volumeStep)
        } else if (action === "volume_mute") {
            outputVolume.toggleMute()
        } else if (action === "brightness_up") {
            backlight.changeBy(1 / 16)
        } else if (action === "brightness_down") {
            backlight.changeBy(-1 / 16)
        } else if (action === "media_play_pause" || action === "media_next" || action === "media_previous") {
            controlMedia(action)
        } else if (action === "lock") {
            screenSaver.stop()
            lockScreen.lock()
        } else if (action === "screensaver") {
            screenSaver.start()
        } else if (action === "screenshot_toolbar") {
            screenshotToolbar.openToolbar()
        } else if (action === "screenshot_full") {
            screenshotToolbar.captureFullNow()
        } else if (action === "screenshot_selection") {
            screenshotToolbar.captureSelectionNow()
        } else if (action === "notification_list") {
            notificationList.toggle()
        } else if (action === "search") {
            searchBox.toggle()
        } else if (action === "quick_note") {
            Quickshell.execDetached(["mavernix-notes", "--quick-note"])
        } else if (action === "window_overview") {
            windowOverview.toggle()
        } else if (action === "app_expose") {
            windowOverview.toggleApp("")
        } else if (action === "switch_program") {
            programSwitcher.step(1)
        } else if (action === "switch_program_back") {
            programSwitcher.step(-1)
        } else if (action === "switch_window") {
            switchAppWindow()
        } else if (action === "empty_trash") {
            dock.emptyTrash()
        } else if (action === "quit_app") {
            quitActiveApp()
        } else if (action === "hide_app") {
            hideActiveApp()
        } else if (action === "hide_others") {
            hideOtherApps()
        } else if (action === "show_all_apps") {
            showAllApps()
        } else if (action === "show_desktop") {
            toggleRevealDesktop()
        } else if (action === "force_quit") {
            forceQuitDialog.showDialog()
        } else if (action === "center_window") {
            tileWindow("center")
        } else if (action === "tile_left") {
            tileWindow("left")
        } else if (action === "tile_right") {
            tileWindow("right")
        } else if (action === "tile_top") {
            tileWindow("top")
        } else if (action === "tile_bottom") {
            tileWindow("bottom")
        } else if (action === "tile_top_left") {
            tileWindow("top_left")
        } else if (action === "tile_top_right") {
            tileWindow("top_right")
        } else if (action === "tile_bottom_left") {
            tileWindow("bottom_left")
        } else if (action === "tile_bottom_right") {
            tileWindow("bottom_right")
        } else if (action === "fill_window") {
            tileWindow("fill")
        } else if (action === "restore_window") {
            tileWindow("restore")
        } else if (action === "edit_widgets") {
            widgetGallery.open = !widgetGallery.open
        } else if (action === "desktop_view_options") {
            shell.desktopViewOptionsOpen = !shell.desktopViewOptionsOpen
        } else {
            console.warn("shell: the config asks for an action the shell does not have:", action,
                         "- known: app_grid, volume_up, volume_down, volume_mute, brightness_up, brightness_down,",
                         "media_play_pause, media_next, media_previous, lock, notification_list, search,",
                         "window_overview, app_expose, switch_program, switch_program_back, empty_trash, quit_app, force_quit, center_window, edit_widgets, quick_note")
        }
    }

    function showAppExpose(appId) {
        windowOverview.toggleApp(appId)
    }

    function controlMedia(action) {
        const players = Mpris.players.values
        const player = players.find(p => p.isPlaying)
            ?? players.find(p => p.canControl)
            ?? players[0]
            ?? null
        if (player === null) {
            return
        }
        if (action === "media_play_pause" && player.canTogglePlaying) {
            player.togglePlaying()
        } else if (action === "media_next" && player.canGoNext) {
            player.next()
        } else if (action === "media_previous" && player.canGoPrevious) {
            player.previous()
        }
    }

    // --- True macOS Hide state & same-app window cycling ------------------------

    property var hiddenWindows: []
    property var revealedHiddenWindows: []
    property bool desktopViewOptionsOpen: false
    readonly property bool desktopRevealed: revealedHiddenWindows.length > 0

    function toggleRevealDesktop() {
        const live = ToplevelManager.toplevels.values
        if (revealedHiddenWindows.length > 0) {
            for (const w of revealedHiddenWindows) {
                if (live.includes(w)) w.minimized = false
            }
            revealedHiddenWindows = []
            return
        }
        const toHide = live.filter(w => !w.minimized && !w.fullscreen)
        if (toHide.length === 0) return
        revealedHiddenWindows = toHide
        for (const w of toHide) w.minimized = true
    }

    function maybeRevealFromWallpaper() {
        const mode = String(userChoices.value("desktop", "click_wallpaper_reveal") ?? "stage_manager").toLowerCase()
        const stageOn = userChoices.value("stage_manager", "enabled") === true
        if (mode === "always" || (mode === "stage_manager" && stageOn)) {
            toggleRevealDesktop()
        }
    }

    Connections {
        target: ToplevelManager
        function onActiveToplevelChanged() {
            if (ToplevelManager.activeToplevel !== null && shell.revealedHiddenWindows.length > 0) {
                shell.revealedHiddenWindows = []
            }
        }
    }

    function pruneHiddenWindows() {
        const live = ToplevelManager.toplevels.values
        const kept = hiddenWindows.filter(w => live.includes(w) && w.minimized)
        if (kept.length !== hiddenWindows.length) {
            hiddenWindows = kept
        }
    }

    function isWindowHidden(w) {
        return hiddenWindows.includes(w)
    }

    function hasHiddenWindowsForApp(appId) {
        if (!appId) return false
        const live = ToplevelManager.toplevels.values
        return hiddenWindows.some(w => live.includes(w) && w.minimized && w.appId === appId)
    }

    function hideApp(appId) {
        const active = ToplevelManager.activeToplevel
        const next = hiddenWindows.slice()
        for (const w of ToplevelManager.toplevels.values) {
            const match = (appId !== "" && w.appId === appId) || (appId === "" && w === active)
            if (match && !w.minimized) {
                if (!next.includes(w)) {
                    next.push(w)
                }
                w.minimized = true
            }
        }
        hiddenWindows = next
    }

    function hideActiveApp() {
        const active = ToplevelManager.activeToplevel
        if (active === null) return
        hideApp(active.appId ?? "")
    }

    function hideOtherApps() {
        const active = ToplevelManager.activeToplevel
        if (active === null) return
        const keepId = active.appId ?? ""
        const next = hiddenWindows.slice()
        for (const w of ToplevelManager.toplevels.values) {
            const same = (keepId !== "" && w.appId === keepId) || w === active
            if (!same && !w.minimized) {
                if (!next.includes(w)) {
                    next.push(w)
                }
                w.minimized = true
            }
        }
        hiddenWindows = next
    }

    function unhideApp(appId) {
        if (!appId) return false
        const live = ToplevelManager.toplevels.values
        const toRestore = hiddenWindows.filter(w => live.includes(w) && w.appId === appId)
        if (toRestore.length === 0) return false
        hiddenWindows = hiddenWindows.filter(w => !toRestore.includes(w))
        for (const w of toRestore) {
            w.minimized = false
        }
        toRestore[toRestore.length - 1].activate()
        return true
    }

    function showAllApps() {
        hiddenWindows = []
        for (const w of ToplevelManager.toplevels.values) {
            if (w.minimized) {
                w.minimized = false
            }
        }
    }

    function switchAppWindow() {
        const active = ToplevelManager.activeToplevel
        if (active === null) return
        const appId = active.appId ?? ""
        if (appId === "") return
        const sameApp = ToplevelManager.toplevels.values.filter(w => w.appId === appId && !w.minimized)
        if (sameApp.length <= 1) return
        const idx = sameApp.indexOf(active)
        const next = sameApp[(idx + 1) % sameApp.length]
        next.activate()
    }

    // Asks every window of the active window's program to close; the
    // program may still ask about unsaved work.
    function quitActiveApp() {
        const active = ToplevelManager.activeToplevel
        if (!active) {
            return
        }
        for (const window of ToplevelManager.toplevels.values) {
            if (window !== active && window.appId !== "" && window.appId === active.appId) {
                window.close()
            }
        }
        active.close()
    }

    // The compositor's key bindings run `qs ipc call shell run ACTION`.
    IpcHandler {
        target: "shell"
        function run(action: string): void {
            shell.run(action)
        }
    }

    // `mavernix-sound EVENT` runs `qs ipc call sounds play EVENT`.
    IpcHandler {
        target: "sounds"
        function play(event: string): void {
            sounds.play(event)
            // Screenshots may also flash the screen ([screenshot] flash).
            if (event === "screen-capture" && (userChoices.value("screenshot", "flash") ?? false)) {
                screenFlash.flash()
            }
        }
    }

    ScreenFlash {
        id: screenFlash
        screen: shell.mainScreen
        settings: shell.settings
    }

    HotCorners {
        screen: shell.mainScreen
        shell: shell
        choices: userChoices
        settings: shell.settings
    }

    Component.onCompleted: {
        // Off unless [session] reload_shell_on_change: an update changes these
        // files under a running desktop, which should keep going until next login.
        Quickshell.watchFiles = (settings.config.session ?? ({})).reload_shell_on_change ?? false

        sounds.play("desktop-login")
    }

    Dock {
        id: dock
        screen: shell.mainScreen
        settings: shell.settings
        shell: shell
        choices: userChoices
        sounds: sounds
        confirmDialog: confirmDialog
        bannerSource: banners
        workspaceService: googleWorkspace
        // In front of overlays that reach down behind it.
        raised: appGrid.open || notificationList.showing || windowOverview.showing
    }

    SideDock {
        id: sideDock
        screen: shell.mainScreen
        settings: shell.settings
        shell: shell
        choices: userChoices
        confirmDialog: confirmDialog
        bottomDock: dock
        raised: appGrid.open || notificationList.showing || windowOverview.showing
    }

    StageManager {
        id: stageManager
        screen: shell.mainScreen
        settings: shell.settings
        choices: userChoices
        hiddenByOverlay: appGrid.open || windowOverview.showing || lockScreen.locked
    }
}
