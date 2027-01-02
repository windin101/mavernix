// A row of panel items, built from a list of names in the config:
//   "logo", "app_name", "menus", "clock", or the name of a status item file
//   NAME.qml from panel.item_folders, an extension or status/
//   (docs/panel-items.md). Unknown names are shown in brackets so that a
//   typo in the config is visible.

import QtQuick
import Quickshell
import Quickshell.Wayland
import Shell.Native
import "ApplicationEntry.js" as ApplicationEntry
import "ApplicationName.js" as ApplicationName
import "StartProgram.js" as StartProgram
import "ThemeValues.js" as ThemeValues

Row {
    id: row

    required property var names
    required property var panel

    spacing: panel.looks.item_spacing

    // Status items stand at their own spacing (panel.status.spacing). The row
    // adds its usual spacing after every item, so each is resized by the
    // difference, except the last, whose picture must end where the row ends.
    readonly property real statusSpacing: (panel.looks.status ?? ({})).spacing ?? spacing
    readonly property int lastShownIndex: {
        for (let index = items.count - 1; index >= 0; index--) {
            const loader = items.itemAt(index)
            if (loader !== null && loader.visible) {
                return index
            }
        }
        return -1
    }
    function statusGapAdjustment(index) {
        return index === lastShownIndex ? 0 : statusSpacing - spacing
    }

    // The active window's desktop entry, or null.
    readonly property var activeEntry: {
        const window = ToplevelManager.activeToplevel
        return window !== null ? ApplicationEntry.of(DesktopEntries, window.appId) : null
    }

    // The active window's application name, from its desktop entry if any.
    readonly property string activeApplicationName: {
        if (showsDesktopMenus) {
            return panel.shell?.desktopName ?? desktopMenus.name ?? ""
        }
        const window = ToplevelManager.activeToplevel
        if (window === null) {
            return ""
        }
        return ApplicationName.of(activeEntry, panel.choices) ?? window.appId
    }

    // While no window is active, the panel shows the desktop's own menus, from
    // the config's [desktop_menus] (docs/configuration.md). An entry runs a
    // command, asking first if it has a `confirm` table, or one of the shell's
    // actions (shell.qml, run()); one with neither is shown disabled.
    readonly property var desktopMenus: panel.settings.config.desktop_menus ?? null
    readonly property bool showsDesktopMenus:
        desktopMenus !== null && ToplevelManager.activeToplevel === null

    // Entry ids start at a multiple of this per menu, so an id tells its menu.
    readonly property int entriesPerMenu: 1000

    readonly property var desktopMenuItems: {
        if (desktopMenus === null) {
            return []
        }
        return (desktopMenus.menus ?? []).map((menu, menuNumber) => ({
            id: (menuNumber + 1) * entriesPerMenu,
            label: menu.title ?? "",
            enabled: true, separator: false, checkable: false, checked: false, shortcut: [],
            children: (menu.entries ?? []).map((entry, entryNumber) => ({
                id: (menuNumber + 1) * entriesPerMenu + entryNumber + 1,
                label: entry.label ?? "",
                // Emptying an empty wastebasket is greyed, as there is nothing to do.
                enabled: (entry.command !== undefined || entry.action !== undefined)
                         && !(entry.action === "empty_trash" && (panel.shell?.trashIsEmpty ?? false)),
                separator: entry.separator ?? false,
                checkable: false, checked: false, shortcut: [], children: []
            }))
        }))
    }

    function runDesktopEntry(id) {
        const menu = (desktopMenus.menus ?? [])[Math.floor(id / entriesPerMenu) - 1]
        const entry = (menu?.entries ?? [])[id % entriesPerMenu - 1]
        if (entry?.action !== undefined) {
            panel.shell?.run(entry.action)
        } else if (entry?.command !== undefined) {
            // Commands do not pass through a shell, so "~" is expanded here.
            const home = Quickshell.env("HOME")
            const command = entry.command.map(word => word.startsWith("~") ? home + word.substring(1) : word)
            panel.runEntry({ command: command, confirm: entry.confirm })
        }
    }

    function chooseMenuEntry(id) {
        if (showsDesktopMenus) {
            runDesktopEntry(id)
        } else {
            panel.applicationMenu.activate(id)
        }
    }
    function menuAboutToShow(id) {
        if (!showsDesktopMenus) {
            panel.applicationMenu.aboutToShow(id)
        }
    }

    // If the first menu is titled like the application, it is the app's own
    // menu: its entries go under the app name title, and the row starts after it.
    // An app renamed by the user still titles it with its own name.
    // The desktop's first menu is always its own, whatever it is called, so
    // that renaming the desktop (Settings, Desktop) keeps it under the name.
    readonly property var applicationMenus:
        showsDesktopMenus ? desktopMenuItems : (panel.applicationMenu?.items ?? [])
    readonly property var ownMenu: {
        if (applicationMenus.length === 0 || activeApplicationName === "") {
            return null
        }
        const label = applicationMenus[0].label
        if (showsDesktopMenus || label === activeApplicationName || label === activeEntry?.name) {
            return applicationMenus[0]
        }
        return null
    }
    readonly property int firstOrdinaryMenu: ownMenu !== null ? 1 : 0

    function activeAppWindows() {
        const active = ToplevelManager.activeToplevel
        if (active === null) {
            return []
        }
        if ((active.appId ?? "") === "") {
            return [active]
        }
        return ToplevelManager.toplevels.values.filter(w => w.appId === active.appId)
    }

    function hideActiveApp() {
        if (row.panel.shell?.hideActiveApp !== undefined) {
            row.panel.shell.hideActiveApp()
            return
        }
        for (const w of activeAppWindows()) {
            if (!w.minimized) {
                w.minimized = true
            }
        }
    }

    function hideOtherApps() {
        if (row.panel.shell?.hideOtherApps !== undefined) {
            row.panel.shell.hideOtherApps()
            return
        }
        const own = activeAppWindows()
        for (const w of ToplevelManager.toplevels.values) {
            if (!own.includes(w) && !w.minimized) {
                w.minimized = true
            }
        }
    }

    function showAllApps() {
        if (row.panel.shell?.showAllApps !== undefined) {
            row.panel.shell.showAllApps()
            return
        }
        for (const w of ToplevelManager.toplevels.values) {
            if (w.minimized) {
                w.minimized = false
            }
        }
    }

    function moveAndResizeSubmenu(active) {
        return {
            id: -29, label: "Move & Resize",
            enabled: active !== null,
            separator: false, checkable: false, checked: false,
            hasSubmenu: true, shortcut: [],
            children: [
                { id: -1, label: "Halves", enabled: false, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -30, label: "Left", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -31, label: "Right", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -32, label: "Top", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -33, label: "Bottom", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -1, label: "Quarters", enabled: false, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -34, label: "Top Left", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -35, label: "Top Right", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -36, label: "Bottom Left", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -37, label: "Bottom Right", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -38, label: "Fill", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -39, label: "Center", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
                { id: -40, label: "Return to Previous Size", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] }
            ]
        }
    }

    function handleSyntheticAction(id, listedWindows) {
        const active = ToplevelManager.activeToplevel
        if (id === -10) {
            row.hideActiveApp()
            return true
        }
        if (id === -11) {
            row.hideOtherApps()
            return true
        }
        if (id === -12) {
            row.showAllApps()
            return true
        }
        if (id === 0) {
            if (row.panel.choices?.value("window", "quit_closes_app") ?? false) {
                row.panel.shell?.quitActiveApp()
            } else {
                active?.close()
            }
            return true
        }
        const tileMap = {
            "-30": "left", "-31": "right", "-32": "top", "-33": "bottom",
            "-34": "top_left", "-35": "top_right", "-36": "bottom_left", "-37": "bottom_right",
            "-38": "fill", "-39": "center", "-40": "restore"
        }
        if (tileMap[String(id)] !== undefined) {
            row.panel.shell?.tileWindow(tileMap[String(id)])
            return true
        }
        if (id === -20) {
            if (active !== null) active.minimized = true
            return true
        }
        if (id === -21) {
            if (active !== null) active.maximized = !active.maximized
            return true
        }
        if (id === -22) {
            if (active !== null) active.fullscreen = !active.fullscreen
            return true
        }
        if (id === -25) {
            const wins = listedWindows ?? row.activeAppWindows()
            for (const w of wins) {
                if (w !== active) {
                    w.minimized = false
                    w.activate()
                }
            }
            if (active !== null) {
                active.minimized = false
                active.activate()
            }
            return true
        }
        if (id <= -1000 && listedWindows !== undefined) {
            const target = listedWindows[-1000 - id]
            if (target !== undefined) {
                target.minimized = false
                target.activate()
            }
            return true
        }
        return false
    }

    readonly property string clockFormat:
        panel.choices?.value("panel", "clock_format") ?? panel.layout.clock_format ?? "hh:mm"
    SystemClock {
        id: clock
        // Ticks each second only for a format that shows seconds ("ss",
        // "s"; text in quotes aside).
        precision: /s/.test(row.clockFormat.replace(/'[^']*'/g, "")) ? SystemClock.Seconds
                                                                     : SystemClock.Minutes
    }

    Repeater {
        id: items
        model: row.names

        Loader {
            required property string modelData
            required property int index
            property int itemIndex: index
            anchors.verticalCenter: parent.verticalCenter
            visible: item === null || (item.shown ?? true)

            sourceComponent: {
                switch (modelData) {
                case "logo": return logoItem
                case "app_name": return appNameItem
                case "menus": return menusItem
                case "clock": return clockItem
                default: return statusItemHolder
                }
            }

            property string itemName: modelData
        }
    }

    component PanelText: Text {
        color: ThemeValues.color(row.panel.looks.text_color)
        font.family: row.panel.font.family
        font.pixelSize: row.panel.font.size
        verticalAlignment: Text.AlignVCenter
    }

    Component {
        id: logoItem
        Item {
            visible: row.panel.looks.logo !== undefined

            // panel.logo_spacing: another gap after the logo, since logo pictures often
            // carry margins; the item is resized by the difference.
            readonly property real gapAdjustment:
                (row.panel.looks.logo_spacing ?? row.spacing) - row.spacing
            width: logoTitle.width + gapAdjustment
            height: row.height

            // Entries from panel.logo_menu; without any, the logo is only a picture.
            readonly property var entries: row.panel.layout.logo_menu ?? []
            readonly property var dockWords: row.panel.settings.config.dock?.words ?? ({})
            readonly property var panelWords: row.panel.layout.logo_words ?? ({})
            readonly property string userLabel:
                row.panel.settings.user?.full_name || row.panel.settings.user?.name || ""

            IconSource {
                id: logoIcons
                choices: row.panel.choices
            }

            RecentItems {
                id: recentItems
            }

            property var recentAppIds: []
            function noteRecentWindow(window) {
                if (window === null || (window.appId ?? "") === "") {
                    return
                }
                const entry = ApplicationEntry.of(DesktopEntries, window.appId)
                if (entry === null) {
                    return
                }
                recentAppIds = [entry.id].concat(recentAppIds.filter(id => id !== entry.id)).slice(0, 10)
            }
            Component.onCompleted: {
                for (const window of ToplevelManager.toplevels.values) {
                    noteRecentWindow(window)
                }
            }
            Connections {
                target: ToplevelManager
                function onActiveToplevelChanged() {
                    logoBox.noteRecentWindow(ToplevelManager.activeToplevel)
                }
            }
            id: logoBox

            function formatLabel(text) {
                return (text ?? "").replace("{user}", userLabel)
            }

            function formattedEntry(entry) {
                if (entry.confirm === undefined) {
                    return entry
                }
                const confirm = Object.assign({}, entry.confirm, {
                    title: formatLabel(entry.confirm.title),
                    text: formatLabel(entry.confirm.text)
                })
                return Object.assign({}, entry, { confirm: confirm })
            }

            function menuRow(id, label, opts) {
                const o = opts ?? ({})
                return {
                    id: id,
                    label: label,
                    icon: o.icon ?? "",
                    enabled: o.enabled ?? true,
                    separator: o.separator ?? false,
                    checkable: o.checkable ?? false,
                    checked: o.checked ?? false,
                    shortcut: o.shortcut ?? [],
                    children: o.children ?? []
                }
            }

            function dockSubmenu() {
                const choices = row.panel.choices
                const autohide = choices?.value("dock", "autohide") ?? false
                const magnification = choices?.value("dock", "magnification") ?? false
                // The same default as the dock's (Dock.qml, minimizeIntoAppIcon).
                const minIntoIcon = choices?.value("dock", "minimize_into_app_icon")
                    ?? (row.panel.settings.config.dock?.minimize_into_app_icon ?? false)
                return [
                    menuRow(1000, autohide
                        ? (panelWords.dock_hiding_off ?? "Turn Hiding Off")
                        : (panelWords.dock_hiding_on ?? "Turn Hiding On")),
                    menuRow(1001, magnification
                        ? (dockWords.magnification_off ?? "Turn Magnification Off")
                        : (dockWords.magnification_on ?? "Turn Magnification On")),
                    menuRow(-1, "", { separator: true }),
                    menuRow(1002, dockWords.minimize_into_app_icon ?? "Minimize Windows into Application Icon", {
                        checkable: true,
                        checked: minIntoIcon
                    }),
                    menuRow(-1, "", { separator: true }),
                    menuRow(1003, dockWords.settings ?? "Dock Preferences…"),
                ]
            }

            property var listedRecentApps: []
            property var listedRecentDocs: []
            function recentSubmenu() {
                const apps = []
                for (const appId of recentAppIds) {
                    const desktopEntry = DesktopEntries.applications.values.find(c => c.id === appId)
                    if (desktopEntry !== undefined) {
                        apps.push(desktopEntry)
                    }
                }
                listedRecentApps = apps
                listedRecentDocs = recentItems.documents

                const items = [menuRow(-1, panelWords.recent_apps ?? "Applications", { enabled: false })]
                if (apps.length === 0) {
                    items.push(menuRow(-1, panelWords.recent_none_apps ?? "None", { enabled: false }))
                } else {
                    apps.forEach((app, i) => items.push(menuRow(2000 + i,
                        ApplicationName.of(app, row.panel.choices), { icon: logoIcons.forEntry(app) })))
                }
                items.push(menuRow(-1, "", { separator: true }))
                items.push(menuRow(-1, panelWords.recent_docs ?? "Documents", { enabled: false }))
                if (listedRecentDocs.length === 0) {
                    items.push(menuRow(-1, panelWords.recent_none_docs ?? "None", { enabled: false }))
                } else {
                    listedRecentDocs.forEach((doc, i) => items.push(menuRow(2100 + i,
                        doc.name, { icon: logoIcons.path(doc.icon, doc.genericIcon) })))
                }
                items.push(menuRow(-1, "", { separator: true }))
                items.push(menuRow(2200, panelWords.recent_clear ?? "Clear Menu", {
                    enabled: apps.length > 0 || listedRecentDocs.length > 0
                }))
                return items
            }

            PanelTitle {
                id: logoTitle
                panel: row.panel
                itemRow: row
                enabled: parent.entries.length > 0
                picture: row.panel.looks.logo ?? ""
                openPicture: row.panel.looks.logo_highlighted ?? ""
                boxOverhang: row.panel.looks.logo_highlight_overhang ?? row.spacing / 2

                // Entries are built when the menu opens so Dock toggles and Recent Items stay current.
                function rebuildMenu() {
                    menuItems = logoBox.entries.map((entry, index) => {
                        let children = []
                        if (entry.special === "dock") {
                            children = logoBox.dockSubmenu()
                        } else if (entry.special === "recent_items") {
                            children = logoBox.recentSubmenu()
                        }
                        return logoBox.menuRow(index, logoBox.formatLabel(entry.label), {
                            separator: entry.separator ?? false,
                            shortcut: entry.shortcut ?? [],
                            children: children
                        })
                    })
                }
                Component.onCompleted: rebuildMenu()
                onOpening: rebuildMenu()
                onChosen: id => {
                    if (id === 2200) {
                        logoBox.recentAppIds = []
                        recentItems.clearDocuments()
                    } else if (id >= 2100 && id < 2200) {
                        const doc = logoBox.listedRecentDocs[id - 2100]
                        if (doc !== undefined) {
                            const openCmd = row.panel.settings.config.dock?.open_command ?? ["gio", "open"]
                            Quickshell.execDetached(openCmd.concat([doc.path]))
                        }
                    } else if (id >= 2000 && id < 2100) {
                        const app = logoBox.listedRecentApps[id - 2000]
                        if (app !== undefined) {
                            // A running app is brought forward, not started
                            // again: an open window first, else a minimised one.
                            const windows = ToplevelManager.toplevels.values.filter(
                                w => ApplicationEntry.of(DesktopEntries, w.appId) === app)
                            const running = windows.find(w => !w.minimized) ?? windows[0]
                            if (running !== undefined) {
                                running.minimized = false
                                running.activate()
                            } else {
                                StartProgram.start(Quickshell, app, null)
                            }
                        }
                    } else if (id === 1000) {
                        const cur = row.panel.choices?.value("dock", "autohide") ?? false
                        row.panel.choices?.set("dock", "autohide", !cur)
                    } else if (id === 1001) {
                        const cur = row.panel.choices?.value("dock", "magnification") ?? false
                        row.panel.choices?.set("dock", "magnification", !cur)
                    } else if (id === 1002) {
                        const cur = row.panel.choices?.value("dock", "minimize_into_app_icon")
                            ?? (row.panel.settings.config.dock?.minimize_into_app_icon ?? false)
                        row.panel.choices?.set("dock", "minimize_into_app_icon", !cur)
                    } else if (id === 1003) {
                        Quickshell.execDetached(["mavernix-settings", "dock"])
                    } else if (id >= 0 && id < logoBox.entries.length) {
                        row.panel.runEntry(logoBox.formattedEntry(logoBox.entries[id]))
                    }
                }
            }
        }
    }

    Component {
        id: appNameItem
        PanelTitle {
            panel: row.panel
            itemRow: row
            visible: row.activeApplicationName !== ""
            text: row.activeApplicationName
            bold: row.panel.looks.app_name_bold ?? false

            // Every app gets "Quit" (worded by the config, %1 the app's name), after
            // the entries of its own menu if it has one. Apps number entries from 1,
            // so 0 is free for "Quit" and -1 for the separator.
            readonly property int quitId: 0
            readonly property int hideAppId: -10
            readonly property int hideOthersId: -11
            readonly property int showAllId: -12
            readonly property var quitEntry: ({
                id: quitId,
                label: (row.panel.layout.quit_label ?? "Quit %1").arg(row.activeApplicationName),
                enabled: true, separator: false, checkable: false, checked: false,
                shortcut: ["Super", "Q"], children: []
            })
            readonly property var lineEntry: ({
                id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false,
                shortcut: [], children: []
            })
            // The desktop has no window to close, so no "Quit" or Hide entries.
            menuItems: {
                const rawOwn = row.ownMenu !== null ? row.ownMenu.children : []
                if (row.showsDesktopMenus) {
                    return rawOwn
                }
                // Strip duplicate trailing Quit entry if the app exported one.
                const own = rawOwn.filter(e => {
                    const lbl = (e?.label ?? "").trim().toLowerCase()
                    return !(lbl === "quit" || lbl.startsWith("quit "))
                })
                const macItems = [
                    {
                        id: hideAppId,
                        label: (row.panel.layout.hide_label ?? "Hide %1").arg(row.activeApplicationName),
                        enabled: ToplevelManager.activeToplevel !== null,
                        separator: false, checkable: false, checked: false,
                        shortcut: ["Super", "H"], children: []
                    },
                    {
                        id: hideOthersId,
                        label: row.panel.layout.hide_others_label ?? "Hide Others",
                        enabled: ToplevelManager.toplevels.values.length > row.activeAppWindows().length,
                        separator: false, checkable: false, checked: false,
                        shortcut: ["Alt", "Super", "H"], children: []
                    },
                    {
                        id: showAllId,
                        label: row.panel.layout.show_all_label ?? "Show All",
                        enabled: (row.panel.shell?.hiddenWindows?.length ?? 0) > 0
                                 || ToplevelManager.toplevels.values.some(w => w.minimized),
                        separator: false, checkable: false, checked: false,
                        shortcut: [], children: []
                    },
                    lineEntry,
                    quitEntry
                ]
                return own.length > 0 ? own.concat([lineEntry]).concat(macItems) : macItems
            }
            onOpening: {
                if (row.ownMenu !== null) {
                    row.menuAboutToShow(row.ownMenu.id)
                }
            }
            onChosen: id => {
                if (id === hideAppId) {
                    row.hideActiveApp()
                } else if (id === hideOthersId) {
                    row.hideOtherApps()
                } else if (id === showAllId) {
                    row.showAllApps()
                } else if (id === quitId) {
                    // [window] quit_closes_app: all of the program's windows, as on OS X.
                    if (row.panel.choices?.value("window", "quit_closes_app") ?? false) {
                        row.panel.shell.quitActiveApp()
                    } else {
                        ToplevelManager.activeToplevel?.close()
                    }
                } else {
                    row.chooseMenuEntry(id)
                }
            }
        }
    }

    Component {
        id: menusItem
        Item {
            id: menusRoot
            width: titles.width
            height: row.height

            readonly property var ordinaryMenus: row.applicationMenus.slice(row.firstOrdinaryMenu)
            readonly property var appHelpMenu:
                row.showsDesktopMenus ? null
                : (ordinaryMenus.find(m => (m?.label ?? "").trim().toLowerCase() === "help") ?? null)
            readonly property var visibleOrdinaryMenus:
                appHelpMenu !== null ? ordinaryMenus.filter(m => m !== appHelpMenu) : ordinaryMenus
            readonly property bool appHasWindowMenu:
                ordinaryMenus.some(m => (m?.label ?? "").trim().toLowerCase() === "window")

            readonly property var syntheticAppSearchMenu: {
                if (row.showsDesktopMenus || ToplevelManager.activeToplevel === null) return []
                return [{
                    id: -1, label: row.activeApplicationName, enabled: true, separator: false,
                    children: [
                        { id: -10, label: (row.panel.layout.hide_label ?? "Hide %1").arg(row.activeApplicationName), enabled: true, separator: false, shortcut: ["Super", "H"], children: [] },
                        { id: -11, label: row.panel.layout.hide_others_label ?? "Hide Others", enabled: true, separator: false, shortcut: ["Alt", "Super", "H"], children: [] },
                        { id: -12, label: row.panel.layout.show_all_label ?? "Show All", enabled: true, separator: false, shortcut: [], children: [] },
                        { id: 0, label: (row.panel.layout.quit_label ?? "Quit %1").arg(row.activeApplicationName), enabled: true, separator: false, shortcut: ["Super", "Q"], children: [] }
                    ]
                }]
            }
            readonly property var syntheticWindowSearchMenu: {
                if (row.showsDesktopMenus || ToplevelManager.activeToplevel === null) return []
                const active = ToplevelManager.activeToplevel
                return [{
                    id: -1, label: row.panel.layout.window_menu_label ?? "Window", enabled: true, separator: false,
                    children: [
                        { id: -20, label: "Minimize", enabled: !active.minimized, separator: false, shortcut: ["Super", "M"], children: [] },
                        { id: -21, label: "Zoom", enabled: true, separator: false, shortcut: [], children: [] },
                        { id: -22, label: active.fullscreen ? "Exit Full Screen" : "Enter Full Screen", enabled: true, separator: false, shortcut: ["Control", "Super", "F"], children: [] },
                        row.moveAndResizeSubmenu(active),
                        { id: -25, label: "Bring All to Front", enabled: true, separator: false, shortcut: [], children: [] }
                    ]
                }]
            }

            Component {
                id: helpPopoverComponent
                HelpMenuPopover {
                    panel: row.panel
                    applicationMenus: row.applicationMenus
                        .concat(menusRoot.syntheticAppSearchMenu)
                        .concat(menusRoot.syntheticWindowSearchMenu)
                    helpItems: menusRoot.appHelpMenu?.children ?? []
                    syntheticActionHandler: id => row.handleSyntheticAction(id, undefined)
                }
            }

            Row {
                id: titles
                spacing: row.spacing
                height: parent.height

                // Titles are made per position, not per menu object: applications re-send
                // their whole menu tree often, and rebuilt titles would forget being open.
                Repeater {
                    model: menusRoot.visibleOrdinaryMenus.length

                    PanelTitle {
                        required property int index
                        // Briefly undefined while a shorter menu bar replaces a longer one.
                        readonly property var topMenu: menusRoot.visibleOrdinaryMenus[index]
                        readonly property bool isWindowMenu:
                            !row.showsDesktopMenus && (topMenu?.label ?? "").trim().toLowerCase() === "window"

                        panel: row.panel
                        itemRow: row
                        text: topMenu?.label ?? ""
                        menuItems: {
                            const base = topMenu?.children ?? []
                            if (!isWindowMenu || ToplevelManager.activeToplevel === null) {
                                return base
                            }
                            const hasMoveResize = base.some(e => (e?.label ?? "").trim().toLowerCase() === "move & resize")
                            const hasBringAll = base.some(e => (e?.label ?? "").trim().toLowerCase() === "bring all to front")
                            const extras = []
                            if (!hasMoveResize) {
                                extras.push(row.moveAndResizeSubmenu(ToplevelManager.activeToplevel))
                            }
                            if (!hasBringAll) {
                                extras.push({ id: -25, label: "Bring All to Front", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] })
                            }
                            if (extras.length === 0) return base
                            const sep = { id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false, shortcut: [], children: [] }
                            return base.length > 0 ? base.concat([sep]).concat(extras) : extras
                        }
                        onOpening: {
                            if (topMenu !== undefined) {
                                row.menuAboutToShow(topMenu.id)
                            }
                        }
                        onChosen: id => {
                            if (id <= -20 && row.handleSyntheticAction(id, row.activeAppWindows())) {
                                return
                            }
                            row.chooseMenuEntry(id)
                        }
                    }
                }

                // Synthetic Window menu for apps that don't export one.
                PanelTitle {
                    id: syntheticWindowMenu
                    visible: !row.showsDesktopMenus && ToplevelManager.activeToplevel !== null
                             && !menusRoot.appHasWindowMenu
                    panel: row.panel
                    itemRow: row
                    text: row.panel.layout.window_menu_label ?? "Window"

                    property var listedWindows: []

                    function rebuildWindowMenu() {
                        const active = ToplevelManager.activeToplevel
                        const windows = row.activeAppWindows()
                        listedWindows = windows
                        const items = [
                            {
                                id: -20, label: "Minimize",
                                enabled: active !== null && !active.minimized,
                                separator: false, checkable: false, checked: false,
                                shortcut: [], children: []
                            },
                            {
                                id: -21, label: "Zoom",
                                enabled: active !== null,
                                separator: false, checkable: false, checked: false,
                                shortcut: [], children: []
                            },
                            {
                                id: -22,
                                label: active?.fullscreen ? "Exit Full Screen" : "Enter Full Screen",
                                enabled: active !== null,
                                separator: false, checkable: false, checked: false,
                                shortcut: [], children: []
                            },
                            {
                                id: -1, label: "", enabled: true, separator: true,
                                checkable: false, checked: false, shortcut: [], children: []
                            },
                            {
                                id: -29, label: "Move & Resize",
                                enabled: active !== null,
                                separator: false, checkable: false, checked: false,
                                hasSubmenu: true, shortcut: [],
                                children: [
                                    { id: -1, label: "Halves", enabled: false, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -30, label: "Left", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -31, label: "Right", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -32, label: "Top", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -33, label: "Bottom", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -1, label: "Quarters", enabled: false, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -34, label: "Top Left", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -35, label: "Top Right", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -36, label: "Bottom Left", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -37, label: "Bottom Right", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -38, label: "Fill", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -39, label: "Center", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -1, label: "", enabled: true, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
                                    { id: -40, label: "Return to Previous Size", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] }
                                ]
                            },
                            {
                                id: -1, label: "", enabled: true, separator: true,
                                checkable: false, checked: false, shortcut: [], children: []
                            },
                            {
                                id: -25, label: "Bring All to Front",
                                enabled: windows.length > 0,
                                separator: false, checkable: false, checked: false,
                                shortcut: [], children: []
                            }
                        ]
                        if (windows.length > 0) {
                            items.push({
                                id: -1, label: "", enabled: true, separator: true,
                                checkable: false, checked: false, shortcut: [], children: []
                            })
                            windows.forEach((w, i) => {
                                items.push({
                                    id: -1000 - i,
                                    label: (w.title ?? "") !== "" ? w.title : row.activeApplicationName,
                                    enabled: true,
                                    separator: false,
                                    checkable: true,
                                    toggleType: "checkmark",
                                    checked: w === active,
                                    shortcut: [],
                                    children: []
                                })
                            })
                        }
                        menuItems = items
                    }

                    Component.onCompleted: rebuildWindowMenu()
                    onOpening: rebuildWindowMenu()
                    onChosen: id => row.handleSyntheticAction(id, syntheticWindowMenu.listedWindows)
                }

                // macOS Help menu with live search across the app's menu tree.
                PanelTitle {
                    visible: ToplevelManager.activeToplevel !== null || row.showsDesktopMenus
                    panel: row.panel
                    itemRow: row
                    text: menusRoot.appHelpMenu?.label ?? (row.panel.layout.help_menu_label ?? "Help")
                    popover: helpPopoverComponent
                    onOpening: {
                        if (menusRoot.appHelpMenu !== null) {
                            row.menuAboutToShow(menusRoot.appHelpMenu.id)
                        }
                    }
                }
            }
        }
    }

    Component {
        id: clockItem
        Item {
            id: clockHolder
            width: clockTitle.width + row.statusGapAdjustment(parent.itemIndex)
            height: row.height

            readonly property bool clockOpensNotifications:
                row.panel.choices?.value("panel", "clock_opens_notifications")
                ?? row.panel.layout.clock_opens_notifications
                ?? false
            property bool forcePopover: false

            Component {
                id: clockPopoverComponent
                ClockPopover {
                    panel: row.panel
                    clockDate: clock.date
                    dateFormat: row.panel.layout.clock_menu_date_format ?? "dddd, MMMM d, yyyy"
                }
            }

            PanelTitle {
                id: clockTitle
                panel: row.panel
                itemRow: row
                boxOverhang: row.statusSpacing / 2
                text: Qt.formatDateTime(clock.date, row.clockFormat)
                popover: (!clockHolder.clockOpensNotifications || clockHolder.forcePopover)
                    ? clockPopoverComponent : null
                onOpenChanged: {
                    if (!open && clockHolder.forcePopover) {
                        clockHolder.forcePopover = false
                    }
                }
                onActivated: {
                    if (clockHolder.clockOpensNotifications) {
                        row.panel.shell?.run("notification_list")
                    }
                }
                onAltActivated: {
                    if (clockHolder.clockOpensNotifications) {
                        clockHolder.forcePopover = true
                        row.panel.openMenu(clockTitle)
                    }
                }
            }
        }
    }

    Component {
        id: statusItemHolder
        Item {
            id: holder

            readonly property string name: parent.itemName
            readonly property bool loaded: fileLoader.status === Loader.Ready
            readonly property bool shown: !loaded || (fileLoader.item.shown ?? true)

            // StatusItem's `gapBefore`: the item is shifted and the holder resized.
            readonly property real leadAdjustment:
                loaded && fileLoader.item.gapBefore !== undefined
                    ? fileLoader.item.gapBefore - row.statusSpacing : 0
            width: (loaded ? fileLoader.item.width : notFound.implicitWidth)
                + row.statusGapAdjustment(parent.itemIndex) + leadAdjustment
            height: row.height

            // An extension's item comes from a new folder when the extension is
            // updated, and is then loaded again from the start. A removed
            // extension's item is about to go, and is left as it is.
            readonly property string ofExtension: row.panel.extensions?.folderOfItem(name) ?? ""
            onFoldersChanged: {
                if (ofExtension === "") {
                    return
                }
                folderNumber = 0
                usesConfig = false
                tryFolder()
            }
            readonly property var folders: {
                const list = []
                for (const folder of (row.panel.layout.item_folders ?? [])) {
                    list.push("file://" + folder)
                }
                if (ofExtension !== "") {
                    list.push("file://" + ofExtension)
                }
                list.push(Qt.resolvedUrl("status"))
                return list
            }
            property int folderNumber: 0

            function tryFolder() {
                const file = folders[folderNumber] + "/" + name + ".qml"
                // The folders may be told as the item is made, and again when done.
                if (fileLoader.source.toString() === file) {
                    return
                }
                fileLoader.setSource(file, { panel: row.panel, itemRow: row })
            }

            // An item may be defined in the config alone (StatusFromConfig.qml); a file
            // of that name wins.
            readonly property var itemConfig: ((row.panel.settings.config.status ?? ({}))[name]) ?? ({})
            readonly property bool madeInConfig:
                itemConfig.command !== undefined || itemConfig.menu !== undefined
            property bool usesConfig: false
            function useConfig() {
                usesConfig = true
                fileLoader.setSource(Qt.resolvedUrl("StatusFromConfig.qml"),
                                     { panel: row.panel, itemRow: row, name: name })
            }

            Component.onCompleted: tryFolder()

            Loader {
                id: fileLoader
                x: holder.leadAdjustment
                height: parent.height
                onStatusChanged: {
                    if (status !== Loader.Error || holder.usesConfig) {
                        return
                    }
                    // Not in this folder: try the next, then the config.
                    if (holder.folderNumber + 1 < holder.folders.length) {
                        holder.folderNumber += 1
                        holder.tryFolder()
                    } else if (holder.madeInConfig) {
                        holder.useConfig()
                    }
                }
            }

            PanelText {
                id: notFound
                visible: fileLoader.status === Loader.Error
                anchors.verticalCenter: parent.verticalCenter
                text: "[" + holder.name + "?]"
            }
        }
    }
}
