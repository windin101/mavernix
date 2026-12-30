// Helpers for turning theme file values into what QML wants.

.pragma library
.import QtQuick as QtQuick

// Turns "#rrggbb" or "#rrggbbaa" into a QML colour. QML reads eight-digit
// strings as "#aarrggbb", so passing them through would swap channels.
function color(text) {
    if (text === undefined || text === null) {
        return "transparent"
    }

    const red = parseInt(text.substr(1, 2), 16) / 255
    const green = parseInt(text.substr(3, 2), 16) / 255
    const blue = parseInt(text.substr(5, 2), 16) / 255
    const alpha = text.length === 9 ? parseInt(text.substr(7, 2), 16) / 255 : 1.0
    return Qt.rgba(red, green, blue, alpha)
}

// A gradient's colour positions, 0.0 (top) to 1.0 (bottom); spread evenly
// unless the theme gives them.
function gradientPositions(fill) {
    if (fill.positions !== undefined) {
        return fill.positions
    }

    const count = fill.gradient.length
    const positions = []
    for (let index = 0; index < count; index++) {
        positions.push(index / (count - 1))
    }
    return positions
}

// Maps "linear", "ease-in", "ease-out", "ease-in-out", and cubic/quart variants
// to a QML easing type; anything else gets "ease-in-out".
function easing(curve) {
    if (curve === "linear") {
        return QtQuick.Easing.Linear
    }
    if (curve === "ease-in") {
        return QtQuick.Easing.InQuad
    }
    if (curve === "ease-out") {
        return QtQuick.Easing.OutQuad
    }
    if (curve === "ease-in-cubic") {
        return QtQuick.Easing.InCubic
    }
    if (curve === "ease-out-cubic") {
        return QtQuick.Easing.OutCubic
    }
    if (curve === "ease-in-out-cubic") {
        return QtQuick.Easing.InOutCubic
    }
    if (curve === "ease-out-quart") {
        return QtQuick.Easing.OutQuart
    }
    return QtQuick.Easing.InOutQuad
}

// Resolves user accent preference (appearance.accent) into a QML color,
// falling back to the theme's highlight color.
function resolveAccentColor(choices, settings, isDark) {
    const raw = String(choices?.value("appearance", "accent") ?? "").trim().toLowerCase()
    const named = {
        blue:     isDark ? "#0a84ff" : "#007aff",
        purple:   isDark ? "#bf5af2" : "#953d96",
        pink:     isDark ? "#ff375f" : "#f74f9e",
        red:      isDark ? "#ff453a" : "#e0383e",
        orange:   isDark ? "#ff9f0a" : "#f7821b",
        yellow:   isDark ? "#e0a800" : "#d69800",
        green:    isDark ? "#30d158" : "#62ba46",
        graphite: isDark ? "#98989d" : "#8e8e93",
    }
    if (named[raw] !== undefined) {
        return color(named[raw])
    }
    if (raw.startsWith("#") && (raw.length === 7 || raw.length === 9)) {
        return color(raw)
    }
    return color(settings?.theme?.controls?.highlight_color ?? (isDark ? "#0a84ff" : "#007aff"))
}

// Resolves whether an icon/widget style should render in dark tone.
function resolveIconToneIsDark(iconStyle, tonePref, desktopIsDark) {
    const t = String(tonePref ?? "").trim().toLowerCase()
    if (t === "dark") {
        return true
    }
    if (t === "light") {
        return false
    }
    if (t === "auto") {
        return Boolean(desktopIsDark)
    }
    if (iconStyle === "dark" || iconStyle === "tinted") {
        return true
    }
    return Boolean(desktopIsDark)
}
