// Reminders desktop widget: interactive Google Tasks checklists with due-date
// badges, one-click completion, list filter chips, and quick-add via Configure.

import QtQuick
import Quickshell
import "WidgetLayout.js" as WidgetLayout

Item {
    id: remRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property var shell: null
    property bool previewMode: false
    property var requestConfigure: null

    readonly property bool isSmall: size === "small"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"

    readonly property var ws: previewMode ? null : (shell?.googleService ?? null)
    readonly property bool activeSvc: previewMode || (ws !== null && Boolean(ws.tasksEnabled))

    readonly property string configListId: String(config?.listId ?? "").trim()
    property string activeChipListId: ""
    readonly property string effectiveListId: activeChipListId !== "" ? activeChipListId : configListId

    readonly property var previewLists: [
        { id: "l1", title: "Personal" },
        { id: "l2", title: "Work" }
    ]

    readonly property var previewTasks: [
        { id: "t1", listId: "l1", listTitle: "Personal", title: "Pay power bill", dueLabel: "Overdue", overdue: true },
        { id: "t2", listId: "l1", listTitle: "Personal", title: "Book dentist", dueLabel: "Today", overdue: false },
        { id: "t3", listId: "l2", listTitle: "Work", title: "Order filament", dueLabel: "Tomorrow", overdue: false }
    ]

    readonly property var allLists: previewMode ? previewLists : (ws ? WidgetLayout.toArray(ws.taskLists) : [])
    readonly property var allTasks: previewMode ? previewTasks : (ws ? WidgetLayout.toArray(ws.tasks) : [])

    readonly property var filteredTasks: {
        if (effectiveListId === "") {
            return allTasks
        }
        return allTasks.filter(t => t && t.listId === effectiveListId)
    }

    readonly property int maxVisible: isSmall ? 3 : (isLarge ? 7 : 3)
    readonly property var visibleTasks: filteredTasks.slice(0, maxVisible)

    // Unconfigured / signed out prompt.
    Column {
        visible: !remRoot.activeSvc
        anchors.centerIn: parent
        width: parent.width - 28
        spacing: 7

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Reminders"
            color: remRoot.fgPrimary
            font.family: remRoot.family
            font.pixelSize: 13
            font.bold: true
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: "Connect Google in Internet Accounts to sync Tasks"
            color: remRoot.fgSecondary
            font.family: remRoot.family
            font.pixelSize: 10
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: openAcctLbl.implicitWidth + 20
            height: 24
            radius: 12
            color: remRoot.accentColor

            Text {
                id: openAcctLbl
                anchors.centerIn: parent
                text: "Open Internet Accounts…"
                color: "#ffffff"
                font.family: remRoot.family
                font.pixelSize: 10
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: Quickshell.execDetached(["mavernix-settings", "accounts"])
            }
        }
    }

    // Active reminders layout.
    Column {
        visible: remRoot.activeSvc
        anchors.fill: parent
        anchors.margins: remRoot.isSmall ? 12 : 14
        spacing: 6

        // Header row.
        Item {
            width: parent.width
            height: 22

            Row {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Reminders"
                    color: remRoot.fgPrimary
                    font.family: remRoot.family
                    font.pixelSize: remRoot.isSmall ? 12 : 13
                    font.bold: true
                }

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(18, cntTxt.implicitWidth + 8)
                    height: 16
                    radius: 8
                    color: remRoot.dimmed ? "#8e8e93" : remRoot.accentColor

                    Text {
                        id: cntTxt
                        anchors.centerIn: parent
                        text: String(remRoot.filteredTasks.length)
                        color: "#ffffff"
                        font.family: remRoot.family
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
            }

            Row {
                visible: !remRoot.isSmall && !remRoot.previewMode
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5

                Rectangle {
                    width: 22
                    height: 22
                    radius: 11
                    color: addArea.containsMouse
                        ? (remRoot.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
                        : (remRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

                    Text {
                        anchors.centerIn: parent
                        text: "+"
                        color: remRoot.fgPrimary
                        font.family: remRoot.family
                        font.pixelSize: 13
                        font.bold: true
                    }
                    MouseArea {
                        id: addArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (remRoot.requestConfigure) {
                                remRoot.requestConfigure()
                            }
                        }
                    }
                }

                Rectangle {
                    width: 22
                    height: 22
                    radius: 11
                    color: refArea.containsMouse
                        ? (remRoot.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
                        : (remRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

                    Text {
                        anchors.centerIn: parent
                        text: remRoot.ws?.tasksLoading ? "…" : "↻"
                        color: remRoot.fgPrimary
                        font.family: remRoot.family
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: refArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: remRoot.ws?.refreshTasks()
                    }
                }
            }
        }

        // List filter chips (Large only, when >1 list).
        Flickable {
            visible: remRoot.isLarge && remRoot.allLists.length > 1
            width: parent.width
            height: 22
            contentWidth: chipRow.implicitWidth
            contentHeight: height
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Row {
                id: chipRow
                spacing: 5

                Rectangle {
                    readonly property bool selected: remRoot.effectiveListId === ""
                    width: allChipTxt.implicitWidth + 14
                    height: 20
                    radius: 10
                    color: selected
                        ? (remRoot.dimmed ? "#8e8e93" : remRoot.accentColor)
                        : (remRoot.isDark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(0, 0, 0, 0.07))

                    Text {
                        id: allChipTxt
                        anchors.centerIn: parent
                        text: "All"
                        color: parent.selected ? "#ffffff" : remRoot.fgPrimary
                        font.family: remRoot.family
                        font.pixelSize: 10
                        font.bold: parent.selected
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: remRoot.activeChipListId = ""
                    }
                }

                Repeater {
                    model: remRoot.allLists
                    Rectangle {
                        required property var modelData
                        readonly property bool selected: remRoot.effectiveListId === modelData.id
                        width: lChipTxt.implicitWidth + 14
                        height: 20
                        radius: 10
                        color: selected
                            ? (remRoot.dimmed ? "#8e8e93" : remRoot.accentColor)
                            : (remRoot.isDark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(0, 0, 0, 0.07))

                        Text {
                            id: lChipTxt
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            text: parent.modelData.title ?? "Tasks"
                            color: parent.selected ? "#ffffff" : remRoot.fgPrimary
                            font.family: remRoot.family
                            font.pixelSize: 10
                            font.bold: parent.selected
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: remRoot.activeChipListId = parent.modelData.id
                        }
                    }
                }
            }
        }

        // Empty / error state.
        Text {
            visible: remRoot.visibleTasks.length === 0
            textFormat: Text.PlainText
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            topPadding: 14
            text: (!remRoot.previewMode && remRoot.ws?.tasksError) ? remRoot.ws.tasksError : "All caught up"
            color: (!remRoot.previewMode && remRoot.ws?.tasksError) ? "#ff453a" : remRoot.fgSecondary
            font.family: remRoot.family
            font.pixelSize: 11
        }

        // Task rows.
        Repeater {
            model: remRoot.visibleTasks

            Rectangle {
                id: taskRow
                required property var modelData
                width: parent.width
                height: remRoot.isSmall ? 34 : 36
                radius: 10
                color: remRoot.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)

                // Circular completion checkbox.
                Rectangle {
                    id: checkCircle
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18
                    height: 18
                    radius: 9
                    color: checkArea.containsMouse
                        ? (remRoot.dimmed ? "#8e8e93" : remRoot.accentColor)
                        : "transparent"
                    border.width: 2
                    border.color: taskRow.modelData.overdue
                        ? (remRoot.dimmed ? "#8e8e93" : "#ff453a")
                        : (remRoot.dimmed ? "#8e8e93" : remRoot.accentColor)

                    Text {
                        visible: checkArea.containsMouse
                        anchors.centerIn: parent
                        text: "✓"
                        color: "#ffffff"
                        font.family: remRoot.family
                        font.pixelSize: 10
                        font.bold: true
                    }

                    MouseArea {
                        id: checkArea
                        anchors.fill: parent
                        anchors.margins: -4
                        hoverEnabled: true
                        cursorShape: remRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onClicked: {
                            if (!remRoot.previewMode && remRoot.ws) {
                                remRoot.ws.completeTask(taskRow.modelData.listId, taskRow.modelData.id)
                            }
                        }
                    }
                }

                Text {
                    textFormat: Text.PlainText
                    anchors.left: checkCircle.right
                    anchors.leftMargin: 8
                    anchors.right: dueBadge.visible ? dueBadge.left : parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: taskRow.modelData.title ?? ""
                    color: remRoot.fgPrimary
                    font.family: remRoot.family
                    font.pixelSize: remRoot.isSmall ? 10 : 12
                }

                Rectangle {
                    id: dueBadge
                    visible: !remRoot.isSmall && String(taskRow.modelData.dueLabel ?? "") !== ""
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: dueTxt.implicitWidth + 10
                    height: 18
                    radius: 6
                    color: taskRow.modelData.overdue
                        ? Qt.rgba(1.0, 0.27, 0.23, 0.22)
                        : (taskRow.modelData.dueLabel === "Today"
                            ? Qt.rgba(0.04, 0.52, 1.0, 0.22)
                            : (remRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)))

                    Text {
                        id: dueTxt
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        text: taskRow.modelData.dueLabel ?? ""
                        color: taskRow.modelData.overdue
                            ? (remRoot.dimmed ? remRoot.fgSecondary : "#ff453a")
                            : (taskRow.modelData.dueLabel === "Today"
                                ? (remRoot.dimmed ? remRoot.fgSecondary : remRoot.accentColor)
                                : remRoot.fgSecondary)
                        font.family: remRoot.family
                        font.pixelSize: 9
                        font.bold: true
                    }
                }
            }
        }
    }
}
