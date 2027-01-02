// Night Shift warm overlay: works across all Wayland setups without requiring
// wlsunset/gammastep; renders a pointer-transparent warm amber veil over the output.

import QtQuick
import Quickshell
import Quickshell.Wayland

PanelWindow {
    id: overlay

    property var choices: null
    readonly property bool active: choices?.value("display", "night_shift") ?? false
    readonly property real rawWarmth: choices?.value("display", "night_shift_warmth") ?? 0.55
    readonly property real tintAlpha: Math.max(0.03, Math.min(0.24, rawWarmth * 0.20))

    anchors {
        left: true
        right: true
        top: true
        bottom: true
    }
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.namespace: "desktop-night-shift"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    color: "transparent"

    mask: Region {}
    visible: veil.opacity > 0.001

    Rectangle {
        id: veil
        anchors.fill: parent
        color: Qt.rgba(1.0, 0.56, 0.14, overlay.tintAlpha)
        opacity: overlay.active ? 1.0 : 0.0

        Behavior on opacity {
            NumberAnimation { duration: 400; easing.type: Easing.InOutQuad }
        }
    }
}
