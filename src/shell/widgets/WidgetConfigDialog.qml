// Overlay configuration modal for configurable desktop widgets (Weather, Sticky Notes, Photos).

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Shell.Native
import "../ThemeValues.js" as ThemeValues
import "WidgetLayout.js" as WidgetLayout

PanelWindow {
    id: cfgDialog

    required property var settings
    required property var choices
    property var workspaceService: null

    property bool open: false
    property string widgetId: ""
    property string widgetType: ""
    property string widgetTitle: "Configure Widget"

    // Weather draft fields.
    property string weatherSearchText: ""
    property bool weatherSearching: false
    property string weatherSearchError: ""
    property var weatherResults: []
    property string selectedLocName: ""
    property var selectedLat: undefined
    property var selectedLon: undefined
    property string weatherUnit: "C"

    // Sticky note draft fields.
    property string noteTitle: "Notes"
    property string noteColor: "yellow"
    property string noteText: ""

    // Photos draft fields.
    property string photoPath: ""
    property int photoIntervalSec: 300
    property string photoFit: "cover"

    // Home Assistant draft fields (token is stored in System Keyring, never in config).
    property string haUrl: ""
    property string haTokenFile: "~/.config/mavernix/ha-token"
    property string haTokenInput: ""
    property bool haTokenSaved: false
    property string haTokenStatus: ""
    property bool haAllowInsecureHttp: false
    property string haEntitiesText: ""
    property bool haFetching: false
    property string haFetchError: ""
    property var haFoundEntities: []
    property bool findMyShowMap: true

    // Stocks / News / Podcasts draft fields.
    property string stocksSymbolsText: ""
    property string feedsText: ""

    // Reminders draft fields.
    property string remTitle: ""
    property string remDue: ""
    property string remListId: ""
    property string remFilterListId: ""
    property string remStatus: ""
    property bool remStatusError: false

    // Contacts draft fields.
    property string contactsSearch: ""
    property var contactsPinned: []

    Connections {
        target: cfgDialog.workspaceService
        function onTaskCreated(ok, message) {
            cfgDialog.remStatusError = !ok
            cfgDialog.remStatus = message
            if (ok) {
                cfgDialog.remTitle = ""
                cfgDialog.remDue = ""
            }
        }
    }

    function filteredContactsForPicker() {
        if (!workspaceService) {
            return []
        }
        const all = WidgetLayout.toArray(workspaceService.contacts)
        const q = contactsSearch.trim().toLowerCase()
        if (q === "") {
            return all.slice(0, 60)
        }
        return all.filter(c => {
            if (!c) return false
            return String(c.name ?? "").toLowerCase().includes(q)
                || String(c.email ?? "").toLowerCase().includes(q)
                || String(c.phone ?? "").toLowerCase().includes(q)
        }).slice(0, 60)
    }

    function togglePinnedContact(resourceId) {
        const next = WidgetLayout.toArray(contactsPinned)
        const idx = next.indexOf(resourceId)
        if (idx >= 0) {
            next.splice(idx, 1)
        } else if (next.length < 8) {
            next.push(resourceId)
        }
        contactsPinned = next
    }

    function submitReminder() {
        if (!workspaceService) {
            remStatusError = true
            remStatus = "Google Tasks service unavailable."
            return
        }
        if (remTitle.trim() === "") {
            remStatusError = true
            remStatus = "Enter a reminder title."
            return
        }
        remStatusError = false
        remStatus = "Adding…"
        workspaceService.createTask(remListId, remTitle.trim(), remDue.trim())
    }

    SecretVault {
        id: haSecretVault
    }

    readonly property color menuBg: ThemeValues.color(settings.theme?.menu?.background ?? "#f4f4f6")
    readonly property bool isDark: (0.299 * menuBg.r + 0.587 * menuBg.g + 0.114 * menuBg.b) < 0.5
    readonly property color accentColor: {
        const userAccent = choices.value("theme", "accent")
        if (typeof userAccent === "string" && userAccent.startsWith("#")) {
            return userAccent
        }
        return ThemeValues.color(settings.theme?.controls?.highlight_color ?? "#007aff")
    }
    readonly property string family: settings.theme?.fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"
    readonly property color fieldBg: isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)
    readonly property color fieldBorder: isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.14)

    function openFor(id) {
        const items = WidgetLayout.toArray(choices.value("desktop_widgets", "items"))
        const entry = items.find(w => w && w.id === id)
        if (!entry) {
            return
        }
        widgetId = entry.id
        widgetType = entry.type
        const cfg = entry.config ?? ({})

        if (widgetType === "weather") {
            widgetTitle = "Weather Settings"
            weatherSearchText = cfg.locationName ?? ""
            weatherResults = []
            weatherSearchError = ""
            weatherSearching = false
            selectedLocName = cfg.locationName ?? ""
            selectedLat = cfg.latitude
            selectedLon = cfg.longitude
            weatherUnit = cfg.unit === "F" ? "F" : "C"
        } else if (widgetType === "sticky_note") {
            widgetTitle = "Edit Note"
            noteTitle = cfg.title || "Notes"
            noteColor = cfg.color || "yellow"
            noteText = cfg.text ?? ""
        } else if (widgetType === "photos") {
            widgetTitle = "Photos Settings"
            photoPath = cfg.path ?? ""
            photoIntervalSec = (cfg.intervalSec !== undefined && !isNaN(Number(cfg.intervalSec)))
                ? Number(cfg.intervalSec) : 300
            photoFit = cfg.fit === "contain" ? "contain" : "cover"
        } else if (widgetType === "home_assistant") {
            widgetTitle = "Home Assistant Settings"
            haUrl = String(cfg.url ?? "")
            haTokenFile = String(cfg.tokenFile ?? "~/.config/mavernix/ha-token")
            haTokenInput = ""
            haTokenStatus = ""
            haAllowInsecureHttp = (cfg.allowInsecureHttp === true)
            haTokenSaved = haSecretVault.readHomeAssistantToken(haTokenFile) !== ""
            const ents = WidgetLayout.toArray(cfg.entities)
            haEntitiesText = ents.map(e => typeof e === "string" ? e : (e?.entityId ?? "")).filter(Boolean).join(", ")
            haFetching = false
            haFetchError = ""
            haFoundEntities = []
        } else if (widgetType === "find_my") {
            widgetTitle = "Find My (Home Assistant)"
            let defaultUrl = String(cfg.url ?? "")
            let defaultInsecure = (cfg.allowInsecureHttp === true)
            if (defaultUrl === "") {
                const otherHa = items.find(w => w && (w.type === "home_assistant" || w.type === "find_my") && w.config && w.config.url)
                if (otherHa) {
                    defaultUrl = String(otherHa.config.url ?? "")
                    defaultInsecure = (otherHa.config.allowInsecureHttp === true)
                }
            }
            haUrl = defaultUrl
            haTokenFile = String(cfg.tokenFile ?? "~/.config/mavernix/ha-token")
            haTokenInput = ""
            haTokenStatus = ""
            haAllowInsecureHttp = defaultInsecure
            haTokenSaved = haSecretVault.readHomeAssistantToken(haTokenFile) !== ""
            const ents = WidgetLayout.toArray(cfg.entities)
            haEntitiesText = ents.map(e => typeof e === "string" ? e : (e?.entityId ?? "")).filter(Boolean).join(", ")
            findMyShowMap = (cfg.showMap !== false)
            haFetching = false
            haFetchError = ""
            haFoundEntities = []
        } else if (widgetType === "stocks") {
            const rawSyms = WidgetLayout.toArray(cfg.symbols)
            widgetTitle = "Stocks Watchlist"
            const syms = rawSyms.length > 0 ? rawSyms : ["AAPL", "MSFT", "NVDA", "BTC-USD"]
            stocksSymbolsText = syms.join(", ")
        } else if (widgetType === "news") {
            const rawFeeds = WidgetLayout.toArray(cfg.feeds)
            widgetTitle = "News Feeds (RSS / Atom)"
            const feeds = rawFeeds.length > 0
                ? rawFeeds : ["https://feeds.bbci.co.uk/news/world/rss.xml", "https://www.rnz.co.nz/rss/national.xml"]
            feedsText = feeds.join("\n")
        } else if (widgetType === "podcasts") {
            widgetTitle = "Podcast RSS Feeds"
            const feeds = WidgetLayout.toArray(cfg.feeds)
            feedsText = feeds.join("\n")
        } else if (widgetType === "reminders") {
            widgetTitle = "Reminders"
            remTitle = ""
            remDue = ""
            remStatus = ""
            remStatusError = false
            remFilterListId = String(cfg.listId ?? "")
            const lists = workspaceService ? WidgetLayout.toArray(workspaceService.taskLists) : []
            remListId = remFilterListId !== "" ? remFilterListId : (lists.length > 0 ? String(lists[0].id ?? "") : "")
        } else if (widgetType === "contacts") {
            widgetTitle = "Contacts Settings"
            contactsSearch = ""
            contactsPinned = WidgetLayout.toArray(cfg.pinned)
        } else {
            return
        }

        open = true
        Qt.callLater(() => {
            if (widgetType === "weather") {
                weatherSearchInput.forceActiveFocus()
            } else if (widgetType === "sticky_note") {
                noteBodyEdit.forceActiveFocus()
            } else if (widgetType === "photos") {
                photoPathInput.forceActiveFocus()
            } else if (widgetType === "home_assistant" || widgetType === "find_my") {
                haUrlInput.forceActiveFocus()
            } else if (widgetType === "stocks") {
                stocksInput.forceActiveFocus()
            } else if (widgetType === "news" || widgetType === "podcasts") {
                feedsEdit.forceActiveFocus()
            } else if (widgetType === "reminders") {
                remTitleInput.forceActiveFocus()
            } else if (widgetType === "contacts") {
                contactsSearchInput.forceActiveFocus()
            }
        })
    }

    function toggleFeedUrl(url) {
        const lines = feedsText.split("\n").map(s => s.trim()).filter(Boolean)
        const idx = lines.indexOf(url)
        if (idx >= 0) {
            lines.splice(idx, 1)
        } else {
            lines.push(url)
        }
        feedsText = lines.join("\n")
    }

    function parsedHaEntities() {
        return haEntitiesText
            .split(",")
            .map(s => s.trim())
            .filter(s => s.length > 0 && s.indexOf(".") > 0)
    }

    function toggleHaEntity(entityId) {
        const current = parsedHaEntities()
        const idx = current.indexOf(entityId)
        if (idx >= 0) {
            current.splice(idx, 1)
        } else if (current.length < 8) {
            current.push(entityId)
        }
        haEntitiesText = current.join(", ")
    }

    function fetchHaEntities() {
        let base = haUrl.trim()
        while (base.endsWith("/")) {
            base = base.slice(0, -1)
        }
        if (base === "") {
            haFetchError = "Enter your Home Assistant URL first."
            return
        }
        const urlOk = haAllowInsecureHttp
            ? WidgetLayout.isSafeHttpUrl(base)
            : WidgetLayout.isSafeHttpsUrl(base)
        if (!urlOk) {
            haFetchError = "Use an https:// URL (e.g. https://has.osbornes.nz) or enable LAN HTTP below."
            return
        }
        let tok = haTokenInput.trim()
        if (tok !== "") {
            if (haSecretVault.saveHomeAssistantToken(tok)) {
                haTokenSaved = true
                haTokenInput = ""
                haTokenStatus = "Saved to System Keyring."
            }
        } else {
            tok = haSecretVault.readHomeAssistantToken(haTokenFile)
        }
        if (tok === "") {
            haFetchError = "Save a Home Assistant token to your System Keyring first."
            return
        }
        haFetching = true
        haFetchError = ""
        haFoundEntities = []
        const xhr = new XMLHttpRequest()
        xhr.open("GET", base + "/api/states")
        xhr.setRequestHeader("Authorization", "Bearer " + tok)
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            cfgDialog.haFetching = false
            if (xhr.status === 401 || xhr.status === 403) {
                cfgDialog.haFetchError = "Authentication failed (check token file)."
                return
            }
            if (xhr.status !== 200) {
                cfgDialog.haFetchError = "Could not connect to Home Assistant."
                return
            }
            try {
                const list = JSON.parse(xhr.responseText)
                const isFindMy = (cfgDialog.widgetType === "find_my")
                const allowed = isFindMy
                    ? { person: true, device_tracker: true }
                    : { light: true, switch: true, fan: true, scene: true, script: true, lock: true, sensor: true, binary_sensor: true, input_boolean: true }
                const filtered = []
                for (let i = 0; i < list.length; i++) {
                    const item = list[i]
                    const id = String(item.entity_id ?? "")
                    const domain = id.split(".")[0]
                    if (allowed[domain]) {
                        filtered.push({
                            entityId: id,
                            name: String(item.attributes?.friendly_name ?? id),
                            state: String(item.state ?? "")
                        })
                    }
                }
                filtered.sort((a, b) => {
                    if (isFindMy) {
                        const aPerson = a.entityId.startsWith("person.") ? 0 : 1
                        const bPerson = b.entityId.startsWith("person.") ? 0 : 1
                        if (aPerson !== bPerson) {
                            return aPerson - bPerson
                        }
                    }
                    return a.entityId.localeCompare(b.entityId)
                })
                cfgDialog.haFoundEntities = filtered.slice(0, 60)
            } catch (e) {
                cfgDialog.haFetchError = "Unexpected response from Home Assistant."
            }
        }
        xhr.send()
    }

    function searchCity() {
        const q = weatherSearchText.trim()
        if (q === "") {
            return
        }
        weatherSearching = true
        weatherSearchError = ""
        weatherResults = []
        const url = "https://geocoding-api.open-meteo.com/v1/search?name="
            + encodeURIComponent(q) + "&count=5&language=en&format=json"
        const xhr = new XMLHttpRequest()
        xhr.open("GET", url)
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            cfgDialog.weatherSearching = false
            if (xhr.status !== 200) {
                cfgDialog.weatherSearchError = "Could not reach Open-Meteo geocoding."
                return
            }
            try {
                const json = JSON.parse(xhr.responseText)
                const list = Array.isArray(json.results) ? json.results : []
                if (list.length === 0) {
                    cfgDialog.weatherSearchError = "No matching cities found."
                }
                cfgDialog.weatherResults = list
            } catch (e) {
                cfgDialog.weatherSearchError = "Unexpected response from geocoding service."
            }
        }
        xhr.send()
    }

    function save() {
        const items = WidgetLayout.toArray(choices.value("desktop_widgets", "items"))
        let newCfg = {}

        if (widgetType === "weather") {
            newCfg = {
                locationName: selectedLocName,
                latitude: selectedLat,
                longitude: selectedLon,
                unit: weatherUnit
            }
        } else if (widgetType === "sticky_note") {
            newCfg = {
                title: noteTitle.trim() || "Notes",
                color: noteColor,
                text: noteText
            }
        } else if (widgetType === "photos") {
            newCfg = {
                path: photoPath.trim(),
                intervalSec: photoIntervalSec,
                fit: photoFit
            }
        } else if (widgetType === "home_assistant") {
            let base = haUrl.trim()
            while (base.endsWith("/")) {
                base = base.slice(0, -1)
            }
            if (haTokenInput.trim() !== "") {
                haSecretVault.saveHomeAssistantToken(haTokenInput.trim())
                haTokenInput = ""
            }
            newCfg = {
                url: base,
                tokenFile: haTokenFile.trim() || "~/.config/mavernix/ha-token",
                allowInsecureHttp: haAllowInsecureHttp,
                entities: parsedHaEntities()
            }
        } else if (widgetType === "find_my") {
            let base = haUrl.trim()
            while (base.endsWith("/")) {
                base = base.slice(0, -1)
            }
            if (haTokenInput.trim() !== "") {
                haSecretVault.saveHomeAssistantToken(haTokenInput.trim())
                haTokenInput = ""
            }
            newCfg = {
                url: base,
                tokenFile: haTokenFile.trim() || "~/.config/mavernix/ha-token",
                allowInsecureHttp: haAllowInsecureHttp,
                entities: parsedHaEntities(),
                showMap: findMyShowMap
            }
        } else if (widgetType === "stocks") {
            const syms = stocksSymbolsText
                .split(",")
                .map(s => s.trim().toUpperCase())
                .filter(Boolean)
                .slice(0, 6)
            newCfg = { symbols: syms }
        } else if (widgetType === "news" || widgetType === "podcasts") {
            const urls = feedsText
                .split("\n")
                .map(s => s.trim())
                .filter(Boolean)
            newCfg = { feeds: urls }
        } else if (widgetType === "reminders") {
            newCfg = { listId: remFilterListId }
        } else if (widgetType === "contacts") {
            newCfg = { pinned: WidgetLayout.toArray(contactsPinned) }
        }

        const next = items.map(entry => {
            if (entry && entry.id === widgetId) {
                return Object.assign({}, entry, { config: newCfg })
            }
            return entry
        })
        choices.set("desktop_widgets", "items", next)
        open = false
    }

    visible: open
    exclusionMode: ExclusionMode.Ignore
    anchors {
        top: true
        bottom: true
        left: true
        right: true
    }
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: open ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
    WlrLayershell.namespace: "desktop-widget-config"
    color: "transparent"

    // Dimmed click-to-dismiss backdrop.
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.36)

        MouseArea {
            anchors.fill: parent
            onClicked: cfgDialog.open = false
        }
    }

    // Centered modal card.
    Rectangle {
        id: modalCard
        anchors.centerIn: parent
        width: 420
        height: cardCol.implicitHeight + 36
        radius: 18
        color: cfgDialog.isDark ? Qt.rgba(0.14, 0.15, 0.17, 0.96) : Qt.rgba(0.96, 0.96, 0.98, 0.97)
        border.width: 1
        border.color: cfgDialog.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.14)

        Keys.onEscapePressed: cfgDialog.open = false

        MouseArea {
            anchors.fill: parent
        }

        Column {
            id: cardCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            spacing: 14

            Text {
                text: cfgDialog.widgetTitle
                color: cfgDialog.fgPrimary
                font.family: cfgDialog.family
                font.pixelSize: 16
                font.bold: true
            }

            // --- Weather Config ---
            Column {
                visible: cfgDialog.widgetType === "weather"
                width: parent.width
                spacing: 10

                Text {
                    text: "City or location"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Row {
                    width: parent.width
                    spacing: 8

                    Rectangle {
                        width: parent.width - searchBtn.width - 8
                        height: 32
                        radius: 8
                        color: cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.fieldBorder

                        TextInput {
                            id: weatherSearchInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            text: cfgDialog.weatherSearchText
                            onTextChanged: cfgDialog.weatherSearchText = text
                            onAccepted: cfgDialog.searchCity()
                            color: cfgDialog.fgPrimary
                            selectionColor: cfgDialog.accentColor
                            font.family: cfgDialog.family
                            font.pixelSize: 12
                            clip: true
                        }
                    }

                    Rectangle {
                        id: searchBtn
                        width: 72
                        height: 32
                        radius: 8
                        color: cfgDialog.accentColor

                        Text {
                            anchors.centerIn: parent
                            text: cfgDialog.weatherSearching ? "…" : "Search"
                            color: "#ffffff"
                            font.family: cfgDialog.family
                            font.pixelSize: 12
                            font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: cfgDialog.searchCity()
                        }
                    }
                }

                Text {
                    visible: cfgDialog.weatherSearchError !== ""
                    text: cfgDialog.weatherSearchError
                    color: "#ff453a"
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                }

                Column {
                    visible: cfgDialog.weatherResults.length > 0
                    width: parent.width
                    spacing: 4

                    Repeater {
                        model: cfgDialog.weatherResults
                        Rectangle {
                            required property var modelData
                            readonly property string label: {
                                const parts = [modelData.name]
                                if (modelData.admin1) {
                                    parts.push(modelData.admin1)
                                }
                                if (modelData.country) {
                                    parts.push(modelData.country)
                                }
                                return parts.join(", ")
                            }
                            readonly property bool chosen:
                                cfgDialog.selectedLat === modelData.latitude &&
                                cfgDialog.selectedLon === modelData.longitude
                            width: parent.width
                            height: 30
                            radius: 8
                            color: chosen
                                ? cfgDialog.accentColor
                                : (resArea.containsMouse ? cfgDialog.fieldBorder : cfgDialog.fieldBg)

                            Text {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                                text: parent.label
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: resArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    cfgDialog.selectedLocName = modelData.name
                                    cfgDialog.selectedLat = modelData.latitude
                                    cfgDialog.selectedLon = modelData.longitude
                                }
                            }
                        }
                    }
                }

                Text {
                    visible: cfgDialog.selectedLocName !== "" && cfgDialog.selectedLat !== undefined
                    text: "Selected: " + cfgDialog.selectedLocName
                        + " (" + Number(cfgDialog.selectedLat).toFixed(2) + ", " + Number(cfgDialog.selectedLon).toFixed(2) + ")"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                }

                Row {
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Temperature unit:"
                        color: cfgDialog.fgSecondary
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                    }
                    Repeater {
                        model: [{ label: "°C", val: "C" }, { label: "°F", val: "F" }]
                        Rectangle {
                            required property var modelData
                            readonly property bool chosen: cfgDialog.weatherUnit === modelData.val
                            width: 44
                            height: 26
                            radius: 8
                            color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                            Text {
                                anchors.centerIn: parent
                                text: modelData.label
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 12
                                font.bold: parent.chosen
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.weatherUnit = modelData.val
                            }
                        }
                    }
                }
            }

            // --- Sticky Note Config ---
            Column {
                visible: cfgDialog.widgetType === "sticky_note"
                width: parent.width
                spacing: 10

                Row {
                    width: parent.width
                    spacing: 10

                    Rectangle {
                        width: parent.width - swatchRow.width - 10
                        height: 32
                        radius: 8
                        color: cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.fieldBorder

                        TextInput {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            text: cfgDialog.noteTitle
                            onTextChanged: cfgDialog.noteTitle = text
                            color: cfgDialog.fgPrimary
                            selectionColor: cfgDialog.accentColor
                            font.family: cfgDialog.family
                            font.pixelSize: 12
                            font.bold: true
                            clip: true
                        }
                    }

                    Row {
                        id: swatchRow
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Repeater {
                            model: [
                                { key: "yellow", col: "#f7de68" },
                                { key: "blue",   col: "#8ec5ff" },
                                { key: "green",  col: "#8ce09e" },
                                { key: "pink",   col: "#f7a4c0" },
                                { key: "glass",  col: "#8e8e93" }
                            ]
                            Rectangle {
                                required property var modelData
                                readonly property bool chosen: cfgDialog.noteColor === modelData.key
                                width: 22
                                height: 22
                                radius: 11
                                color: modelData.col
                                border.width: chosen ? 2 : 1
                                border.color: chosen ? cfgDialog.fgPrimary : Qt.rgba(0, 0, 0, 0.25)

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: cfgDialog.noteColor = modelData.key
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 150
                    radius: 10
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 10
                        contentWidth: width
                        contentHeight: Math.max(height, noteBodyEdit.contentHeight)
                        clip: true

                        TextEdit {
                            id: noteBodyEdit
                            width: parent.width
                            height: Math.max(parent.height, contentHeight)
                            text: cfgDialog.noteText
                            onTextChanged: cfgDialog.noteText = text
                            wrapMode: TextEdit.Wrap
                            color: cfgDialog.fgPrimary
                            selectionColor: cfgDialog.accentColor
                            font.family: cfgDialog.family
                            font.pixelSize: 13
                            Keys.onEscapePressed: cfgDialog.open = false
                        }
                    }
                }
            }

            // --- Photos Config ---
            Column {
                visible: cfgDialog.widgetType === "photos"
                width: parent.width
                spacing: 10

                Text {
                    text: "Image file or folder path"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 8
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    TextInput {
                        id: photoPathInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        text: cfgDialog.photoPath
                        onTextChanged: cfgDialog.photoPath = text
                        color: cfgDialog.fgPrimary
                        selectionColor: cfgDialog.accentColor
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                        clip: true
                    }
                }

                Row {
                    spacing: 6
                    Repeater {
                        model: [
                            { label: "Pictures", val: "~/Pictures" },
                            { label: "Desktop", val: "~/Desktop" },
                            { label: "Wallpapers", val: "~/Pictures/Wallpapers" }
                        ]
                        Rectangle {
                            required property var modelData
                            width: chipLbl.implicitWidth + 18
                            height: 24
                            radius: 12
                            color: cfgDialog.fieldBg
                            border.width: 1
                            border.color: cfgDialog.fieldBorder

                            Text {
                                id: chipLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                color: cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.photoPath = modelData.val
                            }
                        }
                    }
                }

                Row {
                    spacing: 6
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Cycle:"
                        color: cfgDialog.fgSecondary
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                    }
                    Repeater {
                        model: [
                            { label: "Manual", val: 0 },
                            { label: "30s", val: 30 },
                            { label: "5m", val: 300 },
                            { label: "30m", val: 1800 },
                            { label: "1h", val: 3600 }
                        ]
                        Rectangle {
                            required property var modelData
                            readonly property bool chosen: cfgDialog.photoIntervalSec === modelData.val
                            width: ivLbl.implicitWidth + 14
                            height: 24
                            radius: 8
                            color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                            Text {
                                id: ivLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 11
                                font.bold: parent.chosen
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.photoIntervalSec = modelData.val
                            }
                        }
                    }
                }

                Row {
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Framing:"
                        color: cfgDialog.fgSecondary
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                    }
                    Repeater {
                        model: [
                            { label: "Fill", val: "cover" },
                            { label: "Fit", val: "contain" }
                        ]
                        Rectangle {
                            required property var modelData
                            readonly property bool chosen: cfgDialog.photoFit === modelData.val
                            width: fitLbl.implicitWidth + 20
                            height: 24
                            radius: 8
                            color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                            Text {
                                id: fitLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 11
                                font.bold: parent.chosen
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.photoFit = modelData.val
                            }
                        }
                    }
                }
            }

            // --- Home Assistant / Find My Config ---
            Column {
                visible: cfgDialog.widgetType === "home_assistant" || cfgDialog.widgetType === "find_my"
                width: parent.width
                spacing: 8

                Text {
                    text: "Home Assistant URL (HTTPS required by default)"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 8
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    TextInput {
                        id: haUrlInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        text: cfgDialog.haUrl
                        onTextChanged: cfgDialog.haUrl = text
                        color: cfgDialog.fgPrimary
                        selectionColor: cfgDialog.accentColor
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                        clip: true
                    }
                }

                Row {
                    width: parent.width
                    spacing: 8

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: cfgDialog.haAllowInsecureHttp ? "#ff9f0a" : cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.haAllowInsecureHttp ? "#ff9f0a" : cfgDialog.fieldBorder

                        Text {
                            anchors.centerIn: parent
                            visible: cfgDialog.haAllowInsecureHttp
                            text: "✓"
                            color: "#ffffff"
                            font.pixelSize: 11
                            font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: cfgDialog.haAllowInsecureHttp = !cfgDialog.haAllowInsecureHttp
                        }
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 26
                        wrapMode: Text.WordWrap
                        text: "Allow insecure HTTP (LAN only — sends bearer token unencrypted)"
                        color: cfgDialog.haAllowInsecureHttp ? "#ff9f0a" : cfgDialog.fgSecondary
                        font.family: cfgDialog.family
                        font.pixelSize: 10
                    }
                }

                Text {
                    text: cfgDialog.haTokenSaved
                        ? "Access token (stored in System Keyring ✓ — paste to replace)"
                        : "Access token (stored in System Keyring, never in settings)"
                    color: cfgDialog.haTokenSaved ? "#30d158" : cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Row {
                    width: parent.width
                    spacing: 8

                    Rectangle {
                        width: parent.width - saveTokBtn.width - fetchEntBtn.width - 16
                        height: 32
                        radius: 8
                        color: cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.fieldBorder

                        TextInput {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            echoMode: TextInput.Password
                            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase
                            text: cfgDialog.haTokenInput
                            onTextChanged: cfgDialog.haTokenInput = text
                            color: cfgDialog.fgPrimary
                            selectionColor: cfgDialog.accentColor
                            font.family: cfgDialog.family
                            font.pixelSize: 12
                            clip: true
                        }
                    }

                    Rectangle {
                        id: saveTokBtn
                        width: 68
                        height: 32
                        radius: 8
                        color: cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.fieldBorder

                        Text {
                            anchors.centerIn: parent
                            text: "Save Key"
                            color: cfgDialog.fgPrimary
                            font.family: cfgDialog.family
                            font.pixelSize: 11
                            font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                const t = cfgDialog.haTokenInput.trim()
                                if (t === "") {
                                    cfgDialog.haTokenStatus = "Paste a token first."
                                } else if (haSecretVault.saveHomeAssistantToken(t)) {
                                    cfgDialog.haTokenSaved = true
                                    cfgDialog.haTokenInput = ""
                                    cfgDialog.haTokenStatus = "Saved to System Keyring."
                                } else {
                                    cfgDialog.haTokenStatus = "Keyring unavailable."
                                }
                            }
                        }
                    }

                    Rectangle {
                        id: fetchEntBtn
                        width: 96
                        height: 32
                        radius: 8
                        color: cfgDialog.accentColor

                        Text {
                            anchors.centerIn: parent
                            text: cfgDialog.haFetching
                                ? "Loading…"
                                : (cfgDialog.widgetType === "find_my" ? "Fetch People" : "Fetch Entities")
                            color: "#ffffff"
                            font.family: cfgDialog.family
                            font.pixelSize: 11
                            font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: cfgDialog.fetchHaEntities()
                        }
                    }
                }

                Text {
                    visible: cfgDialog.haTokenStatus !== ""
                    text: cfgDialog.haTokenStatus
                    color: cfgDialog.haTokenSaved ? "#30d158" : "#ff9f0a"
                    font.family: cfgDialog.family
                    font.pixelSize: 10
                }

                Text {
                    visible: cfgDialog.haFetchError !== ""
                    text: cfgDialog.haFetchError
                    color: "#ff453a"
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                }

                Text {
                    text: cfgDialog.widgetType === "find_my"
                        ? "People & trackers (comma-separated, up to 8)"
                        : "Entities (comma-separated, up to 8)"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 8
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    TextInput {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        text: cfgDialog.haEntitiesText
                        onTextChanged: cfgDialog.haEntitiesText = text
                        color: cfgDialog.fgPrimary
                        selectionColor: cfgDialog.accentColor
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                        clip: true
                    }
                }

                Flickable {
                    visible: cfgDialog.haFoundEntities.length > 0
                    width: parent.width
                    height: 126
                    contentWidth: width
                    contentHeight: haEntCol.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Column {
                        id: haEntCol
                        width: parent.width
                        spacing: 4

                        Repeater {
                            model: cfgDialog.haFoundEntities
                            Rectangle {
                                required property var modelData
                                readonly property bool chosen: cfgDialog.parsedHaEntities().includes(modelData.entityId)
                                width: parent.width
                                height: 26
                                radius: 6
                                color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg

                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                    text: cfgDialog.widgetType === "find_my"
                                        ? (modelData.name + "  (" + modelData.entityId + ") · " + modelData.state)
                                        : (modelData.name + "  (" + modelData.entityId + ")")
                                    color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                    font.family: cfgDialog.family
                                    font.pixelSize: 11
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: cfgDialog.toggleHaEntity(modelData.entityId)
                                }
                            }
                        }
                    }
                }

                Row {
                    visible: cfgDialog.widgetType === "find_my"
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Show map:"
                        color: cfgDialog.fgSecondary
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                    }
                    Repeater {
                        model: [{ label: "On", val: true }, { label: "Off", val: false }]
                        Rectangle {
                            required property var modelData
                            readonly property bool chosen: cfgDialog.findMyShowMap === modelData.val
                            width: 48
                            height: 26
                            radius: 8
                            color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                            Text {
                                anchors.centerIn: parent
                                text: modelData.label
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 12
                                font.bold: parent.chosen
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.findMyShowMap = modelData.val
                            }
                        }
                    }
                }
            }

            // --- Stocks Config ---
            Column {
                visible: cfgDialog.widgetType === "stocks"
                width: parent.width
                spacing: 8

                Text {
                    text: "Ticker symbols (comma-separated, up to 6)"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 8
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    TextInput {
                        id: stocksInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        text: cfgDialog.stocksSymbolsText
                        onTextChanged: cfgDialog.stocksSymbolsText = text
                        color: cfgDialog.fgPrimary
                        selectionColor: cfgDialog.accentColor
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                        clip: true
                    }
                }

                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: [
                            { label: "Tech", val: "AAPL, MSFT, NVDA, GOOGL" },
                            { label: "Indices", val: "^GSPC, ^IXIC, ^NZ50, ^DJI" },
                            { label: "Crypto", val: "BTC-USD, ETH-USD, SOL-USD" },
                            { label: "NZD FX", val: "NZDUSD=X, NZDAUD=X, NZDEUR=X" }
                        ]
                        Rectangle {
                            required property var modelData
                            width: stkChipLbl.implicitWidth + 18
                            height: 24
                            radius: 12
                            color: cfgDialog.fieldBg
                            border.width: 1
                            border.color: cfgDialog.fieldBorder

                            Text {
                                id: stkChipLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                color: cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.stocksSymbolsText = modelData.val
                            }
                        }
                    }
                }
            }

            // --- News / Podcasts RSS Feeds Config ---
            Column {
                visible: cfgDialog.widgetType === "news" || cfgDialog.widgetType === "podcasts"
                width: parent.width
                spacing: 8

                Text {
                    text: "RSS / Atom feed URLs (one per line)"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    width: parent.width
                    height: 110
                    radius: 10
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 10
                        contentWidth: width
                        contentHeight: Math.max(height, feedsEdit.contentHeight)
                        clip: true

                        TextEdit {
                            id: feedsEdit
                            width: parent.width
                            height: Math.max(parent.height, contentHeight)
                            text: cfgDialog.feedsText
                            onTextChanged: cfgDialog.feedsText = text
                            wrapMode: TextEdit.NoWrap
                            color: cfgDialog.fgPrimary
                            selectionColor: cfgDialog.accentColor
                            font.family: cfgDialog.family
                            font.pixelSize: 11
                            Keys.onEscapePressed: cfgDialog.open = false
                        }
                    }
                }

                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: cfgDialog.widgetType === "news" ? [
                            { label: "BBC World", url: "https://feeds.bbci.co.uk/news/world/rss.xml" },
                            { label: "RNZ National", url: "https://www.rnz.co.nz/rss/national.xml" },
                            { label: "Ars Technica", url: "https://feeds.arstechnica.com/arstechnica/index" },
                            { label: "Hacker News", url: "https://hnrss.org/frontpage" }
                        ] : [
                            { label: "Darknet Diaries", url: "https://feeds.megaphone.fm/darknetdiaries" },
                            { label: "Linux Unplugged", url: "https://feeds.jupiterbroadcasting.com/lup" },
                            { label: "Hard Fork", url: "https://feeds.simplecast.com/l2i9YnTd" },
                            { label: "99% Invisible", url: "https://feeds.simplecast.com/BqbsxVfO" }
                        ]
                        Rectangle {
                            required property var modelData
                            readonly property bool chosen: cfgDialog.feedsText.split("\n").map(s => s.trim()).includes(modelData.url)
                            width: feedChipLbl.implicitWidth + 16
                            height: 24
                            radius: 12
                            color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                            border.width: 1
                            border.color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBorder

                            Text {
                                id: feedChipLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.toggleFeedUrl(modelData.url)
                            }
                        }
                    }
                }
            }

            // --- Reminders Config ---
            Column {
                visible: cfgDialog.widgetType === "reminders"
                width: parent.width
                spacing: 8

                Text {
                    text: "Quick-add reminder"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 8
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    Text {
                        visible: remTitleInput.text === ""
                        anchors.verticalCenter: parent.verticalCenter
                        x: 10
                        text: "Reminder title"
                        color: cfgDialog.fgSecondary
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                    }
                    TextInput {
                        id: remTitleInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        text: cfgDialog.remTitle
                        onTextChanged: cfgDialog.remTitle = text
                        onAccepted: cfgDialog.submitReminder()
                        color: cfgDialog.fgPrimary
                        selectionColor: cfgDialog.accentColor
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                        clip: true
                    }
                }

                Row {
                    width: parent.width
                    spacing: 8

                    Rectangle {
                        width: parent.width - addRemBtn.width - 8
                        height: 32
                        radius: 8
                        color: cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.fieldBorder

                        Text {
                            visible: remDueInput.text === ""
                            anchors.verticalCenter: parent.verticalCenter
                            x: 10
                            text: "Due date YYYY-MM-DD (optional)"
                            color: cfgDialog.fgSecondary
                            font.family: cfgDialog.family
                            font.pixelSize: 11
                        }
                        TextInput {
                            id: remDueInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            text: cfgDialog.remDue
                            onTextChanged: cfgDialog.remDue = text
                            onAccepted: cfgDialog.submitReminder()
                            color: cfgDialog.fgPrimary
                            selectionColor: cfgDialog.accentColor
                            font.family: cfgDialog.family
                            font.pixelSize: 12
                            clip: true
                        }
                    }

                    Rectangle {
                        id: addRemBtn
                        width: 112
                        height: 32
                        radius: 8
                        color: cfgDialog.accentColor

                        Text {
                            anchors.centerIn: parent
                            text: "Add Reminder"
                            color: "#ffffff"
                            font.family: cfgDialog.family
                            font.pixelSize: 11
                            font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: cfgDialog.submitReminder()
                        }
                    }
                }

                Text {
                    visible: cfgDialog.remStatus !== ""
                    text: cfgDialog.remStatus
                    color: cfgDialog.remStatusError ? "#ff453a" : "#30d158"
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                }

                Text {
                    visible: cfgDialog.workspaceService !== null && WidgetLayout.toArray(cfgDialog.workspaceService.taskLists).length > 0
                    text: "Add to list"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: cfgDialog.workspaceService ? WidgetLayout.toArray(cfgDialog.workspaceService.taskLists) : []
                        Rectangle {
                            required property var modelData
                            readonly property bool chosen: cfgDialog.remListId === modelData.id
                            width: addLstTxt.implicitWidth + 16
                            height: 24
                            radius: 12
                            color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                            border.width: 1
                            border.color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBorder

                            Text {
                                id: addLstTxt
                                anchors.centerIn: parent
                                text: modelData.title ?? "Tasks"
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.remListId = parent.modelData.id
                            }
                        }
                    }
                }

                Text {
                    text: "Show tasks from"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Flow {
                    width: parent.width
                    spacing: 6

                    Rectangle {
                        readonly property bool chosen: cfgDialog.remFilterListId === ""
                        width: allFltTxt.implicitWidth + 16
                        height: 24
                        radius: 12
                        color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                        border.width: 1
                        border.color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBorder

                        Text {
                            id: allFltTxt
                            anchors.centerIn: parent
                            text: "All Lists"
                            color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                            font.family: cfgDialog.family
                            font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: cfgDialog.remFilterListId = ""
                        }
                    }

                    Repeater {
                        model: cfgDialog.workspaceService ? WidgetLayout.toArray(cfgDialog.workspaceService.taskLists) : []
                        Rectangle {
                            required property var modelData
                            readonly property bool chosen: cfgDialog.remFilterListId === modelData.id
                            width: fltLstTxt.implicitWidth + 16
                            height: 24
                            radius: 12
                            color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg
                            border.width: 1
                            border.color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBorder

                            Text {
                                id: fltLstTxt
                                anchors.centerIn: parent
                                text: modelData.title ?? "Tasks"
                                color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                font.family: cfgDialog.family
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cfgDialog.remFilterListId = parent.modelData.id
                            }
                        }
                    }
                }
            }

            // --- Contacts Config ---
            Column {
                visible: cfgDialog.widgetType === "contacts"
                width: parent.width
                spacing: 8

                Text {
                    text: "Pin favourite contacts (up to 8; empty = starred/top)"
                    color: cfgDialog.fgSecondary
                    font.family: cfgDialog.family
                    font.pixelSize: 11
                    font.bold: true
                }

                Row {
                    width: parent.width
                    spacing: 8

                    Rectangle {
                        width: parent.width - clrPinBtn.width - 8
                        height: 32
                        radius: 8
                        color: cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.fieldBorder

                        Text {
                            visible: contactsSearchInput.text === ""
                            anchors.verticalCenter: parent.verticalCenter
                            x: 10
                            text: "Search contacts…"
                            color: cfgDialog.fgSecondary
                            font.family: cfgDialog.family
                            font.pixelSize: 12
                        }
                        TextInput {
                            id: contactsSearchInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            text: cfgDialog.contactsSearch
                            onTextChanged: cfgDialog.contactsSearch = text
                            color: cfgDialog.fgPrimary
                            selectionColor: cfgDialog.accentColor
                            font.family: cfgDialog.family
                            font.pixelSize: 12
                            clip: true
                        }
                    }

                    Rectangle {
                        id: clrPinBtn
                        width: 64
                        height: 32
                        radius: 8
                        color: cfgDialog.fieldBg
                        border.width: 1
                        border.color: cfgDialog.fieldBorder

                        Text {
                            anchors.centerIn: parent
                            text: "Clear"
                            color: cfgDialog.fgPrimary
                            font.family: cfgDialog.family
                            font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: cfgDialog.contactsPinned = []
                        }
                    }
                }

                Flickable {
                    width: parent.width
                    height: 150
                    contentWidth: width
                    contentHeight: ctListCol.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Column {
                        id: ctListCol
                        width: parent.width
                        spacing: 4

                        Repeater {
                            model: cfgDialog.filteredContactsForPicker()
                            Rectangle {
                                required property var modelData
                                readonly property bool chosen: WidgetLayout.toArray(cfgDialog.contactsPinned).includes(modelData.resourceId)
                                width: parent.width
                                height: 28
                                radius: 6
                                color: chosen ? cfgDialog.accentColor : cfgDialog.fieldBg

                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                    text: (modelData.starred ? "★ " : "") + modelData.name + ((modelData.phone || modelData.email) ? ("  ·  " + (modelData.phone || modelData.email)) : "")
                                    color: parent.chosen ? "#ffffff" : cfgDialog.fgPrimary
                                    font.family: cfgDialog.family
                                    font.pixelSize: 11
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: cfgDialog.togglePinnedContact(modelData.resourceId)
                                }
                            }
                        }
                    }
                }
            }

            // Footer buttons.
            Row {
                anchors.right: parent.right
                spacing: 8

                Rectangle {
                    width: 76
                    height: 30
                    radius: 8
                    color: cfgDialog.fieldBg
                    border.width: 1
                    border.color: cfgDialog.fieldBorder

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: cfgDialog.fgPrimary
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: cfgDialog.open = false
                    }
                }

                Rectangle {
                    width: 76
                    height: 30
                    radius: 8
                    color: cfgDialog.accentColor

                    Text {
                        anchors.centerIn: parent
                        text: "Save"
                        color: "#ffffff"
                        font.family: cfgDialog.family
                        font.pixelSize: 12
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: cfgDialog.save()
                    }
                }
            }
        }
    }
}
