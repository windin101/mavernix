// macOS-style Hot Corners: 3x3 transparent corner triggers that fire a shell
// action after a brief dwell (suppressed automatically on fullscreen windows
// via KeepShown).

import QtQuick
import Quickshell
import Quickshell.Wayland

Scope {
    id: root

    required property var screen
    required property var shell
    required property var choices
    required property var settings

    component CornerTrigger: PanelWindow {
        id: corner
        property bool atTop: true
        property bool atLeft: true
        property string action: "none"

        screen: root.screen
        implicitWidth: 3
        implicitHeight: 3
        color: "transparent"

        anchors {
            top: corner.atTop
            bottom: !corner.atTop
            left: corner.atLeft
            right: !corner.atLeft
        }

        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

        KeepShown {
            id: keepShown
            target: corner
        }
        visible: corner.action !== "" && corner.action !== "none" && keepShown.canShow

        Timer {
            id: cooldown
            interval: 800
        }

        Timer {
            id: dwell
            interval: 160
            onTriggered: {
                cooldown.restart()
                if (corner.action !== "" && corner.action !== "none") {
                    root.shell.run(corner.action)
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onEntered: {
                if (!cooldown.running) {
                    dwell.restart()
                }
            }
            onExited: dwell.stop()
        }
    }

    CornerTrigger {
        atTop: true
        atLeft: true
        action: root.choices?.value("hot_corners", "top_left") ?? "none"
    }
    CornerTrigger {
        atTop: true
        atLeft: false
        action: root.choices?.value("hot_corners", "top_right") ?? "none"
    }
    CornerTrigger {
        atTop: false
        atLeft: true
        action: root.choices?.value("hot_corners", "bottom_left") ?? "none"
    }
    CornerTrigger {
        atTop: false
        atLeft: false
        action: root.choices?.value("hot_corners", "bottom_right") ?? "none"
    }
}
