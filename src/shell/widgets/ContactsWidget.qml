// Contacts desktop widget: synced Google / Android contacts with avatar
// initials, quick-copy phone/email, mailto launch, and pinned favorites.

import QtQuick
import Quickshell
import "WidgetLayout.js" as WidgetLayout

Item {
    id: ctRoot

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
    readonly property bool activeSvc: previewMode || (ws !== null && Boolean(ws.contactsEnabled))

    readonly property var previewContacts: [
        { resourceId: "c1", name: "Alex Mercer", initials: "AM", color: "#0a84ff", phone: "+64 21 555 0101", email: "alex@example.com", webUrl: "" },
        { resourceId: "c2", name: "Sam Taylor", initials: "ST", color: "#30d158", phone: "+64 21 555 0102", email: "sam@example.com", webUrl: "" },
        { resourceId: "c3", name: "Jordan Lee", initials: "JL", color: "#ff9f0a", phone: "+64 21 555 0103", email: "jordan@example.com", webUrl: "" },
        { resourceId: "c4", name: "Taylor Kim", initials: "TK", color: "#bf5af2", phone: "+64 21 555 0104", email: "taylor@example.com", webUrl: "" }
    ]

    readonly property var pinnedIds: WidgetLayout.toArray(config?.pinned)
    readonly property var allContacts: previewMode ? previewContacts : (ws ? WidgetLayout.toArray(ws.contacts) : [])

    readonly property var displayContacts: {
        if (pinnedIds.length > 0 && !previewMode) {
            const picked = []
            for (let i = 0; i < pinnedIds.length; i++) {
                const found = allContacts.find(c => c && c.resourceId === pinnedIds[i])
                if (found) {
                    picked.push(found)
                }
            }
            if (picked.length > 0) {
                return picked
            }
        }
        return allContacts
    }

    readonly property int maxVisible: isSmall ? 4 : (isLarge ? 6 : 3)
    readonly property var visibleContacts: displayContacts.slice(0, maxVisible)

    property string copiedId: ""

    Timer {
        id: copiedTimer
        interval: 1500
        repeat: false
        onTriggered: ctRoot.copiedId = ""
    }

    function firstName(name) {
        const parts = String(name ?? "").trim().split(/\s+/)
        return parts[0] || ""
    }

    function copyValue(contact) {
        if (previewMode || !ws || !contact) {
            return
        }
        const val = String(contact.phone || contact.email || "").trim()
        if (val !== "") {
            ws.copyText(val)
            copiedId = contact.resourceId
            copiedTimer.restart()
        }
    }

    // Unconfigured / signed out prompt.
    Column {
        visible: !ctRoot.activeSvc
        anchors.centerIn: parent
        width: parent.width - 28
        spacing: 7

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Contacts"
            color: ctRoot.fgPrimary
            font.family: ctRoot.family
            font.pixelSize: 13
            font.bold: true
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: "Connect Google in Internet Accounts to sync Contacts"
            color: ctRoot.fgSecondary
            font.family: ctRoot.family
            font.pixelSize: 10
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: openAcctLbl.implicitWidth + 20
            height: 24
            radius: 12
            color: ctRoot.accentColor

            Text {
                id: openAcctLbl
                anchors.centerIn: parent
                text: "Open Internet Accounts…"
                color: "#ffffff"
                font.family: ctRoot.family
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

    // Small: 2x2 quick-contacts grid.
    Grid {
        visible: ctRoot.activeSvc && ctRoot.isSmall
        anchors.centerIn: parent
        columns: 2
        rowSpacing: 12
        columnSpacing: 14

        Repeater {
            model: ctRoot.visibleContacts

            Item {
                id: smCell
                required property var modelData
                width: 62
                height: 62

                Column {
                    anchors.centerIn: parent
                    spacing: 4

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 40
                        height: 40
                        radius: 20
                        color: ctRoot.dimmed ? "#8e8e93" : (smCell.modelData.color ?? ctRoot.accentColor)

                        Text {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            text: ctRoot.copiedId === smCell.modelData.resourceId ? "✓" : (smCell.modelData.initials ?? "?")
                            color: "#ffffff"
                            font.family: ctRoot.family
                            font.pixelSize: 14
                            font.bold: true
                        }
                    }

                    Text {
                        textFormat: Text.PlainText
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 60
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: ctRoot.copiedId === smCell.modelData.resourceId
                            ? "Copied"
                            : ctRoot.firstName(smCell.modelData.name)
                        color: ctRoot.fgPrimary
                        font.family: ctRoot.family
                        font.pixelSize: 10
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: ctRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                    onClicked: ctRoot.copyValue(smCell.modelData)
                }
            }
        }
    }

    // Medium / Large: contact rows with Copy and Mail actions.
    Column {
        visible: ctRoot.activeSvc && !ctRoot.isSmall
        anchors.fill: parent
        anchors.margins: 14
        spacing: 6

        Item {
            width: parent.width
            height: 22

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: "Contacts"
                color: ctRoot.fgPrimary
                font.family: ctRoot.family
                font.pixelSize: 13
                font.bold: true
            }

            Rectangle {
                visible: !ctRoot.previewMode
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 22
                height: 22
                radius: 11
                color: refArea.containsMouse
                    ? (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
                    : (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

                Text {
                    anchors.centerIn: parent
                    text: ctRoot.ws?.contactsLoading ? "…" : "↻"
                    color: ctRoot.fgPrimary
                    font.family: ctRoot.family
                    font.pixelSize: 11
                }
                MouseArea {
                    id: refArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ctRoot.ws?.refreshContacts()
                }
            }
        }

        Text {
            visible: ctRoot.visibleContacts.length === 0
            textFormat: Text.PlainText
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            topPadding: 14
            text: (!ctRoot.previewMode && ctRoot.ws?.contactsError) ? ctRoot.ws.contactsError : "No contacts synced"
            color: (!ctRoot.previewMode && ctRoot.ws?.contactsError) ? "#ff453a" : ctRoot.fgSecondary
            font.family: ctRoot.family
            font.pixelSize: 11
        }

        Repeater {
            model: ctRoot.visibleContacts

            Rectangle {
                id: cRow
                required property var modelData
                width: parent.width
                height: ctRoot.isLarge ? 46 : 38
                radius: 10
                color: rowArea.containsMouse
                    ? (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.09))
                    : (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05))

                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: ctRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                    onClicked: {
                        const url = String(cRow.modelData.webUrl ?? "").trim()
                        if (!ctRoot.previewMode && WidgetLayout.isSafeHttpUrl(url)) {
                            Qt.openUrlExternally(url)
                        }
                    }
                }

                Rectangle {
                    id: av
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: ctRoot.isLarge ? 30 : 26
                    height: ctRoot.isLarge ? 30 : 26
                    radius: ctRoot.isLarge ? 15 : 13
                    color: ctRoot.dimmed ? "#8e8e93" : (cRow.modelData.color ?? ctRoot.accentColor)

                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        text: cRow.modelData.initials ?? "?"
                        color: "#ffffff"
                        font.family: ctRoot.family
                        font.pixelSize: 11
                        font.bold: true
                    }
                }

                Column {
                    anchors.left: av.right
                    anchors.leftMargin: 8
                    anchors.right: actionsRow.left
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1

                    Text {
                        textFormat: Text.PlainText
                        width: parent.width
                        elide: Text.ElideRight
                        text: cRow.modelData.name ?? ""
                        color: ctRoot.fgPrimary
                        font.family: ctRoot.family
                        font.pixelSize: 12
                        font.bold: true
                    }
                    Text {
                        textFormat: Text.PlainText
                        width: parent.width
                        elide: Text.ElideRight
                        text: cRow.modelData.phone || cRow.modelData.email || ""
                        color: ctRoot.fgSecondary
                        font.family: ctRoot.family
                        font.pixelSize: 10
                    }
                }

                Row {
                    id: actionsRow
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    z: 3

                    Rectangle {
                        visible: String(cRow.modelData.phone || cRow.modelData.email || "") !== ""
                        width: 24
                        height: 24
                        radius: 12
                        color: copyArea.containsMouse
                            ? (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.14))
                            : (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(0, 0, 0, 0.06))

                        Text {
                            anchors.centerIn: parent
                            text: ctRoot.copiedId === cRow.modelData.resourceId ? "✓" : "⎘"
                            color: ctRoot.copiedId === cRow.modelData.resourceId ? "#30d158" : ctRoot.fgPrimary
                            font.family: ctRoot.family
                            font.pixelSize: 11
                            font.bold: true
                        }
                        MouseArea {
                            id: copyArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: ctRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                            onClicked: ctRoot.copyValue(cRow.modelData)
                        }
                    }

                    Rectangle {
                        visible: String(cRow.modelData.email ?? "") !== ""
                        width: 24
                        height: 24
                        radius: 12
                        color: mailArea.containsMouse
                            ? (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.14))
                            : (ctRoot.isDark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(0, 0, 0, 0.06))

                        Text {
                            anchors.centerIn: parent
                            text: "✉"
                            color: ctRoot.fgPrimary
                            font.family: ctRoot.family
                            font.pixelSize: 11
                        }
                        MouseArea {
                            id: mailArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: ctRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                            onClicked: {
                                if (!ctRoot.previewMode) {
                                    const mail = WidgetLayout.safeMailtoUrl(cRow.modelData.email)
                                    if (mail !== "") {
                                        Qt.openUrlExternally(mail)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
