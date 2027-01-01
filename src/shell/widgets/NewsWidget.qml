// News widget backed by Shell.Native FeedReader (RSS 2.0 / Atom).

import QtQuick
import Quickshell
import Shell.Native
import "WidgetLayout.js" as WidgetLayout

Item {
    id: newsRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false

    readonly property bool isSmall: size === "small"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"

    readonly property var feedUrls: {
        const list = WidgetLayout.toArray(config?.feeds)
        if (list.length > 0) {
            return list.map(u => String(u).trim()).filter(Boolean)
        }
        return [
            "https://feeds.bbci.co.uk/news/world/rss.xml",
            "https://www.rnz.co.nz/rss/national.xml"
        ]
    }

    FeedReader {
        id: reader
        urls: newsRoot.feedUrls
        active: !newsRoot.previewMode && newsRoot.feedUrls.length > 0
    }

    readonly property var headlines: previewMode ? [
        { title: "Local renewable grid output reaches seasonal high", source: "RNZ", ageLabel: "14m", summary: "Wind and hydro generation covered over 90% of peak morning demand.", link: "" },
        { title: "Major Linux desktop toolkits improve Wayland color handling", source: "Ars Technica", ageLabel: "1h", summary: "New compositor protocols simplify HDR and per-monitor scaling.", link: "" },
        { title: "Global markets steady ahead of central bank rate updates", source: "BBC World", ageLabel: "2h", summary: "Investors watched bond yields and manufacturing surveys.", link: "" }
    ] : reader.items

    readonly property var visibleItems: headlines.slice(0, isSmall ? 1 : (isLarge ? 5 : 3))

    Column {
        anchors.fill: parent
        anchors.margins: 14
        spacing: newsRoot.isLarge ? 10 : 7

        Row {
            width: parent.width
            Text {
                id: newsTitle
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                text: (!newsRoot.previewMode && reader.error !== "") ? ("News · " + reader.error) : "News"
                color: (!newsRoot.previewMode && reader.error !== "") ? "#ff453a" : (newsRoot.dimmed ? newsRoot.fgPrimary : "#ff453a")
                font.family: newsRoot.family
                font.pixelSize: 13
                font.bold: true

                MouseArea {
                    anchors.fill: parent
                    enabled: !newsRoot.previewMode
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Quickshell.execDetached(["mavernix-news"])
                }
            }
            Item { width: Math.max(0, parent.width - parent.children[0].implicitWidth - refBtn.width); height: 1 }
            Rectangle {
                id: refBtn
                visible: !newsRoot.previewMode
                width: 22
                height: 22
                radius: 11
                color: newsRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                Text { anchors.centerIn: parent; text: reader.loading ? "…" : "↻"; color: newsRoot.fgPrimary; font.pixelSize: 11 }
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.LeftButton; cursorShape: Qt.PointingHandCursor; onClicked: reader.refresh() }
            }
        }

        Text {
            visible: newsRoot.visibleItems.length === 0
            text: reader.loading ? "Loading headlines…" : "No headlines available"
            color: newsRoot.fgSecondary
            font.family: newsRoot.family
            font.pixelSize: 11
            font.italic: true
        }

        Column {
            width: parent.width
            spacing: newsRoot.isLarge ? 10 : 7

            Repeater {
                model: newsRoot.visibleItems
                Item {
                    required property var modelData
                    width: parent.width
                    height: headlineCol.implicitHeight

                    Column {
                        id: headlineCol
                        width: parent.width
                        spacing: 2

                        Text {
                            textFormat: Text.PlainText
                            width: parent.width
                            wrapMode: Text.WordWrap
                            maximumLineCount: newsRoot.isSmall ? 4 : 2
                            elide: Text.ElideRight
                            text: modelData.title ?? ""
                            color: newsRoot.fgPrimary
                            font.family: newsRoot.family
                            font.pixelSize: newsRoot.isSmall ? 12 : 11
                            font.bold: true
                        }

                        Text {
                            textFormat: Text.PlainText
                            visible: newsRoot.isLarge && (modelData.summary ?? "") !== ""
                            width: parent.width
                            elide: Text.ElideRight
                            text: modelData.summary ?? ""
                            color: newsRoot.fgSecondary
                            font.family: newsRoot.family
                            font.pixelSize: 10
                        }

                        Text {
                            textFormat: Text.PlainText
                            width: parent.width
                            elide: Text.ElideRight
                            text: (modelData.source ?? "") + (modelData.ageLabel ? (" · " + modelData.ageLabel) : "")
                            color: newsRoot.fgSecondary
                            font.family: newsRoot.family
                            font.pixelSize: 10
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        cursorShape: (modelData.link ?? "") !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            if (WidgetLayout.isSafeHttpUrl(modelData.link)) {
                                Qt.openUrlExternally(modelData.link)
                            }
                        }
                    }
                }
            }
        }
    }
}
