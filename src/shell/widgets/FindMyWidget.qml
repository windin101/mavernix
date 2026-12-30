// Find My desktop widget: live people & device locations, zones, battery, and
// freshness backed by Home Assistant (Small / Medium / Large). Reads the bearer
// token in-memory from a mode-600 file (default ~/.config/mavernix/ha-token)
// and never logs or persists it.

import QtQuick
import Quickshell
import Quickshell.Io
import Shell.Native
import "WidgetLayout.js" as WidgetLayout

Item {
    id: fmRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false
    property var requestConfigure: null

    readonly property bool isSmall: size === "small"
    readonly property bool isLarge: size === "large"
    readonly property bool showMap: !isSmall && (config?.showMap !== false)
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"

    readonly property string homeDir: Quickshell.env("HOME") ?? ""
    readonly property string baseUrl: {
        let u = String(config?.url ?? "").trim()
        while (u.endsWith("/")) {
            u = u.slice(0, -1)
        }
        return u
    }
    readonly property string rawTokenPath: {
        const p = String(config?.tokenFile ?? "").trim()
        return p !== "" ? p : "~/.config/mavernix/ha-token"
    }
    readonly property string resolvedTokenPath: {
        if (previewMode) {
            return ""
        }
        if (rawTokenPath.indexOf("..") >= 0) {
            return ""
        }
        if (rawTokenPath.startsWith("~/")) {
            return homeDir + rawTokenPath.slice(1)
        }
        return rawTokenPath
    }

    readonly property bool allowInsecureHttp: config?.allowInsecureHttp === true
    readonly property bool hasValidBaseUrl: allowInsecureHttp
        ? WidgetLayout.isSafeHttpUrl(baseUrl)
        : WidgetLayout.isSafeHttpsUrl(baseUrl)

    property int tokenRevision: 0

    SecretVault {
        id: secretVault
        onHomeAssistantTokenChanged: fmRoot.tokenRevision += 1
    }

    readonly property string bearerToken: previewMode ? "" : ((void fmRoot.tokenRevision), secretVault.readHomeAssistantToken(rawTokenPath))

    readonly property var entityIds: {
        if (previewMode) {
            return ["person.alex", "person.sam"]
        }
        const raw = WidgetLayout.toArray(config?.entities)
        const out = []
        for (let i = 0; i < Math.min(8, raw.length); i++) {
            const entry = raw[i]
            const id = typeof entry === "string"
                ? entry.trim()
                : (entry && typeof entry.entityId === "string" ? entry.entityId.trim() : "")
            if (id !== "" && id.indexOf(".") > 0) {
                out.push(id)
            }
        }
        return out
    }

    readonly property bool isConfigured: previewMode || (
        hasValidBaseUrl && bearerToken !== "" && entityIds.length > 0
    )

    readonly property int maxVisible: isSmall ? 3 : (isLarge ? (showMap ? 4 : 6) : 3)

    readonly property var previewItems: [
        {
            entityId: "person.alex",
            name: "Alex",
            initials: "A",
            color: "#0a84ff",
            zoneLabel: "Home",
            isHome: true,
            battery: 86,
            charging: true,
            ageText: "2m",
            isStale: false,
            lat: -36.858,
            lon: 174.756,
            hasCoords: true,
            notifyService: "mobile_app_alex_phone"
        },
        {
            entityId: "person.sam",
            name: "Sam",
            initials: "S",
            color: "#ff9f0a",
            zoneLabel: "4.2 km",
            isHome: false,
            battery: 64,
            charging: false,
            ageText: "8m",
            isStale: false,
            lat: -36.846,
            lon: 174.772,
            hasCoords: true,
            notifyService: "mobile_app_sam_phone"
        }
    ]

    property var trackedItems: previewMode ? previewItems : []
    property var homePoint: previewMode ? ({ lat: -36.858, lon: 174.756 }) : null
    property bool polling: false
    property string lastError: ""
    property string pingingEntityId: ""
    property real nowMs: Date.now()

    readonly property var visibleItems: previewMode
        ? previewItems.slice(0, maxVisible)
        : trackedItems.slice(0, maxVisible)

    readonly property var avatarPalette: [
        "#0a84ff", "#30d158", "#ff9f0a", "#bf5af2", "#ff375f", "#64d2ff", "#5e5ce6", "#ffd60a"
    ]

    MapTileCache {
        id: mapCache
        dark: fmRoot.isDark
        active: !fmRoot.previewMode && fmRoot.isConfigured && fmRoot.showMap && fmRoot.hasAnyCoords
        mapWidth: Math.max(1, Math.round(mapBox.width))
        mapHeight: Math.max(1, Math.round(mapBox.height))
    }

    readonly property bool hasAnyCoords: {
        if (homePoint !== null) {
            return true
        }
        for (let i = 0; i < trackedItems.length; i++) {
            if (trackedItems[i].hasCoords) {
                return true
            }
        }
        return false
    }

    readonly property string refreshKey: baseUrl + "|" + bearerToken.length + "|" + entityIds.join(",")

    onRefreshKeyChanged: {
        if (!previewMode && isConfigured) {
            refreshAll()
        }
    }

    onShowMapChanged: {
        if (!previewMode && isConfigured && showMap) {
            updateMapViewport()
        }
    }

    Component.onCompleted: {
        if (!previewMode && isConfigured) {
            refreshAll()
        }
    }

    Timer {
        interval: 30000
        repeat: true
        running: !fmRoot.previewMode && fmRoot.isConfigured
        onTriggered: fmRoot.refreshAll()
    }

    Timer {
        interval: 60000
        repeat: true
        running: !fmRoot.previewMode && fmRoot.isConfigured
        onTriggered: fmRoot.nowMs = Date.now()
    }

    Timer {
        id: postPingRefreshTimer
        interval: 5000
        repeat: false
        onTriggered: {
            fmRoot.pingingEntityId = ""
            fmRoot.refreshAll()
        }
    }

    function fallbackName(entityId) {
        const dot = entityId.indexOf(".")
        const slug = dot > 0 ? entityId.slice(dot + 1) : entityId
        return slug.replace(/_/g, " ").replace(/\b\w/g, c => c.toUpperCase())
    }

    function initialsFor(name) {
        const parts = String(name ?? "").trim().split(/\s+/).filter(Boolean)
        if (parts.length === 0) {
            return "?"
        }
        if (parts.length === 1) {
            return parts[0].slice(0, 1).toUpperCase()
        }
        return (parts[0].slice(0, 1) + parts[1].slice(0, 1)).toUpperCase()
    }

    function colorFor(entityId) {
        let h = 0
        for (let i = 0; i < entityId.length; i++) {
            h = (h * 31 + entityId.charCodeAt(i)) >>> 0
        }
        return avatarPalette[h % avatarPalette.length]
    }

    function formatAge(isoString) {
        if (!isoString) {
            return { text: "—", stale: false }
        }
        const ts = Date.parse(isoString)
        if (isNaN(ts)) {
            return { text: "—", stale: false }
        }
        const mins = Math.max(0, Math.floor((nowMs - ts) / 60000))
        if (mins < 1) {
            return { text: "now", stale: false }
        }
        if (mins < 60) {
            return { text: mins + "m", stale: false }
        }
        const hours = Math.floor(mins / 60)
        if (hours < 24) {
            return { text: hours + "h", stale: mins >= 120 }
        }
        const days = Math.floor(hours / 24)
        return { text: days + "d", stale: true }
    }

    function formatDistance(km) {
        if (km < 1.0) {
            return Math.round(km * 1000) + " m"
        }
        if (km < 10.0) {
            return km.toFixed(1) + " km"
        }
        return Math.round(km) + " km"
    }

    function numOrNull(val) {
        if (val === null || val === undefined || val === "") {
            return null
        }
        const n = Number(val)
        return isFinite(n) ? n : null
    }

    function updateMapViewport() {
        if (previewMode || !showMap) {
            return
        }
        const pts = []
        for (let i = 0; i < trackedItems.length; i++) {
            const it = trackedItems[i]
            if (it.hasCoords) {
                pts.push({ lat: it.lat, lon: it.lon })
            }
        }
        if (pts.length === 0 && homePoint !== null) {
            pts.push({ lat: homePoint.lat, lon: homePoint.lon })
        } else if (pts.length === 1 && homePoint !== null) {
            const d = mapCache.distanceKm(pts[0].lat, pts[0].lon, homePoint.lat, homePoint.lon)
            if (d > 0.15 && d < 200.0) {
                pts.push({ lat: homePoint.lat, lon: homePoint.lon })
            }
        }
        if (pts.length === 0) {
            return
        }
        const vp = mapCache.fitPoints(pts, 3, 15)
        mapCache.centerLat = vp.centerLat
        mapCache.centerLon = vp.centerLon
        mapCache.zoom = vp.zoom
    }

    function refreshAll() {
        if (previewMode || !isConfigured) {
            return
        }
        polling = true
        lastError = ""
        nowMs = Date.now()
        const xhr = new XMLHttpRequest()
        xhr.open("GET", baseUrl + "/api/states")
        xhr.setRequestHeader("Authorization", "Bearer " + bearerToken)
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            fmRoot.polling = false
            if (xhr.status === 401 || xhr.status === 403) {
                fmRoot.lastError = "Auth failed"
                return
            }
            if (xhr.status === 0) {
                fmRoot.lastError = "Offline"
                return
            }
            if (xhr.status !== 200) {
                fmRoot.lastError = "HTTP " + xhr.status
                return
            }
            try {
                const list = JSON.parse(xhr.responseText)
                const byId = {}
                for (let i = 0; i < list.length; i++) {
                    const row = list[i]
                    if (row && row.entity_id) {
                        byId[row.entity_id] = row
                    }
                }

                let home = null
                const homeZone = byId["zone.home"]
                if (homeZone && homeZone.attributes) {
                    const hLat = fmRoot.numOrNull(homeZone.attributes.latitude)
                    const hLon = fmRoot.numOrNull(homeZone.attributes.longitude)
                    if (hLat !== null && hLon !== null) {
                        home = { lat: hLat, lon: hLon }
                    }
                }
                fmRoot.homePoint = home

                const parsed = []
                for (let i = 0; i < fmRoot.entityIds.length; i++) {
                    const id = fmRoot.entityIds[i]
                    const st = byId[id]
                    if (!st) {
                        parsed.push({
                            entityId: id,
                            name: fmRoot.fallbackName(id),
                            initials: fmRoot.initialsFor(fmRoot.fallbackName(id)),
                            color: fmRoot.colorFor(id),
                            zoneLabel: "Missing",
                            isHome: false,
                            battery: null,
                            charging: false,
                            ageText: "—",
                            isStale: false,
                            lat: 0,
                            lon: 0,
                            hasCoords: false,
                            notifyService: ""
                        })
                        continue
                    }

                    const attrs = st.attributes ?? ({})
                    const name = String(attrs.friendly_name ?? "").trim() || fmRoot.fallbackName(id)
                    const rawState = String(st.state ?? "").trim()

                    // Resolve underlying device_tracker when tracking a person.* entity.
                    let srcId = ""
                    if (id.startsWith("person.") && typeof attrs.source === "string" && attrs.source.startsWith("device_tracker.")) {
                        srcId = attrs.source
                    } else if (id.startsWith("device_tracker.")) {
                        srcId = id
                    }
                    const srcObj = srcId !== "" ? (byId[srcId] ?? null) : null
                    const srcAttrs = srcObj?.attributes ?? ({})

                    const lat = fmRoot.numOrNull(attrs.latitude) ?? fmRoot.numOrNull(srcAttrs.latitude)
                    const lon = fmRoot.numOrNull(attrs.longitude) ?? fmRoot.numOrNull(srcAttrs.longitude)
                    const hasCoords = lat !== null && lon !== null

                    // Use newer timestamp between entity and its source tracker.
                    let bestIso = String(st.last_updated ?? "")
                    const srcIso = String(srcObj?.last_updated ?? "")
                    if (srcIso !== "") {
                        const t1 = Date.parse(bestIso)
                        const t2 = Date.parse(srcIso)
                        if (isNaN(t1) || (!isNaN(t2) && t2 > t1)) {
                            bestIso = srcIso
                        }
                    }
                    const age = fmRoot.formatAge(bestIso)

                    // Auto-pair companion app battery sensors via device_tracker slug.
                    let battery = null
                    let charging = false
                    let notifyService = ""
                    if (srcId.startsWith("device_tracker.")) {
                        const slug = srcId.slice("device_tracker.".length)
                        const battObj = byId["sensor." + slug + "_battery_level"]
                        if (battObj) {
                            const bv = fmRoot.numOrNull(battObj.state)
                            if (bv !== null) {
                                battery = Math.round(Math.max(0, Math.min(100, bv)))
                            }
                        }
                        if (battery === null) {
                            const attrBatt = fmRoot.numOrNull(srcAttrs.battery_level) ?? fmRoot.numOrNull(attrs.battery_level)
                            if (attrBatt !== null) {
                                battery = Math.round(Math.max(0, Math.min(100, attrBatt)))
                            }
                        }
                        const stateObj = byId["sensor." + slug + "_battery_state"]
                        if (stateObj) {
                            const bs = String(stateObj.state ?? "").toLowerCase()
                            charging = (bs === "charging" || bs === "full")
                        }
                        const sourceType = String(srcAttrs.source_type ?? attrs.source_type ?? "").toLowerCase()
                        if (slug !== "" && (sourceType === "gps" || id.startsWith("person."))) {
                            notifyService = "mobile_app_" + slug
                        }
                    }

                    const lowerState = rawState.toLowerCase()
                    let zoneLabel = rawState
                    let isHome = false
                    if (lowerState === "home") {
                        zoneLabel = "Home"
                        isHome = true
                    } else if (lowerState === "not_home") {
                        if (home !== null && hasCoords) {
                            const km = mapCache.distanceKm(home.lat, home.lon, lat, lon)
                            zoneLabel = fmRoot.formatDistance(km)
                        } else {
                            zoneLabel = "Away"
                        }
                    } else if (lowerState === "unknown" || lowerState === "unavailable" || lowerState === "") {
                        zoneLabel = "Unavailable"
                    }

                    parsed.push({
                        entityId: id,
                        name: name,
                        initials: fmRoot.initialsFor(name),
                        color: fmRoot.colorFor(id),
                        zoneLabel: zoneLabel,
                        isHome: isHome,
                        battery: battery,
                        charging: charging,
                        ageText: age.text,
                        isStale: age.stale,
                        lat: hasCoords ? lat : 0,
                        lon: hasCoords ? lon : 0,
                        hasCoords: hasCoords,
                        notifyService: notifyService
                    })
                }

                // Disambiguate colliding 1-letter initials (e.g. Lee / Louise -> Le / Lo).
                const counts = {}
                for (let i = 0; i < parsed.length; i++) {
                    const key = parsed[i].initials
                    counts[key] = (counts[key] ?? 0) + 1
                }
                for (let i = 0; i < parsed.length; i++) {
                    const entry = parsed[i]
                    if (counts[entry.initials] > 1 && entry.initials.length === 1 && entry.name.length >= 2) {
                        entry.initials = entry.name.slice(0, 1).toUpperCase() + entry.name.slice(1, 2).toLowerCase()
                    }
                }

                fmRoot.trackedItems = parsed
                fmRoot.updateMapViewport()
            } catch (e) {
                fmRoot.lastError = "Parse error"
            }
        }
        xhr.send()
    }

    function openItemLocation(item) {
        if (previewMode) {
            return
        }
        if (item && item.hasCoords) {
            const url = "https://www.openstreetmap.org/?mlat=" + item.lat.toFixed(6)
                + "&mlon=" + item.lon.toFixed(6) + "#map=16/"
                + item.lat.toFixed(6) + "/" + item.lon.toFixed(6)
            Qt.openUrlExternally(url)
        } else if (hasValidBaseUrl) {
            Qt.openUrlExternally(baseUrl + "/map")
        }
    }

    function openHaMap() {
        if (previewMode || !hasValidBaseUrl) {
            return
        }
        Qt.openUrlExternally(baseUrl + "/map")
    }

    function pingDevice(item) {
        if (previewMode || !isConfigured || !item || !item.notifyService) {
            return
        }
        pingingEntityId = item.entityId
        const xhr = new XMLHttpRequest()
        xhr.open("POST", baseUrl + "/api/services/notify/" + encodeURIComponent(item.notifyService))
        xhr.setRequestHeader("Authorization", "Bearer " + bearerToken)
        xhr.setRequestHeader("Content-Type", "application/json")
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            if (xhr.status >= 200 && xhr.status < 300) {
                postPingRefreshTimer.restart()
            } else {
                fmRoot.pingingEntityId = ""
                fmRoot.lastError = "Ping failed"
            }
        }
        xhr.send(JSON.stringify({ message: "request_location_update" }))
    }

    // Unconfigured / missing token setup prompt.
    Column {
        visible: !fmRoot.isConfigured
        anchors.centerIn: parent
        width: parent.width - 28
        spacing: 7

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Find My"
            color: fmRoot.fgPrimary
            font.family: fmRoot.family
            font.pixelSize: 13
            font.bold: true
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: fmRoot.baseUrl === ""
                ? "Connect Home Assistant to track people and devices"
                : (!fmRoot.hasValidBaseUrl
                    ? "Use an https:// URL (or enable LAN HTTP in settings)"
                    : (fmRoot.bearerToken === ""
                        ? "Add your Home Assistant token in widget settings (stored in Keyring)"
                        : "Pick people or device trackers"))
            color: fmRoot.fgSecondary
            font.family: fmRoot.family
            font.pixelSize: 10
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: cfgLbl.implicitWidth + 22
            height: 24
            radius: 12
            color: fmRoot.accentColor

            Text {
                id: cfgLbl
                anchors.centerIn: parent
                text: "Configure…"
                color: "#ffffff"
                font.family: fmRoot.family
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (fmRoot.requestConfigure) {
                        fmRoot.requestConfigure()
                    }
                }
            }
        }
    }

    // Reusable map panel component.
    Item {
        id: mapHost
        visible: fmRoot.isConfigured && fmRoot.showMap
        x: 12
        y: fmRoot.isLarge ? 36 : 12
        width: fmRoot.isLarge ? (fmRoot.width - 24) : Math.round((fmRoot.width - 32) * 0.44)
        height: fmRoot.isLarge ? 148 : (fmRoot.height - 24)

        Rectangle {
            id: mapBox
            anchors.fill: parent
            radius: 14
            clip: true
            color: (!fmRoot.previewMode && mapCache.ready)
                ? "transparent"
                : (fmRoot.isDark ? Qt.rgba(0.11, 0.12, 0.15, 0.95) : Qt.rgba(0.91, 0.93, 0.95, 0.95))
            border.width: 1
            border.color: fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.10)

            // Fallback subtle vector grid (also used in previewMode).
            Canvas {
                id: gridCanvas
                anchors.fill: parent
                visible: fmRoot.previewMode || !mapCache.ready
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                Component.onCompleted: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    ctx.strokeStyle = fmRoot.isDark ? "rgba(255,255,255,0.08)" : "rgba(0,0,0,0.08)"
                    ctx.lineWidth = 1
                    const step = 22
                    for (let x = step; x < width; x += step) {
                        ctx.beginPath()
                        ctx.moveTo(x, 0)
                        ctx.lineTo(x, height)
                        ctx.stroke()
                    }
                    for (let y = step; y < height; y += step) {
                        ctx.beginPath()
                        ctx.moveTo(0, y)
                        ctx.lineTo(width, y)
                        ctx.stroke()
                    }
                    if (fmRoot.previewMode) {
                        ctx.strokeStyle = fmRoot.isDark ? "rgba(255,255,255,0.16)" : "rgba(0,0,0,0.14)"
                        ctx.lineWidth = 3
                        ctx.beginPath()
                        ctx.moveTo(0, height * 0.68)
                        ctx.quadraticCurveTo(width * 0.45, height * 0.42, width, height * 0.25)
                        ctx.stroke()
                        ctx.lineWidth = 2
                        ctx.beginPath()
                        ctx.moveTo(width * 0.25, 0)
                        ctx.lineTo(width * 0.62, height)
                        ctx.stroke()
                    }
                }
            }

            Image {
                anchors.fill: parent
                visible: !fmRoot.previewMode && mapCache.ready
                source: (!fmRoot.previewMode && mapCache.ready) ? mapCache.imageSource : ""
                fillMode: Image.PreserveAspectCrop
                cache: false
                smooth: true
            }

            // Click map background to open HA Map.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: fmRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                onClicked: fmRoot.openHaMap()
            }

            // Home zone dot.
            Rectangle {
                readonly property var pt: {
                    const _deps = mapCache.centerLat + mapCache.centerLon + mapCache.zoom + mapCache.mapWidth + mapCache.mapHeight
                    void _deps
                    return (!fmRoot.previewMode && fmRoot.homePoint)
                        ? mapCache.projectPoint(fmRoot.homePoint.lat, fmRoot.homePoint.lon)
                        : ({ x: mapBox.width * 0.34, y: mapBox.height * 0.62, visible: fmRoot.homePoint !== null })
                }

                visible: fmRoot.homePoint !== null && pt.visible
                x: Math.round(pt.x - width / 2)
                y: Math.round(pt.y - height / 2)
                width: 12
                height: 12
                radius: 6
                color: fmRoot.dimmed ? "#8e8e93" : "#30d158"
                border.width: 2
                border.color: "#ffffff"
                z: 1
            }

            // Tracked people/device pins.
            Repeater {
                model: fmRoot.visibleItems

                Rectangle {
                    id: pin
                    required property var modelData
                    required property int index
                    readonly property var pt: {
                        const _deps = mapCache.centerLat + mapCache.centerLon + mapCache.zoom + mapCache.mapWidth + mapCache.mapHeight
                        void _deps
                        return fmRoot.previewMode
                            ? ({
                                x: index === 0 ? mapBox.width * 0.34 : mapBox.width * 0.72,
                                y: index === 0 ? mapBox.height * 0.62 : mapBox.height * 0.32,
                                visible: true
                            })
                            : (modelData.hasCoords
                                ? mapCache.projectPoint(modelData.lat, modelData.lon)
                                : ({ x: -100, y: -100, visible: false }))
                    }

                    visible: modelData.hasCoords && pt.visible
                    x: Math.round(Math.max(2, Math.min(mapBox.width - width - 2, pt.x - width / 2)))
                    y: Math.round(Math.max(2, Math.min(mapBox.height - height - 2, pt.y - height / 2)))
                    width: 24
                    height: 24
                    radius: 12
                    color: fmRoot.dimmed ? "#8e8e93" : modelData.color
                    border.width: 2
                    border.color: "#ffffff"
                    z: 2 + index

                    Text {
                        anchors.centerIn: parent
                        text: pin.modelData.initials
                        color: "#ffffff"
                        font.family: fmRoot.family
                        font.pixelSize: 10
                        font.bold: true
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        cursorShape: fmRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onClicked: fmRoot.openItemLocation(pin.modelData)
                    }
                }
            }

            // Compact refresh button tucked in the map's top-right corner on Medium split layout.
            Rectangle {
                visible: fmRoot.isConfigured && !fmRoot.isSmall && !fmRoot.isLarge && fmRoot.showMap && !fmRoot.previewMode
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 6
                width: 20
                height: 20
                radius: 10
                z: 6
                color: medRefArea.containsMouse
                    ? Qt.rgba(0, 0, 0, 0.62)
                    : Qt.rgba(0, 0, 0, 0.42)

                Text {
                    anchors.centerIn: parent
                    text: fmRoot.polling ? "…" : "↻"
                    color: "#ffffff"
                    font.family: fmRoot.family
                    font.pixelSize: 11
                }
                MouseArea {
                    id: medRefArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: fmRoot.refreshAll()
                }
            }

            // Tiny attribution chip when live tiles are displayed.
            Rectangle {
                visible: !fmRoot.previewMode && mapCache.ready
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 4
                width: attrTxt.implicitWidth + 8
                height: 12
                radius: 4
                color: Qt.rgba(0, 0, 0, 0.45)
                z: 5

                Text {
                    id: attrTxt
                    anchors.centerIn: parent
                    text: "© OSM"
                    color: Qt.rgba(1, 1, 1, 0.85)
                    font.family: fmRoot.family
                    font.pixelSize: 7
                }
            }
        }
    }

    // Header row (Medium without map, and Large).
    Item {
        id: headerBar
        visible: fmRoot.isConfigured && (fmRoot.isLarge || !fmRoot.showMap) && !fmRoot.isSmall
        x: 14
        y: 10
        width: fmRoot.width - 28
        height: 22

        Text {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            text: fmRoot.lastError !== "" ? ("Find My · " + fmRoot.lastError) : "Find My"
            color: fmRoot.lastError !== "" ? "#ff453a" : fmRoot.fgPrimary
            font.family: fmRoot.family
            font.pixelSize: 13
            font.bold: true
        }

        Rectangle {
            visible: !fmRoot.previewMode
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 22
            height: 22
            radius: 11
            color: refreshArea.containsMouse
                ? (fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
                : (fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

            Text {
                anchors.centerIn: parent
                text: fmRoot.polling ? "…" : "↻"
                color: fmRoot.fgPrimary
                font.family: fmRoot.family
                font.pixelSize: 12
            }
            MouseArea {
                id: refreshArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.PointingHandCursor
                onClicked: fmRoot.refreshAll()
            }
        }
    }

    // People & Devices list.
    Item {
        visible: fmRoot.isConfigured
        x: (!fmRoot.isSmall && !fmRoot.isLarge && fmRoot.showMap) ? (mapHost.x + mapHost.width + 10) : 12
        y: fmRoot.isSmall ? 12 : (fmRoot.isLarge ? (fmRoot.showMap ? (mapHost.y + mapHost.height + 10) : 38) : (fmRoot.showMap ? 12 : 36))
        width: (!fmRoot.isSmall && !fmRoot.isLarge && fmRoot.showMap)
            ? (fmRoot.width - x - 12)
            : (fmRoot.width - 24)
        height: fmRoot.height - y - 12

        Column {
            anchors.fill: parent
            spacing: 6

            Repeater {
                model: fmRoot.visibleItems

                Rectangle {
                    id: personRow
                    required property var modelData
                    readonly property real rowHeight: Math.max(
                        38,
                        Math.min(50, Math.floor((parent.height - 6 * Math.max(0, fmRoot.visibleItems.length - 1)) / Math.max(1, fmRoot.visibleItems.length)))
                    )
                    readonly property bool hasPing: !fmRoot.previewMode && modelData.notifyService !== "" && !fmRoot.isSmall

                    width: parent.width
                    height: rowHeight
                    radius: 11
                    color: rowArea.containsMouse
                        ? (fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10))
                        : (fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05))
                    border.width: 1
                    border.color: fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)

                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: fmRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onClicked: fmRoot.openItemLocation(personRow.modelData)
                    }

                    // Initials avatar circle.
                    Rectangle {
                        id: avatar
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: fmRoot.isSmall ? 24 : 28
                        height: fmRoot.isSmall ? 24 : 28
                        radius: fmRoot.isSmall ? 12 : 14
                        color: fmRoot.dimmed ? "#8e8e93" : personRow.modelData.color

                        Text {
                            anchors.centerIn: parent
                            text: personRow.modelData.initials
                            color: "#ffffff"
                            font.family: fmRoot.family
                            font.pixelSize: fmRoot.isSmall ? 10 : 11
                            font.bold: true
                        }
                    }

                    // Name + zone + battery/age details.
                    Column {
                        anchors.left: avatar.right
                        anchors.leftMargin: 8
                        anchors.right: pingBtn.visible ? pingBtn.left : parent.right
                        anchors.rightMargin: pingBtn.visible ? 4 : 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1

                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: personRow.modelData.name
                            color: fmRoot.fgPrimary
                            font.family: fmRoot.family
                            font.pixelSize: fmRoot.isSmall ? 11 : 12
                            font.bold: true
                        }

                        Row {
                            width: parent.width
                            spacing: 4

                            Text {
                                width: Math.min(implicitWidth, parent.width - metaText.implicitWidth - (metaText.visible ? 4 : 0))
                                elide: Text.ElideRight
                                text: personRow.modelData.zoneLabel
                                color: personRow.modelData.isHome
                                    ? (fmRoot.dimmed ? fmRoot.fgSecondary : "#30d158")
                                    : fmRoot.fgSecondary
                                font.family: fmRoot.family
                                font.pixelSize: 10
                            }

                            Text {
                                id: metaText
                                visible: text !== ""
                                text: {
                                    const parts = []
                                    if (!fmRoot.isSmall && personRow.modelData.battery !== null) {
                                        parts.push((personRow.modelData.charging ? "⚡" : "") + personRow.modelData.battery + "%")
                                    }
                                    if (personRow.modelData.ageText && personRow.modelData.ageText !== "—") {
                                        parts.push(personRow.modelData.ageText)
                                    }
                                    return parts.length > 0 ? ("· " + parts.join(" · ")) : ""
                                }
                                color: personRow.modelData.isStale
                                    ? (fmRoot.dimmed ? fmRoot.fgSecondary : "#ff9f0a")
                                    : fmRoot.fgSecondary
                                font.family: fmRoot.family
                                font.pixelSize: 10
                            }
                        }
                    }

                    // Explicit location-update ping button for companion app trackers.
                    Rectangle {
                        id: pingBtn
                        visible: personRow.hasPing
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        width: 22
                        height: 22
                        radius: 11
                        z: 3
                        color: pingArea.containsMouse
                            ? (fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.14))
                            : (fmRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.05))

                        Text {
                            anchors.centerIn: parent
                            text: fmRoot.pingingEntityId === personRow.modelData.entityId ? "…" : "◎"
                            color: fmRoot.pingingEntityId === personRow.modelData.entityId
                                ? fmRoot.accentColor
                                : fmRoot.fgSecondary
                            font.family: fmRoot.family
                            font.pixelSize: 11
                        }

                        MouseArea {
                            id: pingArea
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: fmRoot.pingDevice(personRow.modelData)
                        }
                    }
                }
            }
        }
    }
}
