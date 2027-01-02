// macOS Big Sur–Sequoia Control Center popover with bento layout, frosted
// glass surface, crisp vector glyphs, and inline drill-down sub-views.

import QtQuick
import QtQuick.Effects
import Quickshell
import Quickshell.Bluetooth
import Quickshell.Networking
import Quickshell.Services.Mpris
import Quickshell.Services.Pipewire
import Quickshell.Services.UPower
import Shell.Native
import "ThemeValues.js" as ThemeValues

Item {
    id: root

    property var panel: null
    property var confirmDialog: null

    // Self-framed floating tray rendered outside MenuOverlay's sharp BoxFrame.
    readonly property bool ownFrame: true
    readonly property real floatingGap: Math.max(4, 8 - (panel?.menuGap ?? 0))
    readonly property real edgeMargin: 8

    // Active view: "main", "wifi", "bluetooth", "network", "sound", "focus", "customize".
    property string activePage: "main"

    KeyboardBacklight {
        id: kbdBacklight
    }

    function handleEscape() {
        if (activePage !== "main") {
            activePage = "main"
            return true
        }
        return false
    }

    // --- Theme & Material Palette ---
    readonly property var menuLooks: panel?.settings?.theme?.menu ?? ({})
    readonly property var controlsLooks: panel?.settings?.theme?.controls ?? ({})
    readonly property var ccLooks: panel?.settings?.theme?.control_center ?? ({})
    readonly property var uiFont: panel?.settings?.theme?.fonts?.menu ?? ({ family: "Sans", size: 13 })

    readonly property color menuBg: ThemeValues.color(ccLooks.background?.color ?? menuLooks.background ?? "#f4f4f6")
    readonly property bool isDark: (0.299 * menuBg.r + 0.587 * menuBg.g + 0.114 * menuBg.b) < 0.5
    readonly property var glassOverride: panel?.choices?.value("appearance", "glass_opacity")
    readonly property bool hasGlassOverride: typeof glassOverride === "number" && !isNaN(glassOverride)
    readonly property string activeDesktop: String(panel?.settings?.desktop ?? "")
    readonly property bool isLiquidGlassDesktop: activeDesktop.startsWith("tahoe") || activeDesktop.startsWith("golden-gate")
    readonly property color rawShellBg: ccLooks.background?.color !== undefined
        ? ThemeValues.color(ccLooks.background.color)
        : (isDark ? Qt.rgba(0.14, 0.15, 0.17, 0.84) : Qt.rgba(0.93, 0.94, 0.97, 0.80))
    readonly property real glassAlpha: {
        if (hasGlassOverride) {
            return 0.50 + Math.max(0, Math.min(1, glassOverride)) * 0.46
        }
        if (ccLooks.background?.color !== undefined) {
            return rawShellBg.a
        }
        if (activeDesktop.startsWith("tahoe")) {
            return isDark ? 0.66 : 0.60
        }
        if (activeDesktop.startsWith("golden-gate")) {
            return isDark ? 0.76 : 0.72
        }
        return isDark ? 0.84 : 0.80
    }
    readonly property color accentColor: {
        const userAccent = panel?.choices?.value("theme", "accent")
        if (typeof userAccent === "string" && userAccent.startsWith("#")) {
            return userAccent
        }
        return ThemeValues.color(ccLooks.accent_color ?? controlsLooks.highlight_color ?? "#007aff")
    }
    readonly property color focusColor: ThemeValues.color(ccLooks.focus_color ?? "#5856d6")
    readonly property color textPrimary: ThemeValues.color(ccLooks.text_color ?? menuLooks.text_color ?? (isDark ? "#ffffff" : "#1d1d1f"))
    readonly property color textSecondary: ThemeValues.color(ccLooks.secondary_text_color ?? (isDark ? "#ffffff9e" : "#0000008a"))
    readonly property color shellBg: Qt.rgba(rawShellBg.r, rawShellBg.g, rawShellBg.b, glassAlpha)
    readonly property color shellBorder: ThemeValues.color(ccLooks.background?.border?.color ?? (isDark ? "#ffffff28" : "#0000001a"))
    readonly property real shellRadius: ccLooks.corner_radius ?? 18
    readonly property real cardRadius: ccLooks.card_radius ?? 14
    readonly property color shellRim: (isLiquidGlassDesktop || (hasGlassOverride && glassOverride < 0.45))
        ? (isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.72))
        : (isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.55))
    readonly property color cardBg: ThemeValues.color(ccLooks.card_background?.color ?? (isDark ? "#ffffff18" : "#ffffffb8"))
    readonly property color cardBorder: ThemeValues.color(ccLooks.card_background?.border?.color ?? (isDark ? "#ffffff1e" : "#0000000e"))
    readonly property color cardShadow: Qt.rgba(0, 0, 0, isDark ? 0.20 : 0.07)
    readonly property color chipIdleBg: ThemeValues.color(ccLooks.tile_idle_color ?? (isDark ? "#ffffff24" : "#00000014"))
    readonly property color chipHoverBg: isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.13)
    readonly property color trackBg: ThemeValues.color(ccLooks.slider_track_color ?? (isDark ? "#ffffff28" : "#0000001f"))
    readonly property color hoverOverlay: isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.05)

    // --- Module visibility & Focus profiles ---
    readonly property var defaultModules: ["connectivity", "focus", "appearance", "stage_manager", "display", "keyboard_brightness", "sound", "now_playing", "quick_pills"]
    readonly property var hiddenModules: {
        const raw = panel?.choices?.value("control_center", "hidden_modules")
        return Array.isArray(raw) ? raw : []
    }
    function isModuleShown(id) {
        return !hiddenModules.includes(id)
    }
    function toggleModuleShown(id) {
        if (!panel?.choices) return
        const next = hiddenModules.slice()
        const idx = next.indexOf(id)
        if (idx >= 0) next.splice(idx, 1)
        else next.push(id)
        panel.choices.set("control_center", "hidden_modules", next)
    }

    readonly property var focusProfiles: [
        { id: "dnd", label: "Do Not Disturb", icon: "moon", color: "#5856d6" },
        { id: "work", label: "Work", icon: "briefcase", color: "#0a84ff" },
        { id: "personal", label: "Personal", icon: "person", color: "#34c759" },
        { id: "sleep", label: "Sleep", icon: "bed", color: "#32ade6" }
    ]
    readonly property string activeFocusId: {
        const stored = String(panel?.choices?.value("notifications", "focus_mode") ?? "")
        if (stored !== "" && root.dndActive) return stored
        return root.dndActive ? "dnd" : ""
    }
    readonly property var activeFocusProfile: focusProfiles.find(p => p.id === activeFocusId) ?? null
    function setFocusProfile(id) {
        if (!panel?.choices) return
        if (id === "" || activeFocusId === id) {
            panel.choices.set("notifications", "focus_mode", "")
            panel.choices.set("notifications", "do_not_disturb", false)
        } else {
            panel.choices.set("notifications", "focus_mode", id)
            panel.choices.set("notifications", "do_not_disturb", true)
        }
    }

    readonly property bool nightShiftActive: panel?.choices?.value("display", "night_shift") ?? false
    readonly property bool stageManagerActive: panel?.choices?.value("stage_manager", "enabled") === true

    // --- Connectivity state ---
    readonly property var netDevices: Networking.backend !== NetworkBackendType.None
                                      ? Networking.devices.values : []
    readonly property var wifiDevice: netDevices.find(d => d.type === DeviceType.Wifi) ?? null
    readonly property var wiredDevices: netDevices.filter(d => d.type === DeviceType.Wired)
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
            return "Unavailable"
        }
        if (!Networking.wifiEnabled) {
            return "Off"
        }
        return activeWifiNetwork?.name || "On"
    }
    readonly property var wifiNetworks: {
        if (wifiDevice === null || !Networking.wifiEnabled) {
            return []
        }
        return wifiDevice.networks.values
            .filter(n => n.name !== "")
            .sort((a, b) => (b.connected - a.connected) || (b.signalStrength - a.signalStrength))
    }

    function isOpenWifi(network) {
        return network.security === WifiSecurityType.Open || network.security === WifiSecurityType.Owe
    }

    function needsWifiSetup(network) {
        return network.security === WifiSecurityType.WpaEap
            || network.security === WifiSecurityType.Wpa2Eap
            || network.security === WifiSecurityType.Wpa3Eap
            || network.security === WifiSecurityType.DynamicWep
            || network.security === WifiSecurityType.Leap
    }

    property var joiningWifi: null
    property var pairingBtDevice: null

    function tellWifi(text) {
        const dlg = root.confirmDialog ?? root.panel?.confirmDialog ?? null
        if (dlg !== null) {
            dlg.ask({ title: text, text: "", icon: "network-wireless", button: "OK", cancel: "" })
        }
    }

    function askWifiPassword(network, again) {
        const dlg = root.confirmDialog ?? root.panel?.confirmDialog ?? null
        if (dlg === null) {
            root.joiningWifi = null
            return
        }
        const question = again
            ? "The password for “%1” was not accepted. Try again."
            : "The Wi-Fi network “%1” requires a password."
        dlg.ask({
            title: question.replace("%1", network.name),
            text: "",
            icon: "network-wireless",
            button: "Join",
            cancel: "Cancel",
            field: { placeholder: "Password", secret: true },
            agreed: typed => network.connectWithPsk(typed),
            cancelled: () => { root.joiningWifi = null }
        })
    }

    function joinWifi(network) {
        if (network === undefined || network === null || network.connected) {
            return
        }
        if (needsWifiSetup(network)) {
            tellWifi(("“%1” signs in with a user name or a certificate. Set it up with NetworkManager's connection editor (nm-connection-editor).")
                .replace("%1", network.name))
            return
        }
        root.joiningWifi = network
        if (network.known || isOpenWifi(network)) {
            network.connect()
        } else {
            askWifiPassword(network, false)
        }
    }

    Connections {
        target: root.joiningWifi
        function onConnectedChanged() {
            if (root.joiningWifi !== null && root.joiningWifi.connected) {
                root.joiningWifi = null
            }
        }
        function onConnectionFailed(reason) {
            const network = root.joiningWifi
            if (network !== null && reason === ConnectionFailReason.NoSecrets && !root.isOpenWifi(network)) {
                root.askWifiPassword(network, true)
            } else {
                root.joiningWifi = null
                if (network !== null) {
                    root.tellWifi(("Could not join “%1”. Move closer to it, or try again in a moment.")
                        .replace("%1", network.name))
                }
            }
        }
    }

    Connections {
        target: root.pairingBtDevice
        function onPairedChanged() {
            const device = root.pairingBtDevice
            if (device !== null && device.paired) {
                device.trusted = true
                device.connect()
                root.pairingBtDevice = null
            }
        }
        function onPairingChanged() {
            const device = root.pairingBtDevice
            if (device !== null && !device.pairing && !device.paired) {
                root.pairingBtDevice = null
            }
        }
    }

    property bool startedWifiScan: false
    property bool startedBtScan: false

    onActivePageChanged: {
        // Wi-Fi scanning only while viewing the Wi-Fi sub-page.
        if (activePage === "wifi" && wifiDevice !== null && Networking.wifiEnabled && !wifiDevice.scannerEnabled) {
            wifiDevice.scannerEnabled = true
            startedWifiScan = true
        } else if (activePage !== "wifi" && startedWifiScan) {
            if (wifiDevice !== null) {
                wifiDevice.scannerEnabled = false
            }
            startedWifiScan = false
        }

        // Bluetooth discovery only while viewing the Bluetooth sub-page.
        if (activePage === "bluetooth" && btAdapter !== null && btAdapter.enabled && !btAdapter.discovering) {
            btAdapter.discovering = true
            startedBtScan = true
        } else if (activePage !== "bluetooth" && startedBtScan) {
            if (btAdapter !== null) {
                btAdapter.discovering = false
            }
            startedBtScan = false
        }
    }

    Component.onDestruction: {
        if (startedWifiScan && wifiDevice !== null) {
            wifiDevice.scannerEnabled = false
        }
        if (startedBtScan && btAdapter !== null) {
            btAdapter.discovering = false
        }
    }

    // --- Bluetooth state ---
    readonly property var btAdapter: Bluetooth.defaultAdapter
    readonly property bool btActive: btAdapter !== null && btAdapter.enabled
    readonly property var btAllDevices: btAdapter !== null ? btAdapter.devices.values : []
    function btHasName(device) {
        return device.name !== "" && device.name.replace(/-/g, ":") !== device.address
    }
    readonly property var btConnectedDevice: btActive
        ? (btAllDevices.find(d => d.connected) ?? null) : null
    readonly property var btPairedDevices: btAllDevices.filter(d => d.paired || d.connected)
    readonly property var btNearbyDevices: btAllDevices.filter(d => !d.paired && !d.connected && btHasName(d))
    readonly property string btSubtitle: {
        if (btAdapter === null) {
            return "Unavailable"
        }
        if (!btAdapter.enabled) {
            return "Off"
        }
        return btConnectedDevice?.name || "On"
    }

    // --- Sound / PipeWire state ---
    readonly property var rawSinkNodes: (Pipewire.nodes?.values ?? []).filter(n => !n.isStream && n.isSink)
    readonly property var rawSourceNodes: (Pipewire.nodes?.values ?? []).filter(n => !n.isStream && !n.isSink)
    PwObjectTracker {
        objects: root.rawSinkNodes.concat(root.rawSourceNodes)
    }
    readonly property var outputSinks: rawSinkNodes.filter(n => n.ready && n.audio !== null)
    readonly property var inputSources: rawSourceNodes.filter(n => n.ready && n.audio !== null)
    readonly property var defaultSink: Pipewire.defaultAudioSink
    readonly property var defaultSource: Pipewire.defaultAudioSource
    readonly property var inputAudio: (defaultSource !== null && defaultSource.ready && defaultSource.audio !== null)
        ? defaultSource.audio : null
    readonly property var soundAudio: (panel?.outputVolume?.available ?? false)
        ? panel.outputVolume.sound
        : ((defaultSink !== null && defaultSink.ready && defaultSink.audio !== null) ? defaultSink.audio : null)
    readonly property bool hasSoundSlider: (panel?.outputVolume?.available ?? false)
        || (defaultSink !== null && defaultSink.ready && defaultSink.audio !== null)
        || outputSinks.length > 0
    readonly property bool soundMuted: soundAudio !== null ? soundAudio.muted : false
    readonly property real soundVolume: soundAudio !== null ? soundAudio.volume : 0
    function setSoundVolume(v) {
        if (panel?.outputVolume?.available ?? false) {
            panel.outputVolume.setTo(v)
        } else if (soundAudio !== null) {
            soundAudio.muted = false
            soundAudio.volume = Math.max(0, Math.min(1, v))
        }
    }
    function toggleSoundMute() {
        if (panel?.outputVolume?.available ?? false) {
            panel.outputVolume.toggleMute()
        } else if (soundAudio !== null) {
            soundAudio.muted = !soundAudio.muted
        }
    }
    readonly property string speakerGlyph: {
        const muted = root.soundMuted
        const lvl = root.soundVolume
        if (muted || lvl <= 0.001) {
            return "speaker-muted"
        }
        if (lvl < 1 / 3) {
            return "speaker-low"
        }
        if (lvl < 2 / 3) {
            return "speaker-med"
        }
        return "speaker-high"
    }

    function sinkName(node) {
        if (node === null || node === undefined) {
            return ""
        }
        return node.description !== "" ? node.description : (node.nickname !== "" ? node.nickname : node.name)
    }

    // --- Display / Focus / Appearance ---
    readonly property bool hasDisplaySlider: panel?.backlight?.available ?? false
    readonly property bool dndActive: panel?.shell?.doNotDisturbActive ?? false
    readonly property string currentDesktop: panel?.settings?.desktop ?? ""
    readonly property var availableDesktops: panel?.settings?.desktops ?? []
    readonly property bool isDarkDesktop: currentDesktop.endsWith("-dark")
    readonly property string counterpartDesktop: {
        if (isDarkDesktop) {
            const light = currentDesktop.slice(0, -5)
            return availableDesktops.includes(light) ? light : ""
        }
        const dark = currentDesktop + "-dark"
        return availableDesktops.includes(dark) ? dark : ""
    }

    // --- Media / MPRIS ---
    readonly property var mediaPlayer: {
        const players = Mpris.players.values
        return players.find(p => p.isPlaying)
            ?? players.find(p => p.canControl)
            ?? players[0]
            ?? null
    }
    readonly property string mediaSubtitle: {
        if (mediaPlayer === null) {
            return ""
        }
        const artist = mediaPlayer.trackArtist ?? ""
        const album = mediaPlayer.trackAlbum ?? ""
        if (artist && album) {
            return artist + " — " + album
        }
        return artist || album || mediaPlayer.identity || ""
    }
    readonly property string mediaArtUrl: mediaPlayer?.trackArtUrl ?? ""

    // --- Battery / UPower ---
    readonly property var battery: UPower.displayDevice
    readonly property bool batteryPresent: battery !== null && battery.ready && battery.isLaptopBattery
    readonly property int batteryPercent: batteryPresent ? Math.round(battery.percentage * 100) : 0
    readonly property bool batteryCharging: batteryPresent && (
        battery.state === UPowerDeviceState.Charging
        || battery.state === UPowerDeviceState.PendingCharge
    )

    // --- Layout metrics ---
    readonly property real pad: 12
    readonly property real gap: 10
    readonly property real cardWidth: Math.max(268, (ccLooks.width ?? 320) - pad * 2)
    readonly property real halfWidth: (cardWidth - gap) / 2
    readonly property real quarterWidth: (halfWidth - gap) / 2

    implicitWidth: cardWidth + pad * 2
    implicitHeight: pageStack.implicitHeight + pad * 2

    Behavior on implicitHeight {
        NumberAnimation {
            duration: 150
            easing.type: Easing.OutCubic
        }
    }

    // --- Reusable Components ---
    component Card: Rectangle {
        id: cardItem
        radius: root.cardRadius
        color: root.cardBg
        border.width: 1
        border.color: root.cardBorder

        RectangularShadow {
            anchors.fill: parent
            z: -1
            radius: cardItem.radius
            blur: 8
            offset: Qt.vector2d(0, 2)
            color: root.cardShadow
        }
        GlassRim {
            anchors.fill: parent
            settings: root.panel?.settings ?? ({})
            choices: root.panel?.choices ?? null
            radius: cardItem.radius
        }
    }

    component ToggleSwitch: Item {
        id: sw
        property bool checked: false
        property bool enabledSwitch: true
        signal toggled()

        width: 34
        height: 20

        Rectangle {
            anchors.fill: parent
            radius: 10
            color: sw.checked ? root.accentColor : root.trackBg
            Behavior on color { ColorAnimation { duration: 130 } }

            Rectangle {
                width: 16
                height: 16
                radius: 8
                y: 2
                x: sw.checked ? parent.width - width - 2 : 2
                color: "#ffffff"
                Behavior on x { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

                RectangularShadow {
                    anchors.fill: parent
                    z: -1
                    radius: 8
                    blur: 4
                    offset: Qt.vector2d(0, 1)
                    color: Qt.rgba(0, 0, 0, 0.22)
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: sw.enabledSwitch
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: sw.toggled()
        }
    }

    component PillSlider: Item {
        id: slider
        property real value: 0
        property bool enabledSlider: true
        property string glyph: ""
        signal moved(real newValue)

        height: 24

        readonly property real clampedValue: Math.max(0, Math.min(1, slider.value))

        Rectangle {
            id: track
            anchors.fill: parent
            radius: height / 2
            color: root.trackBg
            border.width: 1
            border.color: root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
            clip: true

            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: Math.max(height, parent.width * slider.clampedValue)
                radius: height / 2
                color: slider.enabledSlider ? "#ffffff" : root.chipIdleBg
                border.width: 1
                border.color: Qt.rgba(0, 0, 0, 0.06)

                ControlCenterGlyph {
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    name: slider.glyph
                    size: 13
                    strokeWidth: 2.0
                    color: slider.enabledSlider ? "#3c3c43" : root.textSecondary
                }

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

                    RectangularShadow {
                        anchors.fill: parent
                        z: -1
                        radius: parent.radius
                        blur: 5
                        offset: Qt.vector2d(-1, 0)
                        color: Qt.rgba(0, 0, 0, 0.16)
                    }
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: slider.enabledSlider
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            function applyAt(x) {
                const v = Math.max(0, Math.min(1, x / Math.max(1, width)))
                slider.moved(v)
            }
            onPressed: mouse => applyAt(mouse.x)
            onPositionChanged: mouse => {
                if (pressed) {
                    applyAt(mouse.x)
                }
            }
            onWheel: wheel => {
                const delta = wheel.angleDelta.y > 0 ? 0.05 : -0.05
                slider.moved(Math.max(0, Math.min(1, slider.clampedValue + delta)))
            }
        }
    }

    component SubPageHeader: Item {
        id: header
        property string title: ""
        property bool showToggle: false
        property bool toggleChecked: false
        property bool toggleEnabled: true
        signal toggleClicked()

        width: root.cardWidth
        height: 28

        Rectangle {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 24
            height: 24
            radius: 12
            color: backArea.containsMouse ? root.hoverOverlay : "transparent"

            ControlCenterGlyph {
                anchors.centerIn: parent
                name: "chevron-left"
                size: 14
                strokeWidth: 2.2
                color: root.textPrimary
            }

            MouseArea {
                id: backArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.activePage = "main"
            }
        }

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 30
            anchors.verticalCenter: parent.verticalCenter
            text: header.title
            font.family: root.uiFont.family
            font.pixelSize: 13
            font.bold: true
            color: root.textPrimary
        }

        ToggleSwitch {
            visible: header.showToggle
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            checked: header.toggleChecked
            enabledSwitch: header.toggleEnabled
            onToggled: header.toggleClicked()
        }
    }

    component SubPageFooter: Rectangle {
        id: footerBtn
        property string label: ""
        signal clicked()

        width: root.cardWidth
        height: 30
        radius: 10
        color: footerArea.containsMouse ? root.hoverOverlay : "transparent"

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: footerBtn.label
            font.family: root.uiFont.family
            font.pixelSize: 12
            color: root.textPrimary
        }

        ControlCenterGlyph {
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-right"
            size: 12
            color: root.textSecondary
            visible: footerArea.containsMouse
        }

        MouseArea {
            id: footerArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: footerBtn.clicked()
        }
    }

    // --- Frosted Glass Outer Shell ---
    RectangularShadow {
        anchors.fill: shellBgRect
        radius: shellBgRect.radius
        blur: 28
        offset: Qt.vector2d(0, 10)
        color: Qt.rgba(0, 0, 0, root.isDark ? 0.48 : 0.24)
    }

    Rectangle {
        id: shellBgRect
        anchors.fill: parent
        radius: root.shellRadius
        color: root.shellBg
        border.width: 1
        border.color: root.shellBorder

        // Specular inner rim highlight for frosted glass depth.
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: Math.max(0, root.shellRadius - 1)
            color: "transparent"
            border.width: 1
            border.color: root.shellRim
        }
    }

    // Absorb clicks inside the glass tray so they don't dismiss the popover.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    // --- Page Stack ---
    Item {
        id: pageStack
        x: root.pad
        y: root.pad
        width: root.cardWidth
        implicitHeight: {
            if (root.activePage === "wifi") return wifiPage.implicitHeight
            if (root.activePage === "bluetooth") return btPage.implicitHeight
            if (root.activePage === "network") return networkPage.implicitHeight
            if (root.activePage === "sound") return soundPage.implicitHeight
            if (root.activePage === "focus") return focusPage.implicitHeight
            if (root.activePage === "customize") return customizePage.implicitHeight
            return mainPage.implicitHeight
        }

        // =====================================================================
        // MAIN PAGE (macOS Big Sur–Sequoia bento layout)
        // =====================================================================
        Column {
            id: mainPage
            visible: root.activePage === "main"
            width: root.cardWidth
            spacing: root.gap

            // --- Top 2-column Bento Grid (150px tall) ---
            Row {
                width: root.cardWidth
                spacing: root.gap

                // Left tall Connectivity card (Wi-Fi, Bluetooth, Ethernet/Network)
                Card {
                    width: root.halfWidth
                    height: 150

                    Column {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 3

                        // Row 1: Wi-Fi
                        Rectangle {
                            width: parent.width
                            height: 43
                            radius: 9
                            color: wifiRowArea.containsMouse ? root.hoverOverlay : "transparent"

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 2
                                anchors.rightMargin: 4
                                spacing: 8

                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 30
                                    height: 30
                                    radius: 15
                                    color: root.wifiActive ? root.accentColor : root.chipIdleBg

                                    ControlCenterGlyph {
                                        anchors.centerIn: parent
                                        name: root.wifiActive ? "wifi" : "wifi-off"
                                        size: 16
                                        color: root.wifiActive ? "#ffffff" : root.textPrimary
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: root.wifiDevice !== null ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            if (root.wifiDevice !== null) {
                                                Networking.wifiEnabled = !Networking.wifiEnabled
                                            }
                                        }
                                    }
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 54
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

                                ControlCenterGlyph {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "chevron-right"
                                    size: 11
                                    color: root.textSecondary
                                    visible: wifiRowArea.containsMouse
                                }
                            }

                            MouseArea {
                                id: wifiRowArea
                                anchors.fill: parent
                                anchors.leftMargin: 36
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.activePage = "wifi"
                            }
                        }

                        // Row 2: Bluetooth
                        Rectangle {
                            width: parent.width
                            height: 43
                            radius: 9
                            color: btRowArea.containsMouse ? root.hoverOverlay : "transparent"

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 2
                                anchors.rightMargin: 4
                                spacing: 8

                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 30
                                    height: 30
                                    radius: 15
                                    color: root.btActive ? root.accentColor : root.chipIdleBg

                                    ControlCenterGlyph {
                                        anchors.centerIn: parent
                                        name: "bluetooth"
                                        size: 16
                                        color: root.btActive ? "#ffffff" : root.textPrimary
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: root.btAdapter !== null ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            if (root.btAdapter !== null) {
                                                root.btAdapter.enabled = !root.btAdapter.enabled
                                            }
                                        }
                                    }
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 54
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

                                ControlCenterGlyph {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "chevron-right"
                                    size: 11
                                    color: root.textSecondary
                                    visible: btRowArea.containsMouse
                                }
                            }

                            MouseArea {
                                id: btRowArea
                                anchors.fill: parent
                                anchors.leftMargin: 36
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (root.btAdapter !== null) {
                                        root.activePage = "bluetooth"
                                    } else {
                                        root.panel?.closeMenu()
                                        Quickshell.execDetached(["mavernix-settings", "bluetooth"])
                                    }
                                }
                            }
                        }

                        // Row 3: Ethernet / Network
                        Rectangle {
                            width: parent.width
                            height: 43
                            radius: 9
                            color: netRowArea.containsMouse ? root.hoverOverlay : "transparent"

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 2
                                anchors.rightMargin: 4
                                spacing: 8

                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 30
                                    height: 30
                                    radius: 15
                                    color: root.wiredDevice !== null ? root.accentColor : root.chipIdleBg

                                    ControlCenterGlyph {
                                        anchors.centerIn: parent
                                        name: "ethernet"
                                        size: 16
                                        color: root.wiredDevice !== null ? "#ffffff" : root.textPrimary
                                    }
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 54
                                    spacing: 0

                                    Text {
                                        width: parent.width
                                        text: root.wiredDevice !== null ? "Ethernet" : "Network"
                                        elide: Text.ElideRight
                                        font.family: root.uiFont.family
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: root.textPrimary
                                    }
                                    Text {
                                        width: parent.width
                                        text: root.wiredDevice !== null
                                              ? "Connected"
                                              : (root.wifiActive ? "Wi-Fi" : "Not Connected")
                                        elide: Text.ElideRight
                                        font.family: root.uiFont.family
                                        font.pixelSize: 10
                                        color: root.textSecondary
                                    }
                                }

                                ControlCenterGlyph {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "chevron-right"
                                    size: 11
                                    color: root.textSecondary
                                    visible: netRowArea.containsMouse
                                }
                            }

                            MouseArea {
                                id: netRowArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.activePage = "network"
                            }
                        }
                    }
                }

                // Right column: Focus wide card + 2 square half-tiles
                Column {
                    width: root.halfWidth
                    spacing: root.gap

                    // Top wide card: Focus (Do Not Disturb)
                    Card {
                        width: root.halfWidth
                        height: 70

                        Rectangle {
                            anchors.fill: parent
                            radius: parent.radius
                            color: focusRowArea.containsMouse ? root.hoverOverlay : "transparent"
                        }

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 8
                            spacing: 9

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 30
                                height: 30
                                radius: 15
                                color: root.activeFocusProfile !== null ? root.activeFocusProfile.color : root.chipIdleBg

                                ControlCenterGlyph {
                                    anchors.centerIn: parent
                                    name: root.activeFocusProfile !== null ? root.activeFocusProfile.icon : "moon"
                                    size: 15
                                    color: root.activeFocusProfile !== null ? "#ffffff" : root.textPrimary
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.panel?.shell?.toggleDoNotDisturb()
                                }
                            }

                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 54
                                spacing: 1

                                Text {
                                    width: parent.width
                                    text: "Focus"
                                    elide: Text.ElideRight
                                    font.family: root.uiFont.family
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: root.textPrimary
                                }
                                Text {
                                    visible: root.activeFocusProfile !== null
                                    width: parent.width
                                    text: root.activeFocusProfile?.label ?? ""
                                    elide: Text.ElideRight
                                    font.family: root.uiFont.family
                                    font.pixelSize: 10
                                    color: root.textSecondary
                                }
                            }

                            ControlCenterGlyph {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "chevron-right"
                                size: 11
                                color: root.textSecondary
                                visible: focusRowArea.containsMouse
                            }
                        }

                        MouseArea {
                            id: focusRowArea
                            anchors.fill: parent
                            anchors.leftMargin: 42
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.activePage = "focus"
                        }
                    }

                    // Bottom pair of square half-tiles
                    Row {
                        width: root.halfWidth
                        height: 70
                        spacing: root.gap

                        // Left half-tile: Light / Dark Mode
                        Card {
                            width: root.quarterWidth
                            height: 70

                            Rectangle {
                                anchors.fill: parent
                                radius: parent.radius
                                color: modeTileArea.containsMouse ? root.hoverOverlay : "transparent"
                            }

                            Column {
                                anchors.centerIn: parent
                                spacing: 4

                                ControlCenterGlyph {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    name: "dark-mode"
                                    size: 18
                                    strokeWidth: 1.7
                                    color: root.isDarkDesktop ? root.accentColor : root.textPrimary
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    horizontalAlignment: Text.AlignHCenter
                                    text: root.isDarkDesktop ? "Dark\nMode" : "Light\nMode"
                                    font.family: root.uiFont.family
                                    font.pixelSize: 10
                                    font.bold: true
                                    lineHeight: 1.1
                                    color: root.textPrimary
                                }
                            }

                            MouseArea {
                                id: modeTileArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.panel?.closeMenu()
                                    if (root.counterpartDesktop !== "") {
                                        Quickshell.execDetached(["mavernix-switch", root.counterpartDesktop])
                                    } else {
                                        Quickshell.execDetached(["mavernix-settings", "theme"])
                                    }
                                }
                            }
                        }

                        // Right half-tile: Night Shift
                        Card {
                            width: root.quarterWidth
                            height: 70

                            Rectangle {
                                anchors.fill: parent
                                radius: parent.radius
                                color: displayTileArea.containsMouse ? root.hoverOverlay : "transparent"
                            }

                            Column {
                                anchors.centerIn: parent
                                spacing: 4

                                ControlCenterGlyph {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    name: "night-shift"
                                    size: 18
                                    strokeWidth: 1.7
                                    color: root.nightShiftActive ? "#ff9f0a" : root.textPrimary
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    horizontalAlignment: Text.AlignHCenter
                                    text: root.nightShiftActive ? "Night Shift\nOn" : "Night\nShift"
                                    font.family: root.uiFont.family
                                    font.pixelSize: 10
                                    font.bold: true
                                    lineHeight: 1.1
                                    color: root.textPrimary
                                }
                            }

                            MouseArea {
                                id: displayTileArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.panel?.choices?.set("display", "night_shift", !root.nightShiftActive)
                                }
                            }
                        }
                    }
                }
            }

            // --- Stage Manager Toggle Card ---
            Card {
                visible: root.isModuleShown("stage_manager")
                width: root.cardWidth
                height: 44

                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: stageTileArea.containsMouse ? root.hoverOverlay : "transparent"
                }

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        radius: 14
                        color: root.stageManagerActive ? root.accentColor : root.chipIdleBg

                        ControlCenterGlyph {
                            anchors.centerIn: parent
                            name: "stage-manager"
                            size: 15
                            color: root.stageManagerActive ? "#ffffff" : root.textPrimary
                        }
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 70
                        text: "Stage Manager"
                        elide: Text.ElideRight
                        font.family: root.uiFont.family
                        font.pixelSize: 12
                        font.bold: true
                        color: root.textPrimary
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.stageManagerActive ? "On" : "Off"
                        font.family: root.uiFont.family
                        font.pixelSize: 11
                        color: root.textSecondary
                    }
                }

                MouseArea {
                    id: stageTileArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.panel?.choices?.set("stage_manager", "enabled", !root.stageManagerActive)
                    }
                }
            }

            // --- Display Brightness Card (only when backlight exists) ---
            Card {
                visible: root.hasDisplaySlider && root.isModuleShown("display")
                width: root.cardWidth
                height: 66

                Column {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    anchors.topMargin: 10
                    spacing: 7

                    Text {
                        text: "Display"
                        font.family: root.uiFont.family
                        font.pixelSize: 12
                        font.bold: true
                        color: root.textPrimary
                    }

                    Row {
                        width: parent.width
                        spacing: 8

                        PillSlider {
                            width: parent.width - 34
                            glyph: "sun"
                            value: root.panel?.backlight?.level ?? 1.0
                            enabledSlider: root.hasDisplaySlider
                            onMoved: v => root.panel?.backlight?.setTo(v)
                        }

                        Rectangle {
                            width: 26
                            height: 26
                            radius: 13
                            anchors.verticalCenter: parent.verticalCenter
                            color: dispBtnArea.containsMouse ? root.chipHoverBg : root.chipIdleBg

                            ControlCenterGlyph {
                                anchors.centerIn: parent
                                name: "displays"
                                size: 13
                                strokeWidth: 1.8
                                color: root.textPrimary
                            }

                            MouseArea {
                                id: dispBtnArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.panel?.closeMenu()
                                    Quickshell.execDetached(["mavernix-settings", "display"])
                                }
                            }
                        }
                    }
                }
            }

            // --- Keyboard Brightness Card (only when UPower KbdBacklight exists) ---
            Card {
                visible: kbdBacklight.available && root.isModuleShown("keyboard_brightness")
                width: root.cardWidth
                height: 62

                Column {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    anchors.topMargin: 9
                    spacing: 6

                    Text {
                        text: "Keyboard Brightness"
                        font.family: root.uiFont.family
                        font.pixelSize: 12
                        font.bold: true
                        color: root.textPrimary
                    }

                    PillSlider {
                        width: parent.width
                        glyph: "keyboard"
                        value: kbdBacklight.level
                        enabledSlider: kbdBacklight.available
                        onMoved: v => kbdBacklight.setTo(v)
                    }
                }
            }

            // --- Sound Card ---
            Card {
                visible: root.hasSoundSlider && root.isModuleShown("sound")
                width: root.cardWidth
                height: 66

                Column {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    anchors.topMargin: 10
                    spacing: 7

                    Item {
                        width: parent.width
                        height: 14

                        Text {
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Sound"
                            font.family: root.uiFont.family
                            font.pixelSize: 12
                            font.bold: true
                            color: root.textPrimary
                        }

                        Text {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.soundMuted ? "Muted"
                                  : Math.round(root.soundVolume * 100) + "%"
                            font.family: root.uiFont.family
                            font.pixelSize: 10
                            color: root.textSecondary

                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -4
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.toggleSoundMute()
                            }
                        }
                    }

                    Row {
                        width: parent.width
                        spacing: 8

                        PillSlider {
                            width: parent.width - 34
                            glyph: root.speakerGlyph
                            value: root.soundMuted ? 0 : root.soundVolume
                            enabledSlider: root.hasSoundSlider
                            onMoved: v => root.setSoundVolume(v)
                        }

                        Rectangle {
                            width: 26
                            height: 26
                            radius: 13
                            anchors.verticalCenter: parent.verticalCenter
                            color: sndOutArea.containsMouse
                                   ? root.chipHoverBg
                                   : (root.outputSinks.length > 1 ? Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.18) : root.chipIdleBg)

                            ControlCenterGlyph {
                                anchors.centerIn: parent
                                name: "airplay"
                                size: 13
                                strokeWidth: 1.8
                                color: root.outputSinks.length > 1 ? root.accentColor : root.textPrimary
                            }

                            MouseArea {
                                id: sndOutArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.activePage = "sound"
                            }
                        }
                    }
                }
            }

            // --- Now Playing Card ---
            Card {
                visible: root.isModuleShown("now_playing")
                width: root.cardWidth
                height: 64

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 11
                    anchors.rightMargin: 10
                    spacing: 10

                    // Rounded album art tile with crisp music glyph fallback.
                    Item {
                        width: 42
                        height: 42
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            id: albumArt
                            visible: false
                            anchors.fill: parent
                            sourceSize: Qt.size(84, 84)
                            fillMode: Image.PreserveAspectCrop
                            source: root.mediaArtUrl
                            asynchronous: true
                        }

                        Rectangle {
                            id: albumMask
                            visible: false
                            layer.enabled: true
                            anchors.fill: parent
                            radius: 7
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: 7
                            color: root.chipIdleBg
                            visible: albumArt.status !== Image.Ready

                            ControlCenterGlyph {
                                anchors.centerIn: parent
                                name: "music"
                                size: 19
                                color: root.mediaPlayer !== null ? root.accentColor : root.textSecondary
                            }
                        }

                        MultiEffect {
                            anchors.fill: parent
                            visible: albumArt.status === Image.Ready
                            source: albumArt
                            maskEnabled: true
                            maskSource: albumMask
                            maskThresholdMin: 0.5
                            maskSpreadAtMin: 1.0
                        }

                        MouseArea {
                            anchors.fill: parent
                            enabled: root.mediaPlayer?.canRaise ?? false
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: root.mediaPlayer?.raise()
                        }
                    }

                    // Track title & subtitle
                    Item {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 122
                        height: trackCol.implicitHeight

                        Column {
                            id: trackCol
                            width: parent.width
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
                                text: root.mediaSubtitle
                                elide: Text.ElideRight
                                font.family: root.uiFont.family
                                font.pixelSize: 10
                                color: root.textSecondary
                                visible: text !== ""
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            enabled: root.mediaPlayer?.canRaise ?? false
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: root.mediaPlayer?.raise()
                        }
                    }

                    // Transport buttons
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 14
                            color: playArea.containsMouse ? root.hoverOverlay : "transparent"

                            ControlCenterGlyph {
                                anchors.centerIn: parent
                                name: (root.mediaPlayer?.isPlaying ?? false) ? "pause" : "play"
                                size: 15
                                color: root.mediaPlayer !== null ? root.textPrimary : root.textSecondary
                            }

                            MouseArea {
                                id: playArea
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: root.mediaPlayer !== null
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    if (root.mediaPlayer?.canTogglePlaying) {
                                        root.mediaPlayer.togglePlaying()
                                    } else {
                                        root.panel?.shell?.run("media_play_pause")
                                    }
                                }
                            }
                        }

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 14
                            color: nextArea.containsMouse ? root.hoverOverlay : "transparent"

                            ControlCenterGlyph {
                                anchors.centerIn: parent
                                name: "next"
                                size: 15
                                color: root.mediaPlayer !== null ? root.textPrimary : root.textSecondary
                            }

                            MouseArea {
                                id: nextArea
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: root.mediaPlayer !== null
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    if (root.mediaPlayer?.canGoNext) {
                                        root.mediaPlayer.next()
                                    } else {
                                        root.panel?.shell?.run("media_next")
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // --- Bottom Compact Status Pills Row ---
            Row {
                visible: root.isModuleShown("quick_pills")
                readonly property real pillWidth: root.batteryPresent ? 46 : (root.cardWidth - 4 * 8) / 5
                width: root.cardWidth
                spacing: 8

                // Battery pill (shown when a laptop battery is present)
                Card {
                    visible: root.batteryPresent
                    width: 80
                    height: 36
                    radius: 12

                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: batPillArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    Row {
                        anchors.centerIn: parent
                        spacing: 5

                        Item {
                            width: 18
                            height: 18
                            anchors.verticalCenter: parent.verticalCenter

                            ControlCenterGlyph {
                                anchors.centerIn: parent
                                name: "battery"
                                size: 17
                                strokeWidth: 1.8
                                color: root.textPrimary
                            }
                            ControlCenterGlyph {
                                visible: root.batteryCharging
                                anchors.centerIn: parent
                                anchors.horizontalCenterOffset: -1
                                name: "bolt"
                                size: 9
                                color: root.textPrimary
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.batteryPercent + "%"
                            font.family: root.uiFont.family
                            font.pixelSize: 12
                            font.bold: true
                            color: root.textPrimary
                        }
                    }

                    MouseArea {
                        id: batPillArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.panel?.closeMenu()
                            Quickshell.execDetached(["mavernix-settings", "energy"])
                        }
                    }
                }

                // User Accounts pill
                Card {
                    width: parent.pillWidth
                    height: 36
                    radius: 12

                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: userPillArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: "user"
                        size: 17
                        strokeWidth: 1.7
                        color: root.textPrimary
                    }

                    MouseArea {
                        id: userPillArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.panel?.closeMenu()
                            Quickshell.execDetached(["mavernix-settings", "users"])
                        }
                    }
                }

                // Accessibility pill
                Card {
                    width: parent.pillWidth
                    height: 36
                    radius: 12

                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: a11yPillArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: "accessibility"
                        size: 17
                        strokeWidth: 1.7
                        color: root.textPrimary
                    }

                    MouseArea {
                        id: a11yPillArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.panel?.closeMenu()
                            Quickshell.execDetached(["mavernix-settings", "accessibility"])
                        }
                    }
                }

                // Notifications pill
                Card {
                    width: parent.pillWidth
                    height: 36
                    radius: 12

                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: notifPillArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: "bell"
                        size: 16
                        strokeWidth: 1.8
                        color: root.textPrimary
                    }

                    MouseArea {
                        id: notifPillArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.panel?.closeMenu()
                            root.panel?.shell?.run("notification_list")
                        }
                    }
                }

                // Screenshot pill
                Card {
                    visible: !root.batteryPresent
                    width: parent.pillWidth
                    height: 36
                    radius: 12

                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: shotPillArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: "screenshot"
                        size: 16
                        strokeWidth: 1.8
                        color: root.textPrimary
                    }

                    MouseArea {
                        id: shotPillArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.panel?.closeMenu()
                            root.panel?.shell?.run("screenshot_toolbar")
                        }
                    }
                }

                // System Settings pill
                Card {
                    width: parent.pillWidth
                    height: 36
                    radius: 12

                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: settingsPillArea.containsMouse ? root.hoverOverlay : "transparent"
                    }

                    ControlCenterGlyph {
                        anchors.centerIn: parent
                        name: "settings"
                        size: 16
                        strokeWidth: 1.8
                        color: root.textPrimary
                    }

                    MouseArea {
                        id: settingsPillArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.panel?.closeMenu()
                            Quickshell.execDetached(["mavernix-settings"])
                        }
                    }
                }
            }

            // --- Edit Controls Footer ---
            Rectangle {
                width: root.cardWidth
                height: 24
                radius: 8
                color: editCcArea.containsMouse ? root.hoverOverlay : "transparent"

                Row {
                    anchors.centerIn: parent
                    spacing: 5
                    ControlCenterGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "edit"
                        size: 11
                        color: root.textSecondary
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Edit Controls…"
                        font.family: root.uiFont.family
                        font.pixelSize: 11
                        color: root.textSecondary
                    }
                }

                MouseArea {
                    id: editCcArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.activePage = "customize"
                }
            }
        }

        // =====================================================================
        // WI-FI SUB-VIEW
        // =====================================================================
        Column {
            id: wifiPage
            visible: root.activePage === "wifi"
            width: root.cardWidth
            spacing: 8

            SubPageHeader {
                title: "Wi-Fi"
                showToggle: true
                toggleChecked: root.wifiActive
                toggleEnabled: root.wifiDevice !== null
                onToggleClicked: {
                    if (root.wifiDevice !== null) {
                        Networking.wifiEnabled = !Networking.wifiEnabled
                    }
                }
            }

            Card {
                width: root.cardWidth
                height: Math.min(212, Math.max(46, wifiListCol.implicitHeight + 12))

                Text {
                    visible: root.wifiDevice === null || !root.wifiActive || root.wifiNetworks.length === 0
                    anchors.centerIn: parent
                    text: root.wifiDevice === null ? "No Wi-Fi hardware detected"
                          : (!root.wifiActive ? "Wi-Fi is Off" : "Looking for networks…")
                    font.family: root.uiFont.family
                    font.pixelSize: 12
                    color: root.textSecondary
                }

                Flickable {
                    visible: root.wifiActive && root.wifiNetworks.length > 0
                    anchors.fill: parent
                    anchors.margins: 6
                    contentHeight: wifiListCol.implicitHeight
                    clip: true

                    Column {
                        id: wifiListCol
                        width: parent.width
                        spacing: 2

                        Repeater {
                            model: root.wifiNetworks

                            Rectangle {
                                required property var modelData
                                width: wifiListCol.width
                                height: 34
                                radius: 8
                                color: netItemArea.containsMouse ? root.hoverOverlay : "transparent"

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 12
                                        color: modelData.connected ? root.accentColor : root.chipIdleBg

                                        ControlCenterGlyph {
                                            anchors.centerIn: parent
                                            name: "wifi"
                                            size: 13
                                            color: modelData.connected ? "#ffffff" : root.textPrimary
                                        }
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 68
                                        text: modelData.name
                                        elide: Text.ElideRight
                                        font.family: root.uiFont.family
                                        font.pixelSize: 12
                                        font.bold: modelData.connected
                                        color: root.textPrimary
                                    }

                                    ControlCenterGlyph {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: !root.isOpenWifi(modelData)
                                        name: "lock"
                                        size: 11
                                        color: root.textSecondary
                                    }

                                    ControlCenterGlyph {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: modelData.connected
                                        name: "check"
                                        size: 12
                                        strokeWidth: 2.3
                                        color: root.accentColor
                                    }
                                }

                                MouseArea {
                                    id: netItemArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.connected) {
                                            modelData.disconnect()
                                        } else {
                                            modelData.connect()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            SubPageFooter {
                label: "Network Settings…"
                onClicked: {
                    root.panel?.closeMenu()
                    Quickshell.execDetached(["mavernix-settings", "network"])
                }
            }
        }

        // =====================================================================
        // BLUETOOTH SUB-VIEW
        // =====================================================================
        Column {
            id: btPage
            visible: root.activePage === "bluetooth"
            width: root.cardWidth
            spacing: 8

            SubPageHeader {
                title: "Bluetooth"
                showToggle: true
                toggleChecked: root.btActive
                toggleEnabled: root.btAdapter !== null
                onToggleClicked: {
                    if (root.btAdapter !== null) {
                        root.btAdapter.enabled = !root.btAdapter.enabled
                    }
                }
            }

            Card {
                width: root.cardWidth
                height: Math.min(212, Math.max(46, btListCol.implicitHeight + 12))

                Text {
                    visible: !root.btActive || (root.btPairedDevices.length === 0 && root.btNearbyDevices.length === 0)
                    anchors.centerIn: parent
                    text: !root.btActive ? "Bluetooth is Off" : "Searching for devices…"
                    font.family: root.uiFont.family
                    font.pixelSize: 12
                    color: root.textSecondary
                }

                Flickable {
                    visible: root.btActive && (root.btPairedDevices.length > 0 || root.btNearbyDevices.length > 0)
                    anchors.fill: parent
                    anchors.margins: 6
                    contentHeight: btListCol.implicitHeight
                    clip: true

                    Column {
                        id: btListCol
                        width: parent.width
                        spacing: 2

                        Text {
                            visible: root.btPairedDevices.length > 0
                            leftPadding: 8
                            topPadding: 2
                            bottomPadding: 2
                            text: "Devices"
                            font.family: root.uiFont.family
                            font.pixelSize: 10
                            font.bold: true
                            color: root.textSecondary
                        }

                        Repeater {
                            model: root.btPairedDevices

                            Rectangle {
                                required property var modelData
                                width: btListCol.width
                                height: 36
                                radius: 8
                                color: btItemArea.containsMouse ? root.hoverOverlay : "transparent"

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 12
                                        color: modelData.connected ? root.accentColor : root.chipIdleBg

                                        ControlCenterGlyph {
                                            anchors.centerIn: parent
                                            name: "bluetooth"
                                            size: 13
                                            color: modelData.connected ? "#ffffff" : root.textPrimary
                                        }
                                    }

                                    Column {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 54

                                        Text {
                                            width: parent.width
                                            text: modelData.name
                                            elide: Text.ElideRight
                                            font.family: root.uiFont.family
                                            font.pixelSize: 12
                                            font.bold: modelData.connected
                                            color: root.textPrimary
                                        }
                                        Text {
                                            visible: modelData.batteryAvailable
                                            text: "Battery: " + Math.round(modelData.battery * 100) + "%"
                                            font.family: root.uiFont.family
                                            font.pixelSize: 10
                                            color: root.textSecondary
                                        }
                                    }

                                    ControlCenterGlyph {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: modelData.connected
                                        name: "check"
                                        size: 12
                                        strokeWidth: 2.3
                                        color: root.accentColor
                                    }
                                }

                                MouseArea {
                                    id: btItemArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.connected) {
                                            modelData.disconnect()
                                        } else {
                                            modelData.connect()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: root.btNearbyDevices.length > 0
                            leftPadding: 8
                            topPadding: 6
                            bottomPadding: 2
                            text: "Nearby"
                            font.family: root.uiFont.family
                            font.pixelSize: 10
                            font.bold: true
                            color: root.textSecondary
                        }

                        Repeater {
                            model: root.btNearbyDevices

                            Rectangle {
                                required property var modelData
                                width: btListCol.width
                                height: 34
                                radius: 8
                                color: btNearArea.containsMouse ? root.hoverOverlay : "transparent"

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 12
                                        color: root.chipIdleBg

                                        ControlCenterGlyph {
                                            anchors.centerIn: parent
                                            name: "bluetooth"
                                            size: 13
                                            color: root.textPrimary
                                        }
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 42
                                        text: modelData.pairing ? modelData.name + " (pairing…)" : modelData.name
                                        elide: Text.ElideRight
                                        font.family: root.uiFont.family
                                        font.pixelSize: 12
                                        color: root.textPrimary
                                    }
                                }

                                MouseArea {
                                    id: btNearArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: !modelData.pairing
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        root.pairingBtDevice = modelData
                                        modelData.pair()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            SubPageFooter {
                label: "Bluetooth Settings…"
                onClicked: {
                    root.panel?.closeMenu()
                    Quickshell.execDetached(["mavernix-settings", "bluetooth"])
                }
            }
        }

        // =====================================================================
        // SOUND OUTPUT SUB-VIEW
        // =====================================================================
        Column {
            id: soundPage
            visible: root.activePage === "sound"
            width: root.cardWidth
            spacing: 8

            SubPageHeader {
                title: "Sound"
            }

            Card {
                width: root.cardWidth
                height: 44

                PillSlider {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    glyph: root.speakerGlyph
                    value: root.soundMuted ? 0 : root.soundVolume
                    enabledSlider: root.hasSoundSlider
                    onMoved: v => root.setSoundVolume(v)
                }
            }

            Text {
                leftPadding: 8
                text: "Output"
                font.family: root.uiFont.family
                font.pixelSize: 11
                font.bold: true
                color: root.textSecondary
            }

            Card {
                width: root.cardWidth
                height: Math.min(180, Math.max(46, sinkListCol.implicitHeight + 12))

                Text {
                    visible: root.outputSinks.length === 0
                    anchors.centerIn: parent
                    text: "No output devices"
                    font.family: root.uiFont.family
                    font.pixelSize: 12
                    color: root.textSecondary
                }

                Flickable {
                    visible: root.outputSinks.length > 0
                    anchors.fill: parent
                    anchors.margins: 6
                    contentHeight: sinkListCol.implicitHeight
                    clip: true

                    Column {
                        id: sinkListCol
                        width: parent.width
                        spacing: 2

                        Repeater {
                            model: root.outputSinks

                            Rectangle {
                                required property var modelData
                                readonly property bool isDefault: modelData === root.defaultSink
                                width: sinkListCol.width
                                height: 34
                                radius: 8
                                color: sinkItemArea.containsMouse ? root.hoverOverlay : "transparent"

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 12
                                        color: isDefault ? root.accentColor : root.chipIdleBg

                                        ControlCenterGlyph {
                                            anchors.centerIn: parent
                                            name: "speaker-high"
                                            size: 13
                                            color: isDefault ? "#ffffff" : root.textPrimary
                                        }
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 56
                                        text: root.sinkName(modelData)
                                        elide: Text.ElideRight
                                        font.family: root.uiFont.family
                                        font.pixelSize: 12
                                        font.bold: isDefault
                                        color: root.textPrimary
                                    }

                                    ControlCenterGlyph {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: isDefault
                                        name: "check"
                                        size: 12
                                        strokeWidth: 2.3
                                        color: root.accentColor
                                    }
                                }

                                MouseArea {
                                    id: sinkItemArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Pipewire.preferredDefaultAudioSink = modelData
                                }
                            }
                        }
                    }
                }
            }

            Text {
                leftPadding: 8
                text: "Input"
                font.family: root.uiFont.family
                font.pixelSize: 11
                font.bold: true
                color: root.textSecondary
            }

            Card {
                width: root.cardWidth
                height: Math.min(130, Math.max(46, srcListCol.implicitHeight + 12))

                Text {
                    visible: root.inputSources.length === 0
                    anchors.centerIn: parent
                    text: "No input devices"
                    font.family: root.uiFont.family
                    font.pixelSize: 12
                    color: root.textSecondary
                }

                Flickable {
                    visible: root.inputSources.length > 0
                    anchors.fill: parent
                    anchors.margins: 6
                    contentHeight: srcListCol.implicitHeight
                    clip: true

                    Column {
                        id: srcListCol
                        width: parent.width
                        spacing: 2

                        Repeater {
                            model: root.inputSources

                            Rectangle {
                                required property var modelData
                                readonly property bool isDefault: modelData === root.defaultSource
                                width: srcListCol.width
                                height: 34
                                radius: 8
                                color: srcItemArea.containsMouse ? root.hoverOverlay : "transparent"

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 12
                                        color: isDefault ? root.accentColor : root.chipIdleBg

                                        ControlCenterGlyph {
                                            anchors.centerIn: parent
                                            name: "mic"
                                            size: 13
                                            color: isDefault ? "#ffffff" : root.textPrimary
                                        }
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 56
                                        text: root.sinkName(modelData)
                                        elide: Text.ElideRight
                                        font.family: root.uiFont.family
                                        font.pixelSize: 12
                                        font.bold: isDefault
                                        color: root.textPrimary
                                    }

                                    ControlCenterGlyph {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: isDefault
                                        name: "check"
                                        size: 12
                                        strokeWidth: 2.3
                                        color: root.accentColor
                                    }
                                }

                                MouseArea {
                                    id: srcItemArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Pipewire.preferredDefaultAudioSource = modelData
                                }
                            }
                        }
                    }
                }
            }

            SubPageFooter {
                label: "Sound Settings…"
                onClicked: {
                    root.panel?.closeMenu()
                    Quickshell.execDetached(["mavernix-settings", "sound"])
                }
            }
        }

        // =====================================================================
        // FOCUS SUB-VIEW
        // =====================================================================
        Column {
            id: focusPage
            visible: root.activePage === "focus"
            width: root.cardWidth
            spacing: 8

            SubPageHeader {
                title: "Focus"
                showToggle: true
                toggleChecked: root.dndActive
                onToggleClicked: root.setFocusProfile("")
            }

            Card {
                width: root.cardWidth
                height: focusCol.implicitHeight + 12

                Column {
                    id: focusCol
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 3

                    Repeater {
                        model: root.focusProfiles

                        Rectangle {
                            required property var modelData
                            readonly property bool isActive: root.activeFocusId === modelData.id
                            width: focusCol.width
                            height: 40
                            radius: 9
                            color: profileArea.containsMouse ? root.hoverOverlay : "transparent"

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 8
                                spacing: 9

                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 28
                                    height: 28
                                    radius: 14
                                    color: isActive ? modelData.color : root.chipIdleBg

                                    ControlCenterGlyph {
                                        anchors.centerIn: parent
                                        name: modelData.icon
                                        size: 14
                                        color: isActive ? "#ffffff" : root.textPrimary
                                    }
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 54

                                    Text {
                                        text: modelData.label
                                        font.family: root.uiFont.family
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: root.textPrimary
                                    }
                                    Text {
                                        text: isActive ? "On — silencing notifications" : "Off"
                                        font.family: root.uiFont.family
                                        font.pixelSize: 10
                                        color: root.textSecondary
                                    }
                                }

                                ControlCenterGlyph {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: isActive
                                    name: "check"
                                    size: 12
                                    strokeWidth: 2.3
                                    color: modelData.color
                                }
                            }

                            MouseArea {
                                id: profileArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.setFocusProfile(modelData.id)
                            }
                        }
                    }

                    Rectangle {
                        width: focusCol.width
                        height: 32
                        radius: 8
                        color: notifOpenRow.containsMouse ? root.hoverOverlay : "transparent"

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            ControlCenterGlyph {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "bell"
                                size: 14
                                strokeWidth: 1.8
                                color: root.textPrimary
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Show Notification Center"
                                font.family: root.uiFont.family
                                font.pixelSize: 12
                                color: root.textPrimary
                            }
                        }

                        MouseArea {
                            id: notifOpenRow
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.panel?.closeMenu()
                                root.panel?.shell?.run("notification_list")
                            }
                        }
                    }
                }
            }

            SubPageFooter {
                label: "Notifications Settings…"
                onClicked: {
                    root.panel?.closeMenu()
                    Quickshell.execDetached(["mavernix-settings", "notifications"])
                }
            }
        }

        // =====================================================================
        // CUSTOMIZE CONTROL CENTER SUB-VIEW
        // =====================================================================
        Column {
            id: customizePage
            visible: root.activePage === "customize"
            width: root.cardWidth
            spacing: 8

            SubPageHeader {
                title: "Edit Controls"
            }

            Card {
                width: root.cardWidth
                height: custCol.implicitHeight + 12

                Column {
                    id: custCol
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 2

                    Repeater {
                        model: [
                            { id: "stage_manager", label: "Stage Manager" },
                            { id: "display", label: "Display Brightness" },
                            { id: "keyboard_brightness", label: "Keyboard Brightness" },
                            { id: "sound", label: "Sound" },
                            { id: "now_playing", label: "Now Playing" },
                            { id: "quick_pills", label: "Bottom Quick Pills" }
                        ]

                        Rectangle {
                            required property var modelData
                            readonly property bool shown: root.isModuleShown(modelData.id)
                            width: custCol.width
                            height: 34
                            radius: 8
                            color: custModArea.containsMouse ? root.hoverOverlay : "transparent"

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8

                                ControlCenterGlyph {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: shown ? "eye" : "eye-off"
                                    size: 14
                                    color: shown ? root.accentColor : root.textSecondary
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 30
                                    text: modelData.label
                                    font.family: root.uiFont.family
                                    font.pixelSize: 12
                                    color: shown ? root.textPrimary : root.textSecondary
                                }
                            }

                            MouseArea {
                                id: custModArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.toggleModuleShown(modelData.id)
                            }
                        }
                    }
                }
            }

            SubPageFooter {
                label: "Menu Bar Settings…"
                onClicked: {
                    root.panel?.closeMenu()
                    Quickshell.execDetached(["mavernix-settings", "dock"])
                }
            }
        }

        // =====================================================================
        // NETWORK (ETHERNET) SUB-VIEW
        // =====================================================================
        Column {
            id: networkPage
            visible: root.activePage === "network"
            width: root.cardWidth
            spacing: 8

            SubPageHeader {
                title: "Network"
            }

            Card {
                width: root.cardWidth
                height: Math.min(212, Math.max(46, netListCol.implicitHeight + 12))

                Text {
                    visible: root.wiredDevices.length === 0
                    anchors.centerIn: parent
                    text: "No Ethernet adapters found"
                    font.family: root.uiFont.family
                    font.pixelSize: 12
                    color: root.textSecondary
                }

                Flickable {
                    visible: root.wiredDevices.length > 0
                    anchors.fill: parent
                    anchors.margins: 6
                    contentHeight: netListCol.implicitHeight
                    clip: true

                    Column {
                        id: netListCol
                        width: parent.width
                        spacing: 2

                        Repeater {
                            model: root.wiredDevices

                            Rectangle {
                                required property var modelData
                                width: netListCol.width
                                height: 40
                                radius: 8
                                color: wiredItemArea.containsMouse ? root.hoverOverlay : "transparent"

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 12
                                        color: modelData.connected ? root.accentColor : root.chipIdleBg

                                        ControlCenterGlyph {
                                            anchors.centerIn: parent
                                            name: "ethernet"
                                            size: 13
                                            color: modelData.connected ? "#ffffff" : root.textPrimary
                                        }
                                    }

                                    Column {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 54

                                        Text {
                                            width: parent.width
                                            text: modelData.name
                                            elide: Text.ElideRight
                                            font.family: root.uiFont.family
                                            font.pixelSize: 12
                                            font.bold: modelData.connected
                                            color: root.textPrimary
                                        }
                                        Text {
                                            text: modelData.connected ? "Connected" : "Not Connected"
                                            font.family: root.uiFont.family
                                            font.pixelSize: 10
                                            color: root.textSecondary
                                        }
                                    }

                                    ControlCenterGlyph {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: modelData.connected
                                        name: "check"
                                        size: 12
                                        strokeWidth: 2.3
                                        color: root.accentColor
                                    }
                                }

                                MouseArea {
                                    id: wiredItemArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.panel?.closeMenu()
                                        Quickshell.execDetached(["mavernix-settings", "network"])
                                    }
                                }
                            }
                        }
                    }
                }
            }

            SubPageFooter {
                label: "Network Settings…"
                onClicked: {
                    root.panel?.closeMenu()
                    Quickshell.execDetached(["mavernix-settings", "network"])
                }
            }
        }
    }
}
