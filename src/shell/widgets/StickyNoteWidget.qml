// Sticky Notes widget with colour themes (Small / Medium / Large).

import QtQuick
import "WidgetLayout.js" as WidgetLayout

Item {
    id: noteRoot

    property string size: "small"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false
    property var requestConfigure: null

    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property string noteColorKey: config?.color ?? "yellow"
    readonly property string noteTitle: config?.title || "Notes"
    readonly property string noteText: previewMode
        ? "• Buy coffee beans\n• Check backups\n• Test Phase 17B"
        : (config?.text ?? "")

    readonly property var palette: {
        const map = {
            yellow: { bg: "#fdf2b8", header: "#f7de68", text: "#3d330c", sub: "#6e5f23" },
            blue:   { bg: "#d9ecff", header: "#8ec5ff", text: "#102a43", sub: "#335c81" },
            green:  { bg: "#dcf7e1", header: "#8ce09e", text: "#11381f", sub: "#2d6a42" },
            pink:   { bg: "#fde0ea", header: "#f7a4c0", text: "#451428", sub: "#75334e" },
            glass:  { bg: "transparent", header: isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06),
                      text: isDark ? "#f5f5f7" : "#1d1d1f", sub: isDark ? "#b8b8be" : "#5e5e64" }
        }
        return map[noteColorKey] ?? map.yellow
    }

    readonly property bool tinted: noteColorKey !== "glass" && !dimmed
    readonly property color bodyText: tinted ? palette.text : (isDark ? "#f5f5f7" : "#1d1d1f")
    readonly property color mutedText: tinted ? palette.sub : (isDark ? "#b8b8be" : "#5e5e64")

    // Paper tint layer (muted to glass when dimmed/monochrome).
    Rectangle {
        visible: noteRoot.tinted
        anchors.fill: parent
        radius: WidgetLayout.CORNER_RADIUS
        color: noteRoot.palette.bg
    }

    // Header band.
    Rectangle {
        id: headerBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 36
        topLeftRadius: WidgetLayout.CORNER_RADIUS
        topRightRadius: WidgetLayout.CORNER_RADIUS
        color: noteRoot.tinted
            ? noteRoot.palette.header
            : (noteRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06))

        Row {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 6

            Text {
                width: parent.width - (noteRoot.previewMode ? 0 : editBtn.width + 6)
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: noteRoot.noteTitle
                color: noteRoot.bodyText
                font.family: noteRoot.family
                font.pixelSize: 12
                font.bold: true
            }

            Rectangle {
                id: editBtn
                visible: !noteRoot.previewMode
                anchors.verticalCenter: parent.verticalCenter
                width: editLabel.implicitWidth + 14
                height: 20
                radius: 10
                color: editArea.containsMouse
                    ? (noteRoot.tinted ? Qt.rgba(0, 0, 0, 0.16) : Qt.rgba(1, 1, 1, 0.22))
                    : (noteRoot.tinted ? Qt.rgba(0, 0, 0, 0.08) : Qt.rgba(1, 1, 1, 0.12))

                Text {
                    id: editLabel
                    anchors.centerIn: parent
                    text: "Edit"
                    color: noteRoot.bodyText
                    font.family: noteRoot.family
                    font.pixelSize: 10
                    font.bold: true
                }
                MouseArea {
                    id: editArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (noteRoot.requestConfigure) {
                            noteRoot.requestConfigure()
                        }
                    }
                }
            }
        }
    }

    // Body text.
    Text {
        anchors.top: headerBar.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 13
        anchors.topMargin: 10
        text: noteRoot.noteText !== "" ? noteRoot.noteText : "Click Edit to write a note…"
        color: noteRoot.noteText !== "" ? noteRoot.bodyText : noteRoot.mutedText
        font.family: noteRoot.family
        font.pixelSize: noteRoot.size === "large" ? 13 : 12
        font.italic: noteRoot.noteText === ""
        wrapMode: Text.WordWrap
        elide: Text.ElideRight
        lineHeight: 1.25
    }
}
