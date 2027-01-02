// Icon image with optional continuous-corner superellipse (squircle) mask,
// Tahoe icon_style tinting (default/dark/clear/tinted), folder colour tinting,
// and pressed darkening. Bypasses MultiEffect completely when no effect is active.

import QtQuick
import QtQuick.Effects

Item {
    id: root

    property string source: ""
    // Fixed square decode size (0 tracks live width/height).
    property real drawnSize: 0
    property bool asynchronous: true
    property bool mipmap: false
    property int fillMode: Image.PreserveAspectFit

    property string iconStyle: "default"
    property bool iconStyleDark: false
    property color accentColor: "#0a84ff"
    property bool pressed: false
    property real pressedDarken: 0.5

    property bool squircleMask: false
    property real squircleRadiusRatio: 0.2237

    property color folderTint: "transparent"
    property real folderTintStrength: 0.0

    readonly property alias status: img.status
    readonly property bool hasFolderTint: folderTintStrength > 0.01 && folderTint.a > 0.01
    readonly property bool needsEffect:
        pressed || squircleMask || iconStyle !== "default" || hasFolderTint

    Image {
        id: img
        anchors.fill: parent
        asynchronous: root.asynchronous
        mipmap: root.mipmap
        fillMode: root.fillMode
        source: root.source
        sourceSize: root.drawnSize > 0
            ? Qt.size(root.drawnSize, root.drawnSize)
            : Qt.size(Math.max(1, Math.round(width * Screen.devicePixelRatio)),
                      Math.max(1, Math.round(height * Screen.devicePixelRatio)))
        visible: !root.needsEffect
    }

    // Continuous-corner superellipse mask (n ~ 4.5 approximates Apple's squircle).
    Canvas {
        id: squircleCanvas
        width: Math.max(1, Math.round(root.drawnSize > 0 ? root.drawnSize : root.width))
        height: Math.max(1, Math.round(root.drawnSize > 0 ? root.drawnSize : root.height))
        visible: false
        layer.enabled: root.squircleMask

        onWidthChanged: if (root.squircleMask) requestPaint()
        onHeightChanged: if (root.squircleMask) requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const w = width
            const h = height
            const r = Math.min(w, h) * root.squircleRadiusRatio
            const k = r * 1.28 // continuous curvature shoulder
            ctx.fillStyle = "#ffffff"
            ctx.beginPath()
            ctx.moveTo(k, 0)
            ctx.lineTo(w - k, 0)
            ctx.bezierCurveTo(w - k * 0.28, 0, w, k * 0.28, w, k)
            ctx.lineTo(w, h - k)
            ctx.bezierCurveTo(w, h - k * 0.28, w - k * 0.28, h, w - k, h)
            ctx.lineTo(k, h)
            ctx.bezierCurveTo(k * 0.28, h, 0, h - k * 0.28, 0, h - k)
            ctx.lineTo(0, k)
            ctx.bezierCurveTo(0, k * 0.28, k * 0.28, 0, k, 0)
            ctx.closePath()
            ctx.fill()
        }

        Component.onCompleted: if (root.squircleMask) requestPaint()
    }

    MultiEffect {
        anchors.fill: parent
        visible: root.needsEffect && root.source !== ""
        source: img
        maskEnabled: root.squircleMask
        maskSource: root.squircleMask ? squircleCanvas : null

        colorization: {
            if (root.pressed) return 1 - root.pressedDarken
            if (root.iconStyle === "tinted") return 1.0
            if (root.hasFolderTint) return Math.min(1.0, root.folderTintStrength)
            return 0.0
        }
        colorizationColor: {
            if (root.pressed) return "black"
            if (root.iconStyle === "tinted") {
                return root.iconStyleDark ? Qt.lighter(root.accentColor, 1.18) : Qt.lighter(root.accentColor, 1.08)
            }
            if (root.hasFolderTint) {
                return Qt.rgba(root.folderTint.r, root.folderTint.g, root.folderTint.b, 1.0)
            }
            return "#ffffff"
        }
        saturation: {
            if (root.pressed) return 0
            if (root.iconStyle === "tinted") return 0.25
            if (root.iconStyle === "clear") return -1.0
            if (root.iconStyle === "dark") return 0.10
            return 0
        }
        contrast: {
            if (root.pressed) return 0
            if (root.iconStyle === "tinted") return root.iconStyleDark ? 0.24 : 0.14
            if (root.iconStyle === "clear") return 0.22
            if (root.iconStyle === "dark") return 0.18
            return 0
        }
        brightness: {
            if (root.pressed) return 0
            if (root.iconStyle === "tinted") return root.iconStyleDark ? -0.06 : 0.14
            if (root.iconStyle === "clear") return root.iconStyleDark ? -0.10 : 0.18
            if (root.iconStyle === "dark") return -0.22
            return 0
        }
    }
}
