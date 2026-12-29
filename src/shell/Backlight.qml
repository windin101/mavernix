// Adjusts screen brightness through systemd-logind's SetBrightness D-Bus
// method (no external tools or root permissions needed) and emits `changed`
// with the new 0..1 level for the on-screen display.

import QtQuick
import Quickshell.Io

Item {
    id: backlight

    property bool available: false
    property real level: 1.0
    property real pendingLevel: -1

    signal changed(real level)

    function changeBy(step) {
        if (adjust.running) {
            return
        }
        adjust.step = step
        adjust.running = true
    }

    function setTo(targetLevel) {
        const clamped = Math.max(0.02, Math.min(1.0, targetLevel))
        level = clamped
        if (setter.running) {
            pendingLevel = clamped
            return
        }
        pendingLevel = -1
        setter.target = clamped
        setter.running = true
    }

    Process {
        id: probe
        command: [
            "sh", "-c",
            'dev=""; for d in /sys/class/backlight/*; do [ -d "$d" ] && { dev="$d"; break; }; done; '
            + '[ -z "$dev" ] && exit 1; '
            + 'cur=$(cat "$dev/brightness"); max=$(cat "$dev/max_brightness"); '
            + 'awk -v c="$cur" -v m="$max" "BEGIN { if (m > 0) printf \\"%.4f\\n\\", c / m; else exit 1 }"'
        ]
        stdout: StdioCollector {
            onStreamFinished: {
                const value = parseFloat(text.trim())
                if (!Number.isNaN(value)) {
                    backlight.available = true
                    backlight.level = Math.max(0, Math.min(1, value))
                }
            }
        }
    }

    Process {
        id: adjust
        property real step: 0
        command: [
            "sh", "-c",
            'dev=""; for d in /sys/class/backlight/*; do [ -d "$d" ] && { dev="$d"; break; }; done; '
            + '[ -z "$dev" ] && exit 1; '
            + 'cur=$(cat "$dev/brightness"); max=$(cat "$dev/max_brightness"); '
            + 'step_val=$(awk -v m="$max" -v s="$1" "BEGIN { d = int(m * s + (s >= 0 ? 0.5 : -0.5)); if (d == 0) d = (s >= 0 ? 1 : -1); print d }"); '
            + 'nxt=$((cur + step_val)); '
            + '[ "$nxt" -lt 1 ] && nxt=1; [ "$nxt" -gt "$max" ] && nxt="$max"; '
            + 'gdbus call --system --dest org.freedesktop.login1 --object-path /org/freedesktop/login1/session/auto '
            + '--method org.freedesktop.login1.Session.SetBrightness backlight "$(basename "$dev")" "$nxt" >/dev/null && '
            + 'awk -v n="$nxt" -v m="$max" "BEGIN { printf \\"%.4f\\n\\", n / m }"',
            "sh", String(adjust.step)
        ]
        stdout: StdioCollector {
            onStreamFinished: {
                const value = parseFloat(text.trim())
                if (!Number.isNaN(value)) {
                    const clamped = Math.max(0, Math.min(1, value))
                    backlight.available = true
                    backlight.level = clamped
                    backlight.changed(clamped)
                }
            }
        }
    }

    Process {
        id: setter
        property real target: 1.0
        command: [
            "sh", "-c",
            'dev=""; for d in /sys/class/backlight/*; do [ -d "$d" ] && { dev="$d"; break; }; done; '
            + '[ -z "$dev" ] && exit 1; '
            + 'max=$(cat "$dev/max_brightness"); '
            + 'nxt=$(awk -v m="$max" -v t="$1" "BEGIN { v = int(m * t + 0.5); if (v < 1) v = 1; if (v > m) v = m; print v }"); '
            + 'gdbus call --system --dest org.freedesktop.login1 --object-path /org/freedesktop/login1/session/auto '
            + '--method org.freedesktop.login1.Session.SetBrightness backlight "$(basename "$dev")" "$nxt" >/dev/null && '
            + 'awk -v n="$nxt" -v m="$max" "BEGIN { printf \\"%.4f\\n\\", n / m }"',
            "sh", String(setter.target)
        ]
        stdout: StdioCollector {
            onStreamFinished: {
                const value = parseFloat(text.trim())
                if (!Number.isNaN(value)) {
                    const clamped = Math.max(0, Math.min(1, value))
                    backlight.available = true
                    if (backlight.pendingLevel < 0) {
                        backlight.level = clamped
                    }
                    backlight.changed(clamped)
                }
            }
        }
        onExited: {
            if (backlight.pendingLevel >= 0) {
                const next = backlight.pendingLevel
                backlight.pendingLevel = -1
                setter.target = next
                setter.running = true
            }
        }
    }

    Component.onCompleted: probe.running = true
}
