// System Monitor widget: CPU, Memory, and GPU load/temperature (Small / Medium).

import QtQuick

Item {
    id: sysRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var stats: null
    property var config: ({})
    property var fonts: ({})

    readonly property bool isMedium: size === "medium"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color trackColor: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.11)

    readonly property real cpuPct: stats ? stats.cpuPercent : 0
    readonly property real cpuTemp: stats ? stats.cpuTempC : -1
    readonly property real memPct: stats ? stats.memoryPercent : 0
    readonly property real memUsed: stats ? stats.memoryUsedGb : 0
    readonly property real memTotal: stats ? stats.memoryTotalGb : 0
    readonly property real gpuPct: stats ? stats.gpuPercent : -1
    readonly property real gpuTemp: stats ? stats.gpuTempC : -1
    readonly property real vramUsed: stats ? stats.gpuVramUsedGb : 0
    readonly property real vramTotal: stats ? stats.gpuVramTotalGb : 0

    function barColor(pct, baseColor) {
        if (dimmed) {
            return isDark ? "#b4b4ba" : "#6e6e73"
        }
        if (pct >= 90) {
            return "#ff453a"
        }
        if (pct >= 75) {
            return "#ff9f0a"
        }
        return baseColor
    }

    function tempText(t) {
        return t > 0 ? (Math.round(t) + "°C") : ""
    }

    Column {
        anchors.fill: parent
        anchors.margins: sysRoot.isMedium ? 16 : 14
        spacing: sysRoot.isMedium ? 11 : 10

        Text {
            text: "System Monitor"
            color: sysRoot.fgPrimary
            font.family: sysRoot.family
            font.pixelSize: sysRoot.isMedium ? 13 : 12
            font.bold: true
        }

        // CPU
        Column {
            width: parent.width
            spacing: 4

            Row {
                width: parent.width
                Text {
                    text: "CPU"
                    color: sysRoot.fgSecondary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
                Item { width: 8; height: 1 }
                Text {
                    visible: sysRoot.cpuTemp > 0
                    text: sysRoot.tempText(sysRoot.cpuTemp)
                    color: sysRoot.fgSecondary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                }
                Item {
                    width: Math.max(0, parent.width - parent.children[0].implicitWidth - parent.children[2].implicitWidth
                                        - parent.children[4].implicitWidth - (sysRoot.cpuTemp > 0 ? 8 : 0))
                    height: 1
                }
                Text {
                    text: Math.round(sysRoot.cpuPct) + "%"
                    color: sysRoot.fgPrimary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Rectangle {
                width: parent.width
                height: 8
                radius: 4
                color: sysRoot.trackColor

                Rectangle {
                    height: parent.height
                    width: Math.max(4, parent.width * Math.min(1, Math.max(0, sysRoot.cpuPct / 100)))
                    radius: 4
                    color: sysRoot.barColor(sysRoot.cpuPct, sysRoot.accentColor)
                    Behavior on width { NumberAnimation { duration: 280 } }
                }
            }
        }

        // Memory
        Column {
            width: parent.width
            spacing: 4

            Row {
                width: parent.width
                Text {
                    text: "Memory"
                    color: sysRoot.fgSecondary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
                Text {
                    width: Math.max(0, parent.width - parent.children[0].implicitWidth)
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideLeft
                    text: sysRoot.isMedium && sysRoot.memTotal > 0
                        ? sysRoot.memUsed.toFixed(1) + " / " + Math.round(sysRoot.memTotal) + " GB (" + Math.round(sysRoot.memPct) + "%)"
                        : Math.round(sysRoot.memPct) + "%"
                    color: sysRoot.fgPrimary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Rectangle {
                width: parent.width
                height: 8
                radius: 4
                color: sysRoot.trackColor

                Rectangle {
                    height: parent.height
                    width: Math.max(4, parent.width * Math.min(1, Math.max(0, sysRoot.memPct / 100)))
                    radius: 4
                    color: sysRoot.barColor(sysRoot.memPct, "#30d158")
                    Behavior on width { NumberAnimation { duration: 280 } }
                }
            }
        }

        // GPU (shown when DRM sysfs provides gpu_busy_percent)
        Column {
            visible: sysRoot.gpuPct >= 0
            width: parent.width
            spacing: 4

            Row {
                width: parent.width
                Text {
                    text: "GPU"
                    color: sysRoot.fgSecondary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
                Item { width: 8; height: 1 }
                Text {
                    visible: sysRoot.gpuTemp > 0
                    text: sysRoot.tempText(sysRoot.gpuTemp)
                    color: sysRoot.fgSecondary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                }
                Text {
                    width: Math.max(0, parent.width - parent.children[0].implicitWidth
                                        - (sysRoot.gpuTemp > 0 ? parent.children[2].implicitWidth + 8 : 0))
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideLeft
                    text: sysRoot.isMedium && sysRoot.vramTotal > 0
                        ? Math.round(sysRoot.gpuPct) + "% · " + sysRoot.vramUsed.toFixed(1) + "/" + Math.round(sysRoot.vramTotal) + " GB"
                        : Math.round(sysRoot.gpuPct) + "%"
                    color: sysRoot.fgPrimary
                    font.family: sysRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Rectangle {
                width: parent.width
                height: 8
                radius: 4
                color: sysRoot.trackColor

                Rectangle {
                    height: parent.height
                    width: Math.max(4, parent.width * Math.min(1, Math.max(0, sysRoot.gpuPct / 100)))
                    radius: 4
                    color: sysRoot.barColor(sysRoot.gpuPct, "#bf5af2")
                    Behavior on width { NumberAnimation { duration: 280 } }
                }
            }
        }
    }
}
