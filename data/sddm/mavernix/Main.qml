// Mavernix macOS-inspired SDDM login screen (Qt 6).
// Reads live-synced wallpaper, avatar, era, dark mode, accent colour, font,
// and clock format from theme.conf.user (/var/lib/mavernix-greeter/theme.conf.user).

import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import SddmComponents 2.0

Rectangle {
    id: root

    width: 1920
    height: 1080
    color: root.bgColor

    // --- Synced configuration with safe defaults ---
    readonly property string wallpaperPath: String(config.wallpaper || "")
    readonly property color bgColor: config.bgColor ? String(config.bgColor) : "#1b2638"
    readonly property string facePath: String(config.face || "")
    readonly property bool isModern: String(config.era || "modern") === "modern"
    readonly property bool isDark: String(config.dark) !== "false"
    readonly property color accentColor: config.accent ? String(config.accent) : "#007aff"
    readonly property string uiFontFamily: String(config.font || "Sans")
    readonly property string statusClockFormat: String(config.clockFormat || "ddd d MMM h:mm AP")

    // --- Active user & session selection ---
    property int userIndex: (userModel && userModel.lastIndex >= 0) ? userModel.lastIndex : 0
    property int sessionIndex: (sessionModel && sessionModel.lastIndex >= 0) ? sessionModel.lastIndex : 0
    property bool sessionMenuOpen: false
    property bool authenticating: false
    property string statusMessage: ""
    property bool statusIsError: false
    property date currentTime: new Date()
    property bool capsLockOn: (typeof keyboard !== "undefined" && keyboard !== null) ? Boolean(keyboard.capsLock) : false

    readonly property var primaryGeometry: {
        if (typeof screenModel !== "undefined" && screenModel !== null && screenModel.primary >= 0) {
            return screenModel.geometry(screenModel.primary)
        }
        return Qt.rect(0, 0, root.width, root.height)
    }

    function modelValue(model, index, roleName, fallback) {
        if (!model || index < 0 || index >= model.count) {
            return fallback
        }
        const val = model.data(model.index(index, 0), roleName)
        return (val !== undefined && val !== null) ? val : fallback
    }

    // Read role values via an off-screen helper list to stay compatible across
    // SDDM Qt 6 QAbstractListModel role bindings.
    readonly property int userCount: (typeof userModel !== "undefined" && userModel !== null) ? userModel.count : 0
    readonly property int sessionCount: (typeof sessionModel !== "undefined" && sessionModel !== null) ? sessionModel.count : 0

    property string selectedUserName: ""
    property string selectedUserRealName: ""
    property string selectedUserIcon: ""
    property string selectedSessionName: ""

    readonly property string effectiveAvatarUrl: {
        if (root.facePath !== "" && (root.userCount <= 1 || root.userIndex === Math.max(0, userModel.lastIndex))) {
            return "file://" + root.facePath
        }
        if (root.selectedUserIcon !== "") {
            return root.selectedUserIcon.startsWith("file://")
                ? root.selectedUserIcon
                : ("file://" + root.selectedUserIcon)
        }
        return ""
    }

    readonly property string displayName: root.selectedUserRealName !== ""
        ? root.selectedUserRealName
        : (root.selectedUserName !== "" ? root.selectedUserName : "User")

    readonly property string initialLetter: displayName.length > 0 ? displayName.charAt(0).toUpperCase() : "U"

    // Sync selected metadata from hidden model repeaters.
    Item {
        visible: false
        Repeater {
            id: userProbe
            model: userModel
            Item {
                required property int index
                required property string name
                required property string realName
                required property string icon
                onIndexChanged: syncUser()
                onNameChanged: syncUser()
                onRealNameChanged: syncUser()
                onIconChanged: syncUser()
                function syncUser() {
                    if (index === root.userIndex) {
                        root.selectedUserName = name
                        root.selectedUserRealName = realName
                        root.selectedUserIcon = icon
                    }
                }
                Component.onCompleted: syncUser()
            }
        }
        Repeater {
            id: sessionProbe
            model: sessionModel
            Item {
                required property int index
                required property string name
                onIndexChanged: syncSession()
                onNameChanged: syncSession()
                function syncSession() {
                    if (index === root.sessionIndex) {
                        root.selectedSessionName = name
                    }
                }
                Component.onCompleted: syncSession()
            }
        }
    }

    onUserIndexChanged: {
        for (let i = 0; i < userProbe.count; i++) {
            const it = userProbe.itemAt(i)
            if (it && it.index === root.userIndex) {
                root.selectedUserName = it.name
                root.selectedUserRealName = it.realName
                root.selectedUserIcon = it.icon
                break
            }
        }
    }

    onSessionIndexChanged: {
        for (let i = 0; i < sessionProbe.count; i++) {
            const it = sessionProbe.itemAt(i)
            if (it && it.index === root.sessionIndex) {
                root.selectedSessionName = it.name
                break
            }
        }
    }

    // --- Live Clock ---
    Timer {
        interval: 1000
        running: true
        repeat: true
        onTriggered: {
            root.currentTime = new Date()
            if (typeof keyboard !== "undefined" && keyboard !== null) {
                root.capsLockOn = Boolean(keyboard.capsLock)
            }
        }
    }

    // Suppress Qt virtual keyboard popups on desktop logins when SDDM enables qtvirtualkeyboard.
    Connections {
        target: Qt.inputMethod
        function onVisibleChanged() {
            if (Qt.inputMethod.visible) {
                Qt.inputMethod.hide()
            }
        }
    }

    // --- SDDM Login Signals (including PAM / Howdy face-auth messages) ---
    Connections {
        target: sddm

        function onInformationMessage(message) {
            root.statusIsError = false
            root.statusMessage = message
        }

        function onLoginFailed() {
            root.authenticating = false
            passwordInput.text = ""
            root.statusIsError = true
            if (root.statusMessage === "") {
                root.statusMessage = "Incorrect password"
            }
            shakeAnim.restart()
            passwordInput.forceActiveFocus()
        }

        function onLoginSucceeded() {
            root.authenticating = false
            passwordInput.text = ""
            root.statusIsError = false
            root.statusMessage = ""
        }
    }

    function attemptLogin() {
        const user = root.selectedUserName
            || ((typeof userModel !== "undefined" && userModel !== null && userModel.lastUser) ? userModel.lastUser : "")
        if (root.authenticating || user === "") {
            return
        }
        root.sessionMenuOpen = false
        root.authenticating = true
        root.statusIsError = false
        root.statusMessage = ""
        const pw = passwordInput.text
        passwordInput.text = ""
        sddm.login(user, pw, root.sessionIndex)
    }

    // --- Reusable Vector Icon Component (24x24 grid) ---
    component VectorIcon: Item {
        id: iconRoot
        property string strokePath: ""
        property string fillPath: ""
        property real size: 16
        property color color: "#ffffff"
        property real strokeWidth: 2

        width: size
        height: size

        Shape {
            width: 24
            height: 24
            transformOrigin: Item.TopLeft
            scale: iconRoot.size / 24
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                fillColor: "transparent"
                strokeColor: iconRoot.strokePath !== "" ? iconRoot.color : "transparent"
                strokeWidth: iconRoot.strokeWidth
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: iconRoot.strokePath }
            }

            ShapePath {
                fillColor: iconRoot.fillPath !== "" ? iconRoot.color : "transparent"
                strokeColor: "transparent"
                PathSvg { path: iconRoot.fillPath }
            }
        }
    }

    // --- Background Wallpaper (multi-monitor aware with test-mode fallback) ---
    component WallpaperSurface: Item {
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.lighter(root.bgColor, 1.18) }
                GradientStop { position: 1.0; color: Qt.darker(root.bgColor, 1.45) }
            }
        }

        Image {
            anchors.fill: parent
            visible: root.wallpaperPath !== ""
            source: root.wallpaperPath !== "" ? ("file://" + root.wallpaperPath) : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: false
            cache: false
        }

        // Subtle scrim so white clock/name stay crisp on bright wallpapers.
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, root.isModern ? 0.24 : 0.28) }
                GradientStop { position: 0.45; color: Qt.rgba(0, 0, 0, root.isModern ? 0.10 : 0.18) }
                GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, root.isModern ? 0.34 : 0.36) }
            }
        }
    }

    WallpaperSurface {
        anchors.fill: parent
        visible: (typeof screenModel === "undefined" || screenModel === null || screenModel.count === 0)
    }

    Repeater {
        model: screenModel
        WallpaperSurface {
            required property var geometry
            x: geometry.x
            y: geometry.y
            width: geometry.width
            height: geometry.height
        }
    }

    // --- Primary Screen UI Container ---
    Item {
        id: stage
        x: root.primaryGeometry.x
        y: root.primaryGeometry.y
        width: root.primaryGeometry.width > 0 ? root.primaryGeometry.width : root.width
        height: root.primaryGeometry.height > 0 ? root.primaryGeometry.height : root.height

        // Dismiss session dropdown when clicking outside.
        MouseArea {
            anchors.fill: parent
            onClicked: root.sessionMenuOpen = false
        }

        // --- Top Subtle Status Bar ---
        Row {
            id: topBar
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 10
            anchors.rightMargin: 16
            spacing: 8

            // Keyboard layout pill (only when multiple layouts exist)
            Rectangle {
                visible: (typeof keyboard !== "undefined" && keyboard !== null && keyboard.layouts && keyboard.layouts.length > 1)
                height: 24
                width: kbLabel.implicitWidth + 18
                radius: 12
                color: kbArea.containsMouse ? Qt.rgba(1, 1, 1, 0.28) : Qt.rgba(0, 0, 0, 0.26)
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.20)

                Text {
                    id: kbLabel
                    anchors.centerIn: parent
                    text: (typeof keyboard !== "undefined" && keyboard !== null && keyboard.layouts && keyboard.currentLayout >= 0 && keyboard.currentLayout < keyboard.layouts.length)
                        ? keyboard.layouts[keyboard.currentLayout].shortName.toUpperCase()
                        : "US"
                    font.family: root.uiFontFamily
                    font.pixelSize: 11
                    font.bold: true
                    color: "#ffffff"
                }

                MouseArea {
                    id: kbArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (keyboard && keyboard.layouts && keyboard.layouts.length > 1) {
                            keyboard.currentLayout = (keyboard.currentLayout + 1) % keyboard.layouts.length
                        }
                    }
                }
            }

            // Session selector pill
            Rectangle {
                id: sessionPill
                visible: root.sessionCount > 0
                height: 24
                width: Math.min(200, sessionLabel.implicitWidth + 32)
                radius: 12
                color: sessionArea.containsMouse || root.sessionMenuOpen
                    ? Qt.rgba(1, 1, 1, 0.28) : Qt.rgba(0, 0, 0, 0.26)
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.20)

                Row {
                    anchors.centerIn: parent
                    spacing: 5

                    Text {
                        id: sessionLabel
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.selectedSessionName !== "" ? root.selectedSessionName : "Session"
                        elide: Text.ElideRight
                        font.family: root.uiFontFamily
                        font.pixelSize: 11
                        font.bold: true
                        color: "#ffffff"
                    }

                    VectorIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 10
                        strokeWidth: 2
                        color: "#e6ffffff"
                        strokePath: "M 5 9 L 12 16 L 19 9"
                    }
                }

                MouseArea {
                    id: sessionArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.sessionMenuOpen = !root.sessionMenuOpen
                }
            }

            // Classic-era top-right clock
            Text {
                visible: !root.isModern
                anchors.verticalCenter: parent.verticalCenter
                text: Qt.formatDateTime(root.currentTime, root.statusClockFormat)
                font.family: root.uiFontFamily
                font.pixelSize: 13
                font.bold: true
                color: "#f2ffffff"
            }
        }

        // Session dropdown menu
        Rectangle {
            id: sessionDropdown
            visible: root.sessionMenuOpen
            anchors.top: topBar.bottom
            anchors.right: topBar.right
            anchors.topMargin: 6
            width: 210
            height: sessionListCol.implicitHeight + 10
            radius: 12
            z: 20
            color: root.isDark ? Qt.rgba(0.14, 0.15, 0.18, 0.90) : Qt.rgba(0.95, 0.96, 0.98, 0.92)
            border.width: 1
            border.color: root.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.14)

            Column {
                id: sessionListCol
                anchors.fill: parent
                anchors.margins: 5
                spacing: 2

                Repeater {
                    model: sessionModel
                    Rectangle {
                        required property int index
                        required property string name
                        readonly property bool selected: index === root.sessionIndex
                        width: sessionListCol.width
                        height: 28
                        radius: 7
                        color: selected
                            ? root.accentColor
                            : (sessRowArea.containsMouse ? (root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent")

                        Text {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: name
                            elide: Text.ElideRight
                            font.family: root.uiFontFamily
                            font.pixelSize: 12
                            font.bold: selected
                            color: selected ? "#ffffff" : (root.isDark ? "#f2f2f4" : "#1d1d1f")
                        }

                        MouseArea {
                            id: sessRowArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.sessionIndex = index
                                root.sessionMenuOpen = false
                                passwordInput.forceActiveFocus()
                            }
                        }
                    }
                }
            }
        }

        // --- Modern Era Giant Top Clock (Big Sur–Sequoia) ---
        Column {
            visible: root.isModern
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.round(stage.height * 0.11)
            spacing: 2

            Text {
                id: dateText
                anchors.horizontalCenter: parent.horizontalCenter
                text: Qt.formatDateTime(root.currentTime, "dddd, MMMM d")
                font.family: root.uiFontFamily
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: "#ebffffff"

                layer.enabled: true
                layer.effect: MultiEffect {
                    shadowEnabled: true
                    shadowColor: Qt.rgba(0, 0, 0, 0.45)
                    shadowBlur: 0.6
                    shadowVerticalOffset: 2
                }
            }

            Text {
                id: bigClockText
                anchors.horizontalCenter: parent.horizontalCenter
                text: Qt.formatDateTime(root.currentTime, root.statusClockFormat.indexOf("AP") >= 0 ? "h:mm" : "HH:mm")
                font.family: root.uiFontFamily
                font.pixelSize: 96
                font.weight: Font.Bold
                color: "#f2ffffff"

                layer.enabled: true
                layer.effect: MultiEffect {
                    shadowEnabled: true
                    shadowColor: Qt.rgba(0, 0, 0, 0.42)
                    shadowBlur: 0.8
                    shadowVerticalOffset: 4
                }
            }
        }

        // --- Login Credentials Stack (bottom in Modern, centered in Classic) ---
        Column {
            id: loginStack
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.isModern ? Math.round(stage.height * 0.60) : Math.round(stage.height * 0.34)
            spacing: root.isModern ? 10 : 12

            // Circular Avatar
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: root.isModern ? 72 : 96
                height: width

                // Subtle frosted ring behind avatar
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -2
                    radius: width / 2
                    color: Qt.rgba(1, 1, 1, 0.16)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.32)
                }

                Image {
                    id: avatarImg
                    visible: false
                    anchors.fill: parent
                    source: root.effectiveAvatarUrl
                    sourceSize: Qt.size(width * 2, height * 2)
                    fillMode: Image.PreserveAspectCrop
                    cache: false
                }

                Rectangle {
                    id: avatarMask
                    visible: false
                    layer.enabled: true
                    anchors.fill: parent
                    radius: width / 2
                }

                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    visible: avatarImg.status !== Image.Ready
                    color: Qt.rgba(1, 1, 1, 0.24)

                    Text {
                        anchors.centerIn: parent
                        text: root.initialLetter
                        font.family: root.uiFontFamily
                        font.pixelSize: root.isModern ? 28 : 38
                        font.bold: true
                        color: "#ffffff"
                    }
                }

                MultiEffect {
                    anchors.fill: parent
                    visible: avatarImg.status === Image.Ready
                    source: avatarImg
                    maskEnabled: true
                    maskSource: avatarMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }
            }

            // Full Name
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.displayName
                font.family: root.uiFontFamily
                font.pixelSize: root.isModern ? 18 : 22
                font.weight: Font.DemiBold
                color: "#ffffff"

                layer.enabled: true
                layer.effect: MultiEffect {
                    shadowEnabled: true
                    shadowColor: Qt.rgba(0, 0, 0, 0.50)
                    shadowBlur: 0.6
                    shadowVerticalOffset: 1
                }
            }

            // Frosted Password Pill with shake on failure
            Item {
                id: passwordWrap
                anchors.horizontalCenter: parent.horizontalCenter
                width: root.isModern ? 228 : 240
                height: 34

                property real shakeOffset: 0

                SequentialAnimation {
                    id: shakeAnim
                    NumberAnimation { target: passwordWrap; property: "shakeOffset"; to: -10; duration: 45 }
                    NumberAnimation { target: passwordWrap; property: "shakeOffset"; to: 10; duration: 55 }
                    NumberAnimation { target: passwordWrap; property: "shakeOffset"; to: -7; duration: 50 }
                    NumberAnimation { target: passwordWrap; property: "shakeOffset"; to: 7; duration: 50 }
                    NumberAnimation { target: passwordWrap; property: "shakeOffset"; to: -3; duration: 45 }
                    NumberAnimation { target: passwordWrap; property: "shakeOffset"; to: 0; duration: 45 }
                }

                Rectangle {
                    id: passwordPill
                    x: passwordWrap.shakeOffset
                    width: parent.width
                    height: parent.height
                    radius: height / 2
                    color: Qt.rgba(1, 1, 1, 0.24)
                    border.width: 1
                    border.color: passwordInput.activeFocus
                        ? Qt.rgba(1, 1, 1, 0.55)
                        : Qt.rgba(1, 1, 1, 0.28)

                    TextInput {
                        id: passwordInput
                        anchors.left: parent.left
                        anchors.right: submitBtn.left
                        anchors.leftMargin: 14
                        anchors.rightMargin: root.capsLockOn ? 24 : 6
                        anchors.verticalCenter: parent.verticalCenter
                        echoMode: TextInput.Password
                        passwordCharacter: "\u25cf"
                        inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                        font.family: root.uiFontFamily
                        font.pixelSize: 13
                        color: "#ffffff"
                        clip: true
                        enabled: !root.authenticating
                        focus: true
                        selectByMouse: true
                        onActiveFocusChanged: {
                            if (activeFocus) {
                                Qt.inputMethod.hide()
                            }
                        }

                        Keys.onReturnPressed: root.attemptLogin()
                        Keys.onEnterPressed: root.attemptLogin()
                        Keys.onEscapePressed: {
                            if (root.sessionMenuOpen) {
                                root.sessionMenuOpen = false
                            } else {
                                text = ""
                            }
                        }
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_CapsLock) {
                                root.capsLockOn = !root.capsLockOn
                            }
                        }
                    }

                    Text {
                        visible: passwordInput.text.length === 0
                        anchors.left: passwordInput.left
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Enter Password"
                        font.family: root.uiFontFamily
                        font.pixelSize: 13
                        color: Qt.rgba(1, 1, 1, 0.68)
                    }

                    // Caps Lock badge
                    Rectangle {
                        visible: root.capsLockOn
                        anchors.right: submitBtn.left
                        anchors.rightMargin: 5
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18
                        height: 18
                        radius: 4
                        color: Qt.rgba(1, 1, 1, 0.25)

                        Text {
                            anchors.centerIn: parent
                            text: "\u21ea"
                            font.pixelSize: 11
                            font.bold: true
                            color: "#ffffff"
                        }
                    }

                    // Submit arrow button
                    Rectangle {
                        id: submitBtn
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26
                        height: 26
                        radius: 13
                        color: root.authenticating
                            ? Qt.rgba(1, 1, 1, 0.14)
                            : (passwordInput.text.length > 0
                               ? (submitArea.containsMouse ? Qt.lighter(root.accentColor, 1.15) : root.accentColor)
                               : (submitArea.containsMouse ? Qt.rgba(1, 1, 1, 0.30) : Qt.rgba(1, 1, 1, 0.18)))

                        VectorIcon {
                            anchors.centerIn: parent
                            size: 13
                            strokeWidth: 2
                            color: "#ffffff"
                            strokePath: "M 5 12 L 19 12 M 13 6 L 19 12 L 13 18"
                        }

                        MouseArea {
                            id: submitArea
                            anchors.fill: parent
                            enabled: !root.authenticating
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.attemptLogin()
                        }
                    }
                }
            }

            // PAM / Howdy face-recognition message
            Text {
                textFormat: Text.PlainText
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.statusMessage !== "" || root.authenticating
                width: Math.min(360, stage.width - 48)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.statusMessage !== "" ? root.statusMessage : "Authenticating…"
                font.family: root.uiFontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
                color: root.statusIsError ? "#ff9b95" : "#e8f0ff"
            }

            // Multi-user switcher pills (only if more than one user)
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.userCount > 1
                spacing: 8

                Repeater {
                    model: userModel
                    Rectangle {
                        required property int index
                        required property string name
                        required property string realName
                        readonly property bool selected: index === root.userIndex
                        height: 26
                        width: pillUserLabel.implicitWidth + 20
                        radius: 13
                        color: selected ? Qt.rgba(1, 1, 1, 0.32) : Qt.rgba(0, 0, 0, 0.25)
                        border.width: 1
                        border.color: selected ? Qt.rgba(1, 1, 1, 0.55) : Qt.rgba(1, 1, 1, 0.18)

                        Text {
                            id: pillUserLabel
                            anchors.centerIn: parent
                            text: realName !== "" ? realName : name
                            font.family: root.uiFontFamily
                            font.pixelSize: 11
                            font.bold: selected
                            color: "#ffffff"
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.userIndex = index
                                passwordInput.forceActiveFocus()
                            }
                        }
                    }
                }
            }
        }

        // --- Bottom Power Controls ---
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 28
            spacing: 28

            // Sleep
            Column {
                visible: sddm.canSuspend
                spacing: 6

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 40
                    height: 40
                    radius: 20
                    color: sleepArea.containsMouse ? Qt.rgba(1, 1, 1, 0.30) : Qt.rgba(1, 1, 1, 0.16)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.26)

                    VectorIcon {
                        anchors.centerIn: parent
                        size: 18
                        color: "#ffffff"
                        fillPath: "M 18.6 14.7 A 7.6 7.6 0 0 1 9.3 5.4 A 7.6 7.6 0 1 0 18.6 14.7 Z"
                    }

                    MouseArea {
                        id: sleepArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: sddm.suspend()
                    }
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Sleep"
                    font.family: root.uiFontFamily
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    color: "#e6ffffff"
                }
            }

            // Restart
            Column {
                visible: sddm.canReboot
                spacing: 6

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 40
                    height: 40
                    radius: 20
                    color: rebootArea.containsMouse ? Qt.rgba(1, 1, 1, 0.30) : Qt.rgba(1, 1, 1, 0.16)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.26)

                    VectorIcon {
                        anchors.centerIn: parent
                        size: 18
                        strokeWidth: 2
                        color: "#ffffff"
                        strokePath: "M 19.2 12 A 7.2 7.2 0 1 1 17.0 6.8 M 17.2 3.8 L 17.2 7.2 L 13.8 7.2"
                    }

                    MouseArea {
                        id: rebootArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: sddm.reboot()
                    }
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Restart"
                    font.family: root.uiFontFamily
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    color: "#e6ffffff"
                }
            }

            // Shut Down
            Column {
                visible: sddm.canPowerOff
                spacing: 6

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 40
                    height: 40
                    radius: 20
                    color: powerArea.containsMouse ? Qt.rgba(1, 1, 1, 0.30) : Qt.rgba(1, 1, 1, 0.16)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.26)

                    VectorIcon {
                        anchors.centerIn: parent
                        size: 18
                        strokeWidth: 2
                        color: "#ffffff"
                        strokePath: "M 12 4.2 L 12 11.4 M 7.1 6.7 A 7.2 7.2 0 1 0 16.9 6.7"
                    }

                    MouseArea {
                        id: powerArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: sddm.powerOff()
                    }
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Shut Down"
                    font.family: root.uiFontFamily
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    color: "#e6ffffff"
                }
            }
        }
    }

    Component.onCompleted: {
        Qt.inputMethod.hide()
        passwordInput.forceActiveFocus()
    }
}
