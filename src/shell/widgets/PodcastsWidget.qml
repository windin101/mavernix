// Podcasts widget backed by Shell.Native FeedReader (RSS enclosure episodes).

import QtQuick
import Shell.Native
import ".." as Shell
import "WidgetLayout.js" as WidgetLayout

Item {
    id: podRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false
    property var requestConfigure: null

    readonly property bool isSmall: size === "small"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"

    readonly property var feedUrls: {
        const list = WidgetLayout.toArray(config?.feeds)
        return list.map(u => String(u).trim()).filter(Boolean)
    }

    readonly property bool hasFeeds: previewMode || feedUrls.length > 0

    FeedReader {
        id: reader
        urls: podRoot.feedUrls
        active: !podRoot.previewMode && podRoot.feedUrls.length > 0
    }

    readonly property var episodes: previewMode ? [
        { title: "Ep. 142: Inside Modern Compositors", source: "Linux Unplugged", duration: "54:12", ageLabel: "1d", imageUrl: "", localImageUrl: "", audioUrl: "", link: "" },
        { title: "How Zero-Knowledge Backups Work", source: "Darknet Diaries", duration: "48:30", ageLabel: "3d", imageUrl: "", localImageUrl: "", audioUrl: "", link: "" },
        { title: "Hardware Design & Local AI", source: "Hard Fork", duration: "62:05", ageLabel: "5d", imageUrl: "", localImageUrl: "", audioUrl: "", link: "" }
    ] : reader.items

    readonly property var visibleEpisodes: episodes.slice(0, isSmall ? 1 : (isLarge ? 5 : 3))

    // Unconfigured prompt.
    Column {
        visible: !podRoot.hasFeeds
        anchors.centerIn: parent
        width: parent.width - 28
        spacing: 8

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Podcasts"
            color: podRoot.fgPrimary
            font.family: podRoot.family
            font.pixelSize: 13
            font.bold: true
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: "Add a podcast RSS feed to follow new episodes"
            color: podRoot.fgSecondary
            font.family: podRoot.family
            font.pixelSize: 11
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: addPodLbl.implicitWidth + 22
            height: 24
            radius: 12
            color: podRoot.dimmed ? (podRoot.isDark ? "#6e6e73" : "#b4b4ba") : "#9d4edd"

            Text {
                id: addPodLbl
                anchors.centerIn: parent
                text: "Add Feed…"
                color: "#ffffff"
                font.family: podRoot.family
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (podRoot.requestConfigure) {
                        podRoot.requestConfigure()
                    }
                }
            }
        }
    }

    // Small layout: stacked card.
    Column {
        id: podSmallCol
        visible: podRoot.hasFeeds && podRoot.isSmall
        anchors.fill: parent
        anchors.margins: 14
        spacing: 6

        readonly property var firstEp: podRoot.visibleEpisodes.length > 0 ? podRoot.visibleEpisodes[0] : null

        Row {
            width: parent.width
            spacing: 10
            Rectangle {
                width: 48
                height: 48
                radius: 10
                color: podRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                clip: true

                Image {
                    anchors.fill: parent
                    visible: (podSmallCol.firstEp?.localImageUrl ?? "") !== ""
                    source: podSmallCol.firstEp?.localImageUrl ?? ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                }
                Shell.ControlCenterGlyph {
                    visible: (podSmallCol.firstEp?.localImageUrl ?? "") === ""
                    anchors.centerIn: parent
                    name: "music"
                    size: 20
                    color: podRoot.dimmed ? podRoot.fgSecondary : "#9d4edd"
                }
            }
            Item { width: Math.max(0, parent.width - 48 - 28 - 10); height: 1 }
            Rectangle {
                width: 28
                height: 28
                radius: 14
                anchors.verticalCenter: parent.verticalCenter
                color: podRoot.dimmed ? (podRoot.isDark ? "#6e6e73" : "#b4b4ba") : "#9d4edd"

                Shell.ControlCenterGlyph {
                    anchors.centerIn: parent
                    name: "play"
                    size: 11
                    color: "#ffffff"
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const ep = podSmallCol.firstEp
                        if (!ep) return
                        const target = (ep.audioUrl ?? "") !== "" ? ep.audioUrl : (ep.link ?? "")
                        if (WidgetLayout.isSafeHttpUrl(target)) Qt.openUrlExternally(target)
                    }
                }
            }
        }

        Text {
            textFormat: Text.PlainText
            width: parent.width
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: podSmallCol.firstEp?.title ?? (reader.loading ? "Loading…" : "No episodes")
            color: podRoot.fgPrimary
            font.family: podRoot.family
            font.pixelSize: 12
            font.bold: true
        }
        Text {
            textFormat: Text.PlainText
            width: parent.width
            elide: Text.ElideRight
            text: podSmallCol.firstEp
                ? ((podSmallCol.firstEp.source ?? "") + (podSmallCol.firstEp.duration ? (" · " + podSmallCol.firstEp.duration) : ""))
                : ""
            color: podRoot.fgSecondary
            font.family: podRoot.family
            font.pixelSize: 10
        }
    }

    // Medium / Large layout.
    Column {
        visible: podRoot.hasFeeds && !podRoot.isSmall
        anchors.fill: parent
        anchors.margins: 14
        spacing: podRoot.isLarge ? 10 : 8

        Row {
            width: parent.width
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: (!podRoot.previewMode && reader.error !== "") ? ("Podcasts · " + reader.error) : "Podcasts"
                color: podRoot.dimmed ? podRoot.fgPrimary : "#9d4edd"
                font.family: podRoot.family
                font.pixelSize: 13
                font.bold: true
            }
            Item { width: Math.max(0, parent.width - parent.children[0].implicitWidth - podRef.width); height: 1 }
            Rectangle {
                id: podRef
                visible: !podRoot.previewMode
                width: 22
                height: 22
                radius: 11
                color: podRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                Text { anchors.centerIn: parent; text: reader.loading ? "…" : "↻"; color: podRoot.fgPrimary; font.pixelSize: 11 }
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.LeftButton; cursorShape: Qt.PointingHandCursor; onClicked: reader.refresh() }
            }
        }

        Column {
            width: parent.width
            spacing: podRoot.isLarge ? 12 : 8

            Repeater {
                model: podRoot.visibleEpisodes
                Row {
                    required property var modelData
                    width: parent.width
                    spacing: 10

                    Rectangle {
                        width: podRoot.isSmall ? 46 : 36
                        height: podRoot.isSmall ? 46 : 36
                        radius: 8
                        color: podRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                        clip: true
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.fill: parent
                            visible: (modelData.localImageUrl ?? "") !== ""
                            source: modelData.localImageUrl ?? ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                        Shell.ControlCenterGlyph {
                            visible: (modelData.localImageUrl ?? "") === ""
                            anchors.centerIn: parent
                            name: "music"
                            size: 18
                            color: podRoot.dimmed ? podRoot.fgSecondary : "#9d4edd"
                        }
                    }

                    Column {
                        width: parent.width - (podRoot.isSmall ? 56 : 46) - playPill.width - 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1

                        Text {
                            textFormat: Text.PlainText
                            width: parent.width
                            elide: Text.ElideRight
                            maximumLineCount: podRoot.isSmall ? 2 : 1
                            text: modelData.title ?? ""
                            color: podRoot.fgPrimary
                            font.family: podRoot.family
                            font.pixelSize: 11
                            font.bold: true
                        }
                        Text {
                            textFormat: Text.PlainText
                            width: parent.width
                            elide: Text.ElideRight
                            text: (modelData.source ?? "")
                                + (modelData.duration ? (" · " + modelData.duration) : "")
                                + (modelData.ageLabel ? (" · " + modelData.ageLabel) : "")
                            color: podRoot.fgSecondary
                            font.family: podRoot.family
                            font.pixelSize: 10
                        }
                    }

                    Rectangle {
                        id: playPill
                        width: 24
                        height: 24
                        radius: 12
                        anchors.verticalCenter: parent.verticalCenter
                        color: podRoot.dimmed ? (podRoot.isDark ? "#6e6e73" : "#b4b4ba") : "#9d4edd"

                        Shell.ControlCenterGlyph {
                            anchors.centerIn: parent
                            name: "play"
                            size: 10
                            color: "#ffffff"
                        }
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                const target = (modelData.audioUrl ?? "") !== "" ? modelData.audioUrl : (modelData.link ?? "")
                                if (WidgetLayout.isSafeHttpUrl(target)) {
                                    Qt.openUrlExternally(target)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
