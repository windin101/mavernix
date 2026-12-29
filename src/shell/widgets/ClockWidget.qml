// Analog and digital Clock widget (Small / Medium).

import QtQuick
import Quickshell

Item {
    id: clockRoot

    property string size: "small"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})

    readonly property bool isMedium: size === "medium"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"

    SystemClock {
        id: clock
        precision: SystemClock.Seconds
    }

    readonly property date now: clock.date

    function pad2(n) {
        return n < 10 ? ("0" + n) : String(n)
    }

    function formattedTime() {
        const h = now.getHours()
        const h12 = h % 12 === 0 ? 12 : h % 12
        return h12 + ":" + pad2(now.getMinutes())
    }

    function amPm() {
        return now.getHours() >= 12 ? "PM" : "AM"
    }

    function formattedDate() {
        return Qt.formatDate(now, "dddd, d MMM")
    }

    function timezoneLabel() {
        const s = now.toTimeString()
        const paren = s.indexOf("(")
        if (paren >= 0 && s.endsWith(")")) {
            return s.slice(paren + 1, -1)
        }
        return Qt.formatDateTime(now, "t") || "Local"
    }

    onNowChanged: analogFace.requestPaint()
    onIsDarkChanged: analogFace.requestPaint()
    onAccentColorChanged: analogFace.requestPaint()

    Row {
        anchors.fill: parent
        anchors.margins: clockRoot.isMedium ? 18 : 12
        spacing: clockRoot.isMedium ? 16 : 0

        Item {
            width: clockRoot.isMedium ? 134 : parent.width
            height: clockRoot.isMedium ? 134 : parent.height
            anchors.verticalCenter: parent.verticalCenter

            Canvas {
                id: analogFace
                anchors.fill: parent
                antialiasing: true
                onPaint: {
                    const ctx = getContext("2d")
                    const w = width
                    const h = height
                    const cx = w / 2
                    const cy = h / 2
                    const r = Math.min(w, h) / 2 - 2
                    ctx.reset()

                    // Dial face.
                    ctx.beginPath()
                    ctx.arc(cx, cy, r, 0, Math.PI * 2)
                    ctx.fillStyle = clockRoot.isDark ? "rgba(255, 255, 255, 0.08)" : "rgba(255, 255, 255, 0.72)"
                    ctx.fill()
                    ctx.lineWidth = 1.5
                    ctx.strokeStyle = clockRoot.isDark ? "rgba(255, 255, 255, 0.2)" : "rgba(0, 0, 0, 0.12)"
                    ctx.stroke()

                    // Hour ticks.
                    for (let i = 0; i < 12; i++) {
                        const angle = (i * Math.PI / 6) - Math.PI / 2
                        const major = (i % 3 === 0)
                        const inner = r - (major ? 10 : 6)
                        const outer = r - 3
                        ctx.beginPath()
                        ctx.moveTo(cx + Math.cos(angle) * inner, cy + Math.sin(angle) * inner)
                        ctx.lineTo(cx + Math.cos(angle) * outer, cy + Math.sin(angle) * outer)
                        ctx.lineWidth = major ? 2.2 : 1.2
                        ctx.lineCap = "round"
                        ctx.strokeStyle = clockRoot.isDark ? "rgba(245, 245, 247, 0.9)" : "rgba(29, 29, 31, 0.85)"
                        ctx.stroke()
                    }

                    const d = clockRoot.now
                    const sec = d.getSeconds()
                    const min = d.getMinutes() + sec / 60
                    const hr = (d.getHours() % 12) + min / 60

                    // Hour hand.
                    const hrAngle = (hr * Math.PI / 6) - Math.PI / 2
                    ctx.beginPath()
                    ctx.moveTo(cx, cy)
                    ctx.lineTo(cx + Math.cos(hrAngle) * (r * 0.50), cy + Math.sin(hrAngle) * (r * 0.50))
                    ctx.lineWidth = 3.5
                    ctx.lineCap = "round"
                    ctx.strokeStyle = clockRoot.isDark ? "#f5f5f7" : "#1d1d1f"
                    ctx.stroke()

                    // Minute hand.
                    const minAngle = (min * Math.PI / 30) - Math.PI / 2
                    ctx.beginPath()
                    ctx.moveTo(cx, cy)
                    ctx.lineTo(cx + Math.cos(minAngle) * (r * 0.72), cy + Math.sin(minAngle) * (r * 0.72))
                    ctx.lineWidth = 2.4
                    ctx.lineCap = "round"
                    ctx.strokeStyle = clockRoot.isDark ? "#f5f5f7" : "#1d1d1f"
                    ctx.stroke()

                    // Second hand.
                    const secAngle = (sec * Math.PI / 30) - Math.PI / 2
                    ctx.beginPath()
                    ctx.moveTo(cx - Math.cos(secAngle) * (r * 0.14), cy - Math.sin(secAngle) * (r * 0.14))
                    ctx.lineTo(cx + Math.cos(secAngle) * (r * 0.80), cy + Math.sin(secAngle) * (r * 0.80))
                    ctx.lineWidth = 1.4
                    ctx.lineCap = "round"
                    ctx.strokeStyle = clockRoot.accentColor
                    ctx.stroke()

                    // Center pivot.
                    ctx.beginPath()
                    ctx.arc(cx, cy, 3.2, 0, Math.PI * 2)
                    ctx.fillStyle = clockRoot.accentColor
                    ctx.fill()
                }
            }
        }

        Column {
            visible: clockRoot.isMedium
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 150
            spacing: 4

            Text {
                width: parent.width
                elide: Text.ElideRight
                text: clockRoot.timezoneLabel()
                color: clockRoot.accentColor
                font.family: clockRoot.family
                font.pixelSize: 11
                font.bold: true
            }

            Row {
                spacing: 5
                Text {
                    text: clockRoot.formattedTime()
                    color: clockRoot.fgPrimary
                    font.family: clockRoot.family
                    font.pixelSize: 40
                    font.weight: Font.Light
                }
                Text {
                    anchors.baseline: parent.children[0].baseline
                    text: clockRoot.amPm()
                    color: clockRoot.fgSecondary
                    font.family: clockRoot.family
                    font.pixelSize: 13
                    font.bold: true
                }
            }

            Text {
                width: parent.width
                elide: Text.ElideRight
                text: clockRoot.formattedDate()
                color: clockRoot.fgSecondary
                font.family: clockRoot.family
                font.pixelSize: 12
            }
        }
    }
}
