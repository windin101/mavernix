// Interactive calendar popover shown when clicking the menu bar clock.
// Integrates live Google Calendar dots, selected-day agenda, and quick-add
// when panel.shell.calendarService is connected.

import QtQuick
import Quickshell
import "ThemeValues.js" as ThemeValues
import "widgets/WidgetLayout.js" as WidgetLayout

Item {
    id: root

    required property var panel
    required property var clockDate
    property string dateFormat: "dddd, MMMM d, yyyy"

    readonly property var looks: panel.settings.theme.menu
    readonly property var menuFont: panel.settings.theme.fonts.menu
    readonly property var calSvc: panel.shell?.calendarService ?? null
    readonly property bool calActive: calSvc !== null && Boolean(calSvc.enabled)

    property int viewYear: clockDate.getFullYear()
    property int viewMonth: clockDate.getMonth()
    property string selectedDateKey: ""
    property bool quickAddOpen: false
    property string quickTitle: ""
    property string quickTime: ""
    property string quickStatus: ""
    property bool quickStatusError: false

    readonly property bool isCurrentMonth:
        viewYear === clockDate.getFullYear() && viewMonth === clockDate.getMonth()

    readonly property string todayKey: dateKeyFor(clockDate.getFullYear(), clockDate.getMonth(), clockDate.getDate())
    readonly property string effectiveSelectedKey: selectedDateKey !== "" ? selectedDateKey : todayKey

    readonly property var selectedDayEvents: {
        if (!calActive) {
            return []
        }
        const _rev = WidgetLayout.toArray(calSvc.events).length
        void _rev
        return WidgetLayout.toArray(calSvc.eventsForDate(effectiveSelectedKey))
    }

    readonly property var weekdayNames: ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"]

    readonly property real padX: 10
    readonly property real topPad: 10
    readonly property real dateHeaderH: 20
    readonly property real monthNavH: 26
    readonly property real weekdayH: 18
    readonly property real cellW: 32
    readonly property real cellH: calActive ? 25 : 22
    readonly property real footerH: Math.max(looks.item_height ?? 22, 24)
    readonly property real bottomPad: 6

    implicitWidth: cellW * 7 + padX * 2
    implicitHeight: contentCol.implicitHeight + topPad + bottomPad

    function pad2(n) {
        return n < 10 ? ("0" + n) : String(n)
    }

    function dateKeyFor(year, monthZeroBased, day) {
        return year + "-" + pad2(monthZeroBased + 1) + "-" + pad2(day)
    }

    function dotsForDateKey(key) {
        if (!calActive || !key || !calSvc.dayDots) {
            return []
        }
        return WidgetLayout.toArray(calSvc.dayDots[key])
    }

    function formatSelectedHeading() {
        if (effectiveSelectedKey === todayKey) {
            return "Today"
        }
        const parts = effectiveSelectedKey.split("-")
        if (parts.length !== 3) {
            return effectiveSelectedKey
        }
        const d = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]))
        return d.toLocaleDateString(Qt.locale(), "ddd, MMM d")
    }

    function resetToToday() {
        viewYear = clockDate.getFullYear()
        viewMonth = clockDate.getMonth()
        selectedDateKey = todayKey
        quickAddOpen = false
        quickStatus = ""
    }

    function handleEscape() {
        if (quickAddOpen) {
            quickAddOpen = false
            quickStatus = ""
            return true
        }
        return false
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

    function submitQuickEvent() {
        if (!calActive) {
            return
        }
        if (quickTitle.trim() === "") {
            quickStatusError = true
            quickStatus = "Enter a title."
            return
        }
        quickStatusError = false
        quickStatus = "Adding…"
        calSvc.createQuickEvent(quickTitle.trim(), effectiveSelectedKey, quickTime.trim(), 60)
    }

    Connections {
        target: root.calSvc
        function onQuickEventCreated(ok, message) {
            if (ok) {
                root.quickTitle = ""
                root.quickTime = ""
                root.quickStatus = ""
                root.quickStatusError = false
                root.quickAddOpen = false
            } else {
                root.quickStatusError = true
                root.quickStatus = message
            }
        }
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
            const key = dateKeyFor(d.getFullYear(), d.getMonth(), d.getDate())
            cells.push({
                day: d.getDate(),
                dateKey: key,
                inMonth: d.getMonth() === viewMonth,
                isToday: d.getFullYear() === todayY && d.getMonth() === todayM && d.getDate() === todayD,
                isSelected: key === effectiveSelectedKey
            })
        }
        return cells
    }

    Column {
        id: contentCol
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

        // 6x7 day grid with clickable selection and coloured event dots.
        Grid {
            x: root.padX
            columns: 7
            Repeater {
                model: root.calendarCells
                Item {
                    id: dayCell
                    required property var modelData
                    width: root.cellW
                    height: root.cellH
                    readonly property var dots: root.dotsForDateKey(modelData.dateKey)

                    Rectangle {
                        visible: dayCell.modelData.isSelected && !dayCell.modelData.isToday && root.calActive
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 0
                        width: 22
                        height: 20
                        radius: 10
                        color: ThemeValues.color(root.looks.separator_color)
                        border.width: 1
                        border.color: ThemeValues.color((root.looks.highlight ?? ({ color: "#007aff" })).color ?? "#007aff")
                    }

                    Rectangle {
                        visible: dayCell.modelData.isToday
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: root.calActive ? 0 : 1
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
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: root.calActive ? 3 : 4
                        text: String(dayCell.modelData.day)
                        color: ThemeValues.color(
                            dayCell.modelData.isToday ? root.looks.highlight_text_color
                            : (dayCell.modelData.inMonth ? root.looks.text_color : root.looks.disabled_text_color))
                        font.family: root.menuFont.family
                        font.pixelSize: Math.max(10, root.menuFont.size - 2)
                        font.bold: dayCell.modelData.isToday || (root.calActive && dayCell.modelData.isSelected)
                    }

                    Row {
                        visible: dayCell.dots.length > 0
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 1
                        spacing: 2

                        Repeater {
                            model: dayCell.dots
                            Rectangle {
                                required property string modelData
                                width: 3
                                height: 3
                                radius: 2
                                color: modelData
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: root.calActive
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            root.selectedDateKey = dayCell.modelData.dateKey
                            root.quickStatus = ""
                        }
                    }
                }
            }
        }

        // --- Google Calendar Agenda & Quick-Add ---
        Item {
            visible: root.calActive
            width: parent.width
            height: 6
        }

        Rectangle {
            visible: root.calActive
            width: parent.width
            height: 1
            color: ThemeValues.color(root.looks.separator_color)
        }

        Item {
            visible: root.calActive
            width: parent.width
            height: 26

            Text {
                x: root.padX + 2
                anchors.verticalCenter: parent.verticalCenter
                text: root.formatSelectedHeading()
                color: ThemeValues.color(root.looks.text_color)
                font.family: root.menuFont.family
                font.pixelSize: Math.max(10, root.menuFont.size - 2)
                font.bold: true
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: root.padX
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Rectangle {
                    width: 20
                    height: 18
                    radius: 4
                    color: addToggleArea.containsMouse ? ThemeValues.color(root.looks.separator_color) : "transparent"

                    Text {
                        anchors.centerIn: parent
                        text: root.quickAddOpen ? "×" : "+"
                        color: ThemeValues.color(root.looks.text_color)
                        font.family: root.menuFont.family
                        font.pixelSize: 13
                        font.bold: true
                    }
                    MouseArea {
                        id: addToggleArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.quickAddOpen = !root.quickAddOpen
                            root.quickStatus = ""
                            if (root.quickAddOpen) {
                                Qt.callLater(() => quickTitleInput.forceActiveFocus())
                            }
                        }
                    }
                }

                Rectangle {
                    width: 20
                    height: 18
                    radius: 4
                    color: calRefArea.containsMouse ? ThemeValues.color(root.looks.separator_color) : "transparent"

                    Text {
                        anchors.centerIn: parent
                        text: root.calSvc?.loading ? "…" : "↻"
                        color: ThemeValues.color(root.looks.text_color)
                        font.family: root.menuFont.family
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: calRefArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.calSvc?.refresh()
                    }
                }
            }
        }

        // Inline Quick-Add form.
        Column {
            visible: root.calActive && root.quickAddOpen
            x: root.padX
            width: parent.width - root.padX * 2
            spacing: 5
            bottomPadding: 6

            Rectangle {
                width: parent.width
                height: 24
                radius: 6
                color: Qt.rgba(0.5, 0.5, 0.5, 0.14)
                border.width: 1
                border.color: ThemeValues.color(root.looks.separator_color)

                Text {
                    visible: quickTitleInput.text === ""
                    anchors.verticalCenter: parent.verticalCenter
                    x: 8
                    text: "Event title"
                    color: ThemeValues.color(root.looks.disabled_text_color)
                    font.family: root.menuFont.family
                    font.pixelSize: 11
                }

                TextInput {
                    id: quickTitleInput
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    verticalAlignment: TextInput.AlignVCenter
                    text: root.quickTitle
                    onTextChanged: root.quickTitle = text
                    onAccepted: root.submitQuickEvent()
                    color: ThemeValues.color(root.looks.text_color)
                    font.family: root.menuFont.family
                    font.pixelSize: 11
                    clip: true
                }
            }

            Row {
                width: parent.width
                spacing: 6

                Rectangle {
                    width: parent.width - addSubmitBtn.width - 6
                    height: 24
                    radius: 6
                    color: Qt.rgba(0.5, 0.5, 0.5, 0.14)
                    border.width: 1
                    border.color: ThemeValues.color(root.looks.separator_color)

                    Text {
                        visible: quickTimeInput.text === ""
                        anchors.verticalCenter: parent.verticalCenter
                        x: 8
                        text: "14:30 (or blank = all day)"
                        color: ThemeValues.color(root.looks.disabled_text_color)
                        font.family: root.menuFont.family
                        font.pixelSize: 10
                    }

                    TextInput {
                        id: quickTimeInput
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        verticalAlignment: TextInput.AlignVCenter
                        text: root.quickTime
                        onTextChanged: root.quickTime = text
                        onAccepted: root.submitQuickEvent()
                        color: ThemeValues.color(root.looks.text_color)
                        font.family: root.menuFont.family
                        font.pixelSize: 11
                        clip: true
                    }
                }

                Rectangle {
                    id: addSubmitBtn
                    width: 48
                    height: 24
                    radius: 6
                    color: "#0a84ff"

                    Text {
                        anchors.centerIn: parent
                        text: "Add"
                        color: "#ffffff"
                        font.family: root.menuFont.family
                        font.pixelSize: 11
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.submitQuickEvent()
                    }
                }
            }

            Text {
                visible: root.quickStatus !== ""
                text: root.quickStatus
                color: root.quickStatusError ? "#ff453a" : ThemeValues.color(root.looks.disabled_text_color)
                font.family: root.menuFont.family
                font.pixelSize: 10
            }
        }

        // Selected-day event rows.
        Column {
            visible: root.calActive
            x: root.padX
            width: parent.width - root.padX * 2
            spacing: 2
            bottomPadding: 4

            Text {
                visible: root.selectedDayEvents.length === 0
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: root.calSvc?.error ? root.calSvc.error : "No events"
                color: root.calSvc?.error ? "#ff453a" : ThemeValues.color(root.looks.disabled_text_color)
                font.family: root.menuFont.family
                font.pixelSize: 10
            }

            Repeater {
                model: root.selectedDayEvents.slice(0, 4)

                Item {
                    id: evItem
                    required property var modelData
                    width: parent.width
                    height: 22

                    Rectangle {
                        visible: evArea.containsMouse
                        anchors.fill: parent
                        radius: 4
                        color: ThemeValues.color(root.looks.separator_color)
                    }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 4
                        spacing: 6

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 6
                            height: 6
                            radius: 3
                            color: evItem.modelData.color ?? "#0a84ff"
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 50
                            elide: Text.ElideRight
                            text: evItem.modelData.timeLabel ?? ""
                            color: ThemeValues.color(root.looks.disabled_text_color)
                            font.family: root.menuFont.family
                            font.pixelSize: 9
                        }

                        Text {
                            textFormat: Text.PlainText
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 70
                            elide: Text.ElideRight
                            text: evItem.modelData.title ?? ""
                            color: ThemeValues.color(root.looks.text_color)
                            font.family: root.menuFont.family
                            font.pixelSize: 10
                        }
                    }

                    MouseArea {
                        id: evArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            const link = String(evItem.modelData.htmlLink ?? "").trim()
                            if (link !== "" && !/[\x00-\x1f\x7f]/.test(link) && /^https?:\/\/[^\/\s]+/i.test(link)) {
                                root.panel.closeMenu()
                                Qt.openUrlExternally(link)
                            }
                        }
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
