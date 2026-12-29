// macOS Sonoma-style bottom overlay drawer for browsing and adding desktop widgets.

import QtQuick
import Quickshell
import Quickshell.Wayland
import Shell.Native
import "../ThemeValues.js" as ThemeValues
import "WidgetLayout.js" as WidgetLayout

PanelWindow {
    id: gallery

    required property var settings
    required property var choices
    property var extensionHost: null
    property var screenTimeTracker: null
    property var shellRoot: null

    property bool open: false
    property string selectedCategory: "All"
    property var chosenSizes: ({
        clock: "small",
        calendar: "small",
        system_monitor: "medium",
        storage: "medium",
        weather: "medium",
        now_playing: "medium",
        sticky_note: "small",
        photos: "small",
        home_assistant: "medium",
        screen_time: "medium",
        tips: "medium",
        stocks: "medium",
        news: "medium",
        podcasts: "medium"
    })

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

    readonly property var fullCatalog: WidgetLayout.widgetCatalog()
        .concat(extensionHost ? extensionHost.desktopWidgets() : [])

    readonly property var categories: {
        const list = ["All"]
        for (let i = 0; i < fullCatalog.length; i++) {
            const cat = fullCatalog[i].category
            if (cat && !list.includes(cat)) {
                list.push(cat)
            }
        }
        return list
    }

    readonly property var filteredCatalog: {
        if (selectedCategory === "All") {
            return fullCatalog
        }
        return fullCatalog.filter(entry => entry.category === selectedCategory)
    }

    visible: open
    mask: Region {
        item: drawer
    }
    exclusionMode: ExclusionMode.Ignore
    anchors {
        top: true
        bottom: true
        left: true
        right: true
    }
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: open ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None
    WlrLayershell.namespace: "desktop-widget-gallery"
    color: "transparent"

    SystemStats {
        id: previewStats
        active: gallery.open
        intervalMs: 2500
    }

    function sizeFor(entry) {
        return chosenSizes[entry.type] ?? entry.defaultSize
    }

    function setSizeFor(type, size) {
        const next = Object.assign({}, chosenSizes)
        next[type] = size
        chosenSizes = next
    }

    function addWidget(entry) {
        const size = sizeFor(entry)
        const existing = WidgetLayout.toArray(choices.value("desktop_widgets", "items"))
        const onScreen = existing.filter(w => !w.screen || w.screen === screen.name)
        const topInset = settings.theme?.panel?.height ?? 28
        const bottomInset = (settings.theme?.dock?.height ?? 60) + 16
        const area = WidgetLayout.usableArea(screen.width, screen.height, topInset, bottomInset)
        const spot = WidgetLayout.findFreeSpot(onScreen, size, area)

        const newItem = {
            id: WidgetLayout.newWidgetId(entry.type),
            type: entry.type,
            size: size,
            screen: screen.name,
            x: spot.x,
            y: spot.y,
            config: {}
        }
        choices.set("desktop_widgets", "enabled", true)
        choices.set("desktop_widgets", "items", existing.concat([newItem]))
    }

    // Bottom glass drawer (input mask lets clicks outside reach desktop widgets for drag/remove).
    Rectangle {
        id: drawer
        focus: gallery.open
        Keys.onEscapePressed: gallery.open = false
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: Math.max(24, Math.round((parent.width - 1020) / 2))
        anchors.rightMargin: Math.max(24, Math.round((parent.width - 1020) / 2))
        anchors.bottomMargin: 18
        height: 356
        radius: 24
        color: gallery.isDark ? Qt.rgba(0.11, 0.11, 0.13, 0.94) : Qt.rgba(0.95, 0.96, 0.98, 0.96)
        border.width: 1
        border.color: gallery.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.14)

        // Swallow clicks inside the drawer so they don't dismiss the overlay.
        MouseArea {
            anchors.fill: parent
        }

        Column {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 16

            // Header row.
            Row {
                width: parent.width
                spacing: 12

                Text {
                    id: galleryTitle
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Edit Widgets"
                    color: gallery.fgPrimary
                    font.family: gallery.family
                    font.pixelSize: 18
                    font.bold: true
                }

                Item { width: 12; height: 1 }

                Row {
                    id: filterRow
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Repeater {
                        model: gallery.categories
                        Rectangle {
                            required property string modelData
                            readonly property bool selected: gallery.selectedCategory === modelData
                            width: catLabel.implicitWidth + 24
                            height: 28
                            radius: 14
                            color: selected
                                ? gallery.accentColor
                                : (gallery.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.07))

                            Text {
                                id: catLabel
                                anchors.centerIn: parent
                                text: parent.modelData
                                color: parent.selected ? "#ffffff" : gallery.fgPrimary
                                font.family: gallery.family
                                font.pixelSize: 12
                                font.bold: parent.selected
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: gallery.selectedCategory = parent.modelData
                            }
                        }
                    }
                }

                Item {
                    width: Math.max(0, parent.width - galleryTitle.implicitWidth - 12
                                        - filterRow.implicitWidth - doneButton.width - 36)
                    height: 1
                }

                Rectangle {
                    id: doneButton
                    anchors.verticalCenter: parent.verticalCenter
                    width: doneLabel.implicitWidth + 28
                    height: 30
                    radius: 15
                    color: gallery.accentColor

                    Text {
                        id: doneLabel
                        anchors.centerIn: parent
                        text: "Done"
                        color: "#ffffff"
                        font.family: gallery.family
                        font.pixelSize: 12
                        font.bold: true
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: gallery.open = false
                    }
                }
            }

            // Widget cards shelf.
            Flickable {
                width: parent.width
                height: parent.height - 46
                contentWidth: cardsRow.implicitWidth
                contentHeight: height
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Row {
                    id: cardsRow
                    height: parent.height
                    spacing: 14

                    Repeater {
                        model: gallery.filteredCatalog

                        Rectangle {
                            id: widgetCard
                            required property var modelData
                            readonly property string activeSize: gallery.sizeFor(modelData)
                            readonly property string widgetType: modelData.type
                            width: 224
                            height: cardsRow.height
                            radius: 16
                            color: gallery.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.04)
                            border.width: 1
                            border.color: gallery.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08)

                            Column {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                // Live scaled preview container.
                                Rectangle {
                                    width: parent.width
                                    height: 118
                                    radius: 12
                                    color: gallery.isDark ? Qt.rgba(0, 0, 0, 0.28) : Qt.rgba(1, 1, 1, 0.72)
                                    border.width: 1
                                    border.color: gallery.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                                    clip: true

                                    Item {
                                        anchors.centerIn: parent
                                        readonly property var dims: WidgetLayout.widgetDimensions(modelData.defaultSize)
                                        width: dims.width
                                        height: dims.height
                                        scale: Math.min(184 / dims.width, 102 / dims.height)

                                        Loader {
                                            anchors.fill: parent
                                            active: !widgetCard.modelData.isExtension
                                            sourceComponent: widgetCard.modelData.type === "clock" ? prevClock
                                                : widgetCard.modelData.type === "calendar" ? prevCalendar
                                                : widgetCard.modelData.type === "system_monitor" ? prevSysMon
                                                : widgetCard.modelData.type === "storage" ? prevStorage
                                                : widgetCard.modelData.type === "weather" ? prevWeather
                                                : widgetCard.modelData.type === "now_playing" ? prevNowPlaying
                                                : widgetCard.modelData.type === "sticky_note" ? prevNote
                                                : widgetCard.modelData.type === "home_assistant" ? prevHomeAssistant
                                                : widgetCard.modelData.type === "find_my" ? prevFindMy
                                                : widgetCard.modelData.type === "screen_time" ? prevScreenTime
                                                : widgetCard.modelData.type === "tips" ? prevTips
                                                : widgetCard.modelData.type === "stocks" ? prevStocks
                                                : widgetCard.modelData.type === "news" ? prevNews
                                                : widgetCard.modelData.type === "podcasts" ? prevPodcasts
                                                : widgetCard.modelData.type === "reminders" ? prevReminders
                                                : widgetCard.modelData.type === "contacts" ? prevContacts
                                                : prevPhotos

                                            Component {
                                                id: prevClock
                                                ClockWidget {
                                                    size: "small"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevCalendar
                                                CalendarWidget {
                                                    size: "small"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevSysMon
                                                SystemMonitorWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    stats: previewStats
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevStorage
                                                StorageWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    stats: previewStats
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevWeather
                                                WeatherWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevNowPlaying
                                                NowPlayingWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevNote
                                                StickyNoteWidget {
                                                    size: "small"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevPhotos
                                                PhotosWidget {
                                                    size: "small"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevHomeAssistant
                                                HomeAssistantWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevFindMy
                                                FindMyWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevScreenTime
                                                ScreenTimeWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevTips
                                                TipsWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevStocks
                                                StocksWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevNews
                                                NewsWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevPodcasts
                                                PodcastsWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevReminders
                                                RemindersWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                            Component {
                                                id: prevContacts
                                                ContactsWidget {
                                                    size: "medium"
                                                    isDark: gallery.isDark
                                                    accentColor: gallery.accentColor
                                                    previewMode: true
                                                    fonts: gallery.settings.theme?.fonts ?? ({})
                                                }
                                            }
                                        }

                                        Loader {
                                            anchors.fill: parent
                                            active: Boolean(widgetCard.modelData.isExtension)
                                            source: active ? (widgetCard.modelData.qmlUrl ?? "") : ""
                                            onLoaded: {
                                                if (!item) {
                                                    return
                                                }
                                                if ("size" in item) item.size = widgetCard.modelData.defaultSize
                                                if ("isDark" in item) item.isDark = gallery.isDark
                                                if ("accentColor" in item) item.accentColor = gallery.accentColor
                                                if ("previewMode" in item) item.previewMode = true
                                                if ("fonts" in item) item.fonts = gallery.settings.theme?.fonts ?? ({})
                                                if ("extension" in item && gallery.extensionHost) item.extension = gallery.extensionHost.info(widgetCard.modelData.extensionName)
                                                if ("running" in item && gallery.extensionHost) item.running = gallery.extensionHost.running(widgetCard.modelData.extensionName)
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: modelData.title
                                    color: gallery.fgPrimary
                                    font.family: gallery.family
                                    font.pixelSize: 13
                                    font.bold: true
                                }

                                Text {
                                    width: parent.width
                                    height: 30
                                    wrapMode: Text.WordWrap
                                    elide: Text.ElideRight
                                    maximumLineCount: 2
                                    text: modelData.description
                                    color: gallery.fgSecondary
                                    font.family: gallery.family
                                    font.pixelSize: 11
                                }

                                // Size pills (S / M / L).
                                Row {
                                    spacing: 6
                                    Repeater {
                                        model: widgetCard.modelData.sizes
                                        Rectangle {
                                            required property string modelData
                                            readonly property bool chosen: widgetCard.activeSize === modelData
                                            width: 30
                                            height: 22
                                            radius: 6
                                            color: chosen
                                                ? gallery.accentColor
                                                : (gallery.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08))

                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData === "small" ? "S" : (modelData === "medium" ? "M" : "L")
                                                color: parent.chosen ? "#ffffff" : gallery.fgPrimary
                                                font.family: gallery.family
                                                font.pixelSize: 11
                                                font.bold: parent.chosen
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: gallery.setSizeFor(widgetCard.widgetType, parent.modelData)
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    width: parent.width
                                    height: 30
                                    radius: 8
                                    color: gallery.accentColor

                                    Text {
                                        anchors.centerIn: parent
                                        text: "Add Widget"
                                        color: "#ffffff"
                                        font.family: gallery.family
                                        font.pixelSize: 12
                                        font.bold: true
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: gallery.addWidget(modelData)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
