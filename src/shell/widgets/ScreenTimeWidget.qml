// Screen Time widget backed by Shell.Native ScreenTime (Small / Medium / Large).

import QtQuick

Item {
    id: stRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var screenTime: null
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false

    readonly property bool isSmall: size === "small"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color trackColor: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10)

    readonly property var barPalette: ["#0a84ff", "#30d158", "#ff9f0a", "#bf5af2", "#ff453a"]

    readonly property string totalText: previewMode
        ? "3h 42m"
        : (screenTime ? screenTime.todayTotalFormatted : "0m")

    readonly property var apps: previewMode ? [
        { name: "VS Code", formatted: "1h 48m", fraction: 0.49 },
        { name: "Chrome", formatted: "1h 04m", fraction: 0.29 },
        { name: "Konsole", formatted: "32m", fraction: 0.14 },
        { name: "Settings", formatted: "18m", fraction: 0.08 }
    ] : (screenTime ? (screenTime.todayApps ?? []) : [])

    readonly property var days: previewMode ? [
        { dayLabel: "Thu", seconds: 9000 },
        { dayLabel: "Fri", seconds: 12600 },
        { dayLabel: "Sat", seconds: 6400 },
        { dayLabel: "Sun", seconds: 8200 },
        { dayLabel: "Mon", seconds: 14100 },
        { dayLabel: "Tue", seconds: 11200 },
        { dayLabel: "Wed", seconds: 13320 }
    ] : (screenTime ? (screenTime.dailyTotals ?? []) : [])

    readonly property int maxDaySeconds: {
        let m = 3600
        for (let i = 0; i < days.length; i++) {
            const s = Number(days[i].seconds ?? 0)
            if (s > m) {
                m = s
            }
        }
        return m
    }

    readonly property var visibleApps: apps.slice(0, isSmall ? 2 : (isLarge ? 5 : 4))

    function appColor(index) {
        if (dimmed) {
            return isDark ? "#b4b4ba" : "#6e6e73"
        }
        return barPalette[index % barPalette.length]
    }

    Column {
        anchors.fill: parent
        anchors.margins: stRoot.isSmall ? 14 : 16
        spacing: stRoot.isLarge ? 12 : (stRoot.isSmall ? 8 : 7)

        // Header + daily total.
        Row {
            width: parent.width
            Text {
                anchors.baseline: totalLbl.baseline
                text: "Screen Time"
                color: stRoot.fgSecondary
                font.family: stRoot.family
                font.pixelSize: 11
                font.bold: true
            }
            Item {
                width: Math.max(0, parent.width - parent.children[0].implicitWidth - totalLbl.implicitWidth)
                height: 1
            }
            Text {
                id: totalLbl
                text: stRoot.totalText
                color: stRoot.fgPrimary
                font.family: stRoot.family
                font.pixelSize: stRoot.isSmall ? 18 : 20
                font.bold: true
            }
        }

        // 7-day bar chart (Large only).
        Item {
            visible: stRoot.isLarge
            width: parent.width
            height: 108

            Row {
                anchors.fill: parent
                spacing: 8

                Repeater {
                    model: stRoot.days
                    Column {
                        required property var modelData
                        required property int index
                        readonly property bool isToday: index === stRoot.days.length - 1
                        width: Math.floor((parent.width - 48) / 7)
                        height: parent.height
                        spacing: 4

                        Item {
                            width: parent.width
                            height: parent.height - 18

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                width: Math.min(22, parent.width - 4)
                                height: Math.max(4, Math.round(parent.height * Math.min(1, Number(modelData.seconds ?? 0) / stRoot.maxDaySeconds)))
                                radius: 5
                                color: parent.parent.isToday
                                    ? (stRoot.dimmed ? (stRoot.isDark ? "#b4b4ba" : "#6e6e73") : stRoot.accentColor)
                                    : stRoot.trackColor
                            }
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData.dayLabel ?? ""
                            color: parent.isToday ? stRoot.fgPrimary : stRoot.fgSecondary
                            font.family: stRoot.family
                            font.pixelSize: 10
                            font.bold: parent.isToday
                        }
                    }
                }
            }
        }

        Rectangle {
            visible: stRoot.isLarge
            width: parent.width
            height: 1
            color: stRoot.trackColor
        }

        // Empty state.
        Text {
            visible: stRoot.visibleApps.length === 0
            width: parent.width
            text: "Tracking active apps locally…"
            color: stRoot.fgSecondary
            font.family: stRoot.family
            font.pixelSize: 11
            font.italic: true
        }

        // App usage bars.
        Column {
            width: parent.width
            spacing: stRoot.isSmall ? 8 : 6

            Repeater {
                model: stRoot.visibleApps
                Column {
                    required property var modelData
                    required property int index
                    width: parent.width
                    spacing: 2

                    Row {
                        width: parent.width
                        Text {
                            width: parent.width * 0.66
                            elide: Text.ElideRight
                            text: modelData.name ?? ""
                            color: stRoot.fgPrimary
                            font.family: stRoot.family
                            font.pixelSize: 11
                            font.bold: true
                        }
                        Text {
                            width: parent.width * 0.34
                            horizontalAlignment: Text.AlignRight
                            text: modelData.formatted ?? ""
                            color: stRoot.fgSecondary
                            font.family: stRoot.family
                            font.pixelSize: 10
                        }
                    }

                    Rectangle {
                        width: parent.width
                        height: 6
                        radius: 3
                        color: stRoot.trackColor

                        Rectangle {
                            height: parent.height
                            width: Math.max(4, parent.width * Math.min(1, Math.max(0, modelData.fraction ?? 0)))
                            radius: 3
                            color: stRoot.appColor(index)
                        }
                    }
                }
            }
        }
    }
}
