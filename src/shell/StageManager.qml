// Stage Manager recent-app strip (src/shell/StageManager.qml).
// Enabled via UserChoices stage_manager.enabled; themed via [stage_manager].
// Click a card to switch active app; Shift+click to add that app to the current Stage group.

import QtQuick
import Quickshell
import Quickshell.Wayland
import Shell.Native
import "ApplicationEntry.js" as ApplicationEntry
import "ApplicationName.js" as ApplicationName
import "ThemeValues.js" as ThemeValues

PanelWindow {
    id: stage

    required property var settings
    required property var choices
    property bool hiddenByOverlay: false

    readonly property bool enabledPref: choices?.value("stage_manager", "enabled") === true
    readonly property bool showRecentPref: choices?.value("stage_manager", "show_recent") ?? true
    readonly property string dockPosition: String(choices?.value("dock", "position") ?? "bottom").toLowerCase()
    readonly property bool onRight: dockPosition === "left"
    readonly property var looks: settings.theme?.stage_manager ?? ({})
    readonly property int stripWidth: looks.width ?? 180
    readonly property int edgeMargin: looks.edge_margin ?? 10
    readonly property int cardRadius: looks.card_radius ?? 12
    readonly property color titleColor: ThemeValues.color(looks.title_color ?? "#ffffff")
    readonly property color badgeBg: ThemeValues.color(looks.badge_background ?? "#00000099")
    readonly property color badgeFg: ThemeValues.color(looks.badge_text ?? "#ffffff")

    IconSource {
        id: themeIcons
        choices: stage.choices
    }

    readonly property bool fullscreenActive: ToplevelManager.toplevels.values.some(w =>
        w.fullscreen && w.activated && w.screens.some(s => s.name === stage.screen?.name))

    // Active Stage group (appIds shown simultaneously).
    property var stageGroupAppIds: []

    readonly property var recentSets: {
        const active = ToplevelManager.activeToplevel
        const activeId = active ? (active.appId ?? "") : ""
        const map = {}
        const order = []
        for (const w of ToplevelManager.toplevels.values) {
            if (w.fullscreen || !w.appId) continue
            if (w.appId === activeId) continue
            if (stageGroupAppIds.includes(w.appId)) continue
            if (!map[w.appId]) {
                map[w.appId] = []
                order.push(w.appId)
            }
            map[w.appId].push(w)
        }
        return order.slice(0, 5).map(appId => {
            const entry = ApplicationEntry.of(DesktopEntries, appId)
            return {
                appId: appId,
                name: entry ? ApplicationName.of(entry, stage.choices) : appId,
                icon: entry ? themeIcons.forEntry(entry, "application-x-executable") : themeIcons.path("application-x-executable"),
                windows: map[appId]
            }
        })
    }

    function switchToApp(appId, addToGroup) {
        const all = ToplevelManager.toplevels.values
        if (addToGroup) {
            const next = stageGroupAppIds.slice()
            const activeId = ToplevelManager.activeToplevel?.appId ?? ""
            if (activeId && !next.includes(activeId)) next.push(activeId)
            if (!next.includes(appId)) next.push(appId)
            stageGroupAppIds = next
            for (const w of all) {
                if (w.appId === appId) {
                    w.minimized = false
                    w.activate()
                }
            }
            return
        }
        stageGroupAppIds = [appId]
        for (const w of all) {
            if (w.fullscreen) continue
            if (w.appId === appId) {
                w.minimized = false
            } else if (!w.minimized) {
                w.minimized = true
            }
        }
        const first = all.find(w => w.appId === appId)
        if (first) first.activate()
    }

    visible: enabledPref && !hiddenByOverlay && !fullscreenActive && recentSets.length > 0 && keepShown.canShow
    KeepShown {
        id: keepShown
        target: stage
    }

    anchors {
        left: !onRight
        right: onRight
        top: true
        bottom: true
    }
    implicitWidth: stripWidth + edgeMargin + 16
    exclusiveZone: 0
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.namespace: "mavernix-stage-manager"
    WlrLayershell.layer: WlrLayer.Top
    color: "transparent"

    readonly property bool expanded: showRecentPref || edgeHover.hovered || stripHover.hovered
    mask: Region {
        item: stage.expanded ? cardColumn : edgeTrigger
    }

    Item {
        id: edgeTrigger
        width: 4
        anchors {
            top: parent.top
            bottom: parent.bottom
            left: !stage.onRight ? parent.left : undefined
            right: stage.onRight ? parent.right : undefined
        }
        HoverHandler { id: edgeHover }
    }

    Column {
        id: cardColumn
        width: stage.stripWidth
        spacing: 14
        anchors.verticalCenter: parent.verticalCenter
        x: stage.onRight
            ? (parent.width - width - stage.edgeMargin + (stage.expanded ? 0 : width + 24))
            : (stage.edgeMargin - (stage.expanded ? 0 : width + 24))
        Behavior on x {
            NumberAnimation { duration: 190; easing.type: Easing.OutCubic }
        }
        HoverHandler { id: stripHover }

        Repeater {
            model: stage.recentSets
            Item {
                id: card
                required property var modelData
                width: stage.stripWidth
                height: 92
                scale: cardMouse.containsMouse ? 1.05 : 1.0
                Behavior on scale {
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }

                // Back-stacked perspective card when app has multiple windows
                Rectangle {
                    visible: card.modelData.windows.length > 1
                    x: 6
                    y: -5
                    width: parent.width - 12
                    height: parent.height - 6
                    radius: stage.cardRadius
                    color: Qt.rgba(1, 1, 1, 0.14)
                    border.width: 1
                    border.color: ThemeValues.color(stage.looks.card_border ?? "#ffffff24")
                }

                Fill {
                    anchors.fill: parent
                    fill: stage.looks.card_background ?? ({ color: "#262629d8", radius: stage.cardRadius })
                    themeDirectory: stage.settings.theme_directory
                }

                Row {
                    anchors.centerIn: parent
                    spacing: 10
                    width: parent.width - 20

                    Image {
                        width: 42
                        height: 42
                        anchors.verticalCenter: parent.verticalCenter
                        source: card.modelData.icon
                        sourceSize: Qt.size(84, 84)
                        fillMode: Image.PreserveAspectFit
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 52
                        spacing: 3
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: card.modelData.name
                            color: stage.titleColor
                            font.pixelSize: 12
                            font.bold: true
                        }
                        Rectangle {
                            height: 16
                            width: cntText.implicitWidth + 10
                            radius: 8
                            color: stage.badgeBg
                            Text {
                                id: cntText
                                anchors.centerIn: parent
                                text: card.modelData.windows.length + (card.modelData.windows.length === 1 ? " window" : " windows")
                                color: stage.badgeFg
                                font.pixelSize: 9
                            }
                        }
                    }
                }

                MouseArea {
                    id: cardMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: mouse => {
                        stage.switchToApp(card.modelData.appId, (mouse.modifiers & Qt.ShiftModifier) !== 0)
                    }
                }
            }
        }
    }
}
