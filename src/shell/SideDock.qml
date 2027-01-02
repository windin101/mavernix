// Vertical side dock (Left / Right) active when dock.position is "left" or "right".
// Uses [dock.shelf.vertical] tokens (2D side bar for classic eras, floating pill for modern).

import QtQuick
import Quickshell
import Quickshell.Wayland
import Shell.Native
import "ApplicationEntry.js" as ApplicationEntry
import "StartProgram.js" as StartProgram
import "ThemeValues.js" as ThemeValues

PanelWindow {
    id: sideDock

    required property var settings
    required property var choices
    property var shell: null
    property var confirmDialog: null
    property bool raised: false
    property var bottomDock: null

    readonly property string dockPosition: String(choices?.value("dock", "position") ?? "bottom").toLowerCase()
    readonly property bool isLeft: dockPosition === "left"
    readonly property bool active: dockPosition === "left" || dockPosition === "right"
    readonly property var looks: settings.theme.dock ?? ({})
    readonly property var vLooks: (looks.shelf ?? ({})).vertical ?? ({})
    readonly property var config: settings.config.dock ?? ({})
    readonly property bool use2DStyle: vLooks.use_2d_side_style ?? false
    readonly property int edgeGap: use2DStyle ? 0 : (vLooks.edge_gap ?? 6)
    readonly property int shelfPad: vLooks.padding ?? 6
    readonly property int shelfRadius: vLooks.corner_radius ?? 14
    readonly property color sepColor: ThemeValues.color(vLooks.separator_color ?? "#00000026")
    readonly property bool autohide: choices?.value("dock", "autohide") ?? false
    readonly property bool showIndicators: choices?.value("dock", "show_running_indicators") ?? true
    readonly property bool showRecents: choices?.value("dock", "show_recents") ?? true
    readonly property int iconPx: {
        const raw = Number(choices?.value("dock", "icon_size") ?? looks.icon_size ?? 44)
        return Math.max(24, Math.min(72, isNaN(raw) ? 44 : Math.round(raw)))
    }
    readonly property int topPanelOffset:
        (settings.config.panel?.position ?? "top") === "top" ? (settings.theme.panel?.height ?? 28) : 0

    IconSource {
        id: themeIcons
        choices: sideDock.choices
    }

    visible: active && keepShown.canShow
    KeepShown {
        id: keepShown
        target: sideDock
    }

    anchors {
        left: isLeft
        right: !isLeft
        top: true
        bottom: true
    }
    implicitWidth: iconPx + shelfPad * 2 + edgeGap + 140
    exclusiveZone: (!active || autohide) ? 0 : (iconPx + shelfPad * 2 + edgeGap + 4)
    exclusionMode: ExclusionMode.Normal
    WlrLayershell.namespace: "mavernix-side-dock"
    WlrLayershell.layer: raised ? WlrLayer.Overlay : WlrLayer.Top
    color: "transparent"

    readonly property bool keptInView: !autohide || shelfHover.hovered || edgeHover.hovered || ctxMenuOpen || raised
    property bool inView: true
    onKeptInViewChanged: hideTimer.restart()
    Timer {
        id: hideTimer
        interval: sideDock.keptInView ? 80 : 280
        onTriggered: sideDock.inView = sideDock.keptInView
    }
    property real slide: inView ? 0 : 1
    Behavior on slide {
        NumberAnimation {
            duration: 180
            easing.type: Easing.OutCubic
        }
    }

    readonly property var items: {
        const installed = DesktopEntries.applications.values
        const out = []
        const seen = new Set()
        const rawGroups = choices?.value("dock", "groups") ?? config.groups ?? []
        for (let g = 0; g < rawGroups.length; g++) {
            const grp = rawGroups[g] ?? []
            if (grp.length === 0) continue
            if (out.length > 0) out.push({ isSep: true })
            for (const entry of grp) {
                if (typeof entry === "string") {
                    const app = installed.find(a => a.id === entry)
                    if (app !== undefined) {
                        out.push({ isSep: false, isTrash: false, entry: app, custom: null, isRecent: false })
                        seen.add(app.id)
                    }
                } else if (entry && typeof entry === "object") {
                    out.push({ isSep: false, isTrash: false, entry: null, custom: entry, isRecent: false })
                }
            }
        }
        // Running non-pinned apps
        const extraRunning = []
        for (const w of ToplevelManager.toplevels.values) {
            const app = ApplicationEntry.of(DesktopEntries, w.appId)
            if (app !== null && !seen.has(app.id)) {
                extraRunning.push({ isSep: false, isTrash: false, entry: app, custom: null, isRecent: false })
                seen.add(app.id)
            }
        }
        if (extraRunning.length > 0) {
            if (out.length > 0) out.push({ isSep: true })
            for (const r of extraRunning) out.push(r)
        }
        // Recent apps
        if (showRecents && bottomDock && Array.isArray(bottomDock.recentApps)) {
            const rec = []
            for (const rid of bottomDock.recentApps) {
                const app = installed.find(a => a.id === rid)
                if (app !== undefined && !seen.has(app.id)) {
                    rec.push({ isSep: false, isTrash: false, entry: app, custom: null, isRecent: true })
                    seen.add(app.id)
                }
            }
            if (rec.length > 0) {
                if (out.length > 0) out.push({ isSep: true })
                for (const r of rec) out.push(r)
            }
        }
        // Trash
        if (config.trash ?? true) {
            if (out.length > 0) out.push({ isSep: true })
            out.push({ isSep: false, isTrash: true, entry: null, custom: null, isRecent: false })
        }
        return out
    }

    function runningWindowsFor(entry) {
        if (!entry) return []
        return ToplevelManager.toplevels.values.filter(w => {
            const matched = ApplicationEntry.of(DesktopEntries, w.appId)
            return matched && matched.id === entry.id
        })
    }

    property string hoveredLabel: ""
    property real hoveredY: 0
    property bool ctxMenuOpen: false
    property point ctxMenuAt: Qt.point(0, 0)

    mask: Region {
        item: sideDock.inView ? shelf : edgeStrip
    }

    Item {
        id: edgeStrip
        width: 4
        anchors {
            top: parent.top
            bottom: parent.bottom
            left: sideDock.isLeft ? parent.left : undefined
            right: !sideDock.isLeft ? parent.right : undefined
        }
        HoverHandler { id: edgeHover }
    }

    Item {
        id: shelf
        width: sideDock.iconPx + sideDock.shelfPad * 2
        height: Math.min(parent.height - sideDock.topPanelOffset - 24,
                         iconCol.implicitHeight + sideDock.shelfPad * 2)
        y: sideDock.topPanelOffset + Math.max(8, (parent.height - sideDock.topPanelOffset - height) / 2)
        x: sideDock.isLeft
            ? (sideDock.edgeGap - sideDock.slide * (width + sideDock.edgeGap + 2))
            : (parent.width - width - sideDock.edgeGap + sideDock.slide * (width + sideDock.edgeGap + 2))

        HoverHandler { id: shelfHover }

        Fill {
            anchors.fill: parent
            fill: sideDock.vLooks.background ?? ({ color: "#242428cc", radius: sideDock.shelfRadius })
            themeDirectory: sideDock.settings.theme_directory
        }
        GlassRim {
            visible: !sideDock.use2DStyle && (sideDock.settings.theme?.materials?.glass?.enabled === true)
            anchors.fill: parent
            settings: sideDock.settings
            choices: sideDock.choices
            radius: sideDock.shelfRadius
        }

        Column {
            id: iconCol
            anchors.centerIn: parent
            spacing: 6

            Repeater {
                model: sideDock.items
                Item {
                    id: slot
                    required property var modelData
                    width: sideDock.iconPx
                    height: modelData.isSep ? 7 : sideDock.iconPx

                    Rectangle {
                        visible: slot.modelData.isSep
                        anchors.centerIn: parent
                        width: sideDock.iconPx - 8
                        height: 1
                        color: sideDock.sepColor
                    }

                    Item {
                        visible: !slot.modelData.isSep
                        anchors.fill: parent
                        scale: slotMouse.containsMouse ? 1.18 : 1.0
                        Behavior on scale {
                            NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                        }

                        readonly property bool isRunning: slot.modelData.entry !== null
                            && sideDock.runningWindowsFor(slot.modelData.entry).length > 0
                        readonly property string iconUrl: {
                            if (slot.modelData.isTrash) {
                                return themeIcons.path((bottomDock?.trashIsEmpty ?? true) ? "user-trash" : "user-trash-full")
                            }
                            if (slot.modelData.custom) {
                                return themeIcons.path(slot.modelData.custom.icon ?? "application-x-executable")
                            }
                            return themeIcons.forEntry(slot.modelData.entry, "application-x-executable")
                        }
                        readonly property string labelText: {
                            if (slot.modelData.isTrash) return config.trash_label ?? "Trash"
                            if (slot.modelData.custom) return slot.modelData.custom.name ?? ""
                            return slot.modelData.entry?.name ?? ""
                        }

                        Image {
                            anchors.fill: parent
                            anchors.margins: 2
                            source: parent.iconUrl
                            sourceSize: Qt.size(sideDock.iconPx * 2, sideDock.iconPx * 2)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }

                        Rectangle {
                            visible: sideDock.showIndicators && parent.isRunning
                            width: 4
                            height: 4
                            radius: 2
                            color: sideDock.settings.theme?.controls?.highlight_color ?? "#ffffff"
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: sideDock.isLeft ? parent.left : undefined
                            anchors.leftMargin: -4
                            anchors.right: !sideDock.isLeft ? parent.right : undefined
                            anchors.rightMargin: -4
                        }

                        MouseArea {
                            id: slotMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onEntered: {
                                sideDock.hoveredLabel = parent.labelText
                                sideDock.hoveredY = slot.mapToItem(null, 0, slot.height / 2).y
                            }
                            onExited: {
                                if (sideDock.hoveredLabel === parent.labelText) sideDock.hoveredLabel = ""
                            }
                            onClicked: mouse => {
                                if (mouse.button === Qt.RightButton) {
                                    sideDock.ctxMenuAt = slot.mapToItem(null, slot.width / 2, slot.height / 2)
                                    sideDock.ctxMenuOpen = true
                                    return
                                }
                                if (slot.modelData.isTrash) {
                                    Quickshell.execDetached(["mavernix-finder", "trash:///"])
                                } else if (slot.modelData.custom) {
                                    if (slot.modelData.custom.shell && sideDock.shell) {
                                        sideDock.shell.run(slot.modelData.custom.shell)
                                    } else if (slot.modelData.custom.folder) {
                                        const fp = slot.modelData.custom.folder.startsWith("~")
                                            ? Quickshell.env("HOME") + slot.modelData.custom.folder.substring(1)
                                            : slot.modelData.custom.folder
                                        Quickshell.execDetached(["mavernix-finder", fp])
                                    }
                                } else if (slot.modelData.entry) {
                                    const wins = sideDock.runningWindowsFor(slot.modelData.entry)
                                    if (wins.length > 0) {
                                        wins[0].minimized = false
                                        wins[0].activate()
                                    } else {
                                        StartProgram.start(Quickshell, slot.modelData.entry, null)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        visible: sideDock.hoveredLabel !== "" && sideDock.inView
        height: 24
        width: tipText.implicitWidth + 16
        radius: 6
        color: ThemeValues.color((sideDock.settings.theme?.dock?.label?.background) ?? "#202020e6")
        x: sideDock.isLeft ? (shelf.x + shelf.width + 10) : (shelf.x - width - 10)
        y: Math.max(8, sideDock.hoveredY - height / 2)
        Text {
            id: tipText
            anchors.centerIn: parent
            text: sideDock.hoveredLabel
            color: ThemeValues.color((sideDock.settings.theme?.dock?.label?.text_color) ?? "#ffffff")
            font.pixelSize: 12
        }
    }

    MenuOverlay {
        screen: sideDock.screen
        settings: sideDock.settings
        open: sideDock.ctxMenuOpen
        items: [
            { id: 1, label: "Position on Left", separator: false, enabled: true, checkable: true, checked: sideDock.dockPosition === "left", shortcut: [], children: [] },
            { id: 2, label: "Position on Bottom", separator: false, enabled: true, checkable: true, checked: sideDock.dockPosition === "bottom", shortcut: [], children: [] },
            { id: 3, label: "Position on Right", separator: false, enabled: true, checkable: true, checked: sideDock.dockPosition === "right", shortcut: [], children: [] },
            { id: 0, label: "", separator: true, enabled: false, checkable: false, checked: false, shortcut: [], children: [] },
            { id: 4, label: "Turn Hiding " + (sideDock.autohide ? "Off" : "On"), separator: false, enabled: true, checkable: false, checked: false, shortcut: [], children: [] },
            { id: 5, label: "Empty Trash…", separator: false, enabled: !(sideDock.bottomDock?.trashIsEmpty ?? true), checkable: false, checked: false, shortcut: [], children: [] },
            { id: 6, label: "Dock Settings…", separator: false, enabled: true, checkable: false, checked: false, shortcut: [], children: [] },
        ]
        menuX: sideDock.isLeft ? (shelf.x + shelf.width + 6) : Math.max(0, shelf.x - menuWidth - 6)
        menuY: Math.max(8, Math.min(sideDock.ctxMenuAt.y, sideDock.height - menuHeight - 8))
        onChosen: id => {
            sideDock.ctxMenuOpen = false
            if (id === 1) sideDock.choices.set("dock", "position", "left")
            else if (id === 2) sideDock.choices.set("dock", "position", "bottom")
            else if (id === 3) sideDock.choices.set("dock", "position", "right")
            else if (id === 4) sideDock.choices.set("dock", "autohide", !sideDock.autohide)
            else if (id === 5 && sideDock.bottomDock) sideDock.bottomDock.emptyTrash()
            else if (id === 6) Quickshell.execDetached(["mavernix-settings", "dock"])
        }
        onDismissed: sideDock.ctxMenuOpen = false
    }
}
