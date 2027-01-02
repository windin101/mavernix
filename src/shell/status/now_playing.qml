// Status item: Now Playing mini controller backed by MPRIS.

import QtQuick
import QtQuick.Effects
import Quickshell
import Quickshell.Services.Mpris
import ".."
import "../ThemeValues.js" as ThemeValues

StatusItem {
    id: item

    readonly property var mediaPlayer: {
        const players = Mpris.players.values
        return players.find(p => p.isPlaying)
            ?? players.find(p => p.canControl)
            ?? players[0]
            ?? null
    }

    shown: mediaPlayer !== null
    iconName: "multimedia-player"

    Component {
        id: nowPlayingPopover
        Item {
            id: card
            readonly property bool ownFrame: true
            readonly property real floatingGap: Math.max(4, 8 - (item.panel?.menuGap ?? 0))
            readonly property real edgeMargin: 8
            readonly property var menuLooks: item.panel?.settings?.theme?.menu ?? ({})
            readonly property color bg: ThemeValues.color(menuLooks.background ?? "#f4f4f6")
            readonly property bool isDark: (0.299 * bg.r + 0.587 * bg.g + 0.114 * bg.b) < 0.5
            readonly property color fg: ThemeValues.color(menuLooks.text_color ?? (isDark ? "#ffffff" : "#1d1d1f"))
            readonly property color subFg: isDark ? Qt.rgba(1, 1, 1, 0.65) : Qt.rgba(0, 0, 0, 0.55)
            readonly property var uiFont: item.panel?.settings?.theme?.fonts?.menu ?? ({ family: "Sans", size: 13 })

            implicitWidth: 276
            implicitHeight: 92

            Rectangle {
                anchors.fill: parent
                radius: 14
                color: Qt.rgba(card.bg.r, card.bg.g, card.bg.b, 0.90)
                border.width: 1
                border.color: card.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12)

                GlassRim {
                    anchors.fill: parent
                    settings: item.panel?.settings ?? ({})
                    choices: item.panel?.choices ?? null
                    radius: 14
                }

                Row {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10

                    Rectangle {
                        width: 54
                        height: 54
                        radius: 8
                        anchors.verticalCenter: parent.verticalCenter
                        color: card.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08)
                        clip: true

                        Image {
                            anchors.fill: parent
                            fillMode: Image.PreserveAspectCrop
                            source: item.mediaPlayer?.trackArtUrl ?? ""
                            visible: status === Image.Ready
                        }
                        ControlCenterGlyph {
                            anchors.centerIn: parent
                            name: "music"
                            size: 22
                            color: card.subFg
                            visible: (item.mediaPlayer?.trackArtUrl ?? "") === ""
                        }
                    }

                    Column {
                        width: parent.width - 64
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Column {
                            width: parent.width
                            spacing: 1
                            Text {
                                width: parent.width
                                text: item.mediaPlayer?.trackTitle || "Not Playing"
                                elide: Text.ElideRight
                                font.family: card.uiFont.family
                                font.pixelSize: 13
                                font.bold: true
                                color: card.fg
                            }
                            Text {
                                width: parent.width
                                text: item.mediaPlayer?.trackArtist || item.mediaPlayer?.identity || ""
                                elide: Text.ElideRight
                                font.family: card.uiFont.family
                                font.pixelSize: 11
                                color: card.subFg
                            }
                        }

                        Row {
                            spacing: 14

                            ControlCenterGlyph {
                                name: "prev"
                                size: 15
                                color: item.mediaPlayer?.canGoPrevious ? card.fg : card.subFg
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    enabled: item.mediaPlayer?.canGoPrevious ?? false
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: item.mediaPlayer?.previous()
                                }
                            }
                            ControlCenterGlyph {
                                name: (item.mediaPlayer?.isPlaying ?? false) ? "pause" : "play"
                                size: 16
                                color: card.fg
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    enabled: item.mediaPlayer !== null
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: item.mediaPlayer?.togglePlaying()
                                }
                            }
                            ControlCenterGlyph {
                                name: "next"
                                size: 15
                                color: item.mediaPlayer?.canGoNext ? card.fg : card.subFg
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    enabled: item.mediaPlayer?.canGoNext ?? false
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: item.mediaPlayer?.next()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    popover: nowPlayingPopover
}
