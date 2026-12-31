// Home Assistant desktop widget: interactive entity toggles and sensor readouts
// (Small / Medium / Large). Reads the bearer token in-memory from a mode-600
// file (default ~/.config/mavernix/ha-token) and never logs or persists it.

import QtQuick
import Quickshell
import Quickshell.Io
import Shell.Native
import "WidgetLayout.js" as WidgetLayout

Item {
    id: haRoot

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
        onHomeAssistantTokenChanged: haRoot.tokenRevision += 1
    }

    readonly property string bearerToken: previewMode ? "" : ((void haRoot.tokenRevision), secretVault.readHomeAssistantToken(rawTokenPath))

    readonly property var entityList: {
        if (previewMode) {
            return [
                { entityId: "light.office", label: "Office Light" },
                { entityId: "sensor.living_room_temp", label: "Living Room" },
                { entityId: "switch.desk_lamp", label: "Desk Lamp" },
                { entityId: "scene.movie_night", label: "Movie Scene" }
            ]
        }
        const raw = WidgetLayout.toArray(config?.entities)
        if (raw.length === 0) {
            return []
        }
        const out = []
        for (let i = 0; i < Math.min(8, raw.length); i++) {
            const entry = raw[i]
            if (typeof entry === "string" && entry.trim() !== "") {
                out.push({ entityId: entry.trim(), label: "" })
            } else if (entry && typeof entry.entityId === "string" && entry.entityId.trim() !== "") {
                out.push({ entityId: entry.entityId.trim(), label: String(entry.label ?? "").trim() })
            }
        }
        return out
    }

    readonly property bool isConfigured: previewMode || (
        hasValidBaseUrl && bearerToken !== "" && entityList.length > 0
    )

    readonly property int maxVisible: isSmall ? 2 : (isLarge ? 8 : 4)
    readonly property var visibleEntities: entityList.slice(0, maxVisible)

    property var statesMap: previewMode ? ({
        "light.office": { state: "on", friendlyName: "Office Light", unit: "", domain: "light" },
        "sensor.living_room_temp": { state: "21.4", friendlyName: "Living Room", unit: "°C", domain: "sensor" },
        "switch.desk_lamp": { state: "off", friendlyName: "Desk Lamp", unit: "", domain: "switch" },
        "scene.movie_night": { state: "scening", friendlyName: "Movie Scene", unit: "", domain: "scene" }
    }) : ({})
    property bool polling: false
    property string lastError: ""

    readonly property string refreshKey: baseUrl + "|" + bearerToken.length + "|" +
        entityList.map(e => e.entityId).join(",")

    onRefreshKeyChanged: {
        if (!previewMode && isConfigured) {
            refreshAll()
        }
    }

    Component.onCompleted: {
        if (!previewMode && isConfigured) {
            refreshAll()
        }
    }

    Timer {
        interval: 15000
        repeat: true
        running: !haRoot.previewMode && haRoot.isConfigured
        onTriggered: haRoot.refreshAll()
    }

    Timer {
        id: postRefreshTimer
        interval: 350
        repeat: false
        onTriggered: haRoot.refreshAll()
    }

    function domainOf(entityId) {
        const dot = entityId.indexOf(".")
        return dot > 0 ? entityId.slice(0, dot) : ""
    }

    function fallbackName(entityId) {
        const dot = entityId.indexOf(".")
        const slug = dot > 0 ? entityId.slice(dot + 1) : entityId
        return slug.replace(/_/g, " ").replace(/\b\w/g, c => c.toUpperCase())
    }

    function isEntityActive(st) {
        return st === "on" || st === "playing" || st === "open" || st === "heat" || st === "cool" || st === "unlocked"
    }

    function formatState(info) {
        if (!info || info.state === undefined || info.state === "") {
            return "—"
        }
        const st = String(info.state)
        if (info.domain === "scene" || info.domain === "script") {
            return "Tap to run"
        }
        if (info.unit && info.unit !== "") {
            return st + info.unit
        }
        return st.charAt(0).toUpperCase() + st.slice(1)
    }

    function tileAccentColor(domain) {
        if (dimmed) {
            return isDark ? "#b4b4ba" : "#6e6e73"
        }
        if (domain === "light") {
            return "#ff9f0a"
        }
        if (domain === "scene" || domain === "script") {
            return "#5856d6"
        }
        if (domain === "lock") {
            return "#30d158"
        }
        return accentColor
    }

    function glyphFor(domain) {
        if (domain === "light") return "💡"
        if (domain === "switch" || domain === "input_boolean") return "⏻"
        if (domain === "fan") return "🌀"
        if (domain === "scene" || domain === "script") return "▶"
        if (domain === "lock") return "🔒"
        if (domain === "sensor") return "◉"
        if (domain === "binary_sensor") return "◈"
        return "•"
    }

    function refreshAll() {
        if (previewMode || !isConfigured) {
            return
        }
        polling = true
        lastError = ""
        let pending = entityList.length
        for (let i = 0; i < entityList.length; i++) {
            fetchEntity(entityList[i].entityId, () => {
                pending -= 1
                if (pending <= 0) {
                    haRoot.polling = false
                }
            })
        }
    }

    function fetchEntity(entityId, done) {
        const xhr = new XMLHttpRequest()
        xhr.open("GET", baseUrl + "/api/states/" + encodeURIComponent(entityId))
        xhr.setRequestHeader("Authorization", "Bearer " + bearerToken)
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            if (xhr.status === 200) {
                try {
                    const data = JSON.parse(xhr.responseText)
                    const attrs = data.attributes ?? ({})
                    const next = Object.assign({}, haRoot.statesMap)
                    next[entityId] = {
                        state: String(data.state ?? ""),
                        friendlyName: String(attrs.friendly_name ?? ""),
                        unit: String(attrs.unit_of_measurement ?? ""),
                        domain: haRoot.domainOf(entityId)
                    }
                    haRoot.statesMap = next
                } catch (e) {
                    haRoot.lastError = "Parse error"
                }
            } else if (xhr.status === 401 || xhr.status === 403) {
                haRoot.lastError = "Auth failed"
            } else if (xhr.status === 0) {
                haRoot.lastError = "Offline"
            }
            if (done) {
                done()
            }
        }
        xhr.send()
    }

    function activateEntity(entityId) {
        if (previewMode || !isConfigured) {
            return
        }
        const domain = domainOf(entityId)
        const info = statesMap[entityId]
        let service = ""
        if (domain === "light" || domain === "switch" || domain === "fan" || domain === "input_boolean") {
            service = "toggle"
        } else if (domain === "scene" || domain === "script") {
            service = "turn_on"
        } else if (domain === "lock") {
            service = (info && info.state === "unlocked") ? "lock" : "unlock"
        } else {
            fetchEntity(entityId, null)
            return
        }

        const xhr = new XMLHttpRequest()
        xhr.open("POST", baseUrl + "/api/services/" + domain + "/" + service)
        xhr.setRequestHeader("Authorization", "Bearer " + bearerToken)
        xhr.setRequestHeader("Content-Type", "application/json")
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            if (xhr.status >= 200 && xhr.status < 300) {
                postRefreshTimer.restart()
            } else if (xhr.status === 401 || xhr.status === 403) {
                haRoot.lastError = "Auth failed"
            }
        }
        xhr.send(JSON.stringify({ entity_id: entityId }))
    }

    // Unconfigured / missing token setup prompt.
    Column {
        visible: !haRoot.isConfigured
        anchors.centerIn: parent
        width: parent.width - 28
        spacing: 7

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Home Assistant"
            color: haRoot.fgPrimary
            font.family: haRoot.family
            font.pixelSize: 13
            font.bold: true
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: haRoot.baseUrl === ""
                ? "Set URL, entities, and Home Assistant token in settings"
                : (!haRoot.hasValidBaseUrl
                    ? "Use an https:// URL (or enable LAN HTTP in settings)"
                    : (haRoot.bearerToken === ""
                        ? "Add your Home Assistant token in widget settings (stored in Keyring)"
                        : "Add one or more entity IDs"))
            color: haRoot.fgSecondary
            font.family: haRoot.family
            font.pixelSize: 10
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: cfgLbl.implicitWidth + 22
            height: 24
            radius: 12
            color: haRoot.accentColor

            Text {
                id: cfgLbl
                anchors.centerIn: parent
                text: "Configure…"
                color: "#ffffff"
                font.family: haRoot.family
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (haRoot.requestConfigure) {
                        haRoot.requestConfigure()
                    }
                }
            }
        }
    }

    // Configured layout.
    Column {
        visible: haRoot.isConfigured
        anchors.fill: parent
        anchors.margins: haRoot.isSmall ? 12 : 14
        spacing: 8

        // Header row (Medium / Large).
        Row {
            visible: !haRoot.isSmall
            width: parent.width

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: haRoot.lastError !== "" ? ("Home · " + haRoot.lastError) : "Home"
                color: haRoot.lastError !== "" ? "#ff453a" : haRoot.fgPrimary
                font.family: haRoot.family
                font.pixelSize: 13
                font.bold: true
            }

            Item {
                width: Math.max(0, parent.width - parent.children[0].implicitWidth - refreshBtn.width)
                height: 1
            }

            Rectangle {
                id: refreshBtn
                visible: !haRoot.previewMode
                width: 22
                height: 22
                radius: 11
                color: refreshArea.containsMouse
                    ? (haRoot.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
                    : (haRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

                Text {
                    anchors.centerIn: parent
                    text: haRoot.polling ? "…" : "↻"
                    color: haRoot.fgPrimary
                    font.family: haRoot.family
                    font.pixelSize: 12
                }
                MouseArea {
                    id: refreshArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: haRoot.refreshAll()
                }
            }
        }

        // Entity grid.
        Grid {
            width: parent.width
            columns: haRoot.isSmall ? 1 : 2
            rowSpacing: 8
            columnSpacing: 8

            readonly property int rowCount: Math.max(1, Math.ceil(haRoot.visibleEntities.length / columns))
            readonly property real tileWidth: columns === 1
                ? width
                : Math.floor((width - columnSpacing * (columns - 1)) / columns)
            readonly property real availHeight: parent.height - (haRoot.isSmall ? 0 : 30)
            readonly property real tileHeight: Math.max(48, Math.floor((availHeight - rowSpacing * (rowCount - 1)) / rowCount))

            Repeater {
                model: haRoot.visibleEntities

                Rectangle {
                    id: tile
                    required property var modelData
                    readonly property string entityId: modelData.entityId
                    readonly property var info: haRoot.statesMap[entityId] ?? null
                    readonly property string domain: info?.domain ?? haRoot.domainOf(entityId)
                    readonly property bool active: info !== null && haRoot.isEntityActive(info.state)
                    readonly property string title: modelData.label !== ""
                        ? modelData.label
                        : (info && info.friendlyName !== "" ? info.friendlyName : haRoot.fallbackName(entityId))
                    readonly property color activeCol: haRoot.tileAccentColor(domain)

                    width: parent.tileWidth
                    height: parent.tileHeight
                    radius: 12
                    color: active
                        ? activeCol
                        : (tileArea.containsMouse
                            ? (haRoot.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10))
                            : (haRoot.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)))
                    border.width: 1
                    border.color: active
                        ? Qt.rgba(1, 1, 1, 0.28)
                        : (haRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08))
                    Behavior on color { ColorAnimation { duration: 160 } }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: haRoot.glyphFor(tile.domain)
                            color: tile.active ? "#ffffff" : haRoot.fgPrimary
                            font.pixelSize: 15
                        }

                        Column {
                            width: parent.width - 26
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1

                            Text {
                                textFormat: Text.PlainText
                                width: parent.width
                                elide: Text.ElideRight
                                text: tile.title
                                color: tile.active ? "#ffffff" : haRoot.fgPrimary
                                font.family: haRoot.family
                                font.pixelSize: 11
                                font.bold: true
                            }
                            Text {
                                textFormat: Text.PlainText
                                width: parent.width
                                elide: Text.ElideRight
                                text: haRoot.formatState(tile.info)
                                color: tile.active ? Qt.rgba(1, 1, 1, 0.86) : haRoot.fgSecondary
                                font.family: haRoot.family
                                font.pixelSize: 10
                            }
                        }
                    }

                    MouseArea {
                        id: tileArea
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: haRoot.activateEntity(tile.entityId)
                    }
                }
            }
        }
    }
}
