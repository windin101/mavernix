// The list of past notifications: a panel at the screen's side, grouped by
// program, holding those whose banners went unanswered. `toggle()` opens and
// closes it; Banners.qml keeps the notifications. Theme:
// [notifications.list], [animation.notification_list]; wording: the
// config's [notifications].
//
// It comes in one of two ways. With "slide", the list slides in over the
// desktop. With "push", it lies still at the screen's edge and the desktop
// slides off it, as on OS X 10.9: the compositor moves the desktop's picture,
// icons and windows aside (src/compositor/desktop-aside), and here the list
// is uncovered in step, while the menu bar and dock stay where they are.

import QtQuick
import Quickshell
import Quickshell.Wayland
import Shell.Native
import "ThemeValues.js" as ThemeValues
import "widgets" as Widgets
import "widgets/WidgetLayout.js" as WidgetLayout

PanelWindow {
    id: list

    IconSource {
        id: themeIcons
    }

    required property var settings
    required property var banners
    property var choices: null
    property var shellRoot: null
    property var extensionHost: null
    property var screenTimeTracker: null

    property bool customizingToday: false
    property var expandedApps: ({})

    function isAppExpanded(name) {
        return Boolean(expandedApps[name])
    }
    function toggleAppExpanded(name) {
        const next = Object.assign({}, expandedApps)
        next[name] = !next[name]
        expandedApps = next
    }

    readonly property var theme: settings.theme
    readonly property var looks: (theme.notifications ?? ({})).list ?? ({})
    readonly property var actionLooks: (theme.notifications ?? ({})).actions ?? ({})
    readonly property var words: settings.config.notifications ?? ({})
    readonly property string themeDirectory: settings.theme_directory
    readonly property string presentation: choices?.value("notifications", "presentation")
        ?? looks.presentation ?? "push_drawer"
    readonly property bool floatingCards: presentation === "floating_cards"
    readonly property real cardRadius: (looks.card_background ?? ({})).radius ?? 14
    readonly property real cardGap: looks.card_gap ?? 10
    readonly property real stackPeekOffset: looks.stack_peek_offset ?? 6

    readonly property color menuBg: ThemeValues.color(theme.menu?.background ?? "#f4f4f6")
    readonly property bool isDark: (0.299 * menuBg.r + 0.587 * menuBg.g + 0.114 * menuBg.b) < 0.5
    readonly property color accentColor: {
        const userAccent = choices ? choices.value("theme", "accent") : undefined
        if (typeof userAccent === "string" && userAccent.startsWith("#")) {
            return userAccent
        }
        return ThemeValues.color(theme.controls?.highlight_color ?? "#007aff")
    }

    readonly property var todayTypes: {
        const raw = choices ? choices.value("notification_widgets", "items") : undefined
        const list = WidgetLayout.toArray(raw)
        return raw === undefined ? ["clock", "calendar", "system_monitor"] : list
    }

    function toggleTodayType(type) {
        if (!choices) {
            return
        }
        const current = todayTypes.slice()
        const idx = current.indexOf(type)
        if (idx >= 0) {
            current.splice(idx, 1)
        } else {
            current.push(type)
        }
        choices.set("notification_widgets", "items", current)
    }

    function configForType(type) {
        if (!choices) {
            return ({})
        }
        const items = WidgetLayout.toArray(choices.value("desktop_widgets", "items"))
        const match = items.find(w => w && w.type === type)
        return match ? (match.config ?? ({})) : ({})
    }

    SystemStats {
        id: sidebarStats
        active: list.showing && list.todayTypes.some(t => t === "system_monitor" || t === "storage")
        intervalMs: 2500
    }

    readonly property var motion: (theme.animation ?? ({})).notification_list ?? ({ kind: "none" })

    property bool open: false
    function toggle() {
        open = !open
    }

    readonly property bool pushes: !floatingCards && motion.kind === "push"
    DesktopAside {
        id: desktopAside
        // A press on the desktop beside the list brings it home.
        onPressed: screenName => {
            if (screenName === list.screen.name) {
                list.open = false
            }
        }
    }
    onOpenChanged: {
        if (pushes) {
            desktopAside.move(screen.name, open ? -width : 0,
                              motion.duration_ms ?? 200, motion.curve ?? "ease-in-out")
        }
    }

    property real shown: open ? 1 : 0
    Behavior on shown {
        NumberAnimation {
            duration: list.motion.kind === "none" ? 0 : (list.motion.duration_ms ?? 200)
            easing.type: ThemeValues.easing(list.motion.curve)
        }
    }
    readonly property bool showing: shown > 0
    // Pushed aside, the desktop uncovers the list from the first frame of its
    // slide, so the list's window is kept made, drawing nothing and letting
    // the pointer through while the list is shut: made as the slide began,
    // its first frame came a tenth of a second late, and the desktop
    // uncovered the bare screen until then.
    visible: (showing || pushes) && keepShown.canShow
    KeepShown {
        id: keepShown
        target: list
    }
    mask: Region {
        item: shownPart
    }

    // Ignores reserved room (or it would end above the dock); shell.qml keeps
    // the dock in front of it while it shows.
    anchors {
        top: true
        bottom: true
        right: true
    }
    margins.top: theme.panel?.height ?? 0
    implicitWidth: looks.width ?? 300
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.namespace: "desktop-notifications"
    WlrLayershell.layer: WlrLayer.Top
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    color: "transparent"

    // [{ name, icon, notifications }], one per program.
    readonly property var sections: {
        const byProgram = []
        for (const notification of banners.kept) {
            let section = byProgram.find(other => other.name === notification.appName)
            if (section === undefined) {
                section = { name: notification.appName, icon: notification.appIcon, notifications: [] }
                byProgram.push(section)
            }
            section.notifications.push(notification)
        }
        return byProgram
    }

    function ago(moment, now) {
        const minutes = Math.floor((now - moment) / 60000)
        if (minutes < 1) {
            return words.time_now ?? "now"
        }
        if (minutes < 60) {
            return (words.time_minutes ?? "%1m ago").arg(minutes)
        }
        return (words.time_hours ?? "%1h ago").arg(Math.floor(minutes / 60))
    }
    SystemClock {
        id: clock
        precision: SystemClock.Minutes
    }

    component ListText: Text {
        textFormat: Text.PlainText
        color: ThemeValues.color(list.looks.text_color ?? "#ffffff")
        font.family: list.theme.fonts.notification_list.family
        font.pixelSize: list.theme.fonts.notification_list.size
        elide: Text.ElideRight
    }

    // The part of the list in view, from its inner edge to the screen's.
    // Sliding, the whole list moves with it; pushed aside, the desktop's
    // edge uncovers a list that stays put.
    Item {
        id: shownPart
        // Whole points, as the desktop moves, so no seam opens between them.
        x: Math.round((1 - list.shown) * list.width)
        width: list.width - x
        height: parent.height
        clip: list.pushes

        Item {
            id: slab
            x: list.pushes ? -shownPart.x : 0
            width: list.width
            height: parent.height

            Fill {
                visible: !list.floatingCards
                anchors.fill: parent
                fill: list.looks.background ?? ({ color: "#303030" })
                themeDirectory: list.themeDirectory
            }

            Item {
                id: dndBar
                anchors {
                    top: parent.top
                    topMargin: list.floatingCards ? 10 : 0
                    left: parent.left
                    leftMargin: list.floatingCards ? 10 : 0
                    right: parent.right
                    rightMargin: list.floatingCards ? 10 : 0
                }
                height: 32

                Rectangle {
                    visible: list.floatingCards
                    anchors.fill: parent
                    radius: list.cardRadius
                    color: ThemeValues.color((list.looks.card_background ?? ({})).color ?? (list.isDark ? "#242428dc" : "#f4f6f9dc"))
                    border.width: (list.looks.card_background?.border ?? ({})).width ?? 1
                    border.color: ThemeValues.color((list.looks.card_background?.border ?? ({})).color ?? (list.isDark ? "#ffffff24" : "#00000014"))
                    GlassRim {
                        anchors.fill: parent
                        settings: list.settings
                        choices: list.choices
                        radius: list.cardRadius
                    }
                }

                ListText {
                    x: list.floatingCards ? 12 : (list.looks.text_left ?? 30)
                    anchors.verticalCenter: parent.verticalCenter
                    text: list.words.dnd_label ?? "Focus"
                    color: ThemeValues.color(list.looks.heading_color ?? list.looks.text_color ?? "#ffffff")
                    font.pixelSize: list.theme.fonts.notification_list_heading.size
                    font.bold: list.theme.fonts.notification_list_heading.bold ?? true
                }

                Rectangle {
                    id: dndPill
                    anchors.right: parent.right
                    anchors.rightMargin: list.looks.time_right ?? 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: dndPillText.implicitWidth + 14
                    height: 18
                    radius: 9
                    color: list.banners.doNotDisturbActive
                        ? list.accentColor
                        : "transparent"
                    opacity: dndArea.pressed ? 0.6 : (dndArea.containsMouse ? 1.0 : 0.85)
                    border.width: 1
                    border.color: list.banners.doNotDisturbActive
                        ? list.accentColor
                        : ThemeValues.color(list.looks.heading_color ?? list.looks.text_color ?? "#ffffff")

                    ListText {
                        id: dndPillText
                        anchors.centerIn: parent
                        text: list.banners.doNotDisturbActive
                            ? (list.banners.activeFocusLabel || "On")
                            : (list.words.dnd_off_label ?? "Off")
                        font.pixelSize: Math.max(10, list.theme.fonts.notification_list_time.size)
                        font.bold: true
                        color: list.banners.doNotDisturbActive
                            ? "#ffffff"
                            : ThemeValues.color(list.looks.heading_color ?? list.looks.text_color ?? "#ffffff")
                    }

                    MouseArea {
                        id: dndArea
                        anchors.fill: parent
                        anchors.margins: -4
                        hoverEnabled: true
                        onClicked: {
                            if (list.banners.doNotDisturbActive) {
                                list.choices?.set("notifications", "focus_mode", "")
                                list.choices?.set("notifications", "do_not_disturb", false)
                            } else {
                                list.choices?.set("notifications", "do_not_disturb", true)
                            }
                        }
                    }
                }

                Rectangle {
                    visible: !list.floatingCards
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: ThemeValues.color(list.looks.divider_color ?? "#00000022")
                }
            }

            Flickable {
                anchors {
                    top: dndBar.bottom
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
                contentHeight: column.height + 16
                clip: true

                TrackpadScroll {}

                Column {
                    id: column
                    width: parent.width

                    Item {
                        visible: list.sections.length === 0
                        width: parent.width
                        height: 64

                        ListText {
                            anchors.centerIn: parent
                            text: list.words.none_label ?? "No notifications"
                            opacity: 0.72
                            font.bold: true
                        }
                    }

                    Item {
                        visible: list.sections.length > 0
                        width: parent.width
                        height: list.looks.heading_height ?? 22
                        ListText {
                            x: list.looks.text_left ?? 30
                            anchors.verticalCenter: parent.verticalCenter
                            text: list.words.list_title ?? "Notifications"
                            color: ThemeValues.color(list.looks.heading_color ?? list.looks.text_color ?? "#ffffff")
                            font.pixelSize: list.theme.fonts.notification_list_heading.size
                            font.bold: list.theme.fonts.notification_list_heading.bold ?? true
                        }
                        // Takes every notification away at once.
                        ListText {
                            anchors.right: parent.right
                            anchors.rightMargin: list.looks.time_right ?? 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: list.words.clear_all_label ?? "Clear All"
                            color: ThemeValues.color(list.looks.heading_color ?? list.looks.text_color ?? "#ffffff")
                            opacity: clearAll.pressed ? 0.5 : (clearAll.containsMouse ? 1 : 0.8)
                            font.underline: clearAll.containsMouse
                            MouseArea {
                                id: clearAll
                                anchors.fill: parent
                                anchors.margins: -4
                                hoverEnabled: true
                                onClicked: list.banners.dismissAll()
                            }
                        }
                    }

                    Repeater {
                        model: list.sections

                        Column {
                            id: section
                            required property var modelData
                            readonly property bool stacked: modelData.notifications.length > 1
                            readonly property bool expanded: list.isAppExpanded(modelData.name)
                            readonly property var visibleNotes: (stacked && !expanded)
                                ? [modelData.notifications[0]] : modelData.notifications
                            width: column.width
                            spacing: list.floatingCards ? 6 : 0
                            topPadding: list.floatingCards ? list.cardGap : 0

                            Item {
                                width: list.floatingCards ? parent.width - 20 : parent.width
                                x: list.floatingCards ? 10 : 0
                                height: list.looks.section_height ?? 24
                                Fill {
                                    visible: !list.floatingCards
                                    anchors.fill: parent
                                    fill: list.looks.section_background ?? ({ color: "#00000040" })
                                    themeDirectory: list.themeDirectory
                                }
                                Image {
                                    x: list.floatingCards ? 4 : (list.looks.icon_left ?? 10)
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 16
                                    height: 16
                                    sourceSize: Qt.size(16, 16)
                                    source: section.modelData.icon !== "" ? themeIcons.find(section.modelData.icon) : ""
                                }
                                ListText {
                                    x: list.floatingCards ? 24 : (list.looks.text_left ?? 30)
                                    width: parent.width - x - (section.stacked ? 108 : 40)
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: section.modelData.name
                                    font.pixelSize: list.theme.fonts.notification_list_heading.size
                                    font.bold: list.theme.fonts.notification_list_heading.bold ?? true
                                }
                                Rectangle {
                                    visible: section.stacked
                                    anchors.right: closeButton.left
                                    anchors.rightMargin: 4
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: stackBtnLbl.implicitWidth + 12
                                    height: 18
                                    radius: 9
                                    color: list.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10)

                                    ListText {
                                        id: stackBtnLbl
                                        anchors.centerIn: parent
                                        text: section.expanded
                                            ? "Show Less"
                                            : (section.modelData.notifications.length - 1) + " more"
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: list.toggleAppExpanded(section.modelData.name)
                                    }
                                }
                                Item {
                                    id: closeButton
                                    readonly property var picture: list.looks.close_image
                                    width: 24
                                    height: parent.height
                                    x: parent.width - width - (list.looks.close_right ?? 6)
                                    Image {
                                        visible: !list.floatingCards && closeButton.picture !== undefined
                                        anchors.centerIn: parent
                                        source: closeButton.picture !== undefined
                                            ? "file://" + list.themeDirectory + "/"
                                              + (closeArea.pressed ? (list.looks.close_pressed_image ?? closeButton.picture)
                                                                   : closeButton.picture)
                                            : ""
                                    }
                                    ListText {
                                        visible: list.floatingCards || closeButton.picture === undefined
                                        anchors.centerIn: parent
                                        text: "×"
                                        opacity: closeArea.pressed ? 0.5 : 1
                                    }
                                    MouseArea {
                                        id: closeArea
                                        anchors.fill: parent
                                        onClicked: list.banners.dismissProgram(section.modelData.name)
                                    }
                                }
                            }

                            Repeater {
                                model: section.visibleNotes

                                Item {
                                    id: entry
                                    required property var modelData
                                    required property int index
                                    readonly property var actionList: list.banners.extraActions(entry.modelData)
                                    readonly property bool showPeek: section.stacked && !section.expanded && index === 0
                                    width: list.floatingCards ? section.width - 20 : section.width
                                    x: list.floatingCards ? 10 : 0
                                    height: body.y + (body.text !== "" ? body.height : 0)
                                            + (actionList.length > 0 ? 30 : 0)
                                            + (list.looks.entry_bottom_padding ?? 8)
                                            + (showPeek ? list.stackPeekOffset : 0)

                                    // Peek card layer underneath collapsed notification stack.
                                    Rectangle {
                                        visible: entry.showPeek
                                        x: 8
                                        y: list.stackPeekOffset
                                        width: parent.width - 16
                                        height: parent.height - list.stackPeekOffset
                                        radius: list.floatingCards ? list.cardRadius : 6
                                        opacity: 0.72
                                        color: list.floatingCards
                                            ? ThemeValues.color((list.looks.card_background ?? ({})).color ?? (list.isDark ? "#242428dc" : "#f4f6f9dc"))
                                            : (list.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))
                                        border.width: 1
                                        border.color: list.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10)
                                    }

                                    Rectangle {
                                        visible: list.floatingCards
                                        width: parent.width
                                        height: parent.height - (entry.showPeek ? list.stackPeekOffset : 0)
                                        radius: list.cardRadius
                                        color: ThemeValues.color((list.looks.card_background ?? ({})).color ?? (list.isDark ? "#242428dc" : "#f4f6f9dc"))
                                        border.width: (list.looks.card_background?.border ?? ({})).width ?? 1
                                        border.color: ThemeValues.color((list.looks.card_background?.border ?? ({})).color ?? (list.isDark ? "#ffffff24" : "#00000014"))
                                        GlassRim {
                                            anchors.fill: parent
                                            settings: list.settings
                                            choices: list.choices
                                            radius: list.cardRadius
                                        }
                                    }

                                    Rectangle {
                                        visible: !list.floatingCards && list.looks.divider_color !== undefined
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 1
                                        color: ThemeValues.color(list.looks.divider_color)
                                    }
                                    Image {
                                        visible: !list.floatingCards && list.looks.unread_image !== undefined
                                        x: list.looks.unread_left ?? 12
                                        y: list.looks.unread_top ?? 8
                                        source: visible ? "file://" + list.themeDirectory + "/" + list.looks.unread_image : ""
                                    }
                                    ListText {
                                        id: title
                                        x: list.floatingCards ? 12 : (list.looks.text_left ?? 30)
                                        y: list.floatingCards ? 8 : (list.looks.title_top ?? 2)
                                        width: parent.width - x - 60
                                        text: entry.modelData.summary
                                        font.bold: true
                                    }
                                    ListText {
                                        // Under the pointer, the time gives way to a close button.
                                        visible: !entryHover.hovered
                                        anchors.right: parent.right
                                        anchors.rightMargin: list.looks.time_right ?? 10
                                        y: title.y + 2
                                        text: list.ago(list.banners.arrivedAt(entry.modelData), clock.date.getTime())
                                        font.pixelSize: list.theme.fonts.notification_list_time.size
                                        font.bold: list.theme.fonts.notification_list_time.bold ?? true
                                    }
                                    ListText {
                                        id: body
                                        x: title.x
                                        y: title.y + (list.looks.line_height ?? 17)
                                        width: parent.width - x - (list.looks.time_right ?? 10)
                                        text: entry.modelData.body
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: 3
                                        lineHeightMode: Text.FixedHeight
                                        lineHeight: list.looks.line_height ?? 17
                                    }
                                    HoverHandler {
                                        id: entryHover
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            if (entry.showPeek) {
                                                list.toggleAppExpanded(section.modelData.name)
                                            } else {
                                                list.banners.answerKept(entry.modelData)
                                            }
                                        }
                                    }
                                    Row {
                                        visible: entry.actionList.length > 0
                                        x: title.x
                                        y: body.y + (body.text !== "" ? body.height : 0) + 4
                                        spacing: 6
                                        z: 2

                                        Repeater {
                                            model: entry.actionList
                                            Rectangle {
                                                required property var modelData
                                                width: Math.min(115, Math.max(50, nActLbl.implicitWidth + 14))
                                                height: 22
                                                radius: (list.actionLooks.button ?? ({})).radius ?? 6
                                                color: ThemeValues.color(nActHover.hovered
                                                    ? ((list.actionLooks.button_hover ?? ({})).color ?? "#00000024")
                                                    : ((list.actionLooks.button ?? ({})).color ?? "#00000014"))

                                                Text {
                                                    id: nActLbl
                                                    anchors.centerIn: parent
                                                    width: parent.width - 8
                                                    horizontalAlignment: Text.AlignHCenter
                                                    elide: Text.ElideRight
                                                    textFormat: Text.PlainText
                                                    text: modelData.text || modelData.identifier
                                                    color: ThemeValues.color(list.actionLooks.text_color ?? list.looks.text_color ?? "#1d1d1f")
                                                    font.family: list.theme.fonts.notification_list.family
                                                    font.pixelSize: Math.max(10, list.theme.fonts.notification_list.size - 1)
                                                    font.bold: true
                                                }
                                                HoverHandler { id: nActHover }
                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: mouse => {
                                                        mouse.accepted = true
                                                        list.banners.invokeAction(entry.modelData, modelData)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    ListText {
                                        visible: entryHover.hovered
                                        anchors.right: parent.right
                                        anchors.rightMargin: list.looks.time_right ?? 10
                                        y: title.y
                                        text: "×"
                                        font.bold: true
                                        opacity: entryClose.pressed ? 0.5 : 1
                                        MouseArea {
                                            id: entryClose
                                            anchors.fill: parent
                                            anchors.margins: -6
                                            onClicked: list.banners.dismiss(entry.modelData)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // --- Today Widgets Section ---
                    Rectangle {
                        width: parent.width
                        height: 1
                        color: ThemeValues.color(list.looks.divider_color ?? "#00000022")
                    }

                    Item {
                        width: parent.width
                        height: 34

                        ListText {
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Today"
                            color: ThemeValues.color(list.looks.heading_color ?? list.looks.text_color ?? "#ffffff")
                            font.pixelSize: Math.max(11, list.theme.fonts.notification_list_heading.size)
                            font.bold: true
                        }

                        Rectangle {
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            width: custLbl.implicitWidth + 14
                            height: 20
                            radius: 10
                            color: list.customizingToday
                                ? list.accentColor
                                : (list.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10))

                            ListText {
                                id: custLbl
                                anchors.centerIn: parent
                                text: list.customizingToday ? "Done" : "Customize"
                                font.pixelSize: 10
                                font.bold: true
                                color: list.customizingToday
                                    ? "#ffffff"
                                    : ThemeValues.color(list.looks.heading_color ?? list.looks.text_color ?? "#ffffff")
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: list.customizingToday = !list.customizingToday
                            }
                        }
                    }

                    Flow {
                        visible: list.customizingToday
                        width: parent.width - 24
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 6
                        bottomPadding: 10

                        Repeater {
                            model: WidgetLayout.widgetCatalog()
                            Rectangle {
                                required property var modelData
                                readonly property bool enabled: list.todayTypes.includes(modelData.type)
                                width: pillTxt.implicitWidth + 16
                                height: 22
                                radius: 11
                                color: enabled
                                    ? list.accentColor
                                    : (list.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08))

                                Text {
                                    id: pillTxt
                                    anchors.centerIn: parent
                                    text: modelData.title
                                    color: parent.enabled ? "#ffffff" : (list.isDark ? "#f5f5f7" : "#1d1d1f")
                                    font.family: list.theme.fonts.notification_list.family
                                    font.pixelSize: 10
                                    font.bold: parent.enabled
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: list.toggleTodayType(modelData.type)
                                }
                            }
                        }
                    }

                    Column {
                        width: parent.width - 24
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Component { id: sbClock; Widgets.ClockWidget {} }
                        Component { id: sbCalendar; Widgets.CalendarWidget {} }
                        Component { id: sbSysMon; Widgets.SystemMonitorWidget {} }
                        Component { id: sbStorage; Widgets.StorageWidget {} }
                        Component { id: sbWeather; Widgets.WeatherWidget {} }
                        Component { id: sbNowPlaying; Widgets.NowPlayingWidget {} }
                        Component { id: sbNote; Widgets.StickyNoteWidget {} }
                        Component { id: sbPhotos; Widgets.PhotosWidget {} }
                        Component { id: sbHomeAssistant; Widgets.HomeAssistantWidget {} }
                        Component { id: sbFindMy; Widgets.FindMyWidget {} }
                        Component { id: sbScreenTime; Widgets.ScreenTimeWidget {} }
                        Component { id: sbTips; Widgets.TipsWidget {} }
                        Component { id: sbStocks; Widgets.StocksWidget {} }
                        Component { id: sbNews; Widgets.NewsWidget {} }
                        Component { id: sbPodcasts; Widgets.PodcastsWidget {} }
                        Component { id: sbReminders; Widgets.RemindersWidget {} }
                        Component { id: sbContacts; Widgets.ContactsWidget {} }

                        Repeater {
                            model: list.todayTypes
                            Rectangle {
                                id: sbCard
                                required property string modelData
                                readonly property real scaleFactor: width / 356
                                width: parent.width
                                height: Math.round(170 * scaleFactor)
                                radius: 16
                                clip: true
                                color: list.isDark ? Qt.rgba(0.14, 0.15, 0.17, 0.78) : Qt.rgba(0.95, 0.96, 0.98, 0.85)
                                border.width: 1
                                border.color: list.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.10)

                                Item {
                                    width: 356
                                    height: 170
                                    transformOrigin: Item.TopLeft
                                    scale: sbCard.scaleFactor

                                    Loader {
                                        anchors.fill: parent
                                        sourceComponent: sbCard.modelData === "clock" ? sbClock
                                            : sbCard.modelData === "calendar" ? sbCalendar
                                            : sbCard.modelData === "system_monitor" ? sbSysMon
                                            : sbCard.modelData === "storage" ? sbStorage
                                            : sbCard.modelData === "weather" ? sbWeather
                                            : sbCard.modelData === "now_playing" ? sbNowPlaying
                                            : sbCard.modelData === "sticky_note" ? sbNote
                                            : sbCard.modelData === "photos" ? sbPhotos
                                            : sbCard.modelData === "home_assistant" ? sbHomeAssistant
                                            : sbCard.modelData === "find_my" ? sbFindMy
                                            : sbCard.modelData === "screen_time" ? sbScreenTime
                                            : sbCard.modelData === "tips" ? sbTips
                                            : sbCard.modelData === "stocks" ? sbStocks
                                            : sbCard.modelData === "news" ? sbNews
                                            : sbCard.modelData === "podcasts" ? sbPodcasts
                                            : sbCard.modelData === "reminders" ? sbReminders
                                            : sbCard.modelData === "contacts" ? sbContacts
                                            : null
                                        onLoaded: {
                                            if (!item) {
                                                return
                                            }
                                            if ("size" in item) item.size = "medium"
                                            if ("isDark" in item) item.isDark = Qt.binding(() => list.isDark)
                                            if ("accentColor" in item) item.accentColor = Qt.binding(() => list.accentColor)
                                            if ("config" in item) item.config = Qt.binding(() => list.configForType(sbCard.modelData))
                                            if ("fonts" in item) item.fonts = Qt.binding(() => list.theme.fonts ?? ({}))
                                            if ("stats" in item) item.stats = sidebarStats
                                            if ("screenTime" in item) item.screenTime = list.screenTimeTracker
                                            if ("shell" in item) item.shell = list.shellRoot
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Item {
                        width: parent.width
                        height: 44

                        Rectangle {
                            anchors.centerIn: parent
                            width: editDesktopLbl.implicitWidth + 24
                            height: 26
                            radius: 13
                            color: list.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08)
                            border.width: 1
                            border.color: list.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.10)

                            ListText {
                                id: editDesktopLbl
                                anchors.centerIn: parent
                                text: "Edit Desktop Widgets…"
                                font.pixelSize: 11
                                font.bold: true
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    list.open = false
                                    if (list.shellRoot) {
                                        list.shellRoot.run("edit_widgets")
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // An optional shadow along the inner edge, colours listed from the
        // edge inwards: the desktop's own, when it slides aside.
        Row {
            visible: !list.floatingCards
            Repeater {
                model: list.looks.edge_shadow ?? []
                Rectangle {
                    required property string modelData
                    width: 1
                    height: shownPart.height
                    color: ThemeValues.color(modelData)
                }
            }
        }
    }
}
