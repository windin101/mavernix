.pragma library

var CELL = 170
var GUTTER = 16
var STEP = CELL + GUTTER
var EDGE_MARGIN = 22
var CORNER_RADIUS = 22

function widgetDimensions(size) {
    if (size === "medium") {
        return { width: 356, height: 170, cols: 2, rows: 1 }
    }
    if (size === "large") {
        return { width: 356, height: 356, cols: 2, rows: 2 }
    }
    return { width: 170, height: 170, cols: 1, rows: 1 }
}

function widgetCatalog() {
    return [
        {
            type: "clock",
            title: "Clock",
            category: "Time",
            description: "Analog clock face with optional digital time and date.",
            sizes: ["small", "medium"],
            defaultSize: "small",
            configurable: false
        },
        {
            type: "calendar",
            title: "Calendar",
            category: "Time",
            description: "Today's date and monthly calendar grid.",
            sizes: ["small", "medium", "large"],
            defaultSize: "small",
            configurable: false
        },
        {
            type: "system_monitor",
            title: "System Monitor",
            category: "System",
            description: "Live CPU, memory, and GPU load and temperatures.",
            sizes: ["small", "medium"],
            defaultSize: "medium",
            configurable: false
        },
        {
            type: "storage",
            title: "Storage",
            category: "System",
            description: "Capacity and free space for your installed drives.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: false
        },
        {
            type: "weather",
            title: "Weather",
            category: "Info",
            description: "Current conditions and 5-day forecast via Open-Meteo.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        },
        {
            type: "now_playing",
            title: "Now Playing",
            category: "Media",
            description: "Album art and playback controls for active media players.",
            sizes: ["small", "medium"],
            defaultSize: "medium",
            configurable: false
        },
        {
            type: "sticky_note",
            title: "Sticky Notes",
            category: "Notes",
            description: "Quick editable notes pinned to your desktop.",
            sizes: ["small", "medium", "large"],
            defaultSize: "small",
            configurable: true
        },
        {
            type: "photos",
            title: "Photos",
            category: "Media",
            description: "Display a photo or cycle through a folder of images.",
            sizes: ["small", "medium", "large"],
            defaultSize: "small",
            configurable: true
        },
        {
            type: "home_assistant",
            title: "Home Assistant",
            category: "Home",
            description: "Control lights, switches, scenes, and view live sensors.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        },
        {
            type: "find_my",
            title: "Find My",
            category: "Home",
            description: "People and device locations, battery, and zones via Home Assistant.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        },
        {
            type: "screen_time",
            title: "Screen Time",
            category: "System",
            description: "Daily and 7-day application usage tracked locally.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: false
        },
        {
            type: "tips",
            title: "Tips",
            category: "Info",
            description: "Quick Mavernix shortcuts and desktop tips.",
            sizes: ["small", "medium"],
            defaultSize: "medium",
            configurable: false
        },
        {
            type: "stocks",
            title: "Stocks",
            category: "Info",
            description: "Watchlist quotes and intraday sparkline charts.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        },
        {
            type: "news",
            title: "News",
            category: "Info",
            description: "Top headlines from RSS and Atom news feeds.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        },
        {
            type: "podcasts",
            title: "Podcasts",
            category: "Media",
            description: "Latest episodes from podcast RSS feeds.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        },
        {
            type: "reminders",
            title: "Reminders",
            category: "Notes",
            description: "Google Tasks checklists, due dates, and quick-add.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        },
        {
            type: "contacts",
            title: "Contacts",
            category: "Info",
            description: "Synced Google contacts with quick copy and email.",
            sizes: ["small", "medium", "large"],
            defaultSize: "medium",
            configurable: true
        }
    ]
}

function catalogEntry(type) {
    var list = widgetCatalog()
    for (var i = 0; i < list.length; i++) {
        if (list[i].type === type) {
            return list[i]
        }
    }
    return null
}

function usableArea(screenWidth, screenHeight, topInset, bottomInset) {
    var top = Math.max(EDGE_MARGIN, (topInset ?? 0) + 16)
    var bottomMargin = Math.max(EDGE_MARGIN, (bottomInset ?? 0) + 16)
    return {
        left: EDGE_MARGIN,
        top: top,
        right: Math.max(EDGE_MARGIN + CELL, screenWidth - EDGE_MARGIN),
        bottom: Math.max(top + CELL, screenHeight - bottomMargin)
    }
}

function clampPosition(x, y, size, area) {
    var dims = widgetDimensions(size)
    var maxX = Math.max(area.left, area.right - dims.width)
    var maxY = Math.max(area.top, area.bottom - dims.height)
    return {
        x: Math.round(Math.max(area.left, Math.min(maxX, x))),
        y: Math.round(Math.max(area.top, Math.min(maxY, y)))
    }
}

function snapToGrid(x, y, size, area) {
    var snap = STEP / 2
    var gx = area.left + Math.round((x - area.left) / snap) * snap
    var gy = area.top + Math.round((y - area.top) / snap) * snap
    return clampPosition(gx, gy, size, area)
}

function rectsOverlap(a, b) {
    return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y
}

function findFreeSpot(existingItems, size, area) {
    var dims = widgetDimensions(size)
    var boxes = []
    var items = existingItems ?? []
    for (var i = 0; i < items.length; i++) {
        var it = items[i]
        var d = widgetDimensions(it.size)
        boxes.push({
            x: it.x ?? area.left,
            y: it.y ?? area.top,
            w: d.width,
            h: d.height
        })
    }

    var maxCols = Math.max(1, Math.floor((area.right - area.left - dims.width) / STEP) + 1)
    var maxRows = Math.max(1, Math.floor((area.bottom - area.top - dims.height) / STEP) + 1)

    // Walk top-to-bottom down the left columns first to stay away from desktop icons.
    for (var col = 0; col < maxCols; col++) {
        for (var row = 0; row < maxRows; row++) {
            var cx = area.left + col * STEP
            var cy = area.top + row * STEP
            var candidate = { x: cx, y: cy, w: dims.width, h: dims.height }
            var hit = false
            for (var j = 0; j < boxes.length; j++) {
                if (rectsOverlap(candidate, boxes[j])) {
                    hit = true
                    break
                }
            }
            if (!hit) {
                return { x: cx, y: cy }
            }
        }
    }
    return clampPosition(area.left, area.top, size, area)
}

function formatStorageSize(gb) {
    var value = gb ?? 0
    if (value >= 1000) {
        return (value / 1000).toFixed(2).replace(/\.?0+$/, "") + " TB"
    }
    if (value >= 1) {
        return value.toFixed(1) + " GB"
    }
    return Math.round(value * 1000) + " MB"
}

function newWidgetId(type) {
    return type + "-" + Date.now() + "-" + Math.floor(Math.random() * 10000)
}

// Converts native JS arrays AND Qt 6 QVariantList sequence proxies into plain JS arrays.
function toArray(val) {
    if (val === null || val === undefined || typeof val === "string") {
        return []
    }
    if (Array.isArray(val)) {
        return val.slice()
    }
    if (typeof val === "object" && typeof val.length === "number") {
        var out = []
        for (var i = 0; i < val.length; i++) {
            out.push(val[i])
        }
        return out
    }
    return []
}

function isSafeHttpUrl(raw) {
    if (typeof raw !== "string") {
        return false
    }
    var trimmed = raw.trim()
    if (trimmed === "" || /[\x00-\x1f\x7f]/.test(trimmed)) {
        return false
    }
    return /^https?:\/\/[^\/\s]+\S*$/i.test(trimmed)
}

function isSafeHttpsUrl(raw) {
    if (typeof raw !== "string") {
        return false
    }
    var trimmed = raw.trim()
    if (trimmed === "" || /[\x00-\x1f\x7f]/.test(trimmed)) {
        return false
    }
    return /^https:\/\/[^\/\s]+\S*$/i.test(trimmed)
}

function safeMailtoUrl(email) {
    if (typeof email !== "string") {
        return ""
    }
    var trimmed = email.trim()
    if (trimmed === "" || /[\s\x00-\x1f\x7f]/.test(trimmed)) {
        return ""
    }
    var parts = trimmed.split("@")
    if (parts.length !== 2) {
        return ""
    }
    var local = parts[0]
    var domain = parts[1]
    if (local.length < 1 || local.length > 64 || domain.length < 3 || domain.length > 253) {
        return ""
    }
    if (local[0] === "." || local[local.length - 1] === "." || local.indexOf("..") !== -1) {
        return ""
    }
    if (!/^[A-Za-z0-9.!#$'*+\-=_^`{}|~]+$/.test(local)) {
        return ""
    }
    if (!/^[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)+$/.test(domain)) {
        return ""
    }
    return "mailto:" + trimmed
}
