// Per-screen host for native desktop widgets inside DesktopBackground.qml.

import QtQuick
import Shell.Native
import "../ThemeValues.js" as ThemeValues
import "WidgetLayout.js" as WidgetLayout

Item {
    id: widgetHost

    required property var settings
    required property var userChoices
    required property var screen
    property var wallpaperItem: null
    property var extensions: null
    property var screenTime: null
    property var shell: null
    property bool hasActiveWindow: false
    property bool editMode: false

    signal editWidgetsRequested()
    signal configureWidgetRequested(string widgetId)

    readonly property bool widgetsEnabled: {
        const val = userChoices.value("desktop_widgets", "enabled")
        return val === undefined ? true : Boolean(val)
    }

    readonly property string widgetStyle: {
        const val = userChoices.value("desktop_widgets", "style")
        return (typeof val === "string" && val !== "") ? val : "full-color"
    }

    readonly property var glassOpacity: userChoices.value("appearance", "glass_opacity")
    readonly property string iconStyle: {
        const s = String(userChoices.value("appearance", "icon_style") ?? "default").trim().toLowerCase()
        return (s === "dark" || s === "clear" || s === "tinted") ? s : "default"
    }
    readonly property string iconTonePref:
        String(userChoices.value("appearance", "icon_style_tone") ?? "").trim().toLowerCase()

    readonly property color menuBg: ThemeValues.color(settings.theme?.menu?.background ?? "#f4f4f6")
    readonly property bool isDark: (0.299 * menuBg.r + 0.587 * menuBg.g + 0.114 * menuBg.b) < 0.5

    readonly property bool iconStyleDark:
        ThemeValues.resolveIconToneIsDark(iconStyle, iconTonePref, isDark)

    readonly property color accentColor:
        ThemeValues.resolveAccentColor(userChoices, settings, iconStyleDark || isDark)

    readonly property bool dimmed: {
        if (editMode) {
            return false
        }
        if (widgetStyle === "monochrome") {
            return true
        }
        if (widgetStyle === "full-color") {
            return false
        }
        return hasActiveWindow
    }

    readonly property var allItems: WidgetLayout.toArray(userChoices.value("desktop_widgets", "items"))

    readonly property var screenItems: allItems.filter(w => {
        if (!w || typeof w !== "object") {
            return false
        }
        return !w.screen || w.screen === screen.name
    })

    readonly property bool needsStats:
        widgetsEnabled && screenItems.some(w => w.type === "system_monitor" || w.type === "storage")

    readonly property int topInset: settings.theme?.panel?.height ?? 28
    readonly property int bottomInset: (settings.theme?.dock?.height ?? 60) + 16
    readonly property var area: WidgetLayout.usableArea(width, height, topInset, bottomInset)

    visible: widgetsEnabled

    SystemStats {
        id: systemStats
        active: widgetHost.needsStats
        intervalMs: 2000
    }

    Component { id: clockComponent; ClockWidget {} }
    Component { id: calendarComponent; CalendarWidget {} }
    Component { id: sysMonComponent; SystemMonitorWidget {} }
    Component { id: storageComponent; StorageWidget {} }
    Component { id: weatherComponent; WeatherWidget {} }
    Component { id: nowPlayingComponent; NowPlayingWidget {} }
    Component { id: stickyNoteComponent; StickyNoteWidget {} }
    Component { id: photosComponent; PhotosWidget {} }
    Component { id: homeAssistantComponent; HomeAssistantWidget {} }
    Component { id: findMyComponent; FindMyWidget {} }
    Component { id: screenTimeComponent; ScreenTimeWidget {} }
    Component { id: tipsComponent; TipsWidget {} }
    Component { id: stocksComponent; StocksWidget {} }
    Component { id: newsComponent; NewsWidget {} }
    Component { id: podcastsComponent; PodcastsWidget {} }
    Component { id: remindersComponent; RemindersWidget {} }
    Component { id: contactsComponent; ContactsWidget {} }

    function componentFor(type) {
        if (type === "clock") {
            return clockComponent
        }
        if (type === "calendar") {
            return calendarComponent
        }
        if (type === "system_monitor") {
            return sysMonComponent
        }
        if (type === "storage") {
            return storageComponent
        }
        if (type === "weather") {
            return weatherComponent
        }
        if (type === "now_playing") {
            return nowPlayingComponent
        }
        if (type === "sticky_note") {
            return stickyNoteComponent
        }
        if (type === "photos") {
            return photosComponent
        }
        if (type === "home_assistant") {
            return homeAssistantComponent
        }
        if (type === "find_my") {
            return findMyComponent
        }
        if (type === "screen_time") {
            return screenTimeComponent
        }
        if (type === "tips") {
            return tipsComponent
        }
        if (type === "stocks") {
            return stocksComponent
        }
        if (type === "news") {
            return newsComponent
        }
        if (type === "podcasts") {
            return podcastsComponent
        }
        if (type === "reminders") {
            return remindersComponent
        }
        if (type === "contacts") {
            return contactsComponent
        }
        return null
    }

    function updateWidget(id, patch) {
        const next = allItems.map(entry => entry.id === id ? Object.assign({}, entry, patch) : entry)
        userChoices.set("desktop_widgets", "items", next)
    }

    function removeWidget(id) {
        const next = allItems.filter(entry => entry.id !== id)
        userChoices.set("desktop_widgets", "items", next)
    }

    function resizeWidget(id, newSize) {
        const current = allItems.find(entry => entry.id === id)
        if (!current) {
            return
        }
        const clamped = WidgetLayout.clampPosition(current.x ?? area.left, current.y ?? area.top, newSize, area)
        updateWidget(id, { size: newSize, x: clamped.x, y: clamped.y })
    }

    Repeater {
        model: widgetHost.widgetsEnabled ? widgetHost.screenItems : []

        delegate: WidgetFrame {
            required property var modelData
            readonly property var meta: WidgetLayout.catalogEntry(modelData.type)
                ?? (widgetHost.extensions ? widgetHost.extensions.desktopWidgetInfo(modelData.type) : null)
                ?? ({ sizes: ["small"], isExtension: false })
            readonly property bool isExt: Boolean(meta.isExtension)

            widgetData: modelData
            screen: widgetHost.screen
            settings: widgetHost.settings
            wallpaperItem: widgetHost.wallpaperItem
            isDark: widgetHost.isDark
            accentColor: widgetHost.accentColor
            dimmed: widgetHost.dimmed
            glassOpacity: widgetHost.glassOpacity
            iconStyle: widgetHost.iconStyle
            iconStyleDark: widgetHost.iconStyleDark
            editMode: widgetHost.editMode
            configurable: Boolean(meta.configurable)
            usableArea: widgetHost.area
            supportedSizes: meta.sizes
            contentComponent: isExt ? null : widgetHost.componentFor(modelData.type)
            contentSource: isExt ? (meta.qmlUrl ?? "") : ""
            extensionInfo: (isExt && widgetHost.extensions) ? widgetHost.extensions.info(meta.extensionName) : null
            extensionRunning: (isExt && widgetHost.extensions) ? widgetHost.extensions.running(meta.extensionName) : null
            stats: systemStats
            screenTime: widgetHost.screenTime
            shell: widgetHost.shell

            onMoved: (id, newX, newY) => widgetHost.updateWidget(id, { x: newX, y: newY })
            onResized: (id, newSize) => widgetHost.resizeWidget(id, newSize)
            onRemoved: id => widgetHost.removeWidget(id)
            onEditWidgetsRequested: widgetHost.editWidgetsRequested()
            onConfigureRequested: id => widgetHost.configureWidgetRequested(id)
        }
    }
}
