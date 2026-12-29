.pragma library

function describeCode(code, isDay) {
    var day = isDay === undefined ? true : Boolean(isDay)
    var c = Number(code)

    if (c === 0) {
        return day
            ? { label: "Clear", icon: "☀️", tintTop: "#2f80ed", tintBottom: "#56ccf2" }
            : { label: "Clear", icon: "🌙", tintTop: "#141e30", tintBottom: "#243b55" }
    }
    if (c === 1) {
        return day
            ? { label: "Mostly Clear", icon: "🌤️", tintTop: "#3a7bd5", tintBottom: "#67b2f5" }
            : { label: "Mostly Clear", icon: "🌙", tintTop: "#1c2541", tintBottom: "#3a506b" }
    }
    if (c === 2) {
        return day
            ? { label: "Partly Cloudy", icon: "⛅", tintTop: "#4b79a1", tintBottom: "#89a8c5" }
            : { label: "Partly Cloudy", icon: "☁️", tintTop: "#1f2937", tintBottom: "#374151" }
    }
    if (c === 3) {
        return { label: "Overcast", icon: "☁️", tintTop: "#52616b", tintBottom: "#7b8794" }
    }
    if (c === 45 || c === 48) {
        return { label: "Fog", icon: "🌫️", tintTop: "#616e7c", tintBottom: "#9aa5b1" }
    }
    if (c >= 51 && c <= 57) {
        return { label: "Drizzle", icon: "🌦️", tintTop: "#486581", tintBottom: "#7b8ea3" }
    }
    if (c >= 61 && c <= 67) {
        return { label: "Rain", icon: "🌧️", tintTop: "#2c4c6b", tintBottom: "#567594" }
    }
    if (c >= 71 && c <= 77) {
        return { label: "Snow", icon: "❄️", tintTop: "#5c768d", tintBottom: "#b0c4d4" }
    }
    if (c >= 80 && c <= 82) {
        return { label: "Showers", icon: "🌧️", tintTop: "#2c4c6b", tintBottom: "#4f6d8a" }
    }
    if (c === 85 || c === 86) {
        return { label: "Snow Showers", icon: "🌨️", tintTop: "#536976", tintBottom: "#9bb1c0" }
    }
    if (c >= 95 && c <= 99) {
        return { label: "Thunderstorm", icon: "⛈️", tintTop: "#232526", tintBottom: "#414345" }
    }
    return { label: "Weather", icon: "🌤️", tintTop: "#4b79a1", tintBottom: "#283e51" }
}

function formatTemp(tempC, useFahrenheit) {
    if (tempC === null || tempC === undefined || isNaN(Number(tempC))) {
        return "—"
    }
    var val = Number(tempC)
    if (useFahrenheit) {
        val = val * 9 / 5 + 32
    }
    return Math.round(val) + "°"
}

function shortDayName(isoDate) {
    if (typeof isoDate !== "string" || isoDate.length < 10) {
        return ""
    }
    var parts = isoDate.slice(0, 10).split("-")
    if (parts.length !== 3) {
        return ""
    }
    var y = parseInt(parts[0], 10)
    var m = parseInt(parts[1], 10)
    var d = parseInt(parts[2], 10)
    if (isNaN(y) || isNaN(m) || isNaN(d)) {
        return ""
    }
    var dt = new Date(y, m - 1, d)
    var days = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"]
    return days[dt.getDay()]
}
