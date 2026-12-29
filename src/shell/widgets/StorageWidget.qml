// Storage widget: circular gauge (Small), up to 3 drives (Medium),
// or up to 6 detailed drives (Large).

import QtQuick
import "WidgetLayout.js" as WidgetLayout

Item {
    id: storageRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var stats: null
    property var config: ({})
    property var fonts: ({})

    readonly property bool isSmall: size === "small"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color trackColor: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.11)

    readonly property var volumes: stats ? (stats.storageVolumes ?? []) : []
    readonly property var startup: volumes.length > 0 ? volumes[0] : null
    readonly property var visibleVolumes: volumes.slice(0, isLarge ? 6 : 3)

    onStartupChanged: ring.requestPaint()
    onIsDarkChanged: ring.requestPaint()
    onAccentColorChanged: ring.requestPaint()

    // Small: startup disk ring gauge.
    Item {
        visible: storageRoot.isSmall
        anchors.fill: parent
        anchors.margins: 14

        Canvas {
            id: ring
            width: 96
            height: 96
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            antialiasing: true
            onPaint: {
                const ctx = getContext("2d")
                const cx = width / 2
                const cy = height / 2
                const r = width / 2 - 8
                const frac = storageRoot.startup ? Math.min(1, Math.max(0, storageRoot.startup.used_fraction ?? 0)) : 0
                ctx.reset()

                ctx.beginPath()
                ctx.arc(cx, cy, r, 0, Math.PI * 2)
                ctx.lineWidth = 9
                ctx.strokeStyle = storageRoot.isDark ? "rgba(255,255,255,0.14)" : "rgba(0,0,0,0.10)"
                ctx.stroke()

                if (frac > 0) {
                    ctx.beginPath()
                    ctx.arc(cx, cy, r, -Math.PI / 2, -Math.PI / 2 + frac * Math.PI * 2)
                    ctx.lineWidth = 9
                    ctx.lineCap = "round"
                    ctx.strokeStyle = storageRoot.dimmed
                        ? (storageRoot.isDark ? "#b4b4ba" : "#6e6e73")
                        : (frac >= 0.9 ? "#ff453a" : storageRoot.accentColor)
                    ctx.stroke()
                }
            }
        }

        Column {
            anchors.centerIn: ring
            spacing: 0
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: storageRoot.startup ? (Math.round((storageRoot.startup.used_fraction ?? 0) * 100) + "%") : "—"
                color: storageRoot.fgPrimary
                font.family: storageRoot.family
                font.pixelSize: 20
                font.bold: true
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "used"
                color: storageRoot.fgSecondary
                font.family: storageRoot.family
                font.pixelSize: 10
            }
        }

        Column {
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: 1
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: storageRoot.startup ? (storageRoot.startup.name || "Startup Disk") : "Storage"
                color: storageRoot.fgPrimary
                font.family: storageRoot.family
                font.pixelSize: 12
                font.bold: true
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: storageRoot.startup
                    ? WidgetLayout.formatStorageSize(storageRoot.startup.available_gb) + " free"
                    : "Unavailable"
                color: storageRoot.fgSecondary
                font.family: storageRoot.family
                font.pixelSize: 11
            }
        }
    }

    // Medium & Large: multi-drive bar list.
    Column {
        visible: !storageRoot.isSmall
        anchors.fill: parent
        anchors.margins: storageRoot.isLarge ? 18 : 14
        spacing: storageRoot.isLarge ? 12 : 8

        Text {
            text: "Storage"
            color: storageRoot.fgPrimary
            font.family: storageRoot.family
            font.pixelSize: 13
            font.bold: true
        }

        Repeater {
            model: storageRoot.visibleVolumes

            Column {
                required property var modelData
                width: parent.width
                spacing: 3

                Row {
                    width: parent.width
                    Text {
                        width: parent.width * 0.52
                        elide: Text.ElideRight
                        text: modelData.name || "Drive"
                        color: storageRoot.fgPrimary
                        font.family: storageRoot.family
                        font.pixelSize: 11
                        font.bold: true
                    }
                    Text {
                        width: parent.width * 0.48
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideLeft
                        text: WidgetLayout.formatStorageSize(modelData.available_gb) + " / "
                              + WidgetLayout.formatStorageSize(modelData.total_gb)
                        color: storageRoot.fgSecondary
                        font.family: storageRoot.family
                        font.pixelSize: 10
                    }
                }

                Rectangle {
                    width: parent.width
                    height: storageRoot.isLarge ? 10 : 7
                    radius: storageRoot.isLarge ? 5 : 3
                    color: storageRoot.trackColor

                    Rectangle {
                        height: parent.height
                        readonly property real frac: Math.min(1, Math.max(0, modelData.used_fraction ?? 0))
                        width: Math.max(4, parent.width * frac)
                        radius: parent.radius
                        color: storageRoot.dimmed
                            ? (storageRoot.isDark ? "#b4b4ba" : "#6e6e73")
                            : (frac >= 0.9 ? "#ff453a" : (frac >= 0.78 ? "#ff9f0a" : storageRoot.accentColor))
                    }
                }

                Text {
                    visible: storageRoot.isLarge
                    width: parent.width
                    elide: Text.ElideRight
                    text: modelData.mount_point + " (" + modelData.fs_type + ")"
                          + (modelData.model && modelData.model !== modelData.name ? " · " + modelData.model : "")
                    color: storageRoot.fgSecondary
                    font.family: storageRoot.family
                    font.pixelSize: 10
                }
            }
        }
    }
}
