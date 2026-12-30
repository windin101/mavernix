// Rounded translucent glass frame for a single desktop widget: theme-matched
// surface, Sonoma dim/monochrome mode, drag-to-snap, edit-mode remove badge,
// and right-click context menu (Small / Medium / Large / Edit Widgets / Remove).

import QtQuick
import QtQuick.Effects
import ".." as Shell
import "WidgetLayout.js" as WidgetLayout

Item {
    id: frame

    required property var widgetData
    required property var screen
    required property var settings
    property var wallpaperItem: null
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var glassOpacity: undefined
    property string iconStyle: "default"
    property bool iconStyleDark: false
    readonly property bool effectiveDark: (iconStyle === "default") ? isDark : iconStyleDark
    property bool editMode: false
    property bool configurable: false
    property var usableArea: ({ left: 22, top: 44, right: 1200, bottom: 720 })
    property var supportedSizes: ["small"]
    property var contentComponent: null
    property url contentSource: ""
    property var extensionInfo: null
    property var extensionRunning: null
    property var stats: null
    property var screenTime: null
    property var shell: null

    signal moved(string id, real newX, real newY)
    signal resized(string id, string newSize)
    signal removed(string id)
    signal editWidgetsRequested()
    signal configureRequested(string id)

    readonly property string widgetId: widgetData.id ?? ""
    readonly property string widgetSize: widgetData.size ?? "small"
    readonly property var dims: WidgetLayout.widgetDimensions(widgetSize)
    readonly property real cornerRadius: WidgetLayout.CORNER_RADIUS
    readonly property color effectiveAccent:
        dimmed ? (effectiveDark ? "#b4b4ba" : "#6e6e73") : accentColor
    readonly property real baseGlassAlpha: {
        if (typeof glassOpacity === "number" && !isNaN(glassOpacity)) {
            return 0.32 + Math.max(0, Math.min(1, glassOpacity)) * 0.62
        }
        const d = String(settings.desktop ?? "")
        if (d.startsWith("tahoe")) {
            return 0.54
        }
        if (d.startsWith("golden-gate")) {
            return 0.68
        }
        return isDark ? 0.78 : 0.80
    }
    readonly property real effectiveCardAlpha: {
        let a = dimmed ? (baseGlassAlpha * 0.72) : baseGlassAlpha
        if (iconStyle === "clear") {
            a *= 0.72
        }
        return Math.max(0.18, Math.min(0.96, a))
    }

    width: dims.width
    height: dims.height
    x: widgetData.x ?? usableArea.left
    y: widgetData.y ?? usableArea.top

    property bool menuOpen: false
    property point menuAt: Qt.point(0, 0)
    property bool dragging: false
    property point snapPreview: Qt.point(x, y)

    // Ghost snap target while dragging.
    Rectangle {
        visible: frame.dragging
        x: frame.snapPreview.x - frame.x
        y: frame.snapPreview.y - frame.y
        width: frame.width
        height: frame.height
        radius: frame.cornerRadius
        color: frame.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.08)
        border.width: 2
        border.color: frame.accentColor
        opacity: 0.65
    }

    // Soft drop shadow behind card.
    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 6
        anchors.leftMargin: -1
        anchors.rightMargin: -1
        anchors.bottomMargin: -5
        radius: frame.cornerRadius + 2
        color: Qt.rgba(0, 0, 0, frame.effectiveDark ? 0.30 : 0.14)
    }

    // Translucent glass card (matching ControlCenterPopover material).
    Rectangle {
        id: cardBg
        anchors.fill: parent
        radius: frame.cornerRadius
        color: {
            if (frame.iconStyle === "tinted") {
                return frame.effectiveDark
                    ? Qt.rgba(frame.accentColor.r * 0.18 + 0.06, frame.accentColor.g * 0.18 + 0.06, frame.accentColor.b * 0.22 + 0.07, frame.effectiveCardAlpha)
                    : Qt.rgba(frame.accentColor.r * 0.34 + 0.64, frame.accentColor.g * 0.34 + 0.64, frame.accentColor.b * 0.34 + 0.64, frame.effectiveCardAlpha)
            }
            if (frame.iconStyle === "clear") {
                return frame.effectiveDark
                    ? Qt.rgba(0.11, 0.11, 0.13, frame.effectiveCardAlpha)
                    : Qt.rgba(0.92, 0.92, 0.94, frame.effectiveCardAlpha)
            }
            return frame.effectiveDark
                ? Qt.rgba(0.12, 0.13, 0.15, frame.effectiveCardAlpha)
                : Qt.rgba(0.94, 0.95, 0.97, frame.effectiveCardAlpha)
        }
        border.width: 1
        border.color: frame.dragging
            ? frame.accentColor
            : (frame.iconStyle === "tinted"
                ? Qt.rgba(frame.accentColor.r, frame.accentColor.g, frame.accentColor.b, frame.effectiveDark ? 0.62 : 0.55)
                : (frame.effectiveDark ? Qt.rgba(1, 1, 1, frame.iconStyle === "clear" ? 0.28 : 0.18)
                                         : Qt.rgba(0, 0, 0, frame.iconStyle === "clear" ? 0.08 : 0.10)))
        Behavior on color { ColorAnimation { duration: 220 } }

        // Optional Tinted Liquid Glass color wash.
        Rectangle {
            visible: frame.iconStyle === "tinted"
            anchors.fill: parent
            radius: frame.cornerRadius
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: Qt.rgba(frame.accentColor.r, frame.accentColor.g, frame.accentColor.b, frame.effectiveDark ? 0.34 : 0.26)
                }
                GradientStop {
                    position: 1.0
                    color: Qt.rgba(frame.accentColor.r, frame.accentColor.g, frame.accentColor.b, 0.12)
                }
            }
        }

        // Subtle top specular sheen.
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: frame.cornerRadius - 1
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: frame.effectiveDark
                        ? Qt.rgba(1, 1, 1, frame.iconStyle === "clear" ? 0.16 : 0.08)
                        : Qt.rgba(1, 1, 1, frame.iconStyle === "clear" ? 0.68 : 0.50)
                }
                GradientStop {
                    position: 0.45
                    color: Qt.rgba(1, 1, 1, 0.0)
                }
            }
        }

        // Inner rim sheen.
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: frame.cornerRadius - 1
            color: "transparent"
            border.width: 1
            border.color: frame.effectiveDark
                ? Qt.rgba(1, 1, 1, frame.iconStyle === "clear" ? 0.22 : 0.08)
                : Qt.rgba(1, 1, 1, frame.iconStyle === "clear" ? 0.72 : 0.55)
        }
    }

    // Drag and right-click handler BEHIND content so interactive widget buttons receive left clicks.
    MouseArea {
        id: dragArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        drag.target: frame
        drag.threshold: 5
        drag.minimumX: frame.usableArea.left
        drag.maximumX: Math.max(frame.usableArea.left, frame.usableArea.right - frame.width)
        drag.minimumY: frame.usableArea.top
        drag.maximumY: Math.max(frame.usableArea.top, frame.usableArea.bottom - frame.height)

        onPressed: mouse => {
            if (mouse.button === Qt.RightButton) {
                const pt = mapToItem(null, mouse.x, mouse.y)
                frame.menuAt = pt
                frame.menuOpen = true
            }
        }

        onPositionChanged: {
            if (drag.active) {
                frame.dragging = true
                const snapped = WidgetLayout.snapToGrid(frame.x, frame.y, frame.widgetSize, frame.usableArea)
                frame.snapPreview = Qt.point(snapped.x, snapped.y)
            }
        }

        onReleased: {
            if (frame.dragging) {
                frame.dragging = false
                const snapped = WidgetLayout.snapToGrid(frame.x, frame.y, frame.widgetSize, frame.usableArea)
                frame.x = snapped.x
                frame.y = snapped.y
                frame.moved(frame.widgetId, snapped.x, snapped.y)
            }
        }
    }

    // Widget body content.
    Item {
        id: contentHost
        anchors.fill: parent
        opacity: frame.dimmed ? 0.72 : 1.0
        Behavior on opacity { NumberAnimation { duration: 220 } }

        layer.enabled: frame.iconStyle === "tinted" || frame.iconStyle === "clear"
        layer.effect: MultiEffect {
            saturation: frame.iconStyle === "tinted" ? 0.25 : -1.0
            colorization: frame.iconStyle === "tinted" ? 1.0 : 0.0
            colorizationColor: frame.effectiveDark ? Qt.lighter(frame.accentColor, 1.25) : frame.accentColor
            contrast: frame.iconStyle === "tinted" ? 0.16 : 0.10
            brightness: frame.iconStyle === "tinted"
                ? (frame.effectiveDark ? 0.08 : -0.04)
                : (frame.effectiveDark ? 0.06 : 0.0)
        }

        Loader {
            id: contentLoader
            anchors.fill: parent
            active: frame.contentComponent !== null
            sourceComponent: frame.contentComponent
            onLoaded: frame.syncWidgetProps(item)
        }

        Loader {
            id: extContentLoader
            anchors.fill: parent
            active: frame.contentComponent === null && frame.contentSource.toString() !== ""
            source: active ? frame.contentSource : ""
            onLoaded: frame.syncWidgetProps(item)
        }
    }

    function syncWidgetProps(loaded) {
        if (loaded === null) {
            return
        }
        if ("size" in loaded) {
            loaded.size = Qt.binding(() => frame.widgetSize)
        }
        if ("isDark" in loaded) {
            loaded.isDark = Qt.binding(() => frame.effectiveDark)
        }
        if ("accentColor" in loaded) {
            loaded.accentColor = Qt.binding(() => frame.effectiveAccent)
        }
        if ("dimmed" in loaded) {
            loaded.dimmed = Qt.binding(() => frame.dimmed || frame.iconStyle === "clear")
        }
        if ("config" in loaded) {
            loaded.config = Qt.binding(() => frame.widgetData.config ?? ({}))
        }
        if ("fonts" in loaded) {
            loaded.fonts = Qt.binding(() => frame.settings.theme?.fonts ?? ({}))
        }
        if ("stats" in loaded) {
            loaded.stats = Qt.binding(() => frame.stats)
        }
        if ("screenTime" in loaded) {
            loaded.screenTime = Qt.binding(() => frame.screenTime)
        }
        if ("shell" in loaded) {
            loaded.shell = Qt.binding(() => frame.shell)
        }
        if ("requestConfigure" in loaded) {
            loaded.requestConfigure = () => frame.configureRequested(frame.widgetId)
        }
        if ("extension" in loaded) {
            loaded.extension = Qt.binding(() => frame.extensionInfo)
        }
        if ("running" in loaded) {
            loaded.running = Qt.binding(() => frame.extensionRunning)
        }
    }

    // Global right-click catcher so right-clicking anywhere on an interactive widget opens the menu.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onPressed: mouse => {
            const pt = mapToItem(null, mouse.x, mouse.y)
            frame.menuAt = pt
            frame.menuOpen = true
        }
    }

    // In edit mode, allow dragging from anywhere on the card (beneath the remove badge).
    MouseArea {
        visible: frame.editMode
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        drag.target: frame
        drag.threshold: 5
        drag.minimumX: frame.usableArea.left
        drag.maximumX: Math.max(frame.usableArea.left, frame.usableArea.right - frame.width)
        drag.minimumY: frame.usableArea.top
        drag.maximumY: Math.max(frame.usableArea.top, frame.usableArea.bottom - frame.height)

        onPositionChanged: {
            if (drag.active) {
                frame.dragging = true
                const snapped = WidgetLayout.snapToGrid(frame.x, frame.y, frame.widgetSize, frame.usableArea)
                frame.snapPreview = Qt.point(snapped.x, snapped.y)
            }
        }

        onReleased: {
            if (frame.dragging) {
                frame.dragging = false
                const snapped = WidgetLayout.snapToGrid(frame.x, frame.y, frame.widgetSize, frame.usableArea)
                frame.x = snapped.x
                frame.y = snapped.y
                frame.moved(frame.widgetId, snapped.x, snapped.y)
            }
        }
    }

    // Edit-mode remove badge (top-left minus circle).
    Rectangle {
        visible: frame.editMode
        z: 10
        x: -7
        y: -7
        width: 24
        height: 24
        radius: 12
        color: frame.isDark ? "#d8d8dc" : "#48484a"
        border.width: 1
        border.color: frame.isDark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(1, 1, 1, 0.65)

        Rectangle {
            anchors.centerIn: parent
            width: 10
            height: 2
            radius: 1
            color: frame.isDark ? "#1d1d1f" : "#ffffff"
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: frame.removed(frame.widgetId)
        }
    }

    // Context menu items.
    readonly property var contextItems: {
        const sep = { id: 0, label: "", separator: true, enabled: false,
                      checkable: false, checked: false, shortcut: [], children: [] }
        const entry = (id, label, checked) =>
            ({ id: id, label: label, separator: false, enabled: true,
               checkable: checked !== undefined, checked: checked ?? false, shortcut: [], children: [] })
        const items = []
        const labels = { small: "Small", medium: "Medium", large: "Large" }
        const sizeIds = { small: 1, medium: 2, large: 3 }
        for (let i = 0; i < frame.supportedSizes.length; i++) {
            const sz = frame.supportedSizes[i]
            items.push(entry(sizeIds[sz], labels[sz], frame.widgetSize === sz))
        }
        items.push(sep)
        if (frame.configurable) {
            items.push(entry(12, "Configure Widget…"))
        }
        items.push(entry(10, "Edit Widgets…"))
        items.push(entry(11, "Remove Widget"))
        return items
    }

    Shell.MenuOverlay {
        screen: frame.screen
        settings: frame.settings
        open: frame.menuOpen
        items: frame.contextItems
        menuX: Math.max(0, Math.min(frame.menuAt.x, frame.screen.width - menuWidth))
        menuY: Math.max(0, Math.min(frame.menuAt.y, frame.screen.height - menuHeight))
        onChosen: id => {
            frame.menuOpen = false
            if (id === 1) {
                frame.resized(frame.widgetId, "small")
            } else if (id === 2) {
                frame.resized(frame.widgetId, "medium")
            } else if (id === 3) {
                frame.resized(frame.widgetId, "large")
            } else if (id === 12) {
                frame.configureRequested(frame.widgetId)
            } else if (id === 10) {
                frame.editWidgetsRequested()
            } else if (id === 11) {
                frame.removed(frame.widgetId)
            }
        }
        onDismissed: frame.menuOpen = false
    }
}
