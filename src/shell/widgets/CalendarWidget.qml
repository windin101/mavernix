// Calendar widget: Today card (Small), Today + upcoming + mini month (Medium),
// and interactive full month grid + selected-day agenda (Large). Pulls live
// events from shell.calendarService when Google Calendar is connected.

import QtQuick
import Quickshell
import "WidgetLayout.js" as WidgetLayout

Item {
    id: calRoot

    property string size: "small"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property var shell: null
    property bool previewMode: false

    readonly property bool isSmall: size === "small"
    readonly property bool isMedium: size === "medium"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color todayRed: dimmed ? (isDark ? "#b4b4ba" : "#6e6e73") : "#ff453a"

    readonly property var calSvc: previewMode ? null : (shell?.calendarService ?? null)
    readonly property bool calActive: calSvc !== null && Boolean(calSvc.enabled)

    SystemClock {
        id: clock
        precision: SystemClock.Minutes
    }

    readonly property date today: clock.date
    readonly property int todayYear: today.getFullYear()
    readonly property int todayMonth: today.getMonth()
    readonly property int todayDay: today.getDate()
    readonly property string todayKey: dateKeyFor(todayYear, todayMonth, todayDay)

    property string selectedDateKey: ""
    readonly property string effectiveSelectedKey: selectedDateKey !== "" ? selectedDateKey : todayKey

    readonly property var upcomingList: calActive ? WidgetLayout.toArray(calSvc.upcomingEvents) : []
    readonly property var selectedDayEvents: {
        if (!calActive) {
            return []
        }
        const _rev = WidgetLayout.toArray(calSvc.events).length
        void _rev
        return WidgetLayout.toArray(calSvc.eventsForDate(effectiveSelectedKey))
    }

    function pad2(n) {
        return n < 10 ? ("0" + n) : String(n)
    }

    function dateKeyFor(year, monthZeroBased, day) {
        return year + "-" + pad2(monthZeroBased + 1) + "-" + pad2(day)
    }

    function dotsForDay(day) {
        if (!calActive || day <= 0) {
            return []
        }
        const dots = calSvc.dayDots
        if (!dots) {
            return []
        }
        return WidgetLayout.toArray(dots[dateKeyFor(todayYear, todayMonth, day)])
    }

    function openEvent(ev) {
        if (previewMode || !ev) {
            return
        }
        const link = String(ev.htmlLink ?? "").trim()
        if (WidgetLayout.isSafeHttpUrl(link)) {
            Qt.openUrlExternally(link)
        }
    }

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

    // Small: centered Today card with optional 1-line next event pill.
    Item {
        visible: calRoot.isSmall
        anchors.fill: parent
        anchors.margins: 12

        Column {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: (calRoot.calActive && calRoot.upcomingList.length > 0) ? -12 : 0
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
                font.pixelSize: 60
                font.weight: Font.Light
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Qt.formatDate(calRoot.today, "MMMM yyyy")
                color: calRoot.fgSecondary
                font.family: calRoot.family
                font.pixelSize: 11
            }
        }

        Rectangle {
            visible: calRoot.calActive && calRoot.upcomingList.length > 0
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 24
            radius: 8
            color: calRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)

            readonly property var nextEv: calRoot.upcomingList.length > 0 ? calRoot.upcomingList[0] : null

            Row {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 5

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 3
                    height: 12
                    radius: 2
                    color: calRoot.dimmed ? "#8e8e93" : (parent.parent.nextEv?.color ?? calRoot.accentColor)
                }

                Text {
                    textFormat: Text.PlainText
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 10
                    elide: Text.ElideRight
                    text: parent.parent.nextEv
                        ? ((parent.parent.nextEv.timeLabel ?? "") + " · " + (parent.parent.nextEv.title ?? ""))
                        : ""
                    color: calRoot.fgPrimary
                    font.family: calRoot.family
                    font.pixelSize: 9
                    font.bold: true
                }
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: calRoot.openEvent(parent.nextEv)
            }
        }
    }

    // Medium: Today + up to 2 upcoming events on left, compact month grid with dots on right.
    Row {
        visible: calRoot.isMedium
        anchors.fill: parent
        anchors.margins: 14
        spacing: 12

        Item {
            width: 136
            height: parent.height

            Column {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: (calRoot.calActive && calRoot.upcomingList.length > 0) ? undefined : parent.verticalCenter
                spacing: 1

                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: Qt.formatDate(calRoot.today, "dddd").toUpperCase()
                    color: calRoot.todayRed
                    font.family: calRoot.family
                    font.pixelSize: 10
                    font.bold: true
                }
                Text {
                    text: String(calRoot.todayDay)
                    color: calRoot.fgPrimary
                    font.family: calRoot.family
                    font.pixelSize: (calRoot.calActive && calRoot.upcomingList.length > 0) ? 38 : 48
                    font.weight: Font.Light
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: Qt.formatDate(calRoot.today, "MMMM")
                    color: calRoot.fgSecondary
                    font.family: calRoot.family
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Column {
                visible: calRoot.calActive && calRoot.upcomingList.length > 0
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                spacing: 4

                Repeater {
                    model: calRoot.upcomingList.slice(0, 2)

                    Rectangle {
                        id: upRow
                        required property var modelData
                        width: parent.width
                        height: 28
                        radius: 6
                        color: upArea.containsMouse
                            ? (calRoot.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10))
                            : (calRoot.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05))

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 5
                            anchors.rightMargin: 5
                            spacing: 5

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 3
                                height: 18
                                radius: 2
                                color: calRoot.dimmed ? "#8e8e93" : (upRow.modelData.color ?? calRoot.accentColor)
                            }

                            Column {
                                width: parent.width - 10
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 0

                                Text {
                                    textFormat: Text.PlainText
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: upRow.modelData.title ?? ""
                                    color: calRoot.fgPrimary
                                    font.family: calRoot.family
                                    font.pixelSize: 9
                                    font.bold: true
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: upRow.modelData.timeLabel ?? ""
                                    color: calRoot.fgSecondary
                                    font.family: calRoot.family
                                    font.pixelSize: 8
                                }
                            }
                        }

                        MouseArea {
                            id: upArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: calRoot.openEvent(upRow.modelData)
                        }
                    }
                }
            }
        }

        Column {
            width: parent.width - 148
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3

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
                        font.pixelSize: 9
                        font.bold: true
                    }
                }
            }

            Grid {
                columns: 7
                width: parent.width
                rowSpacing: 1

                Repeater {
                    model: calRoot.monthCells
                    Item {
                        required property int modelData
                        width: Math.floor(parent.width / 7)
                        height: 20
                        readonly property bool isToday: modelData === calRoot.todayDay
                        readonly property var dots: calRoot.dotsForDay(modelData)

                        Rectangle {
                            visible: parent.isToday
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 0
                            width: 17
                            height: 17
                            radius: 9
                            color: calRoot.todayRed
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 2
                            visible: parent.modelData > 0
                            text: String(parent.modelData)
                            color: parent.isToday ? "#ffffff" : calRoot.fgPrimary
                            font.family: calRoot.family
                            font.pixelSize: 9
                            font.bold: parent.isToday
                        }

                        Row {
                            visible: parent.dots.length > 0 && !parent.isToday
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            spacing: 2

                            Repeater {
                                model: parent.parent.dots
                                Rectangle {
                                    required property string modelData
                                    width: 3
                                    height: 3
                                    radius: 2
                                    color: calRoot.dimmed ? "#8e8e93" : modelData
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Large: full monthly calendar with clickable days, dots, and selected-day agenda.
    Column {
        visible: calRoot.isLarge
        anchors.fill: parent
        anchors.margins: 16
        spacing: 8

        Item {
            width: parent.width
            height: 26

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: Qt.formatDate(calRoot.today, "MMMM yyyy")
                color: calRoot.fgPrimary
                font.family: calRoot.family
                font.pixelSize: 18
                font.bold: true
            }

            Rectangle {
                visible: calRoot.calActive
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 22
                height: 22
                radius: 11
                color: lgRefArea.containsMouse
                    ? (calRoot.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
                    : (calRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

                Text {
                    anchors.centerIn: parent
                    text: calRoot.calSvc?.loading ? "…" : "↻"
                    color: calRoot.fgPrimary
                    font.family: calRoot.family
                    font.pixelSize: 11
                }
                MouseArea {
                    id: lgRefArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: calRoot.calSvc.refresh()
                }
            }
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
                    id: lgCell
                    required property int modelData
                    width: Math.floor(parent.width / 7)
                    height: calRoot.calActive ? 26 : 36
                    readonly property bool isToday: modelData === calRoot.todayDay
                    readonly property string cellKey: modelData > 0 ? calRoot.dateKeyFor(calRoot.todayYear, calRoot.todayMonth, modelData) : ""
                    readonly property bool isSelected: calRoot.calActive && cellKey !== "" && cellKey === calRoot.effectiveSelectedKey
                    readonly property var dots: calRoot.dotsForDay(modelData)

                    Rectangle {
                        visible: lgCell.isSelected && !lgCell.isToday
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 0
                        width: 22
                        height: 20
                        radius: 10
                        color: calRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                        border.width: 1
                        border.color: calRoot.accentColor
                    }

                    Rectangle {
                        visible: lgCell.isToday
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 0
                        width: 22
                        height: 20
                        radius: 10
                        color: calRoot.todayRed
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: calRoot.calActive ? 3 : 8
                        visible: lgCell.modelData > 0
                        text: String(lgCell.modelData)
                        color: lgCell.isToday ? "#ffffff" : calRoot.fgPrimary
                        font.family: calRoot.family
                        font.pixelSize: calRoot.calActive ? 11 : 13
                        font.bold: lgCell.isToday || lgCell.isSelected
                    }

                    Row {
                        visible: lgCell.dots.length > 0
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        spacing: 2

                        Repeater {
                            model: lgCell.dots
                            Rectangle {
                                required property string modelData
                                width: 4
                                height: 4
                                radius: 2
                                color: calRoot.dimmed ? "#8e8e93" : modelData
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: calRoot.calActive && lgCell.modelData > 0
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: calRoot.selectedDateKey = lgCell.cellKey
                    }
                }
            }
        }

        // Divider + Selected day agenda (shown when Google Calendar is enabled).
        Rectangle {
            visible: calRoot.calActive
            width: parent.width
            height: 1
            color: calRoot.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.10)
        }

        Column {
            visible: calRoot.calActive
            width: parent.width
            spacing: 4

            Text {
                width: parent.width
                elide: Text.ElideRight
                text: calRoot.selectedDayEvents.length === 0 ? "No events" : ("Events · " + calRoot.effectiveSelectedKey)
                color: calRoot.fgSecondary
                font.family: calRoot.family
                font.pixelSize: 10
                font.bold: true
            }

            Repeater {
                model: calRoot.selectedDayEvents.slice(0, 3)

                Rectangle {
                    id: agRow
                    required property var modelData
                    width: parent.width
                    height: 24
                    radius: 6
                    color: agArea.containsMouse
                        ? (calRoot.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10))
                        : (calRoot.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05))

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        spacing: 6

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 3
                            height: 14
                            radius: 2
                            color: calRoot.dimmed ? "#8e8e93" : (agRow.modelData.color ?? calRoot.accentColor)
                        }

                        Text {
                            textFormat: Text.PlainText
                            anchors.verticalCenter: parent.verticalCenter
                            width: 50
                            elide: Text.ElideRight
                            text: agRow.modelData.timeLabel ?? ""
                            color: calRoot.fgSecondary
                            font.family: calRoot.family
                            font.pixelSize: 9
                        }

                        Text {
                            textFormat: Text.PlainText
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 66
                            elide: Text.ElideRight
                            text: agRow.modelData.title ?? ""
                            color: calRoot.fgPrimary
                            font.family: calRoot.family
                            font.pixelSize: 10
                            font.bold: true
                        }
                    }

                    MouseArea {
                        id: agArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: calRoot.openEvent(agRow.modelData)
                    }
                }
            }
        }
    }
}
