// macOS Big Sur–Sequoia style Control Center popover.

import QtQuick
import Quickshell
import Quickshell.Bluetooth
import Quickshell.Networking
import Quickshell.Services.Mpris
import "ThemeValues.js" as ThemeValues

Item {
    id: root

    required property var panel

    readonly property var menuLooks: panel.settings.theme.menu ?? ({})
    readonly property var controlsLooks: panel.settings.theme.controls ?? ({})
    readonly property var uiFont: panel.settings.theme.fonts?.menu ?? ({ family: "Sans", size: 13 })

    readonly property color menuBg: ThemeValues.color(menuLooks.background ?? "#f4f4f6")
    readonly property bool isDark: (0.299 * menuBg.r + 0.587 * menuBg.g + 0.114 * menuBg.b) < 0.5
    readonly property color accentColor: ThemeValues.color(controlsLooks.highlight_color ?? "#007aff")
    readonly property color textPrimary: ThemeValues.color(menuLooks.text_color ?? (isDark ? "#ffffff" : "#1d1d1f"))
    readonly property color textSecondary: isDark ? Qt.rgba(1, 1, 1, 0.62) : Qt.rgba(0, 0, 0, 0.56)
    readonly property color cardBg: isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.62)
    readonly property color cardBorder: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.08)
    readonly property color chipIdleBg: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.09)
    readonly property color trackBg: isDark ? Qt.rgba(1, 1, 1, 0.15) : Qt.rgba(0, 0, 0, 0.10)
    readonly property color hoverOverlay: isDark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(0, 0, 0, 0.06)

    // --- Connectivity state ---
    readonly property var netDevices: Networking.backend !== NetworkBackendType.None
                                      ? Networking.devices.values : []
    readonly property var wifiDevice: netDevices.find(d => d.type === DeviceType.Wifi) ?? null
    readonly property var wiredDevice: netDevices.find(d => d.type === DeviceType.Wired && d.connected) ?? null
    readonly property var activeWifiNetwork: {
        if (wifiDevice === null) {
            return null
        }
        return wifiDevice.networks.values.find(n => n.connected) ?? null
    }
    readonly property bool wifiActive: wifiDevice !== null && Networking.wifiEnabled
    readonly property string wifiSubtitle: {
        if (wifiDevice === null) {
            return wiredDevice !== null ? "Wired" : "Unavailable"
        }
        if (!Networking.wifiEnabled) {
            return "Off"
        }
        return activeWifiNetwork?.name || "On"
    }

    readonly property var btAdapter: Bluetooth.defaultAdapter
    readonly property bool btActive: btAdapter !== null && btAdapter.enabled
    readonly property var btConnectedDevice: {
        if (btAdapter === null || !btAdapter.enabled) {
            return null
        }
        return btAdapter.devices.values.find(d => d.connected) ?? null
    }
    readonly property string btSubtitle: {
        if (btAdapter === null) {
            return "Unavailable"
        }
        if (!btAdapter.enabled) {
            return "Off"
        }
        return btConnectedDevice?.name || "On"
    }

    // --- Do Not Disturb & Appearance state ---
    readonly property bool dndActive: panel.shell?.doNotDisturbActive ?? false
    readonly property string currentDesktop: panel.settings.desktop ?? ""
    readonly property var availableDesktops: panel.settings.desktops ?? []
    readonly property bool isDarkDesktop: currentDesktop.endsWith("-dark")
    readonly property string counterpartDesktop: {
        if (isDarkDesktop) {
            const light = currentDesktop.slice(0, -5)
            return availableDesktops.includes(light) ? light : ""
        }
        const dark = currentDesktop + "-dark"
        return availableDesktops.includes(dark) ? dark : ""
    }

    function readableDesktop(name) {
        if (!name) {
            return ""
        }
        return name.split("-").filter(w => w.length > 0)
            .map(w => w[0].toUpperCase() + w.slice(1)).join(" ")
    }

    // --- Media state ---
    readonly property var mediaPlayer: {
        const players = Mpris.players.values
        return players.find(p => p.isPlaying)
            ?? players.find(p => p.canControl)
            ?? players[0]
            ?? null
    }

    // --- Availability of sliders ---
    readonly property bool hasDisplaySlider: panel.backlight?.available ?? false
    readonly property bool hasSoundSlider: panel.outputVolume?.available ?? false

    readonly property real pad: 12
    readonly property real gap: 10
    readonly property real cardWidth: 288
    readonly property real halfWidth: (cardWidth - gap) / 2

    implicitWidth: cardWidth + pad * 2
    implicitHeight: body.implicitHeight + pad * 2

    component Card: Rectangle {
        radius: 12
        color: root.cardBg
        border.width: 1
        border.color: root.cardBorder
    }

    component PillSlider: Item {
        id: slider
        property real value: 0
        property bool enabledSlider: true
        property string glyph: ""
        signal moved(real newValue)

        height: 24

        Rectangle {
            id: track
            anchors.fill: parent
            radius: height / 2
            color: root.trackBg
            border.width: 1
            border.color: root.cardBorder
            clip: true

            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: Math.max(height, parent.width * Math.max(0, Math.min(1, slider.value)))
                radius: height / 2
                color: slider.enabledSlider ? (root.isDark ? Qt.rgba(1, 1, 1, 0.90) : "#ffffff") : root.chipIdleBg
                border.width: root.isDark ? 0 : 1
                border.color: Qt.rgba(0, 0, 0, 0.08)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    text: slider.glyph
                    font.family: root.uiFont.family
                    font.pixelSize: 12
                    color: root.isDark ? "#1d1d1f" : "#3a3a3c"
                }

                // Subtle right-end knob highlight like macOS Control Center
                Rectangle {
                    anchors.right: parent.right
                    anchors.rightMargin: 1
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.height - 2
                    height: width
                    radius: width / 2
                    color: "#ffffff"
                    border.width: 1
                    border.color: Qt.rgba(0, 0, 0, 0.14)
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: slider.enabledSlider
            function applyAt(x) {
                const clamped = Math.max(0, Math.min(1, x / Math.max(1, width)))
                slider.moved(clamped)
            }
            onPressed: mouse => applyAt(mouse.x)
            onPositionChanged: mouse => {
                if (pressed) {
                    applyAt(mouse.x)
                }
            }
        }
    }

    Column {
        id: body
        x: root.pad
        y: root.pad
        width: root.cardWidth
        spacing: root.gap

        // --- Top 2-column grid ---
        Row {
            width: root.cardWidth
            spacing: root.gap

            // Left: Connectivity card (Wi-Fi + Bluetooth)
            Card {
                width: root.halfWidth
                height: 106

                Column {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 4

                    // Wi-Fi row
                    Rectangle {
                        width: parent.width
                        height: 43
                        radius: 8
                        color: wifiArea.containsMouse && root.wifiDevice !== null ? root.hoverOverlay : "transparent"

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 2
                            anchors.rightMargin: 4
                            spacing: 8

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 28
                                height: 28
                                radius: 14
                                color: root.wifiActive ? root.accentColor : root.chipIdleBg

                                Text {
                                    anchors.centerIn: parent
                                    text: "W"
                                    font.family: root.uiFont.family
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: root.wifiActive ? "#ffffff" : root.textPrimary
                                }
                            }

                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 40
                                spacing: 0

                                Text {
                                    width: parent.width
                                    text: "Wi-Fi"
                                    elide: Text.ElideRight
                                    font.family: root.uiFont.family
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: root.textPrimary
                                }
                                Text {
                                    width: parent.width
                                    text: root.wifiSubtitle
                                    elide: Text.ElideRight
                                    font.family: root.uiFont.family
                                    font.pixelSize: 10
                                    color: root.textSecondary
                                }
                            }
                        }

                        MouseArea {
                            id: wifiArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: root.wifiDevice !== null ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (root.wifiDevice !== null) {
                                    Networking.wifiEnabled = !Networking.wifiEnabled
                                }
                            }
                        }
                    }

                    // Bluetooth row
                    Rectangle {
                        width: parent.width
                        height: 43
                        radius: 8
                        color: btArea.containsMouse && root.btAdapter !== null ? root.hoverOverlay : "transparent"

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 2
                            anchors.rightMargin: 4
                            spacing: 8

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 28
                                height: 28
                                radius: 14
                                color: root.btActive ? root.accentColor : root.chipIdleBg

                                Text {
                                    anchors.centerIn: parent
                                    text: "B"
                                    font.family: root.uiFont.family
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: root.btActive ? "#ffffff" : root.textPrimary
                                }
                            }

                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 40
                                spacing: 0

                                Text {
                                    width: parent.width
                                    text: "Bluetooth"
                                    elide: Text.ElideRight
                                    font.family: root.uiFont.family
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: root.textPrimary
                                }
                                Text {
                                    width: parent.width
                                    text: root.btSubtitle
                                    elide: Text.ElideRight
                                    font.family: root.uiFont.family
                                    font.pixelSize: 10
                                    color: root.textSecondary
                                }
                            }
                        }

                        MouseArea {
                            id: btArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: root.btAdapter !== null ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (root.btAdapter !== null) {
                                    root.btAdapter.enabled = !root.btAdapter.enabled
                                }
                            }
                        }
                    }
                }
            }

            // Right: DND + Appearance tiles
            Column {
                width: root.halfWidth
                spacing: root.gap

                // Do Not Disturb
                Card {
                    width: root.halfWidth
                    height: 48

                    Rectangle {
                        anchors.fill: parent
                        radius: 12
                        color: dndArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 28
                            height: 28
                            radius: 14
                            color: root.dndActive ? "#5856d6" : root.chipIdleBg

                            Text {
                                anchors.centerIn: parent
                                text: "☾"
                                font.family: root.uiFont.family
                                font.pixelSize: 13
                                color: root.dndActive ? "#ffffff" : root.textPrimary
                            }
                        }

                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 42

                            Text {
                                width: parent.width
                                text: "Do Not Disturb"
                                elide: Text.ElideRight
                                font.family: root.uiFont.family
                                font.pixelSize: 11
                                font.bold: true
                                color: root.textPrimary
                            }
                            Text {
                                width: parent.width
                                text: root.dndActive ? "On" : "Off"
                                elide: Text.ElideRight
                                font.family: root.uiFont.family
                                font.pixelSize: 10
                                color: root.textSecondary
                            }
                        }
                    }

                    MouseArea {
                        id: dndArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.panel.shell?.toggleDoNotDisturb()
                    }
                }

                // Appearance (Light / Dark mode toggle)
                Card {
                    width: root.halfWidth
                    height: 48

                    Rectangle {
                        anchors.fill: parent
                        radius: 12
                        color: modeArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 28
                            height: 28
                            radius: 14
                            color: root.isDarkDesktop ? "#5e5ce6" : root.chipIdleBg

                            Text {
                                anchors.centerIn: parent
                                text: root.isDarkDesktop ? "◐" : "☀"
                                font.family: root.uiFont.family
                                font.pixelSize: 13
                                color: root.isDarkDesktop ? "#ffffff" : root.textPrimary
                            }
                        }

                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 42

                            Text {
                                width: parent.width
                                text: root.isDarkDesktop ? "Dark Mode" : "Light Mode"
                                elide: Text.ElideRight
                                font.family: root.uiFont.family
                                font.pixelSize: 11
                                font.bold: true
                                color: root.textPrimary
                            }
                            Text {
                                width: parent.width
                                text: root.readableDesktop(root.currentDesktop) || "Theme…"
                                elide: Text.ElideRight
                                font.family: root.uiFont.family
                                font.pixelSize: 10
                                color: root.textSecondary
                            }
                        }
                    }

                    MouseArea {
                        id: modeArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.panel.closeMenu()
                            if (root.counterpartDesktop !== "") {
                                Quickshell.execDetached(["mavernix-switch", root.counterpartDesktop])
                            } else {
                                Quickshell.execDetached(["mavernix-settings", "theme"])
                            }
                        }
                    }
                }
            }
        }

        // --- Display brightness card ---
        Card {
            visible: root.hasDisplaySlider
            width: root.cardWidth
            height: 60

            Column {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 8
                spacing: 6

                Text {
                    text: "Display"
                    font.family: root.uiFont.family
                    font.pixelSize: 11
                    font.bold: true
                    color: root.textPrimary
                }

                PillSlider {
                    width: parent.width
                    glyph: "☀"
                    value: root.panel.backlight?.level ?? 1.0
                    enabledSlider: root.hasDisplaySlider
                    onMoved: v => root.panel.backlight?.setTo(v)
                }
            }
        }

        // --- Sound card ---
        Card {
            visible: root.hasSoundSlider
            width: root.cardWidth
            height: 60

            Column {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 8
                spacing: 6

                Item {
                    width: parent.width
                    height: 14

                    Text {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Sound"
                        font.family: root.uiFont.family
                        font.pixelSize: 11
                        font.bold: true
                        color: root.textPrimary
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: (root.panel.outputVolume?.muted ?? false) ? "Muted"
                              : Math.round((root.panel.outputVolume?.loudness ?? 0) * 100) + "%"
                        font.family: root.uiFont.family
                        font.pixelSize: 10
                        color: root.textSecondary

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.panel.outputVolume?.toggleMute()
                        }
                    }
                }

                PillSlider {
                    width: parent.width
                    glyph: (root.panel.outputVolume?.muted ?? false) ? "🔇" : "🔊"
                    value: (root.panel.outputVolume?.muted ?? false) ? 0 : (root.panel.outputVolume?.loudness ?? 0)
                    enabledSlider: root.hasSoundSlider
                    onMoved: v => root.panel.outputVolume?.setTo(v)
                }
            }
        }

        // --- Now Playing card ---
        Card {
            width: root.cardWidth
            height: 58

            Row {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 10

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 34
                    height: 34
                    radius: 8
                    color: root.chipIdleBg

                    Text {
                        anchors.centerIn: parent
                        text: "♪"
                        font.family: root.uiFont.family
                        font.pixelSize: 16
                        color: root.mediaPlayer !== null ? root.accentColor : root.textSecondary
                    }
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 134
                    spacing: 1

                    Text {
                        width: parent.width
                        text: root.mediaPlayer?.trackTitle || "Not Playing"
                        elide: Text.ElideRight
                        font.family: root.uiFont.family
                        font.pixelSize: 12
                        font.bold: true
                        color: root.textPrimary
                    }
                    Text {
                        width: parent.width
                        text: root.mediaPlayer?.trackArtist || root.mediaPlayer?.identity || ""
                        elide: Text.ElideRight
                        font.family: root.uiFont.family
                        font.pixelSize: 10
                        color: root.textSecondary
                        visible: text !== ""
                    }
                }

                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Rectangle {
                        width: 24; height: 24; radius: 12
                        color: prevArea.containsMouse ? root.hoverOverlay : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "⏮"
                            font.pixelSize: 12
                            color: root.mediaPlayer !== null ? root.textPrimary : root.textSecondary
                        }
                        MouseArea {
                            id: prevArea
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: root.mediaPlayer !== null
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: root.panel.shell?.run("media_previous")
                        }
                    }

                    Rectangle {
                        width: 26; height: 26; radius: 13
                        color: playArea.containsMouse ? root.hoverOverlay : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: (root.mediaPlayer?.isPlaying ?? false) ? "⏸" : "▶"
                            font.pixelSize: 13
                            color: root.mediaPlayer !== null ? root.textPrimary : root.textSecondary
                        }
                        MouseArea {
                            id: playArea
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: root.mediaPlayer !== null
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: root.panel.shell?.run("media_play_pause")
                        }
                    }

                    Rectangle {
                        width: 24; height: 24; radius: 12
                        color: nextArea.containsMouse ? root.hoverOverlay : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "⏭"
                            font.pixelSize: 12
                            color: root.mediaPlayer !== null ? root.textPrimary : root.textSecondary
                        }
                        MouseArea {
                            id: nextArea
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: root.mediaPlayer !== null
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: root.panel.shell?.run("media_next")
                        }
                    }
                }
            }
        }

        // --- Quick actions footer ---
        Row {
            width: root.cardWidth
            spacing: root.gap

            Card {
                width: root.halfWidth
                height: 30
                radius: 9

                Rectangle {
                    anchors.fill: parent
                    radius: 9
                    color: notifBtnArea.containsMouse ? root.hoverOverlay : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: "Notifications"
                    font.family: root.uiFont.family
                    font.pixelSize: 11
                    font.bold: true
                    color: root.textPrimary
                }

                MouseArea {
                    id: notifBtnArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.panel.closeMenu()
                        root.panel.shell?.run("notification_list")
                    }
                }
            }

            Card {
                width: root.halfWidth
                height: 30
                radius: 9

                Rectangle {
                    anchors.fill: parent
                    radius: 9
                    color: settingsBtnArea.containsMouse ? root.hoverOverlay : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: "Settings…"
                    font.family: root.uiFont.family
                    font.pixelSize: 11
                    font.bold: true
                    color: root.textPrimary
                }

                MouseArea {
                    id: settingsBtnArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.panel.closeMenu()
                        Quickshell.execDetached(["mavernix-settings"])
                    }
                }
            }
        }
    }
}
