// Tips widget: curated Mavernix shortcuts and desktop features (Small / Medium).

import QtQuick

Item {
    id: tipsRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var shell: null
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false

    readonly property bool isSmall: size === "small"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color chipBg: isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08)

    readonly property var deck: [
        { title: "Edit Widgets", body: "Right-click any empty area of the desktop and pick Edit Widgets… to add, drag, or resize cards.", action: "edit_widgets", actionLabel: "Open" },
        { title: "Spotlight Search", body: "Jump straight to apps, files, and settings with the search icon in the menu bar.", action: "search", actionLabel: "Search" },
        { title: "Control Center", body: "Toggle Wi-Fi, Bluetooth, Focus, Dark Mode, Sound, and Media controls from the top-right tray.", action: "", actionLabel: "" },
        { title: "Today Sidebar", body: "Open Notification Center to see your notifications alongside customizable Today widgets.", action: "notification_list", actionLabel: "Open" },
        { title: "Window Overview", body: "View every open window across your desktop in one glance with Mission Control.", action: "window_overview", actionLabel: "Show" },
        { title: "Mix & Match Themes", body: "In System Settings → Theme, pair any macOS era look with your own Icons and System font.", action: "", actionLabel: "" },
        { title: "Window Tiling", body: "Snap windows left, right, or centered cleanly from the menu bar or Window shortcuts.", action: "", actionLabel: "" },
        { title: "Quick Look", body: "Right-click any file on the desktop and choose Quick Look to preview it without opening an app.", action: "", actionLabel: "" },
        { title: "Custom Widgets", body: "Drop a QML widget into ~/.config/mavernix/extensions/ with [[desktop_widgets]] in extension.toml.", action: "", actionLabel: "" },
        { title: "About This PC", body: "Open About This PC for live display refresh rate and capacity across every installed drive.", action: "", actionLabel: "" }
    ]

    property int currentIndex: 0
    readonly property var tip: deck[currentIndex % deck.length]

    Column {
        anchors.fill: parent
        anchors.margins: tipsRoot.isSmall ? 14 : 16
        spacing: tipsRoot.isSmall ? 6 : 8

        Row {
            width: parent.width
            spacing: 6

            Rectangle {
                width: 22
                height: 22
                radius: 6
                color: tipsRoot.dimmed ? (tipsRoot.isDark ? "#6e6e73" : "#b4b4ba") : "#ff9f0a"
                Text {
                    anchors.centerIn: parent
                    text: "✦"
                    color: "#ffffff"
                    font.pixelSize: 12
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "TIPS"
                color: tipsRoot.accentColor
                font.family: tipsRoot.family
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 1
            }

            Item {
                width: Math.max(0, parent.width - 22 - 6 - parent.children[1].implicitWidth - pageLbl.implicitWidth - 6)
                height: 1
            }

            Text {
                id: pageLbl
                anchors.verticalCenter: parent.verticalCenter
                text: (tipsRoot.currentIndex + 1) + "/" + tipsRoot.deck.length
                color: tipsRoot.fgSecondary
                font.family: tipsRoot.family
                font.pixelSize: 10
            }
        }

        Text {
            width: parent.width
            elide: Text.ElideRight
            text: tipsRoot.tip.title
            color: tipsRoot.fgPrimary
            font.family: tipsRoot.family
            font.pixelSize: tipsRoot.isSmall ? 13 : 15
            font.bold: true
        }

        Text {
            width: parent.width
            height: tipsRoot.isSmall ? 58 : 52
            wrapMode: Text.WordWrap
            elide: Text.ElideRight
            maximumLineCount: tipsRoot.isSmall ? 4 : 3
            text: tipsRoot.tip.body
            color: tipsRoot.fgSecondary
            font.family: tipsRoot.family
            font.pixelSize: 11
            lineHeight: 1.2
        }

        Row {
            width: parent.width
            spacing: 6

            Rectangle {
                visible: !tipsRoot.previewMode && tipsRoot.tip.action !== ""
                width: tryLbl.implicitWidth + 18
                height: 22
                radius: 11
                color: tipsRoot.accentColor

                Text {
                    id: tryLbl
                    anchors.centerIn: parent
                    text: tipsRoot.tip.actionLabel
                    color: "#ffffff"
                    font.family: tipsRoot.family
                    font.pixelSize: 10
                    font.bold: true
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (tipsRoot.shell) {
                            tipsRoot.shell.run(tipsRoot.tip.action)
                        }
                    }
                }
            }

            Item {
                width: Math.max(0, parent.width - (parent.children[0].visible ? parent.children[0].width + 6 : 0) - 52)
                height: 1
            }

            Rectangle {
                width: 22
                height: 22
                radius: 11
                color: tipsRoot.chipBg
                Text {
                    anchors.centerIn: parent
                    text: "‹"
                    color: tipsRoot.fgPrimary
                    font.pixelSize: 14
                    font.bold: true
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: tipsRoot.currentIndex = (tipsRoot.currentIndex - 1 + tipsRoot.deck.length) % tipsRoot.deck.length
                }
            }

            Rectangle {
                width: 22
                height: 22
                radius: 11
                color: tipsRoot.chipBg
                Text {
                    anchors.centerIn: parent
                    text: "›"
                    color: tipsRoot.fgPrimary
                    font.pixelSize: 14
                    font.bold: true
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: tipsRoot.currentIndex = (tipsRoot.currentIndex + 1) % tipsRoot.deck.length
                }
            }
        }
    }
}
