// The panel: a bar along one edge of the screen. Its looks come from the
// theme's [panel] table and [fonts].panel, its contents and position from
// the config's [panel] table.

import QtQuick
import Quickshell
import Quickshell.Wayland
import "ThemeValues.js" as ThemeValues

PanelWindow {
    id: panel

    // Lets the compositor tell this surface apart (to keep it still while
    // desktops slide, say).
    WlrLayershell.namespace: "desktop-panel"

    required property var settings
    property var confirmDialog: null
    property var outputVolume: null
    property var backlight: null
    // The shell's root, which items can ask to `run(action)`.
    property var shell: null
    property var extensions: null
    // The shell's UserChoices, for what the user changes from the panel; may be null.
    property var choices: null
    // A panel end's items: the config's, with extensions' items added on the
    // inner side; an item the config lists itself stays where it is.
    // Items the person hid in the settings (Dock & Menu Bar) are left out.
    readonly property var hiddenItems: choices?.value("panel", "hidden") ?? layout.hidden ?? []
    function itemsAt(end) {
        let defaults = layout[end] ?? []
        const userChosen = choices?.changed?.panel?.[end]
        if (end === "right" && !Array.isArray(userChosen) && !defaults.includes("control_center")) {
            defaults = defaults.slice()
            const clockIdx = defaults.indexOf("clock")
            if (clockIdx >= 0) {
                defaults.splice(clockIdx, 0, "control_center")
            } else {
                defaults.push("control_center")
            }
        }
        const baseList = Array.isArray(userChosen)
            ? userChosen.concat(defaults.filter(name => !userChosen.includes(name)))
            : defaults
        const listed = baseList.filter(name => !hiddenItems.includes(name))
        const added = (extensions?.panelItems(end) ?? []).filter(name => !listed.includes(name))
        return end === "right" ? added.concat(listed) : listed.concat(added)
    }

    // Subtly dim inactive monitors on multi-monitor setups (like macOS).
    readonly property bool isActiveScreen: {
        if (Quickshell.screens.length <= 1) {
            return true
        }
        const active = ToplevelManager.activeToplevel
        if (active !== null && (active.screens?.length ?? 0) > 0) {
            return active.screens.some(s => s.name === panel.screen?.name)
        }
        return panel.screen === panel.shell?.mainScreen
    }
    readonly property real foregroundOpacity: (isActiveScreen || menuShowing) ? 1.0 : 0.62
    // The native ApplicationMenu for the "menus" item; null for no menus.
    property var applicationMenu: null

    readonly property var looks: settings.theme.panel
    readonly property var font: settings.theme.fonts.panel
    readonly property var layout: settings.config.panel
    readonly property string themeDirectory: settings.theme_directory
    readonly property real menuGap: looks.menu_gap ?? 0

    // One-pixel lines along the panel's inner edge (panel.separator).
    readonly property var separatorColors: looks.separator ?? []

    // One-pixel lines along the outer edge, over the fill (panel.highlight).
    readonly property var highlightColors: looks.highlight ?? []

    readonly property bool atBottom: layout.position === "bottom"

    anchors {
        top: !panel.atBottom
        bottom: panel.atBottom
        left: true
        right: true
    }
    implicitHeight: looks.height

    color: "transparent"

    visible: keepShown.canShow
    KeepShown {
        id: keepShown
        target: panel
    }

    readonly property var panelHideLooks: (settings.theme.animation ?? ({})).panel_hide ?? ({})
    readonly property string autoHideMode: choices?.value("panel", "auto_hide") ?? layout.auto_hide ?? "never"
    readonly property bool shouldAutoHide:
        (autoHideMode === "always")
        || (autoHideMode === "fullscreen" && (ToplevelManager.activeToplevel?.fullscreen ?? false))
    property bool autoHideRevealed: false
    readonly property bool reduceMotion: choices?.value("accessibility", "reduce_motion") ?? false
    readonly property bool panelHidden: shouldAutoHide && !autoHideRevealed && !menuShowing

    exclusiveZone: shouldAutoHide ? 0 : implicitHeight

    Timer {
        id: showTimer
        interval: panel.panelHideLooks.show_delay_ms ?? 80
        onTriggered: panel.autoHideRevealed = true
    }
    Timer {
        id: hideTimer
        interval: panel.panelHideLooks.hide_delay_ms ?? 350
        onTriggered: {
            if (!panel.menuShowing) {
                panel.autoHideRevealed = false
            }
        }
    }
    HoverHandler {
        id: panelHover
        onHoveredChanged: {
            if (!panel.shouldAutoHide) return
            if (hovered) {
                hideTimer.stop()
                if (!panel.autoHideRevealed) showTimer.restart()
            } else {
                showTimer.stop()
                if (panel.autoHideRevealed && !panel.menuShowing) hideTimer.restart()
            }
        }
    }

    // Hides the panel's contents and input but keeps its reserved strip, so
    // windows do not move (for full-screen overlays such as the app grid).
    property bool concealed: false
    contentItem.y: panelHidden ? (panel.atBottom ? panel.height - 2 : -(panel.height - 2)) : 0
    Behavior on contentItem.y {
        enabled: !panel.reduceMotion
        NumberAnimation {
            duration: panel.panelHideLooks.duration_ms ?? 160
            easing.type: Easing.OutCubic
        }
    }
    contentItem.opacity: concealed ? 0 : (panelHidden ? 0.01 : 1)
    Behavior on contentItem.opacity {
        enabled: !panel.reduceMotion
        NumberAnimation {
            duration: panel.panelHideLooks.duration_ms ?? 160
            easing.type: Easing.OutCubic
        }
    }
    Region {
        id: nothing
    }
    Region {
        id: revealStrip
        x: 0
        y: panel.atBottom ? panel.height - 2 : 0
        width: panel.width
        height: 2
    }
    mask: concealed ? nothing : (panelHidden ? revealStrip : null)

    readonly property bool translucentMenuBar:
        choices?.value("panel", "translucent_menu_bar") ?? layout.translucent_menu_bar ?? false
    readonly property var glassOverride: choices?.value("appearance", "glass_opacity")
    readonly property bool hasGlassOverride: typeof glassOverride === "number" && !isNaN(glassOverride)
    readonly property real effectivePanelOpacity: {
        if (hasGlassOverride) {
            return Math.max(0, Math.min(1, glassOverride))
        }
        if (translucentMenuBar) {
            return Math.max(0, Math.min(1,
                panel.choices?.value("blur", "panel_opacity")
                ?? panel.settings.config.blur?.panel_opacity
                ?? panel.settings.theme.blur?.panel_opacity ?? 1))
        }
        return 1
    }

    Fill {
        id: background
        fill: panel.looks.background
        opacity: panel.effectivePanelOpacity
        themeDirectory: panel.themeDirectory
        anchors {
            left: parent.left
            right: parent.right
            top: panel.atBottom ? separator.bottom : parent.top
            bottom: panel.atBottom ? parent.bottom : separator.top
        }
    }

    Column {
        id: separator
        opacity: panel.effectivePanelOpacity < 0.08 ? 0 : 1
        anchors {
            left: parent.left
            right: parent.right
            top: panel.atBottom ? parent.top : undefined
            bottom: panel.atBottom ? undefined : parent.bottom
        }

        Repeater {
            // Listed from the line next to the desktop; reversed for a top panel,
            // since a column fills downwards.
            model: panel.atBottom ? panel.separatorColors
                                  : panel.separatorColors.slice().reverse()
            Rectangle {
                required property string modelData
                width: separator.width
                height: 1
                color: ThemeValues.color(modelData)
            }
        }
    }

    Column {
        id: highlight
        opacity: panel.effectivePanelOpacity < 0.08 ? 0 : 1
        anchors {
            left: parent.left
            right: parent.right
            top: panel.atBottom ? undefined : parent.top
            bottom: panel.atBottom ? parent.bottom : undefined
        }

        Repeater {
            // Listed from the screen's edge; reversed for a bottom panel.
            model: panel.atBottom ? panel.highlightColors.slice().reverse()
                                  : panel.highlightColors
            Rectangle {
                required property string modelData
                width: highlight.width
                height: 1
                color: ThemeValues.color(modelData)
            }
        }
    }

    Item {
        id: leftArea
        clip: true
        opacity: panel.foregroundOpacity
        anchors {
            left: parent.left
            leftMargin: panel.looks.edge_padding
            right: rightItems.left
            rightMargin: Math.max(12, panel.looks.item_spacing)
            top: background.top
            bottom: background.bottom
        }

        PanelItems {
            id: leftItems
            anchors {
                left: parent.left
                top: parent.top
                bottom: parent.bottom
            }
            names: panel.itemsAt("left")
            panel: panel
        }
    }

    PanelItems {
        id: rightItems
        opacity: panel.foregroundOpacity
        anchors {
            right: parent.right
            rightMargin: panel.looks.edge_padding
            top: background.top
            bottom: background.bottom
        }
        names: panel.itemsAt("right")
        panel: panel
    }

    Loader {
        active: panel.looks.shadow !== undefined && !panel.concealed
        sourceComponent: PanelShadow {
            screen: panel.screen
            forPanel: panel
        }
    }

    // --- Menus opened from titles ----------------------------------------------

    // The PanelTitle whose menu is open, or null.
    property var openTitle: null

    // The title whose menu is showing: the open one, or the last one while
    // its menu fades out. It stays lit until then, as the menu bar's titles
    // do on a Mac.
    property var shownTitle: null
    onOpenTitleChanged: {
        if (openTitle !== null) {
            shownTitle = openTitle
        }
    }
    readonly property bool menuShowing: titleMenu.visible

    // A menu belongs to the window active when it opened; close it when that changes.
    Connections {
        target: ToplevelManager
        function onActiveToplevelChanged() {
            panel.closeMenu()
        }
    }

    // Runs a config menu entry: one of the shell's actions (`action`, such as
    // "lock"), or its command, asking first if it has a `confirm` table.
    function runEntry(entry) {
        if (entry.action !== undefined) {
            panel.shell?.run(entry.action)
        } else if (confirmDialog !== null) {
            confirmDialog.run(entry)
        } else {
            Quickshell.execDetached(entry.command)
        }
    }

    function openMenu(title) {
        title.opening()
        openTitle = title
    }

    function closeMenu() {
        openTitle = null
    }

    // Registered by each PanelTitle, for moving between menus by key.
    property var titles: []
    function registerTitle(title) {
        titles = titles.concat([title])
    }
    function forgetTitle(title) {
        titles = titles.filter(other => other !== title)
    }

    // Opens the next (1) or previous (-1) title's menu, wrapping at the ends.
    function openNeighbour(direction) {
        if (openTitle === null) {
            return
        }
        // Only among titles at the same end, so the keys never wander from the
        // menus onto the status items.
        const withMenus = titles
            .filter(title => title.itemRow === openTitle.itemRow)
            .filter(title => title.visible && title.width > 0 && title.opensMenu)
            .sort((first, second) => first.mapToItem(null, 0, 0).x - second.mapToItem(null, 0, 0).x)
        const now = withMenus.indexOf(openTitle)
        if (now < 0 || withMenus.length < 2) {
            return
        }
        openMenu(withMenus[(now + direction + withMenus.length) % withMenus.length])
    }

    // A press on a title keeps the pointer until it is released, and may
    // drag on, as on a Mac: across the titles it opens theirs, and in the
    // open menu it marks the item under it, which the release chooses. A
    // press that closed a menu drags nothing. Points are in the panel
    // window's coordinates.
    function dragTo(point) {
        if (openTitle === null) {
            return
        }
        const over = titleAt(point)
        if (over !== undefined) {
            if (over !== openTitle) {
                openMenu(over)
            }
            return
        }
        const onScreen = screenPoint(point)
        titleMenu.markAt(onScreen.x, onScreen.y)
    }

    function releaseAt(point) {
        if (openTitle !== null) {
            const onScreen = screenPoint(point)
            // Outside the bar: below it, or above it for a bar at the bottom.
            if (!titleMenu.chooseAt(onScreen.x, onScreen.y) && (point.y > panel.height || point.y < 0)) {
                closeMenu(titleMenu)
            }
        }
    }

    // The title with a menu or panel whose box (as wide as its press area) holds the point.
    function titleAt(point) {
        if (point.y < 0 || point.y >= panel.height) {
            return undefined
        }
        return titles.find(title => {
            if (!title.visible || !title.opensMenu) {
                return false
            }
            if (title.itemRow === leftItems && point.x >= leftArea.x + leftArea.width) {
                return false
            }
            const local = title.mapFromItem(null, point.x, point.y)
            return local.x >= -title.boxOverhang && local.x < title.width + title.boxOverhang
        })
    }

    // From the panel window to the screen, which the menu's window covers.
    function screenPoint(point) {
        return Qt.point(point.x, panel.atBottom ? point.y + screen.height - panel.height : point.y)
    }

    function toggleMenu(title) {
        if (openTitle === title) {
            closeMenu()
        } else {
            openMenu(title)
        }
    }

    MenuOverlay {
        id: titleMenu
        ownerPanel: panel
        screen: panel.screen
        settings: panel.settings
        open: panel.openTitle !== null
        items: panel.openTitle?.menuItems ?? []
        // The shown title's, so that it stays while it fades.
        popover: panel.shownTitle?.popover ?? null

        // Hangs from the panel's inner edge, aligned with the title's box.
        menuX: panel.shownTitle ? panel.shownTitle.mapToItem(null, 0, 0).x - panel.shownTitle.boxOverhang : 0
        menuY: panel.atBottom ? screen.height - panel.height - menuHeight - panel.menuGap
                              : panel.height + panel.menuGap
        squareTop: !panel.atBottom && panel.menuGap <= 0

        // The panel stays reachable, so hovering another title switches menus.
        passX: 0
        passY: panel.atBottom ? screen.height - panel.height : 0
        passWidth: panel.width
        passHeight: panel.height

        onChosen: id => {
            const title = panel.openTitle
            panel.closeMenu()
            title.chosen(id)
        }
        onSubmenuWanted: id => panel.applicationMenu?.aboutToShow(id)
        onDismissed: panel.closeMenu()
        onSlid: (id, value) => panel.openTitle?.slid(id, value)
        onNeighbourWanted: direction => panel.openNeighbour(direction)
    }
}
