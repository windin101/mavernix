// Photos widget: displays a single image or cycles through a folder (Small / Medium / Large).

import QtQuick
import Quickshell
import Shell.Native
import "WidgetLayout.js" as WidgetLayout

Item {
    id: photosRoot

    property string size: "small"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false
    property var requestConfigure: null

    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"

    readonly property string rawPath: (config?.path ?? "").trim()
    readonly property string homeDir: Quickshell.env("HOME") ?? ""
    readonly property string resolvedPath: {
        if (rawPath === "") {
            return homeDir !== "" ? (homeDir + "/Pictures") : ""
        }
        if (rawPath.startsWith("~/")) {
            return homeDir + rawPath.slice(1)
        }
        return rawPath
    }

    readonly property int intervalSec: {
        const v = config?.intervalSec
        return (v !== undefined && !isNaN(Number(v))) ? Math.max(0, Number(v)) : 300
    }
    readonly property bool fillCover: (config?.fit ?? "cover") !== "contain"

    function isImagePath(p) {
        if (typeof p !== "string") {
            return false
        }
        const lower = p.toLowerCase()
        return lower.endsWith(".jpg") || lower.endsWith(".jpeg") || lower.endsWith(".png")
            || lower.endsWith(".webp") || lower.endsWith(".bmp") || lower.endsWith(".avif")
            || lower.endsWith(".heic")
    }

    readonly property bool singleFile: isImagePath(resolvedPath)

    FolderContents {
        id: folder
        path: (!photosRoot.previewMode && !photosRoot.singleFile) ? photosRoot.resolvedPath : ""
        order: "name"
    }

    readonly property var imagePaths: {
        if (previewMode) {
            return []
        }
        if (singleFile) {
            return [resolvedPath]
        }
        const out = []
        const list = folder.entries ?? []
        for (let i = 0; i < list.length; i++) {
            const entry = list[i]
            if (!entry.isFolder && isImagePath(entry.path)) {
                out.push(entry.path)
            }
        }
        return out
    }

    property int currentIndex: 0
    onImagePathsChanged: {
        if (currentIndex >= imagePaths.length) {
            currentIndex = 0
        }
    }

    readonly property string currentPath: imagePaths.length > 0 ? imagePaths[currentIndex % imagePaths.length] : ""
    readonly property string currentName: {
        if (currentPath === "") {
            return ""
        }
        const slash = currentPath.lastIndexOf("/")
        return slash >= 0 ? currentPath.slice(slash + 1) : currentPath
    }

    Timer {
        interval: Math.max(5000, photosRoot.intervalSec * 1000)
        repeat: true
        running: !photosRoot.previewMode && photosRoot.imagePaths.length > 1 && photosRoot.intervalSec > 0
        onTriggered: photosRoot.currentIndex = (photosRoot.currentIndex + 1) % photosRoot.imagePaths.length
    }

    // Gallery preview scenic tile (no filesystem access needed).
    Rectangle {
        visible: photosRoot.previewMode
        anchors.fill: parent
        anchors.margins: 6
        radius: WidgetLayout.CORNER_RADIUS - 6
        clip: true
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#3b82f6" }
            GradientStop { position: 0.58; color: "#93c5fd" }
            GradientStop { position: 1.0; color: "#fde68a" }
        }
        Rectangle {
            width: 34
            height: 34
            radius: 17
            x: parent.width - 54
            y: 22
            color: "#fef08a"
        }
        Rectangle {
            width: parent.width * 1.1
            height: parent.height * 0.6
            x: -24
            y: parent.height * 0.58
            rotation: -11
            color: "#1e3a5f"
        }
        Rectangle {
            width: parent.width * 1.1
            height: parent.height * 0.55
            x: 18
            y: parent.height * 0.68
            rotation: 10
            color: "#0f2742"
        }
    }

    // Empty state when no images exist in the selected folder.
    Column {
        visible: !photosRoot.previewMode && photosRoot.imagePaths.length === 0
        anchors.centerIn: parent
        width: parent.width - 28
        spacing: 8

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "No Photos Found"
            color: photosRoot.fgPrimary
            font.family: photosRoot.family
            font.pixelSize: 13
            font.bold: true
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            text: photosRoot.resolvedPath || "~/Pictures"
            color: photosRoot.fgSecondary
            font.family: photosRoot.family
            font.pixelSize: 10
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: chooseLabel.implicitWidth + 22
            height: 24
            radius: 12
            color: photosRoot.accentColor

            Text {
                id: chooseLabel
                anchors.centerIn: parent
                text: "Choose Folder…"
                color: "#ffffff"
                font.family: photosRoot.family
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (photosRoot.requestConfigure) {
                        photosRoot.requestConfigure()
                    }
                }
            }
        }
    }

    // Displayed photo + hover caption/controls.
    Item {
        id: photoFrame
        visible: !photosRoot.previewMode && photosRoot.currentPath !== ""
        anchors.fill: parent
        anchors.margins: 6

        Rectangle {
            anchors.fill: parent
            radius: WidgetLayout.CORNER_RADIUS - 6
            color: photosRoot.isDark ? "#1c1c1e" : "#e5e5ea"
            clip: true

            Image {
                anchors.fill: parent
                source: photosRoot.currentPath !== "" ? ("file://" + photosRoot.currentPath) : ""
                fillMode: photosRoot.fillCover ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                asynchronous: true
                smooth: true
                opacity: photosRoot.dimmed ? 0.72 : 1.0
                Behavior on opacity { NumberAnimation { duration: 220 } }
            }

            // Bottom gradient scrim + filename/counter on hover.
            Rectangle {
                visible: photoHover.hovered
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 40
                bottomLeftRadius: WidgetLayout.CORNER_RADIUS - 6
                bottomRightRadius: WidgetLayout.CORNER_RADIUS - 6
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.0) }
                    GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.65) }
                }

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    anchors.bottomMargin: 8
                    elide: Text.ElideMiddle
                    text: photosRoot.imagePaths.length > 1
                        ? (photosRoot.currentName + "  (" + (photosRoot.currentIndex + 1) + "/" + photosRoot.imagePaths.length + ")")
                        : photosRoot.currentName
                    color: "#ffffff"
                    font.family: photosRoot.family
                    font.pixelSize: 10
                }
            }

            // Previous / Next cycle pills on hover when folder has multiple images.
            Rectangle {
                visible: photoHover.hovered && photosRoot.imagePaths.length > 1
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 8
                width: 24
                height: 24
                radius: 12
                color: Qt.rgba(0, 0, 0, 0.45)

                Text {
                    anchors.centerIn: parent
                    text: "‹"
                    color: "#ffffff"
                    font.pixelSize: 16
                    font.bold: true
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const n = photosRoot.imagePaths.length
                        photosRoot.currentIndex = (photosRoot.currentIndex - 1 + n) % n
                    }
                }
            }

            Rectangle {
                visible: photoHover.hovered && photosRoot.imagePaths.length > 1
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: 8
                width: 24
                height: 24
                radius: 12
                color: Qt.rgba(0, 0, 0, 0.45)

                Text {
                    anchors.centerIn: parent
                    text: "›"
                    color: "#ffffff"
                    font.pixelSize: 16
                    font.bold: true
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        photosRoot.currentIndex = (photosRoot.currentIndex + 1) % photosRoot.imagePaths.length
                    }
                }
            }

            HoverHandler {
                id: photoHover
            }
        }
    }
}
