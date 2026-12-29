// Interactive calendar popover shown when clicking the menu bar clock.

import QtQuick
import Quickshell
import "ThemeValues.js" as ThemeValues

Item {
    id: root

    required property var panel
    required property var clockDate
    property string dateFormat: "dddd, MMMM d, yyyy"

    readonly property var looks: panel.settings.theme.menu
    readonly property var menuFont: panel.settings.theme.fonts.menu

    property int viewYear: clockDate.getFullYear()
    property int viewMonth: clockDate.getMonth()

    readonly property bool isCurrentMonth:
        viewYear === clockDate.getFullYear() && viewMonth === clockDate.getMonth()

    readonly property var weekdayNames: ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"]

    readonly property real padX: 10
    readonly property real topPad: 10
    readonly property real dateHeaderH: 20
    readonly property real monthNavH: 26
    readonly property real weekdayH: 18
    readonly property real cellW: 32
    readonly property real cellH: 22
    readonly property real footerH: Math.max(looks.item_height ?? 22, 24)
    readonly property real bottomPad: 6

    implicitWidth: cellW * 7 + padX * 2
    implicitHeight: topPad + dateHeaderH + 4 + monthNavH + weekdayH + cellH * 6 + 6 + 1 + 4 + footerH + bottomPad

    function resetToToday() {
        viewYear = clockDate.getFullYear()
        viewMonth = clockDate.getMonth()
    }

    function stepMonth(delta) {
        let m = viewMonth + delta
        let y = viewYear
        while (m < 0) {
            m += 12
            y -= 1
        }
        while (m > 11) {
            m -= 12
            y += 1
        }
        viewMonth = m
        viewYear = y
    }

    Component.onCompleted: resetToToday()
    onVisibleChanged: {
        if (visible) {
            resetToToday()
        }
    }
    Connections {
        target: root.panel
        function onOpenTitleChanged() {
            if (root.panel.openTitle !== null && root.visible) {
                root.resetToToday()
            }
        }
    }

    readonly property string monthTitle: {
        const first = new Date(viewYear, viewMonth, 1)
        return first.toLocaleDateString(Qt.locale(), "MMMM yyyy")
    }

    readonly property var calendarCells: {
        const todayY = clockDate.getFullYear()
        const todayM = clockDate.getMonth()
        const todayD = clockDate.getDate()

        const firstOfMonth = new Date(viewYear, viewMonth, 1)
        const startOffset = firstOfMonth.getDay()
        const cells = []
        for (let i = 0; i < 42; i++) {
            const d = new Date(viewYear, viewMonth, 1 - startOffset + i)
            cells.push({
                day: d.getDate(),
                inMonth: d.getMonth() === viewMonth,
                isToday: d.getFullYear() === todayY && d.getMonth() === todayM && d.getDate() === todayD
            })
        }
        return cells
    }

    Column {
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            topMargin: root.topPad
        }

        // Full date header.
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            height: root.dateHeaderH
            verticalAlignment: Text.AlignVCenter
            text: root.clockDate.toLocaleDateString(Qt.locale(), root.dateFormat)
            color: ThemeValues.color(root.looks.text_color)
            font.family: root.menuFont.family
            font.pixelSize: Math.max(11, root.menuFont.size - 1)
            font.bold: true
            elide: Text.ElideRight
        }

        Item { width: 1; height: 4 }

        // Month navigation row.
        Item {
            width: parent.width
            height: root.monthNavH

            Rectangle {
                id: prevBtn
                x: root.padX
                anchors.verticalCenter: parent.verticalCenter
                width: 22
                height: 20
                radius: 4
                color: prevArea.containsMouse ? ThemeValues.color(root.looks.separator_color) : "transparent"

                Text {
                    anchors.centerIn: parent
                    text: "‹"
                    color: ThemeValues.color(root.looks.text_color)
                    font.family: root.menuFont.family
                    font.pixelSize: root.menuFont.size + 2
                }
                MouseArea {
                    id: prevArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.stepMonth(-1)
                }
            }

            Row {
                anchors.centerIn: parent
                spacing: 6

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.monthTitle
                    color: ThemeValues.color(root.looks.text_color)
                    font.family: root.menuFont.family
                    font.pixelSize: Math.max(11, root.menuFont.size - 1)
                }

                Rectangle {
                    visible: !root.isCurrentMonth
                    anchors.verticalCenter: parent.verticalCenter
                    width: todayText.implicitWidth + 10
                    height: 16
                    radius: 8
                    color: todayArea.containsMouse ? ThemeValues.color(root.looks.separator_color) : "transparent"
                    border.width: 1
                    border.color: ThemeValues.color(root.looks.separator_color)

                    Text {
                        id: todayText
                        anchors.centerIn: parent
                        text: "Today"
                        color: ThemeValues.color(root.looks.text_color)
                        font.family: root.menuFont.family
                        font.pixelSize: Math.max(9, root.menuFont.size - 4)
                        font.bold: true
                    }
                    MouseArea {
                        id: todayArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: root.resetToToday()
                    }
                }
            }

            Rectangle {
                id: nextBtn
                anchors.right: parent.right
                anchors.rightMargin: root.padX
                anchors.verticalCenter: parent.verticalCenter
                width: 22
                height: 20
                radius: 4
                color: nextArea.containsMouse ? ThemeValues.color(root.looks.separator_color) : "transparent"

                Text {
                    anchors.centerIn: parent
                    text: "›"
                    color: ThemeValues.color(root.looks.text_color)
                    font.family: root.menuFont.family
                    font.pixelSize: root.menuFont.size + 2
                }
                MouseArea {
                    id: nextArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.stepMonth(1)
                }
            }
        }

        // Weekday headings.
        Row {
            x: root.padX
            height: root.weekdayH
            Repeater {
                model: root.weekdayNames
                Text {
                    required property string modelData
                    width: root.cellW
                    height: root.weekdayH
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: modelData
                    color: ThemeValues.color(root.looks.disabled_text_color)
                    font.family: root.menuFont.family
                    font.pixelSize: Math.max(9, root.menuFont.size - 3)
                    font.bold: true
                }
            }
        }

        // 6x7 day grid.
        Grid {
            x: root.padX
            columns: 7
            Repeater {
                model: root.calendarCells
                Item {
                    required property var modelData
                    width: root.cellW
                    height: root.cellH

                    Rectangle {
                        visible: modelData.isToday
                        anchors.centerIn: parent
                        width: 22
                        height: 20
                        radius: 10
                        clip: true
                        color: "transparent"

                        Fill {
                            anchors.fill: parent
                            fill: root.looks.highlight ?? ({ color: "#007aff" })
                            themeDirectory: root.panel.themeDirectory
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        text: String(modelData.day)
                        color: ThemeValues.color(
                            modelData.isToday ? root.looks.highlight_text_color
                            : (modelData.inMonth ? root.looks.text_color : root.looks.disabled_text_color))
                        font.family: root.menuFont.family
                        font.pixelSize: Math.max(10, root.menuFont.size - 2)
                        font.bold: modelData.isToday
                    }
                }
            }
        }

        Item { width: 1; height: 6 }

        Rectangle {
            width: parent.width
            height: 1
            color: ThemeValues.color(root.looks.separator_color)
        }

        Item { width: 1; height: 4 }

        // Open Date & Time Preferences row.
        Item {
            width: parent.width
            height: root.footerH

            Fill {
                anchors.fill: parent
                visible: openPrefsArea.containsMouse
                fill: root.looks.highlight
                themeDirectory: root.panel.themeDirectory
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: root.padX + 2
                width: parent.width - (root.padX + 2) * 2
                text: "Open Date & Time Preferences…"
                color: ThemeValues.color(
                    openPrefsArea.containsMouse ? root.looks.highlight_text_color : root.looks.text_color)
                font.family: root.menuFont.family
                font.pixelSize: Math.max(11, root.menuFont.size - 1)
                elide: Text.ElideRight
            }

            MouseArea {
                id: openPrefsArea
                anchors.fill: parent
                hoverEnabled: true
                onClicked: {
                    root.panel.closeMenu()
                    Quickshell.execDetached(["mavernix-settings", "datetime"])
                }
            }
        }
    }
}
