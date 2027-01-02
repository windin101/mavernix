// Notifications: the shell is the session's notification service. Each
// notification shows as a banner in the screen's top right corner for
// notifications.banner_seconds, then moves to `kept`, the list of past
// notifications. Looks: the theme's [notifications.banner] and [animation.banner].

import QtQuick
import Quickshell
import Quickshell.Wayland
import Quickshell.Services.Notifications
import "ApplicationEntry.js" as ApplicationEntry
import "ThemeValues.js" as ThemeValues

Scope {
    id: root

    IconSource {
        id: themeIcons
    }

    required property var settings
    // May be null.
    property var sounds: null
    property var screen: null

    readonly property var theme: settings.theme
    readonly property var looks: (theme.notifications ?? ({})).banner ?? ({})
    readonly property var actionLooks: (theme.notifications ?? ({})).actions ?? ({})
    readonly property var wishes: settings.config.notifications ?? ({})
    // The shell's UserChoices, for the banner time and DND settings chosen in Settings.
    property var choices: null
    readonly property string themeDirectory: settings.theme_directory

    readonly property bool dndManual: choices?.value("notifications", "do_not_disturb") ?? wishes.do_not_disturb ?? false
    readonly property string focusMode: String(choices?.value("notifications", "focus_mode") ?? "")
    readonly property bool dndScheduled: choices?.value("notifications", "dnd_schedule") ?? wishes.dnd_schedule ?? false
    readonly property string dndFrom: choices?.value("notifications", "dnd_from") ?? wishes.dnd_from ?? "22:00"
    readonly property string dndUntil: choices?.value("notifications", "dnd_until") ?? wishes.dnd_until ?? "07:00"
    readonly property bool playSound: choices?.value("notifications", "sound") ?? wishes.sound ?? true
    readonly property var mutedApps: choices?.value("notifications", "muted_apps") ?? wishes.muted_apps ?? []

    SystemClock {
        id: dndClock
        precision: SystemClock.Minutes
    }

    function minutesOf(hhmm) {
        const match = /^(\d{1,2}):(\d{2})$/.exec(hhmm ?? "")
        if (!match) {
            return -1
        }
        const hours = Number(match[1])
        const mins = Number(match[2])
        if (hours < 0 || hours > 23 || mins < 0 || mins > 59) {
            return -1
        }
        return hours * 60 + mins
    }

    function inDndWindow(now, fromStr, untilStr) {
        const from = minutesOf(fromStr)
        const until = minutesOf(untilStr)
        if (from < 0 || until < 0 || from === until) {
            return false
        }
        const cur = now.getHours() * 60 + now.getMinutes()
        if (from < until) {
            return cur >= from && cur < until
        }
        return cur >= from || cur < until
    }

    readonly property bool dndScheduleActive: dndScheduled && inDndWindow(dndClock.date, dndFrom, dndUntil)
    readonly property bool doNotDisturbActive: dndManual || dndScheduleActive || focusMode !== ""
    readonly property string activeFocusLabel: {
        if (!doNotDisturbActive) return ""
        const map = { dnd: "Do Not Disturb", work: "Work", personal: "Personal", sleep: "Sleep" }
        return map[focusMode] ?? (dndManual ? "Do Not Disturb" : (dndScheduleActive ? "Scheduled" : "Focus"))
    }

    function isMutedApp(notification) {
        const list = mutedApps ?? []
        if (list.length === 0) {
            return false
        }
        const candidates = []
        if (notification.appName) {
            candidates.push(notification.appName.toLowerCase())
        }
        if (notification.desktopEntry) {
            candidates.push(notification.desktopEntry.toLowerCase())
            const entry = DesktopEntries.heuristicLookup(notification.desktopEntry)
            if (entry && entry.name) {
                candidates.push(entry.name.toLowerCase())
            }
        }
        for (const name of list) {
            if (candidates.includes(String(name).toLowerCase())) {
                return true
            }
        }
        return false
    }

    // Each of `arrive` and `leave` (or one for both): { kind, duration_ms, curve,
    // fade }, kind being "none", "fade", "slide" (sideways) or "drop" (from above).
    readonly property var motion: (theme.animation ?? ({})).banner ?? ({ kind: "none" })
    readonly property var arriving: motion.arrive ?? motion
    readonly property var leaving: motion.leave ?? motion
    function durationOf(way) {
        return (way.kind ?? "none") === "none" ? 0 : (way.duration_ms ?? 150)
    }

    property var showing: []

    // Banners that went unanswered, newest first, until they are closed.
    property var kept: []
    // Arrival time in milliseconds since 1970, by notification id.
    property var arrivals: ({})

    function arrivedAt(notification) {
        return arrivals[notification.id] ?? Date.now()
    }

    function keep(notification) {
        kept = [notification].concat(kept)
    }

    // A minimised window of the program a pressed notification came from;
    // shell.qml has the dock bring it back, perhaps from another desktop.
    signal minimizedWindowWanted(var window)

    // Tells the program its notification was pressed and brings its window
    // to the front: on Wayland, a program cannot raise itself on its own.
    function answer(notification) {
        for (const action of notification.actions) {
            if (action.identifier === "default") {
                action.invoke()
            }
        }
        if (!(notification.fromShell ?? false)) {
            bringForward(notification)
        }
    }

    // The program's window in view, or else a minimised one; a program
    // without windows is left alone.
    function bringForward(notification) {
        const names = [notification.desktopEntry, notification.appName].filter(name => name !== "")
        const entry = names.map(name => DesktopEntries.heuristicLookup(name)).find(found => found) ?? null
        const windows = ToplevelManager.toplevels.values.filter(window =>
            names.includes(window.appId)
            || (entry !== null && ApplicationEntry.of(DesktopEntries, window.appId) === entry))
        const inView = windows.find(window => !window.minimized)
        if (inView !== undefined) {
            inView.activate()
        } else if (windows.length > 0) {
            minimizedWindowWanted(windows[0])
        }
    }

    function extraActions(notification) {
        const list = notification?.actions ?? []
        const result = []
        for (const a of list) {
            if (a && a.identifier !== "default") {
                result.push(a)
                if (result.length >= 3) break
            }
        }
        return result
    }

    function invokeAction(notification, action) {
        if (!notification || !action) return
        action.invoke()
        if (!(notification.fromShell ?? false)) {
            bringForward(notification)
        }
        dismiss(notification)
    }

    function answerKept(notification) {
        answer(notification)
        dismiss(notification)
    }

    function dismiss(notification) {
        kept = kept.filter(other => other !== notification)
        notification.dismiss()
    }

    function dismissAll() {
        for (const notification of kept) {
            dismiss(notification)
        }
    }

    function dismissProgram(name) {
        for (const notification of kept.filter(other => other.appName === name)) {
            dismiss(notification)
        }
    }

    // A notice of the shell's own (ShellNotice.qml), shown like a program's.
    function showOwn(notice) {
        arrivals[notice.id] = Date.now()
        notice.closed.connect(() => {
            root.kept = root.kept.filter(other => other !== notice)
            root.remove(notice)
            notice.destroy()
        })
        show(notice)
    }

    function show(notification) {
        if (!(notification.fromShell ?? false) && (doNotDisturbActive || isMutedApp(notification))) {
            keep(notification)
            return
        }
        if (sounds !== null && playSound) {
            sounds.play("message")
        }
        showing = showing.concat([notification])
    }

    function remove(notification) {
        if (showing.includes(notification)) {
            showing = showing.filter(other => other !== notification)
        }
    }

    NotificationServer {
        bodySupported: true
        actionsSupported: true
        imageSupported: true

        onNotification: notification => {
            notification.tracked = true
            root.arrivals[notification.id] = Date.now()
            // Quickshell destroys the notification as soon as this handler returns, so
            // it must leave both lists now: a Repeater over a list holding a destroyed
            // object crashes the shell (a Qt bug).
            notification.closed.connect(() => {
                root.kept = root.kept.filter(other => other !== notification)
                root.remove(notification)
            })
            root.show(notification)
        }
    }

    PanelWindow {
        screen: root.screen
        id: stackWindow

        visible: root.showing.length > 0

        // The banner pictures may have room for a shadow around the panel
        // (background_margins: top, right, bottom, left).
        readonly property var margin: root.looks.background_margins ?? [0, 0, 0, 0]
        readonly property var panelLooks: root.theme.panel ?? ({})
        readonly property bool panelOnTop: (root.settings.config.panel?.position ?? "top") === "top"

        anchors {
            top: true
            right: true
        }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.namespace: "desktop-banner"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        margins.top: (panelOnTop ? (panelLooks.height ?? 0) : 0) + (root.looks.top_gap ?? 8) - margin[0]
        margins.right: (root.looks.edge_gap ?? 8) - margin[1]
        color: "transparent"

        implicitWidth: (root.looks.width ?? 320) + margin[1] + margin[3]
        implicitHeight: stack.height + margin[0] + margin[2]

        // Only the banners take the pointer, not their shadows or the gaps between.
        mask: Region {
            item: stack
        }

        Column {
            id: stack
            x: stackWindow.margin[3]
            y: stackWindow.margin[0]
            width: root.looks.width ?? 320
            spacing: root.looks.gap ?? 8

            Repeater {
                // A ScriptModel keeps the banners that stay when the list changes; a
                // Repeater over the list itself rebuilds every banner, restarting its time.
                model: ScriptModel {
                    values: root.showing
                }

                Item {
                    id: banner

                    required property var modelData
                    readonly property var notification: modelData

                    readonly property int textLines: notification.body === "" ? 0 : Math.min(body.lineCount, 2)
                    readonly property var heights: root.looks.heights ?? [44, 60, 76]
                    readonly property var actionList: root.extraActions(notification)
                    readonly property real actionRowH: actionList.length > 0 ? 30 : 0

                    width: stack.width
                    height: heights[textLines] + actionRowH

                    // `come` runs from 0 to 1 as the banner arrives, `gone` as it leaves.
                    property bool present: false
                    Component.onCompleted: present = true
                    property real come: present || gone > 0 || throwing.running ? 1 : 0
                    property real gone: 0
                    Behavior on come {
                        NumberAnimation {
                            duration: root.durationOf(root.arriving)
                            easing.type: ThemeValues.easing(root.arriving.curve ?? "ease-out")
                        }
                    }
                    NumberAnimation {
                        id: going
                        target: banner
                        property: "gone"
                        to: 1
                        duration: root.durationOf(root.leaving)
                        easing.type: ThemeValues.easing(root.leaving.curve ?? "ease-in")
                    }

                    function share(way, kind, along) {
                        return (way.kind ?? "none") === kind ? along : 0
                    }
                    function fades(way) {
                        return way.kind === "fade" || (way.fade ?? false)
                    }
                    opacity: (fades(root.arriving) ? come : 1) * (fades(root.leaving) ? 1 - gone : 1)
                    transform: Translate {
                        x: (banner.share(root.arriving, "slide", 1 - banner.come) + banner.share(root.leaving, "slide", banner.gone))
                           * (banner.width + stackWindow.margin[1]) + banner.swiped
                        // Up past the window's top, so the banner comes out from under the panel.
                        y: -(banner.share(root.arriving, "drop", 1 - banner.come) + banner.share(root.leaving, "drop", banner.gone))
                           * (banner.y + banner.height + stackWindow.margin[0])
                    }

                    property bool answered: false
                    function leave(tellProgram) {
                        if (!present) {
                            return
                        }
                        present = false
                        answered = tellProgram
                        stay.stop()
                        // First, so that a banner never stays invisible yet holding its corner.
                        going.start()
                        goodbye.start()
                        if (tellProgram) {
                            root.answer(notification)
                        }
                    }

                    // Swiped to the right, a banner follows the pointer or the fingers on
                    // a touchpad; let go far or fast enough, it is thrown off the screen
                    // into the notification list, as if its time had run out.
                    property real swiped: 0
                    readonly property real throwDistance: width / 3
                    readonly property real throwSpeed: 800
                    readonly property bool swiping: swipeDrag.active || swipeQuiet.running
                    Behavior on swiped {
                        enabled: !banner.swiping && !throwing.running
                        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                    }
                    // Pixels a second to the right, as the pointer last moved.
                    property real swipeSpeed: 0
                    onSwipingChanged: {
                        if (swiping) {
                            stay.stop()
                            swipeSpeed = 0
                        } else if (present && (swiped > throwDistance || swipeSpeed > throwSpeed)) {
                            present = false
                            throwing.start()
                        } else if (present) {
                            swiped = 0
                            stay.restart()
                        }
                    }
                    NumberAnimation {
                        id: throwing
                        target: banner
                        property: "swiped"
                        to: banner.width + stackWindow.margin[1]
                        duration: 150
                        easing.type: Easing.InCubic
                        onFinished: {
                            root.keep(banner.notification)
                            // Last: this removes the banner.
                            root.remove(banner.notification)
                        }
                    }

                    // The program's own time is in milliseconds (the notification protocol's
                    // unit, though Quickshell's documentation says seconds).
                    Timer {
                        id: stay
                        running: true
                        interval: banner.notification.expireTimeout > 0
                                  ? banner.notification.expireTimeout
                                  : 1000 * (root.choices?.value("notifications", "banner_seconds") ?? 5)
                        onTriggered: banner.leave(false)
                    }
                    Timer {
                        id: goodbye
                        interval: root.durationOf(root.leaving)
                        onTriggered: {
                            const notification = banner.notification
                            // A pressed banner is done with; an unanswered one goes to `kept`.
                            if (banner.answered) {
                                // Closing the notification removes this banner too.
                                notification.dismiss()
                            } else {
                                root.keep(notification)
                                // Last: this removes the banner.
                                root.remove(notification)
                            }
                        }
                    }

                    Fill {
                        x: -stackWindow.margin[3]
                        y: -stackWindow.margin[0]
                        width: parent.width + stackWindow.margin[1] + stackWindow.margin[3]
                        height: parent.height + stackWindow.margin[0] + stackWindow.margin[2]
                        themeDirectory: root.themeDirectory
                        fill: (root.looks.backgrounds ?? [])[banner.textLines] ?? ({ color: "#f4f4f4" })
                    }
                    GlassRim {
                        x: -stackWindow.margin[3]
                        y: -stackWindow.margin[0]
                        width: parent.width + stackWindow.margin[1] + stackWindow.margin[3]
                        height: parent.height + stackWindow.margin[0] + stackWindow.margin[2]
                        settings: root.settings
                        choices: root.choices
                        radius: ((root.looks.backgrounds ?? [])[banner.textLines] ?? ({})).radius ?? 14
                    }

                    Image {
                        id: icon
                        readonly property var inset: root.looks.icon_inset ?? [8, 6]
                        x: inset[0]
                        y: inset[1]
                        width: root.looks.icon_size ?? 32
                        height: width
                        sourceSize: Qt.size(width, height)
                        source: banner.notification.image !== ""
                            ? banner.notification.image
                            : (banner.notification.appIcon !== "" ? themeIcons.find(banner.notification.appIcon) : "")
                    }

                    Text {
                        id: title
                        x: root.looks.text_left ?? 48
                        width: parent.width - x - (root.looks.text_right ?? 12)
                        y: (root.looks.title_baseline_row ?? 20) - baselineOffset
                        elide: Text.ElideRight
                        // Programs may send markup; it is shown as typed.
                        textFormat: Text.PlainText
                        text: banner.notification.summary
                        color: ThemeValues.color(root.looks.title_color ?? "#000000")
                        font.family: root.theme.fonts.banner_title.family
                        font.pixelSize: root.theme.fonts.banner_title.size
                        font.bold: root.theme.fonts.banner_title.bold ?? false
                    }

                    Text {
                        id: body
                        x: title.x
                        width: title.width
                        y: (root.looks.text_baseline_row ?? 36) - baselineOffset
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: banner.notification.body
                        color: ThemeValues.color(root.looks.text_color ?? "#000000")
                        font.family: root.theme.fonts.banner_text.family
                        font.pixelSize: root.theme.fonts.banner_text.size
                        font.bold: root.theme.fonts.banner_text.bold ?? false
                        lineHeightMode: Text.FixedHeight
                        lineHeight: root.looks.text_line_height ?? 14
                    }

                    // A press; once the pointer moves, the swipe below takes over and it
                    // is not one.
                    TapHandler {
                        onTapped: banner.leave(true)
                    }
                    Row {
                        visible: banner.actionList.length > 0
                        x: title.x
                        y: banner.heights[banner.textLines] - 2
                        width: title.width
                        spacing: 6
                        z: 2

                        Repeater {
                            model: banner.actionList
                            Rectangle {
                                required property var modelData
                                width: Math.min(120, Math.max(54, actLabel.implicitWidth + 16))
                                height: 22
                                radius: (root.actionLooks.button ?? ({})).radius ?? 6
                                color: ThemeValues.color(actHover.hovered
                                    ? ((root.actionLooks.button_hover ?? ({})).color ?? "#00000024")
                                    : ((root.actionLooks.button ?? ({})).color ?? "#00000014"))

                                Text {
                                    id: actLabel
                                    anchors.centerIn: parent
                                    width: parent.width - 8
                                    horizontalAlignment: Text.AlignHCenter
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                    text: modelData.text || modelData.identifier
                                    color: ThemeValues.color(root.actionLooks.text_color ?? root.looks.title_color ?? "#1d1d1f")
                                    font.family: root.theme.fonts.banner_text.family
                                    font.pixelSize: Math.max(10, root.theme.fonts.banner_text.size - 1)
                                    font.bold: true
                                }
                                HoverHandler { id: actHover }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: mouse => {
                                        mouse.accepted = true
                                        root.invokeAction(banner.notification, modelData)
                                    }
                                }
                            }
                        }
                    }
                    DragHandler {
                        id: swipeDrag
                        target: null
                        yAxis.enabled: false
                        enabled: banner.present
                        onTranslationChanged: {
                            banner.swiped = Math.max(0, translation.x)
                            banner.swipeSpeed = centroid.velocity.x
                        }
                    }
                    WheelHandler {
                        enabled: banner.present
                        acceptedDevices: PointerDevice.TouchPad
                        onWheel: event => {
                            if (Math.abs(event.pixelDelta.x) < Math.abs(event.pixelDelta.y)) {
                                return
                            }
                            banner.swiped = Math.max(0, banner.swiped + event.pixelDelta.x)
                            if (event.phase === Qt.ScrollEnd) {
                                // Ends the swipe.
                                swipeQuiet.stop()
                            } else {
                                swipeQuiet.restart()
                            }
                        }
                    }
                    // A touchpad does not always say when the fingers have left it.
                    Timer {
                        id: swipeQuiet
                        interval: 150
                    }
                }
            }
        }
    }
}
