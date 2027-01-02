// Full-screen idle Screen Saver with themeable styles:
// "ribbons" (animated flowing ribbons), "clock" (minimal drifting clock),
// or "slideshow" (photos from idle.screensaver_photos_folder).

import QtQuick
import Quickshell
import Quickshell.Wayland
import Shell.Native
import "ThemeValues.js" as ThemeValues

Scope {
    id: saver

    required property var settings
    property var choices: null
    property var desktopFill: settings.theme.desktop.background

    property bool active: false
    property real openedAt: 0

    readonly property var looks: settings.theme?.screensaver ?? ({})
    readonly property string style: choices?.value("idle", "screensaver_style")
        ?? settings.config.idle?.screensaver_style ?? "ribbons"
    readonly property string photosFolder: {
        const raw = String(choices?.value("idle", "screensaver_photos_folder")
            ?? settings.config.idle?.screensaver_photos_folder ?? "~/Pictures")
        const home = Quickshell.env("HOME")
        return raw.startsWith("~/") ? home + raw.slice(1) : (raw === "~" ? home : raw)
    }

    function start() {
        if (active) return
        openedAt = Date.now()
        active = true
    }
    function stop() {
        active = false
    }
    function wakeIfReady() {
        if (Date.now() - openedAt > 500) {
            stop()
        }
    }

    FolderContents {
        id: photoList
        path: saver.active && saver.style === "slideshow" ? saver.photosFolder : ""
    }

    readonly property var photos: {
        const out = []
        for (const entry of (photoList.entries ?? [])) {
            if (!entry || entry.isFolder) continue
            const lower = String(entry.name ?? "").toLowerCase()
            if (lower.endsWith(".jpg") || lower.endsWith(".jpeg") || lower.endsWith(".png") || lower.endsWith(".webp")) {
                out.push(entry.path)
            }
        }
        return out
    }

    Variants {
        model: Quickshell.screens

        PanelWindow {
            id: win
            required property var modelData
            screen: modelData
            visible: saver.active

            anchors { top: true; bottom: true; left: true; right: true }
            exclusionMode: ExclusionMode.Ignore
            WlrLayershell.namespace: "desktop-screensaver"
            WlrLayershell.layer: WlrLayer.Overlay
            WlrLayershell.keyboardFocus: saver.active ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
            color: "#000000"

            SystemClock {
                id: sClock
                precision: SystemClock.Minutes
            }

            readonly property color clockColor: ThemeValues.color(saver.looks.clock_color ?? "#ffffffeb")
            readonly property real clockSize: saver.looks.clock_size ?? 72
            readonly property real dateSize: saver.looks.date_size ?? 20
            readonly property var accents: saver.looks.accent_colors ?? ["#0a84ff", "#bf5af2", "#ff375f", "#ff9f0a", "#30d158"]

            Fill {
                anchors.fill: parent
                fill: saver.looks.background ?? ({ color: "#000000" })
                themeDirectory: saver.settings.theme_directory
            }

            // Style: Luminous Ribbons
            Canvas {
                id: ribbonCanvas
                visible: saver.style === "ribbons" && saver.active
                anchors.fill: parent
                property real phase: 0

                onPaint: {
                    const ctx = getContext("2d")
                    ctx.fillStyle = "rgba(0, 0, 0, 0.14)"
                    ctx.fillRect(0, 0, width, height)
                    const count = Math.min(5, win.accents.length)
                    for (let i = 0; i < count; i++) {
                        ctx.beginPath()
                        ctx.strokeStyle = win.accents[i]
                        ctx.lineWidth = 2.6
                        ctx.globalAlpha = 0.55
                        const freq = 0.0022 + i * 0.0005
                        const amp = height * (0.14 + i * 0.03)
                        const offset = phase * (0.9 + i * 0.18) + i * 1.15
                        for (let x = 0; x <= width; x += 24) {
                            const y = height * 0.5 + Math.sin(x * freq + offset) * amp
                                + Math.cos(x * freq * 0.6 - offset * 0.7) * (amp * 0.35)
                            if (x === 0) ctx.moveTo(x, y)
                            else ctx.lineTo(x, y)
                        }
                        ctx.stroke()
                    }
                    ctx.globalAlpha = 1.0
                }

                Timer {
                    interval: 33
                    repeat: true
                    running: ribbonCanvas.visible
                    onTriggered: {
                        ribbonCanvas.phase += 0.025
                        ribbonCanvas.requestPaint()
                    }
                }
            }

            // Style: Photo Slideshow
            Item {
                visible: saver.style === "slideshow" && saver.active
                anchors.fill: parent
                property int photoIndex: 0

                Fill {
                    visible: saver.photos.length === 0
                    anchors.fill: parent
                    fill: saver.desktopFill
                    themeDirectory: saver.settings.theme_directory
                }
                Image {
                    visible: saver.photos.length > 0
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    source: saver.photos.length > 0
                        ? ("file://" + saver.photos[parent.photoIndex % saver.photos.length]) : ""
                    asynchronous: true
                }
                Timer {
                    interval: 8000
                    repeat: true
                    running: parent.visible && saver.photos.length > 1
                    onTriggered: parent.photoIndex = (parent.photoIndex + 1) % saver.photos.length
                }
            }

            // Floating / Drifting Clock
            Column {
                id: clockBlock
                property real driftX: 0
                property real driftY: 0
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: clockBlock.driftX
                anchors.verticalCenterOffset: clockBlock.driftY
                spacing: 6

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Qt.formatDateTime(sClock.date, saver.settings.config.panel?.clock_format ?? "HH:mm")
                    color: win.clockColor
                    font.family: saver.settings.theme.fonts.interface.family
                    font.pixelSize: win.clockSize
                    font.weight: Font.Thin
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Qt.formatDateTime(sClock.date, "dddd, MMMM d")
                    color: Qt.rgba(win.clockColor.r, win.clockColor.g, win.clockColor.b, 0.72)
                    font.family: saver.settings.theme.fonts.interface.family
                    font.pixelSize: win.dateSize
                }

                Timer {
                    interval: 20000
                    repeat: true
                    running: saver.active && saver.style === "clock"
                    onTriggered: {
                        clockBlock.driftX = (Math.random() - 0.5) * 260
                        clockBlock.driftY = (Math.random() - 0.5) * 180
                    }
                }
            }

            Item {
                anchors.fill: parent
                focus: true
                Keys.onPressed: saver.stop()
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.AllButtons
                onPressed: saver.stop()
                onPositionChanged: saver.wakeIfReady()
            }
        }
    }
}
