// macOS Cmd+Shift+5 Screenshot & Recording utility.
// Themeable via [screenshot_toolbar]; degrades gracefully if wf-recorder is absent.

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import "ThemeValues.js" as ThemeValues

Scope {
    id: shot

    property var screen: null
    required property var settings
    property var choices: null
    property var sounds: null
    property var screenFlash: null
    property var activeWindow: null

    readonly property var looks: settings.theme?.screenshot_toolbar ?? ({})
    readonly property var uiFont: settings.theme?.fonts?.menu ?? ({ family: "Sans", size: 12 })
    readonly property color bgColor: ThemeValues.color((looks.background ?? ({})).color ?? "#242426e6")
    readonly property real bgRadius: (looks.background ?? ({})).radius ?? 14
    readonly property color fgColor: ThemeValues.color(looks.text_color ?? "#ffffff")
    readonly property color activeBg: ThemeValues.color((looks.active_background ?? ({})).color ?? "#ffffff2e")
    readonly property color hoverBg: ThemeValues.color((looks.button_hover ?? ({})).color ?? "#ffffff1a")
    readonly property color borderCol: ThemeValues.color((looks.background?.border ?? ({})).color ?? "#ffffff26")
    readonly property color accentCol: ThemeValues.color(looks.accent_color ?? "#0a84ff")

    property bool open: false
    property bool optionsOpen: false
    property string mode: "full" // "full", "window", "selection", "record_full", "record_selection"
    property bool hasRecorder: false
    property bool recording: false
    property string statusNote: ""
    property int countdownLeft: 0
    property string pendingMode: ""
    property string thumbnailPath: ""
    property bool showThumbnailWindow: false

    readonly property string saveFolder: choices?.value("screenshot", "save_folder")
        ?? settings.config.screenshot?.save_folder ?? "~/Desktop"
    readonly property int delaySeconds: choices?.value("screenshot", "delay_seconds")
        ?? settings.config.screenshot?.delay_seconds ?? 0
    readonly property bool showThumbnail: choices?.value("screenshot", "show_thumbnail")
        ?? settings.config.screenshot?.show_thumbnail ?? true
    readonly property bool copyToClipboard: choices?.value("screenshot", "copy_to_clipboard")
        ?? settings.config.screenshot?.copy_to_clipboard ?? true
    readonly property bool includeCursor: choices?.value("screenshot", "include_cursor")
        ?? settings.config.screenshot?.include_cursor ?? false

    function expandHome(path) {
        const home = Quickshell.env("HOME")
        if (path === "~") return home
        if (path.startsWith("~/")) return home + path.slice(1)
        return path
    }

    function timestampName(prefix, ext) {
        const d = new Date()
        const pad = n => String(n).padStart(2, "0")
        return prefix + " " + d.getFullYear() + "-" + pad(d.getMonth() + 1) + "-" + pad(d.getDate())
            + " at " + pad(d.getHours()) + "." + pad(d.getMinutes()) + "." + pad(d.getSeconds()) + ext
    }

    function shellQuote(str) {
        return "'" + String(str).replace(/'/g, "'\\''") + "'"
    }

    function openToolbar() {
        statusNote = ""
        optionsOpen = false
        recorderCheck.running = false
        recorderCheck.running = true
        activeWindow?.refreshWindowRects()
        open = true
    }

    function captureFullNow() {
        open = false
        optionsOpen = false
        runCapture("full")
    }

    function captureSelectionNow() {
        open = false
        optionsOpen = false
        runCapture("selection")
    }

    function startAction(selectedMode) {
        statusNote = ""
        if (selectedMode.startsWith("record_") && !hasRecorder) {
            statusNote = "Install wf-recorder to record screen"
            return
        }
        optionsOpen = false
        pendingMode = selectedMode
        open = false
        if (delaySeconds > 0 && !selectedMode.startsWith("record_")) {
            countdownLeft = delaySeconds
            countdownTimer.start()
        } else {
            hideThenRun.start()
        }
    }

    function cancelAll() {
        countdownTimer.stop()
        hideThenRun.stop()
        countdownLeft = 0
        pendingMode = ""
        optionsOpen = false
        open = false
    }

    function runCapture(capMode) {
        const destDir = saveFolder === "clipboard" ? "/tmp" : expandHome(saveFolder)
        const filePath = destDir + "/" + timestampName("Screenshot", ".png")
        const cursorFlag = includeCursor ? "-c " : ""
        const copyCmd = (copyToClipboard || saveFolder === "clipboard")
            ? (" && wl-copy --type image/png < " + shellQuote(filePath)) : ""

        let script = ""
        if (capMode === "full") {
            script = "mkdir -p " + shellQuote(destDir) + " && grim " + cursorFlag + shellQuote(filePath) + copyCmd
        } else if (capMode === "selection") {
            script = "mkdir -p " + shellQuote(destDir) + " && g=$(slurp) && [ -n \"$g\" ] && grim " + cursorFlag + "-g \"$g\" " + shellQuote(filePath) + copyCmd
        } else if (capMode === "window") {
            const rects = (activeWindow?.windowRects ?? []).join("\n")
            if (rects !== "") {
                script = "mkdir -p " + shellQuote(destDir) + " && g=$(printf '%s\\n' " + shellQuote(rects) + " | slurp -r) && [ -n \"$g\" ] && grim " + cursorFlag + "-g \"$g\" " + shellQuote(filePath) + copyCmd
            } else {
                script = "mkdir -p " + shellQuote(destDir) + " && g=$(slurp) && [ -n \"$g\" ] && grim " + cursorFlag + "-g \"$g\" " + shellQuote(filePath) + copyCmd
            }
        } else if (capMode === "record_full" || capMode === "record_selection") {
            const recPath = (saveFolder === "clipboard" ? expandHome("~/Desktop") : destDir)
                + "/" + timestampName("Screen Recording", ".mp4")
            recording = true
            recorderProc.command = capMode === "record_full"
                ? ["wf-recorder", "-f", recPath]
                : ["sh", "-c", "g=$(slurp) && [ -n \"$g\" ] && exec wf-recorder -g \"$g\" -f " + shellQuote(recPath)]
            recorderProc.running = true
            return
        }

        if (script !== "") {
            captureProc.targetPath = filePath
            captureProc.command = ["sh", "-c", script]
            captureProc.running = true
        }
    }

    function stopRecording() {
        if (recorderProc.running) {
            if (typeof recorderProc.signal === "function") {
                recorderProc.signal(2) // SIGINT finalizes MP4 container cleanly
            } else {
                recorderProc.running = false
            }
        }
        recording = false
    }

    Process {
        id: recorderCheck
        command: ["sh", "-c", "command -v wf-recorder"]
        onExited: code => {
            shot.hasRecorder = (code === 0)
        }
    }

    Process {
        id: captureProc
        property string targetPath: ""
        onExited: code => {
            if (code === 0 && targetPath !== "") {
                shot.sounds?.play("screen-capture")
                if (shot.choices?.value("screenshot", "flash") ?? false) {
                    shot.screenFlash?.flash()
                }
                if (shot.showThumbnail && shot.saveFolder !== "clipboard") {
                    shot.thumbnailPath = targetPath
                    shot.showThumbnailWindow = true
                    thumbTimer.restart()
                }
            }
        }
    }

    Process {
        id: recorderProc
        onExited: {
            shot.recording = false
        }
    }

    Timer {
        id: hideThenRun
        interval: 180
        onTriggered: {
            if (shot.pendingMode !== "") {
                const m = shot.pendingMode
                shot.pendingMode = ""
                shot.runCapture(m)
            }
        }
    }

    Timer {
        id: countdownTimer
        interval: 1000
        repeat: true
        onTriggered: {
            shot.countdownLeft -= 1
            if (shot.countdownLeft <= 0) {
                countdownTimer.stop()
                hideThenRun.start()
            }
        }
    }

    Timer {
        id: thumbTimer
        interval: 5500
        onTriggered: shot.showThumbnailWindow = false
    }

    // --- Main Floating Toolbar ---
    PanelWindow {
        id: barWindow
        screen: shot.screen
        visible: shot.open && barKeep.canShow
        KeepShown { id: barKeep; target: barWindow }

        anchors {
            bottom: true
            left: true
            right: true
        }
        implicitHeight: 280
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.namespace: "desktop-screenshot"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: shot.open ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
        color: "transparent"

        mask: Region {
            item: toolbarCard
            Region {
                item: shot.optionsOpen ? optionsCard : null
            }
        }

        Item {
            anchors.fill: parent
            focus: true
            Keys.onEscapePressed: shot.cancelAll()
            Keys.onReturnPressed: shot.startAction(shot.mode)
            Keys.onEnterPressed: shot.startAction(shot.mode)
        }

        // Options Popup
        Rectangle {
            id: optionsCard
            visible: shot.optionsOpen
            width: 248
            height: optCol.implicitHeight + 16
            anchors.bottom: toolbarCard.top
            anchors.bottomMargin: 10
            anchors.horizontalCenter: toolbarCard.horizontalCenter
            anchors.horizontalCenterOffset: 76
            radius: 12
            color: shot.bgColor
            border.width: 1
            border.color: shot.borderCol

            GlassRim {
                anchors.fill: parent
                settings: shot.settings
                choices: shot.choices
                radius: 12
            }

            Column {
                id: optCol
                anchors.fill: parent
                anchors.margins: 8
                spacing: 2

                component OptHeading: Text {
                    leftPadding: 8
                    topPadding: 4
                    bottomPadding: 2
                    font.family: shot.uiFont.family
                    font.pixelSize: 10
                    font.bold: true
                    color: Qt.rgba(shot.fgColor.r, shot.fgColor.g, shot.fgColor.b, 0.58)
                }
                component OptRow: Rectangle {
                    property string label: ""
                    property bool checked: false
                    signal clicked()
                    width: optCol.width
                    height: 24
                    radius: 6
                    color: oArea.containsMouse ? shot.hoverBg : "transparent"

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 22
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.label
                        font.family: shot.uiFont.family
                        font.pixelSize: 12
                        color: shot.fgColor
                    }
                    Text {
                        visible: parent.checked
                        anchors.left: parent.left
                        anchors.leftMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        text: "✓"
                        font.pixelSize: 11
                        color: shot.accentCol
                    }
                    MouseArea {
                        id: oArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: parent.clicked()
                    }
                }

                OptHeading { text: "SAVE TO" }
                OptRow {
                    label: "Desktop"
                    checked: shot.saveFolder === "~/Desktop"
                    onClicked: shot.choices?.set("screenshot", "save_folder", "~/Desktop")
                }
                OptRow {
                    label: "Pictures"
                    checked: shot.saveFolder === "~/Pictures"
                    onClicked: shot.choices?.set("screenshot", "save_folder", "~/Pictures")
                }
                OptRow {
                    label: "Clipboard Only"
                    checked: shot.saveFolder === "clipboard"
                    onClicked: shot.choices?.set("screenshot", "save_folder", "clipboard")
                }

                OptHeading { text: "TIMER" }
                OptRow {
                    label: "None"
                    checked: shot.delaySeconds === 0
                    onClicked: shot.choices?.set("screenshot", "delay_seconds", 0)
                }
                OptRow {
                    label: "5 Seconds"
                    checked: shot.delaySeconds === 5
                    onClicked: shot.choices?.set("screenshot", "delay_seconds", 5)
                }
                OptRow {
                    label: "10 Seconds"
                    checked: shot.delaySeconds === 10
                    onClicked: shot.choices?.set("screenshot", "delay_seconds", 10)
                }

                OptHeading { text: "OPTIONS" }
                OptRow {
                    label: "Show Floating Thumbnail"
                    checked: shot.showThumbnail
                    onClicked: shot.choices?.set("screenshot", "show_thumbnail", !shot.showThumbnail)
                }
                OptRow {
                    label: "Copy to Clipboard"
                    checked: shot.copyToClipboard
                    onClicked: shot.choices?.set("screenshot", "copy_to_clipboard", !shot.copyToClipboard)
                }
                OptRow {
                    label: "Show Mouse Pointer"
                    checked: shot.includeCursor
                    onClicked: shot.choices?.set("screenshot", "include_cursor", !shot.includeCursor)
                }
            }
        }

        // Toolbar Pill
        Rectangle {
            id: toolbarCard
            width: barRow.implicitWidth + 24
            height: 58
            anchors.bottom: parent.bottom
            anchors.bottomMargin: shot.looks.bottom_margin ?? 56
            anchors.horizontalCenter: parent.horizontalCenter
            radius: shot.bgRadius
            color: shot.bgColor
            border.width: 1
            border.color: shot.borderCol

            GlassRim {
                anchors.fill: parent
                settings: shot.settings
                choices: shot.choices
                radius: shot.bgRadius
            }

            Row {
                id: barRow
                anchors.centerIn: parent
                spacing: 6

                component ModeBtn: Rectangle {
                    property string modeId: ""
                    property string label: ""
                    property string glyph: ""
                    readonly property bool selected: shot.mode === modeId
                    width: 68
                    height: 44
                    radius: 8
                    color: selected ? shot.activeBg : (mArea.containsMouse ? shot.hoverBg : "transparent")
                    opacity: (modeId.startsWith("record_") && !shot.hasRecorder) ? 0.5 : 1.0

                    Column {
                        anchors.centerIn: parent
                        spacing: 2
                        ControlCenterGlyph {
                            anchors.horizontalCenter: parent.horizontalCenter
                            name: parent.parent.glyph
                            size: 16
                            color: shot.fgColor
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: parent.parent.label
                            font.family: shot.uiFont.family
                            font.pixelSize: 10
                            color: shot.fgColor
                        }
                    }
                    MouseArea {
                        id: mArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            shot.mode = modeId
                            if (modeId.startsWith("record_") && !shot.hasRecorder) {
                                shot.statusNote = "Install wf-recorder to record screen"
                            } else {
                                shot.statusNote = ""
                            }
                        }
                    }
                }

                // Close button
                Rectangle {
                    width: 24
                    height: 24
                    radius: 12
                    anchors.verticalCenter: parent.verticalCenter
                    color: closeArea.containsMouse ? shot.hoverBg : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        font.pixelSize: 16
                        color: shot.fgColor
                    }
                    MouseArea {
                        id: closeArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: shot.cancelAll()
                    }
                }

                ModeBtn { modeId: "full"; label: "Entire"; glyph: "displays" }
                ModeBtn { modeId: "window"; label: "Window"; glyph: "screenshot" }
                ModeBtn { modeId: "selection"; label: "Portion"; glyph: "edit" }

                Rectangle {
                    width: 1
                    height: 30
                    anchors.verticalCenter: parent.verticalCenter
                    color: shot.borderCol
                }

                ModeBtn { modeId: "record_full"; label: "Rec All"; glyph: "play" }
                ModeBtn { modeId: "record_selection"; label: "Rec Area"; glyph: "settings" }

                Rectangle {
                    width: 1
                    height: 30
                    anchors.verticalCenter: parent.verticalCenter
                    color: shot.borderCol
                }

                // Options button
                Rectangle {
                    width: 66
                    height: 34
                    radius: 8
                    anchors.verticalCenter: parent.verticalCenter
                    color: shot.optionsOpen ? shot.activeBg : (optArea.containsMouse ? shot.hoverBg : "transparent")
                    Text {
                        anchors.centerIn: parent
                        text: "Options ▾"
                        font.family: shot.uiFont.family
                        font.pixelSize: 12
                        color: shot.fgColor
                    }
                    MouseArea {
                        id: optArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: shot.optionsOpen = !shot.optionsOpen
                    }
                }

                // Capture / Record button
                Rectangle {
                    width: 78
                    height: 34
                    radius: 8
                    anchors.verticalCenter: parent.verticalCenter
                    color: shot.mode.startsWith("record_") ? "#ff453a" : shot.accentCol
                    Text {
                        anchors.centerIn: parent
                        text: shot.mode.startsWith("record_") ? "Record" : "Capture"
                        font.family: shot.uiFont.family
                        font.pixelSize: 12
                        font.bold: true
                        color: "#ffffff"
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: shot.startAction(shot.mode)
                    }
                }
            }
        }

        Text {
            visible: shot.statusNote !== ""
            anchors.bottom: toolbarCard.top
            anchors.bottomMargin: 8
            anchors.horizontalCenter: toolbarCard.horizontalCenter
            text: shot.statusNote
            font.family: shot.uiFont.family
            font.pixelSize: 11
            color: "#ffd60a"
        }
    }

    // --- Countdown Overlay ---
    PanelWindow {
        screen: shot.screen
        visible: shot.countdownLeft > 0
        anchors { top: true; bottom: true; left: true; right: true }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.namespace: "desktop-screenshot"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive
        color: "transparent"

        Item {
            anchors.fill: parent
            focus: true
            Keys.onEscapePressed: shot.cancelAll()

            Rectangle {
                width: 110
                height: 110
                radius: 55
                anchors.centerIn: parent
                color: shot.bgColor
                border.width: 2
                border.color: shot.borderCol

                Text {
                    anchors.centerIn: parent
                    text: String(shot.countdownLeft)
                    font.family: shot.uiFont.family
                    font.pixelSize: 48
                    font.bold: true
                    color: shot.fgColor
                }
            }
        }
    }

    // --- Floating Stop Recording Pill ---
    PanelWindow {
        screen: shot.screen
        visible: shot.recording
        anchors { top: true; right: true }
        margins.top: 38
        margins.right: 14
        implicitWidth: 136
        implicitHeight: 34
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        color: "transparent"

        Rectangle {
            anchors.fill: parent
            radius: 17
            color: "#ff3b30e8"
            Text {
                anchors.centerIn: parent
                text: "■  Stop Recording"
                font.family: shot.uiFont.family
                font.pixelSize: 12
                font.bold: true
                color: "#ffffff"
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: shot.stopRecording()
            }
        }
    }

    // --- Bottom-Right Floating Preview Thumbnail ---
    PanelWindow {
        screen: shot.screen
        visible: shot.showThumbnailWindow && shot.thumbnailPath !== ""
        anchors { bottom: true; right: true }
        margins.bottom: 72
        margins.right: 18
        implicitWidth: 186
        implicitHeight: 126
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.namespace: "desktop-screenshot"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        color: "transparent"

        Rectangle {
            anchors.fill: parent
            radius: 10
            color: shot.bgColor
            border.width: 1
            border.color: shot.borderCol
            clip: true

            Image {
                anchors.fill: parent
                anchors.margins: 4
                fillMode: Image.PreserveAspectCrop
                source: shot.thumbnailPath !== "" ? ("file://" + shot.thumbnailPath) : ""
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    Quickshell.execDetached(["gio", "open", shot.thumbnailPath])
                    shot.showThumbnailWindow = false
                }
            }
            Rectangle {
                width: 20
                height: 20
                radius: 10
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 6
                color: Qt.rgba(0, 0, 0, 0.65)
                Text {
                    anchors.centerIn: parent
                    text: "×"
                    font.pixelSize: 13
                    color: "#ffffff"
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: shot.showThumbnailWindow = false
                }
            }
        }
    }
}
