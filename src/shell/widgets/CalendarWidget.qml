// Calendar widget: Today card (Small), Today + mini month (Medium),
// and full month grid (Large).

import QtQuick
import Quickshell

Item {
    id: calRoot

    property string size: "small"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})

    readonly property bool isSmall: size === "small"
    readonly property bool isMedium: size === "medium"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color todayRed: dimmed ? (isDark ? "#b4b4ba" : "#6e6e73") : "#ff453a"

    SystemClock {
        id: clock
        precision: SystemClock.Minutes
    }

    readonly property date today: clock.date
    readonly property int todayYear: today.getFullYear()
    readonly property int todayMonth: today.getMonth()
    readonly property int todayDay: today.getDate()

    readonly property var monthCells: {
        const first = new Date(todayYear, todayMonth, 1)
        const startOffset = (first.getDay() + 6) % 7 // Monday = 0
        const daysInMonth = new Date(todayYear, todayMonth + 1, 0).getDate()
        const cells = []
        for (let i = 0; i < startOffset; i++) {
            cells.push(0)
        }
        for (let d = 1; d <= daysInMonth; d++) {
            cells.push(d)
        }
        while (cells.length < 42 && cells.length % 7 !== 0) {
            cells.push(0)
        }
        return cells
    }

    readonly property var weekHeaders: ["M", "T", "W", "T", "F", "S", "S"]

    // Small: centered Today card.
    Column {
        visible: calRoot.isSmall
        anchors.centerIn: parent
        spacing: 2

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.formatDate(calRoot.today, "dddd").toUpperCase()
            color: calRoot.todayRed
            font.family: calRoot.family
            font.pixelSize: 12
            font.bold: true
            font.letterSpacing: 1
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: String(calRoot.todayDay)
            color: calRoot.fgPrimary
            font.family: calRoot.family
            font.pixelSize: 64
            font.weight: Font.Light
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.formatDate(calRoot.today, "MMMM yyyy")
            color: calRoot.fgSecondary
            font.family: calRoot.family
            font.pixelSize: 12
        }
    }

    // Medium: Today summary on left + compact month grid on right.
    Row {
        visible: calRoot.isMedium
        anchors.fill: parent
        anchors.margins: 16
        spacing: 14

        Column {
            width: 112
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Text {
                width: parent.width
                elide: Text.ElideRight
                text: Qt.formatDate(calRoot.today, "dddd").toUpperCase()
                color: calRoot.todayRed
                font.family: calRoot.family
                font.pixelSize: 11
                font.bold: true
            }
            Text {
                text: String(calRoot.todayDay)
                color: calRoot.fgPrimary
                font.family: calRoot.family
                font.pixelSize: 48
                font.weight: Font.Light
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: Qt.formatDate(calRoot.today, "MMMM")
                color: calRoot.fgSecondary
                font.family: calRoot.family
                font.pixelSize: 12
                font.bold: true
            }
        }

        Column {
            width: parent.width - 126
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Grid {
                columns: 7
                width: parent.width
                Repeater {
                    model: calRoot.weekHeaders
                    Text {
                        required property string modelData
                        width: Math.floor(parent.width / 7)
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData
                        color: calRoot.fgSecondary
                        font.family: calRoot.family
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
            }

            Grid {
                columns: 7
                width: parent.width
                rowSpacing: 2

                Repeater {
                    model: calRoot.monthCells
                    Item {
                        required property int modelData
                        width: Math.floor(parent.width / 7)
                        height: 19
                        readonly property bool isToday: modelData === calRoot.todayDay

                        Rectangle {
                            visible: parent.isToday
                            anchors.centerIn: parent
                            width: 18
                            height: 18
                            radius: 9
                            color: calRoot.todayRed
                        }

                        Text {
                            anchors.centerIn: parent
                            visible: parent.modelData > 0
                            text: String(parent.modelData)
                            color: parent.isToday ? "#ffffff" : calRoot.fgPrimary
                            font.family: calRoot.family
                            font.pixelSize: 10
                            font.bold: parent.isToday
                        }
                    }
                }
            }
        }
    }

    // Large: full monthly calendar.
    Column {
        visible: calRoot.isLarge
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12

        Row {
            width: parent.width
            Text {
                text: Qt.formatDate(calRoot.today, "MMMM yyyy")
                color: calRoot.fgPrimary
                font.family: calRoot.family
                font.pixelSize: 20
                font.bold: true
            }
            Item { width: 1; height: 1 }
        }

        Grid {
            columns: 7
            width: parent.width
            Repeater {
                model: ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
                Text {
                    required property string modelData
                    width: Math.floor(parent.width / 7)
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData
                    color: calRoot.fgSecondary
                    font.family: calRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
            }
        }

        Grid {
            columns: 7
            width: parent.width
            rowSpacing: 8

            Repeater {
                model: calRoot.monthCells
                Item {
                    required property int modelData
                    width: Math.floor(parent.width / 7)
                    height: 36
                    readonly property bool isToday: modelData === calRoot.todayDay

                    Rectangle {
                        visible: parent.isToday
                        anchors.centerIn: parent
                        width: 30
                        height: 30
                        radius: 15
                        color: calRoot.todayRed
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: parent.modelData > 0
                        text: String(parent.modelData)
                        color: parent.isToday ? "#ffffff" : calRoot.fgPrimary
                        font.family: calRoot.family
                        font.pixelSize: 13
                        font.bold: parent.isToday
                    }
                }
            }
        }
    }
}
