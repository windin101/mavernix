// Now Playing widget backed by Quickshell MPRIS (Small / Medium).

import QtQuick
import Quickshell.Services.Mpris
import ".." as Shell

Item {
    id: mediaRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false

    readonly property bool isSmall: size === "small"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color chipBg: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.08)
    readonly property color chipHover: isDark ? Qt.rgba(1, 1, 1, 0.24) : Qt.rgba(0, 0, 0, 0.14)

    readonly property var mediaPlayer: {
        if (previewMode) {
            return null
        }
        const players = Mpris.players.values
        return players.find(p => p.isPlaying)
            ?? players.find(p => p.canControl)
            ?? players[0]
            ?? null
    }

    readonly property string trackTitle: previewMode
        ? "Midnight Horizon"
        : (mediaPlayer?.trackTitle || "Not Playing")
    readonly property string trackArtist: previewMode
        ? "Sample Artist"
        : (mediaPlayer?.trackArtist || (mediaPlayer ? (mediaPlayer.identity || "Media Player") : "Play media to control"))
    readonly property string artUrl: previewMode ? "" : (mediaPlayer?.trackArtUrl ?? "")
    readonly property bool playing: previewMode ? true : (mediaPlayer?.isPlaying ?? false)
    readonly property bool hasPlayer: previewMode || mediaPlayer !== null

    // Small layout.
    Column {
        visible: mediaRoot.isSmall
        anchors.fill: parent
        anchors.margins: 14
        spacing: 6

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 64
            height: 64
            radius: 12
            color: mediaRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
            border.width: 1
            border.color: mediaRoot.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.08)
            clip: true

            Image {
                anchors.fill: parent
                visible: mediaRoot.artUrl !== ""
                source: mediaRoot.artUrl
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
            }
            Shell.ControlCenterGlyph {
                visible: mediaRoot.artUrl === ""
                anchors.centerIn: parent
                name: "music"
                size: 26
                color: mediaRoot.accentColor
            }
        }

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: mediaRoot.trackTitle
            color: mediaRoot.fgPrimary
            font.family: mediaRoot.family
            font.pixelSize: 12
            font.bold: true
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: mediaRoot.trackArtist
            color: mediaRoot.fgSecondary
            font.family: mediaRoot.family
            font.pixelSize: 10
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10

            Rectangle {
                width: 26
                height: 26
                radius: 13
                color: prevSmArea.containsMouse ? mediaRoot.chipHover : mediaRoot.chipBg
                opacity: (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoPrevious) ? 1.0 : 0.45

                Shell.ControlCenterGlyph {
                    anchors.centerIn: parent
                    name: "prev"
                    size: 12
                    color: mediaRoot.fgPrimary
                }
                MouseArea {
                    id: prevSmArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoPrevious) {
                            mediaRoot.mediaPlayer.previous()
                        }
                    }
                }
            }

            Rectangle {
                width: 30
                height: 26
                radius: 13
                color: mediaRoot.hasPlayer ? mediaRoot.accentColor : mediaRoot.chipBg

                Shell.ControlCenterGlyph {
                    anchors.centerIn: parent
                    name: mediaRoot.playing ? "pause" : "play"
                    size: 13
                    color: mediaRoot.hasPlayer ? "#ffffff" : mediaRoot.fgSecondary
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canTogglePlaying) {
                            mediaRoot.mediaPlayer.togglePlaying()
                        }
                    }
                }
            }

            Rectangle {
                width: 26
                height: 26
                radius: 13
                color: nextSmArea.containsMouse ? mediaRoot.chipHover : mediaRoot.chipBg
                opacity: (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoNext) ? 1.0 : 0.45

                Shell.ControlCenterGlyph {
                    anchors.centerIn: parent
                    name: "next"
                    size: 12
                    color: mediaRoot.fgPrimary
                }
                MouseArea {
                    id: nextSmArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoNext) {
                            mediaRoot.mediaPlayer.next()
                        }
                    }
                }
            }
        }
    }

    // Medium layout.
    Row {
        visible: !mediaRoot.isSmall
        anchors.fill: parent
        anchors.margins: 18
        spacing: 16

        Rectangle {
            width: 122
            height: 122
            anchors.verticalCenter: parent.verticalCenter
            radius: 16
            color: mediaRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
            border.width: 1
            border.color: mediaRoot.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.08)
            clip: true

            Image {
                anchors.fill: parent
                visible: mediaRoot.artUrl !== ""
                source: mediaRoot.artUrl
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
            }
            Shell.ControlCenterGlyph {
                visible: mediaRoot.artUrl === ""
                anchors.centerIn: parent
                name: "music"
                size: 40
                color: mediaRoot.accentColor
            }
        }

        Column {
            width: parent.width - 138
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Text {
                width: parent.width
                elide: Text.ElideRight
                text: mediaRoot.previewMode ? "NOW PLAYING" : (mediaRoot.mediaPlayer?.identity ?? "NOW PLAYING").toUpperCase()
                color: mediaRoot.accentColor
                font.family: mediaRoot.family
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 1
            }

            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                text: mediaRoot.trackTitle
                color: mediaRoot.fgPrimary
                font.family: mediaRoot.family
                font.pixelSize: 15
                font.bold: true
            }

            Text {
                width: parent.width
                elide: Text.ElideRight
                text: mediaRoot.trackArtist
                color: mediaRoot.fgSecondary
                font.family: mediaRoot.family
                font.pixelSize: 12
            }

            Item { width: 1; height: 6 }

            Row {
                spacing: 10

                Rectangle {
                    width: 34
                    height: 30
                    radius: 15
                    color: prevMdArea.containsMouse ? mediaRoot.chipHover : mediaRoot.chipBg
                    opacity: (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoPrevious) ? 1.0 : 0.45

                    Shell.ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: "prev"
                        size: 14
                        color: mediaRoot.fgPrimary
                    }
                    MouseArea {
                        id: prevMdArea
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoPrevious) {
                                mediaRoot.mediaPlayer.previous()
                            }
                        }
                    }
                }

                Rectangle {
                    width: 44
                    height: 30
                    radius: 15
                    color: mediaRoot.hasPlayer ? mediaRoot.accentColor : mediaRoot.chipBg

                    Shell.ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: mediaRoot.playing ? "pause" : "play"
                        size: 15
                        color: mediaRoot.hasPlayer ? "#ffffff" : mediaRoot.fgSecondary
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canTogglePlaying) {
                                mediaRoot.mediaPlayer.togglePlaying()
                            }
                        }
                    }
                }

                Rectangle {
                    width: 34
                    height: 30
                    radius: 15
                    color: nextMdArea.containsMouse ? mediaRoot.chipHover : mediaRoot.chipBg
                    opacity: (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoNext) ? 1.0 : 0.45

                    Shell.ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: "next"
                        size: 14
                        color: mediaRoot.fgPrimary
                    }
                    MouseArea {
                        id: nextMdArea
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (!mediaRoot.previewMode && mediaRoot.mediaPlayer?.canGoNext) {
                                mediaRoot.mediaPlayer.next()
                            }
                        }
                    }
                }
            }
        }
    }
}
