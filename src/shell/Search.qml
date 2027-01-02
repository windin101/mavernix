// Search: a field that drops from the panel, listing applications and home
// folder files matching the name typed, then any web searches from the
// config. `toggle()` opens and closes it. Theme: [search]; wording, folders
// and web searches: the config's [search].
//
// Files are found with `find`, restarted shortly after each change, not
// through an index.

import QtQuick
import QtQuick.Effects
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Shell.Native
import "ApplicationMatch.js" as ApplicationMatch
import "ApplicationName.js" as ApplicationName
import "SearchMath.js" as SearchMath
import "StartProgram.js" as StartProgram
import "ThemeValues.js" as ThemeValues

PanelWindow {
    id: search

    IconSource {
        id: themeIcons
        choices: search.choices
    }

    // UserChoices, for user-chosen app icons; may be null.
    property var choices: null
    property var shell: null
    property var clipboardHistory: null

    required property var settings

    readonly property var theme: settings.theme
    readonly property var looks: theme.search ?? ({})
    readonly property var menuLooks: theme.menu
    readonly property var wishes: settings.config.search ?? ({})
    readonly property string themeDirectory: settings.theme_directory

    property bool open: false
    function toggle() {
        open = !open
    }
    onOpenChanged: {
        field.text = ""
        marked = 0
        if (open) {
            field.forceActiveFocus()
        }
    }

    visible: open && keepShown.canShow
    KeepShown {
        id: keepShown
        target: search
    }

    // Full-screen unblurred click-catcher; the blurred Spotlight box lives in
    // boxWindow below so Wayfire only blurs the box region.
    anchors {
        left: true
        right: true
        top: true
        bottom: true
    }
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    color: "transparent"

    mask: Region {
        item: search.open ? searchOutside : null

        Region {
            x: boxWindow.margins.left
            y: boxWindow.margins.top
            width: search.open ? boxWindow.width : 0
            height: search.open ? boxWindow.height : 0
            intersection: Intersection.Subtract
        }
    }

    MouseArea {
        id: searchOutside
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: search.open = false
    }

    // --- What is found ----------------------------------------------------------

    readonly property string wanted: field.text.trim()
    readonly property string wantedLowerCase: wanted.toLowerCase()
    readonly property int mostOfAKind: search.choices?.value("search", "most_of_a_kind") ?? wishes.most_of_a_kind ?? 5
    readonly property int searchDepth: search.choices?.value("search", "depth") ?? wishes.depth ?? 4
    readonly property var searchFolders: search.choices?.value("search", "folders") ?? wishes.folders ?? ["~"]
    readonly property var excludedFolders: search.choices?.value("search", "excluded_folders") ?? wishes.excluded_folders ?? []
    readonly property bool showApplications: search.choices?.value("search", "show_applications") ?? wishes.show_applications ?? true
    readonly property bool showFiles: search.choices?.value("search", "show_files") ?? wishes.show_files ?? true
    readonly property bool showFolders: search.choices?.value("search", "show_folders") ?? wishes.show_folders ?? true
    readonly property bool showWeb: search.choices?.value("search", "show_web") ?? wishes.show_web ?? true
    readonly property bool showCalculator: search.choices?.value("search", "show_calculator") ?? wishes.show_calculator ?? true
    readonly property bool showSettings: search.choices?.value("search", "show_settings") ?? wishes.show_settings ?? true
    readonly property bool showActions: search.choices?.value("search", "show_actions") ?? wishes.show_actions ?? true
    readonly property bool showClipboard: search.choices?.value("search", "show_clipboard") ?? wishes.show_clipboard ?? true
    readonly property bool showPreview: search.choices?.value("search", "show_preview")
        ?? (wishes.show_preview !== undefined ? wishes.show_preview : (looks.preview?.enabled ?? false))
    // One letter is in nearly every name, so files wait for this many.
    readonly property int fewestLettersForFiles: 2

    TextEdit {
        id: clipboardHelper
        visible: false
        function copyText(value) {
            text = value
            selectAll()
            copy()
        }
    }

    readonly property var settingsPanes: [
        { id: "theme", title: "Theme", icon: "preferences-desktop-theme", keywords: "look appearance dark light colors colours style night day schedule" },
        { id: "desktop", title: "Desktop", icon: "preferences-desktop-wallpaper", keywords: "wallpaper background picture image name icons files" },
        { id: "dock", title: "Dock & Menu Bar", icon: "preferences-dock", keywords: "taskbar launcher magnification hide autohide size menu bar status icons" },
        { id: "notifications", title: "Notifications", icon: "preferences-system-notifications", keywords: "alerts banners do not disturb dnd quiet silent mute sound schedule" },
        { id: "search", title: "Spotlight", icon: "system-search", keywords: "search find files folders privacy exclude index web calculator" },
        { id: "icons", title: "App Icons & Names", icon: "applications-other", keywords: "application program icon picture change name rename" },
        { id: "desktops", title: "Mission Control", icon: "preferences-desktop-virtual", keywords: "desktops workspaces spaces virtual overview hot corners expose" },
        { id: "windows", title: "Windows", icon: "preferences-system-windows", keywords: "snap tile title bar buttons double click drag move resize" },
        { id: "defaults", title: "Default Apps", icon: "applications-other", keywords: "default programs browser mail open with" },
        { id: "startup", title: "Startup", icon: "preferences-system-startup", keywords: "login autostart start programs items" },
        { id: "toolkits", title: "App Style", icon: "preferences-system", keywords: "gtk qt kde programs apps look theme icons" },
        { id: "display", title: "Display", icon: "preferences-desktop-display", keywords: "screen monitor resolution refresh rate scale size brightness arrange" },
        { id: "energy", title: "Energy", icon: "preferences-system-power-management", keywords: "power battery sleep suspend screen off lock lid saver" },
        { id: "keyboard", title: "Keyboard", icon: "input-keyboard", keywords: "shortcuts keys hotkeys layout language input sources typing repeat" },
        { id: "mouse", title: "Mouse", icon: "input-mouse", keywords: "pointer cursor speed acceleration scroll wheel left handed button" },
        { id: "trackpad", title: "Trackpad", icon: "input-touchpad", keywords: "touchpad tap click scroll natural gestures" },
        { id: "sound", title: "Sound", icon: "preferences-desktop-sound", keywords: "volume audio speaker headphones microphone input output alert beep" },
        { id: "network", title: "Network", icon: "preferences-system-network", keywords: "wifi wi-fi wlan wireless internet ethernet cable lan ip router password" },
        { id: "bluetooth", title: "Bluetooth", icon: "preferences-system-bluetooth", keywords: "pair headphones keyboard mouse speaker devices" },
        { id: "datetime", title: "Date & Time", icon: "preferences-system-time", keywords: "clock time date timezone zone ntp calendar 24 hour seconds" },
        { id: "users", title: "Users & Groups", icon: "system-users", keywords: "account user profile picture avatar face name admin login items" },
        { id: "printers", title: "Printers & Scanners", icon: "printer", keywords: "print printer scanner cups queue fax paper default" },
        { id: "accessibility", title: "Accessibility", icon: "preferences-desktop-accessibility", keywords: "cursor pointer size shake reduce motion transparency blur flash keyboard repeat" },
        { id: "extensions", title: "Extensions", icon: "preferences-plugin", keywords: "plugins add-ons addons" }
    ]

    readonly property var foundSettingsPanes: {
        if (!showSettings || wanted === "") {
            return []
        }
        const matches = settingsPanes.filter(pane =>
            pane.title.toLowerCase().includes(wantedLowerCase) ||
            pane.keywords.toLowerCase().includes(wantedLowerCase))
        matches.sort((a, b) => closerMatchFirst(a.title, b.title))
        return matches.slice(0, mostOfAKind)
    }

    // Names starting with the text come first, then shorter ones.
    function closerMatchFirst(firstName, secondName) {
        const firstBegins = firstName.toLowerCase().startsWith(wantedLowerCase)
        const secondBegins = secondName.toLowerCase().startsWith(wantedLowerCase)
        if (firstBegins !== secondBegins) {
            return firstBegins ? -1 : 1
        }
        if (firstName.length !== secondName.length) {
            return firstName.length - secondName.length
        }
        return firstName.localeCompare(secondName)
    }

    readonly property var foundApplications: {
        if (wanted === "") {
            return []
        }
        // Found by name first, then by what they are or their keywords.
        const matches = []
        for (const entry of DesktopEntries.applications.values) {
            const strength = entry.noDisplay ? 0 : ApplicationMatch.strength(entry, search.wantedLowerCase, search.choices)
            if (strength > 0) {
                matches.push({ entry: entry, strength: strength })
            }
        }
        matches.sort((first, second) => second.strength - first.strength
                                         || search.closerMatchFirst(ApplicationName.of(first.entry, search.choices),
                                                                  ApplicationName.of(second.entry, search.choices)))
        return matches.slice(0, mostOfAKind).map(match => match.entry)
    }

    // Paths from `find`; folders end with a slash.
    property var foundPaths: []

    // Debounced, so typing a word does not start a search per letter.
    Timer {
        id: afterTyping
        interval: 250
        onTriggered: {
            finder.running = false
            if ((search.showFiles || search.showFolders) && search.wanted.length >= search.fewestLettersForFiles) {
                finder.running = true
            } else {
                search.foundPaths = []
            }
        }
    }
    onWantedChanged: {
        marked = 0
        afterTyping.restart()
    }

    Process {
        id: finder
        // Under the configured folders (home if none), skipping hidden ones and
        // privacy exclusions, a few levels deep. Characters special to -iname
        // are kept out of the pattern.
        function expandHome(path) {
            const home = Quickshell.env("HOME")
            return path.startsWith("~") ? home + path.substring(1) : path
        }
        readonly property var folders: (search.searchFolders ?? ["~"]).map(folder => expandHome(folder))
        readonly property var excluded: (search.excludedFolders ?? []).map(folder => {
            const full = expandHome(folder)
            return full.length > 1 && full.endsWith("/") ? full.slice(0, -1) : full
        })
        readonly property string pattern: "*" + search.wanted.replace(/[*?\[\]\\]/g, "") + "*"
        command: {
            const prune = ["-name", ".*"]
            for (const ex of excluded) {
                prune.push("-o", "-path", ex)
            }
            return ["find"].concat(folders).concat([
                "-mindepth", "1", "-maxdepth", String(search.searchDepth),
                "("]).concat(prune).concat([")", "-prune", "-o",
                "-iname", pattern,
                "(", "-type", "d", "-printf", "%p/\\n", "-o", "-type", "f", "-print", ")"])
        }
        stdout: StdioCollector {
            onStreamFinished: search.foundPaths = text.split("\n").filter(line => line !== "")
        }
    }

    function lastPart(path) {
        const trimmed = path.endsWith("/") ? path.slice(0, -1) : path
        return trimmed.substring(trimmed.lastIndexOf("/") + 1)
    }

    function closestPaths(folders) {
        const paths = foundPaths.filter(path => path.endsWith("/") === folders)
        paths.sort((first, second) => closerMatchFirst(lastPart(first), lastPart(second)))
        return paths.slice(0, mostOfAKind)
    }

    FileKind {
        id: fileKinds
    }

    // The file type's icon, else its family's, else a plain document.
    function fileIcon(path) {
        const icons = fileKinds.iconsFor(path)
        const own = themeIcons.find(icons.icon)
        return own !== "" ? own : themeIcons.path(icons.genericIcon, "text-x-generic")
    }

    function openPath(path) {
        Quickshell.execDetached((wishes.open_command ?? ["gio", "open"]).concat([path]))
    }

    readonly property var quickActions: [
        { title: "Toggle Dark Mode", keywords: "dark light appearance theme mode", icon: "preferences-desktop-theme",
          run: () => {
              const cur = String(search.settings?.desktop ?? "")
              const all = search.settings?.desktops ?? []
              const next = cur.endsWith("-dark") ? cur.slice(0, -5) : cur + "-dark"
              if (all.includes(next)) Quickshell.execDetached(["mavernix-switch", next])
              else Quickshell.execDetached(["mavernix-settings", "theme"])
          } },
        { title: "Lock Screen", keywords: "lock sleep password security", icon: "system-lock-screen",
          run: () => search.shell?.run("lock") },
        { title: "Start Screen Saver", keywords: "screensaver screen saver idle", icon: "preferences-desktop-screensaver",
          run: () => search.shell?.run("screensaver") },
        { title: "Toggle Do Not Disturb", keywords: "dnd focus silence mute notifications", icon: "notifications-disabled",
          run: () => search.shell?.toggleDoNotDisturb() },
        { title: "Take Screenshot", keywords: "capture screenshot record screen", icon: "applets-screenshooter",
          run: () => search.shell?.run("screenshot_toolbar") },
        { title: "Empty Trash", keywords: "trash bin empty clean delete", icon: "user-trash",
          run: () => search.shell?.run("empty_trash") },
        { title: "Mission Control", keywords: "overview windows spaces desktops", icon: "preferences-desktop-virtual",
          run: () => search.shell?.run("window_overview") },
        { title: "Force Quit…", keywords: "kill hang quit force app", icon: "process-stop",
          run: () => search.shell?.run("force_quit") },
        { title: "Tile Window Left", keywords: "snap tile left half window", icon: "view-left-new",
          run: () => search.shell?.run("tile_left") },
        { title: "Tile Window Right", keywords: "snap tile right half window", icon: "view-right-new",
          run: () => search.shell?.run("tile_right") },
        { title: "Fill Window", keywords: "maximize fill window snap", icon: "view-fullscreen",
          run: () => search.shell?.run("fill_window") },
        { title: "Center Window", keywords: "center middle window", icon: "view-restore",
          run: () => search.shell?.run("center_window") },
        { title: "Sleep", keywords: "suspend sleep power", icon: "system-suspend",
          run: () => Quickshell.execDetached(["systemctl", "suspend"]) },
        { title: "Restart…", keywords: "reboot restart power", icon: "system-reboot",
          run: () => Quickshell.execDetached(["systemctl", "reboot"]) },
        { title: "Shut Down…", keywords: "shutdown power off halt", icon: "system-shutdown",
          run: () => Quickshell.execDetached(["systemctl", "poweroff"]) }
    ]

    readonly property var foundActions: {
        if (!showActions || wanted === "") return []
        const matches = quickActions.filter(a =>
            a.title.toLowerCase().includes(wantedLowerCase) ||
            a.keywords.toLowerCase().includes(wantedLowerCase))
        matches.sort((a, b) => closerMatchFirst(a.title, b.title))
        return matches.slice(0, mostOfAKind)
    }

    readonly property var foundClipboard: {
        if (!showClipboard || wanted === "" || clipboardHistory === null) return []
        const all = clipboardHistory.items ?? []
        if (all.length === 0) return []
        let filter = ""
        if (wantedLowerCase === "clip" || wantedLowerCase === "clipboard") {
            return all.slice(0, mostOfAKind)
        } else if (wantedLowerCase.startsWith("clip ")) {
            filter = wantedLowerCase.slice(5).trim()
            return all.filter(it => filter === "" || it.text.toLowerCase().includes(filter)).slice(0, mostOfAKind)
        }
        if (wanted.length < 3) return []
        return all.filter(it => it.text.toLowerCase().includes(wantedLowerCase)).slice(0, Math.min(3, mostOfAKind))
    }

    // Rows { heading, name, icon, open(), kind, ... }; heading only on a kind's first row.
    readonly property var rows: {
        if (wanted === "") {
            return []
        }

        const result = []
        const add = (heading, entries) => entries.forEach((entry, number) => {
            result.push(Object.assign({}, entry, { heading: number === 0 ? heading : "" }))
        })

        if (showCalculator) {
            const calc = SearchMath.evaluate(wanted)
            if (calc !== null) {
                add(wishes.calculator_label ?? "Calculator", [{
                    kind: "calc",
                    name: calc.display,
                    subtitle: calc.expression,
                    detailText: calc.result,
                    icon: themeIcons.path("accessories-calculator", "application-x-executable"),
                    open: () => clipboardHelper.copyText(calc.result)
                }])
            }
        }
        if (showApplications) {
            add(wishes.applications_label ?? "Applications", foundApplications.map(entry => ({
                kind: "app",
                name: ApplicationName.of(entry, search.choices),
                subtitle: entry.genericName || "Application",
                detailText: entry.comment || entry.exec || "",
                icon: themeIcons.forEntry(entry, "application-x-executable"),
                open: () => StartProgram.start(Quickshell, entry, null)
            })))
        }
        if (showSettings && foundSettingsPanes.length > 0) {
            add(wishes.settings_label ?? "System Preferences", foundSettingsPanes.map(pane => ({
                kind: "setting",
                name: pane.title,
                subtitle: "System Settings Pane",
                detailText: "Open the " + pane.title + " settings pane.",
                icon: themeIcons.path(pane.icon, "preferences-system"),
                open: () => Quickshell.execDetached(["mavernix-settings", pane.id])
            })))
        }
        if (showActions && foundActions.length > 0) {
            add(wishes.actions_label ?? "Actions", foundActions.map(act => ({
                kind: "action",
                name: act.title,
                subtitle: "Quick Action",
                detailText: "Press Return to run " + act.title + ".",
                icon: themeIcons.path(act.icon, "system-run"),
                open: () => act.run()
            })))
        }
        if (showClipboard && foundClipboard.length > 0) {
            add(wishes.clipboard_label ?? "Clipboard", foundClipboard.map(clip => ({
                kind: "clipboard",
                name: clip.preview,
                subtitle: "Copied at " + clip.timestamp,
                detailText: clip.text,
                icon: themeIcons.path("edit-paste", "text-x-generic"),
                open: () => search.clipboardHistory?.copyText(clip.text)
            })))
        }
        if (showFiles) {
            add(wishes.files_label ?? "Files", closestPaths(false).map(path => ({
                kind: "file",
                path: path,
                name: lastPart(path),
                subtitle: path,
                icon: fileIcon(path),
                open: () => search.openPath(path)
            })))
        }
        if (showFolders) {
            add(wishes.folders_label ?? "Folders", closestPaths(true).map(path => ({
                kind: "folder",
                path: path,
                name: lastPart(path),
                subtitle: path,
                icon: themeIcons.path("folder"),
                open: () => search.openPath(path)
            })))
        }

        // The top hit is repeated first if the config has a heading for it.
        if (result.length > 0 && (wishes.top_hit_label ?? "") !== "") {
            result.unshift(Object.assign({}, result[0], { heading: wishes.top_hit_label }))
        }

        // "%s" in a web search's label and address stands for the text typed.
        if (showWeb) {
            const typed = wanted
            add(wishes.web_label ?? "Web", (wishes.web ?? []).map(entry => ({
                kind: "web",
                name: entry.label.replace("%s", typed),
                subtitle: "Web Search",
                detailText: entry.address.replace("%s", encodeURIComponent(typed)),
                icon: themeIcons.path(entry.icon ?? "applications-internet", "text-html"),
                open: () => search.openPath(entry.address.replace("%s", encodeURIComponent(typed)))
            })))
        }
        return result
    }

    readonly property var markedRow: rows[marked] ?? null
    readonly property bool previewVisible: showPreview && rows.length > 0
    readonly property real previewWidth: looks.preview?.width ?? 280
    readonly property var markedFilePreview: (previewVisible && markedRow !== null && (markedRow.kind === "file" || markedRow.kind === "folder"))
        ? fileKinds.filePreview(markedRow.path)
        : null

    property int marked: 0

    function openMarked() {
        const row = rows[marked]
        if (row !== undefined) {
            row.open()
            open = false
        }
    }

    // --- What is shown ----------------------------------------------------------

    // A font from this part's theme table, else the menus' font.
    component SearchText: Text {
        property var face: search.theme.fonts.search ?? search.theme.fonts.menu
        font.family: face.family
        font.pixelSize: face.size
        font.bold: face.bold ?? false
        elide: Text.ElideRight
    }

    // placement "centered": a box in the upper middle of the screen, rounded
    // all round (Spotlight since OS X 10.10); the default hangs from the panel.
    readonly property bool centered: (looks.placement ?? "panel") === "centered"
    // headings "above": a kind's name is a row of its own over its results,
    // rather than a column beside them.
    readonly property bool headingsAbove: (looks.headings ?? "beside") === "above"
    readonly property real headingRowHeight: looks.heading_row_height ?? 22
    readonly property real headingWidth: headingsAbove ? 0 : (looks.heading_width ?? 110)
    readonly property real rowHeight: looks.row_height ?? 22
    readonly property real iconSize: looks.icon_size ?? 16
    // Drawn like a menu's marked item unless the theme gives its own colours.
    readonly property var markFill: looks.highlight ?? menuLooks.highlight
    readonly property color markTextColor: ThemeValues.color(
        looks.highlight_text_color ?? menuLooks.highlight_text_color)

    PanelWindow {
        id: boxWindow
        screen: search.screen
        WlrLayershell.namespace: "desktop-search"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: search.open ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
        visible: search.open && boxKeepShown.canShow
        KeepShown {
            id: boxKeepShown
            target: boxWindow
        }
        exclusionMode: ExclusionMode.Ignore
        color: "transparent"
        anchors {
            left: true
            top: true
        }

        readonly property int pad: 40
        readonly property int topPad: search.centered ? pad : 0
        readonly property real screenW: Math.max(1, search.screen?.width ?? search.width)
        readonly property real screenH: Math.max(1, search.screen?.height ?? search.height)
        readonly property real baseBoxW: search.looks.width ?? 420
        readonly property real boxW: baseBoxW + (search.previewVisible ? search.previewWidth : 0)
        readonly property real boxScreenX: search.centered
            ? Math.round((screenW - boxW) / 2)
            : Math.round(screenW - boxW - (search.looks.right_inset ?? 12))
        readonly property real boxScreenY: search.centered
            ? Math.round(screenH * (search.looks.top_share ?? 0.25))
            : (search.theme.panel?.height ?? 0)

        margins.left: Math.max(0, boxScreenX - pad)
        margins.top: Math.max(0, boxScreenY - topPad)
        implicitWidth: Math.min(screenW - margins.left,
                                Math.max(1, Math.ceil(boxW) + (boxScreenX - margins.left) + pad))
        implicitHeight: Math.min(screenH - margins.top,
                                 Math.max(1, Math.ceil(box.height) + (boxScreenY - margins.top) + pad))

        onVisibleChanged: {
            if (visible && search.open) {
                field.forceActiveFocus()
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: search.open = false
        }

        Item {
            id: box
            width: boxWindow.boxW
            x: boxWindow.boxScreenX - boxWindow.margins.left
            y: boxWindow.boxScreenY - boxWindow.margins.top
            height: header.height + (search.previewVisible ? Math.max(results.height, 260) : results.height)

        // Keeps presses on the box from closing it.
        MouseArea {
            anchors.fill: parent
        }
        BoxFrame {
            looks: Object.assign({}, search.menuLooks, search.looks.box ?? ({}))
            squareTopLeft: !search.centered
            squareTopRight: !search.centered
        }
        GlassRim {
            anchors.fill: parent
            settings: search.settings
            choices: search.choices
            radius: (search.looks.box ?? ({})).corner_radius ?? search.menuLooks.corner_radius ?? 14
        }

        Rectangle {
            visible: search.looks.heading_column_color !== undefined && !search.headingsAbove
            y: header.height
            width: search.headingWidth
            height: results.height
            bottomLeftRadius: search.menuLooks.corner_radius
            color: ThemeValues.color(search.looks.heading_column_color ?? "#00000000")
        }
        Rectangle {
            visible: search.looks.divider_color !== undefined && !search.headingsAbove
            x: search.headingWidth
            y: header.height
            width: 1
            height: results.height
            color: ThemeValues.color(search.looks.divider_color ?? "#00000000")
        }

        Item {
            id: header
            width: parent.width
            height: search.looks.header_height ?? 32

            Fill {
                anchors.fill: parent
                fill: search.looks.header_background ?? ({ color: "#00000000" })
                themeDirectory: search.themeDirectory
            }
            Rectangle {
                visible: search.looks.header_line_color !== undefined
                         && (!search.centered || search.rows.length > 0)
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: ThemeValues.color(search.looks.header_line_color ?? "#00000000")
            }
            // The label, with an optional shadow one row lower.
            SearchText {
                visible: search.looks.header_text_shadow_color !== undefined
                face: label.face
                width: label.width
                horizontalAlignment: Text.AlignRight
                y: label.y + 1
                text: label.text
                color: ThemeValues.color(search.looks.header_text_shadow_color ?? "#00000000")
            }
            SearchText {
                id: label
                face: search.theme.fonts.search_label ?? search.theme.fonts.menu
                width: Math.max(0, search.headingWidth - (search.looks.label_gap ?? 8))
                horizontalAlignment: Text.AlignRight
                anchors.verticalCenter: parent.verticalCenter
                text: search.headingsAbove ? "" : (search.wishes.label ?? "")
                color: ThemeValues.color(search.looks.header_text_color ?? "#ffffff")
            }

            Item {
                id: fieldBox
                x: search.headingWidth + (search.looks.field_inset ?? 10)
                width: parent.width - x - (search.looks.field_right ?? 8)
                height: search.looks.field_height ?? 22
                y: search.looks.field_top ?? Math.round((header.height - height) / 2)

                Fill {
                    anchors.fill: parent
                    fill: search.looks.field ?? ({ color: "#ffffff", radius: 4 })
                    themeDirectory: search.themeDirectory
                }
                // The magnifier at the field's start, if the theme sizes it.
                Image {
                    id: fieldIcon
                    readonly property color iconColor: ThemeValues.color(search.looks.heading_color ?? "#808080")
                    visible: search.looks.field_icon_size !== undefined
                    x: search.looks.field_icon_inset ?? 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: search.looks.field_icon_size ?? 0
                    height: width
                    sourceSize: Qt.size(width * 2, height * 2)
                    source: {
                        if (!visible) {
                            return ""
                        }
                        const symbolic = themeIcons.find("edit-find-symbolic")
                        return symbolic !== "" ? symbolic : themeIcons.path("edit-find")
                    }
                    opacity: iconColor.a
                    layer.enabled: true
                    layer.effect: MultiEffect {
                        brightness: 1.0
                        colorization: 1.0
                        colorizationColor: Qt.rgba(fieldIcon.iconColor.r, fieldIcon.iconColor.g, fieldIcon.iconColor.b, 1)
                    }
                }
                SearchText {
                    visible: search.centered && field.text === ""
                    x: field.x
                    y: field.y
                    width: field.width
                    font.family: field.font.family
                    font.pixelSize: field.font.pixelSize
                    text: search.wishes.placeholder ?? search.wishes.label ?? ""
                    color: ThemeValues.color(search.looks.heading_color ?? "#808080")
                }
                TextInput {
                    id: field
                    x: search.looks.field_text_inset ?? 10
                    width: clearButton.x - x
                    // Centred unless the theme gives the baseline row.
                    y: search.looks.field_text_baseline_row !== undefined
                        ? Math.round(search.looks.field_text_baseline_row - baselineOffset)
                        : Math.round((fieldBox.height - height) / 2)
                    clip: true
                    color: ThemeValues.color(search.looks.field_text_color ?? "#000000")
                    readonly property var face: search.theme.fonts.search ?? search.theme.fonts.menu
                    font.family: face.family
                    font.pixelSize: search.looks.field_font_size ?? face.size

                    Keys.onEscapePressed: search.open = false
                    Keys.onDownPressed: search.marked = Math.min(search.rows.length - 1, search.marked + 1)
                    Keys.onUpPressed: search.marked = Math.max(0, search.marked - 1)
                    onAccepted: search.openMarked()
                }

                // Empties the field; shown while there is text.
                Rectangle {
                    id: clearButton
                    readonly property var buttonLooks: search.looks.clear_button ?? ({})
                    readonly property real crossLength: buttonLooks.cross_length ?? 7
                    visible: field.text !== ""
                    width: buttonLooks.size ?? 14
                    height: width
                    radius: width / 2
                    x: parent.width - width - (buttonLooks.right_inset ?? 4)
                    anchors.verticalCenter: parent.verticalCenter
                    color: ThemeValues.color(buttonLooks.color ?? "#b0b0b0")

                    Repeater {
                        model: [45, -45]
                        Rectangle {
                            required property int modelData
                            anchors.centerIn: parent
                            width: clearButton.crossLength
                            height: clearButton.buttonLooks.cross_thickness ?? 1.5
                            rotation: modelData
                            antialiasing: true
                            color: ThemeValues.color(clearButton.buttonLooks.cross_color ?? "#ffffff")
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: field.text = ""
                    }
                }
            }
        }

        // A new kind begins after a larger gap than a row of the same kind.
        Column {
            id: results
            y: header.height
            width: boxWindow.baseBoxW
            topPadding: search.rows.length > 0 ? (search.looks.results_padding ?? 6) : 0
            bottomPadding: topPadding

            Repeater {
                model: search.rows

                Item {
                    id: row
                    required property int index
                    required property var modelData
                    readonly property bool isMarked: index === search.marked
                    readonly property real gapAbove: {
                        if (index === 0) {
                            return 0
                        }
                        return modelData.heading !== "" ? (search.looks.kind_gap ?? 10)
                                                        : (search.looks.row_gap ?? 0)
                    }
                    readonly property real headingAbove:
                        search.headingsAbove && modelData.heading !== "" ? search.headingRowHeight : 0
                    width: results.width
                    height: search.rowHeight + gapAbove + headingAbove

                    Rectangle {
                        visible: row.index > 0 && row.headingAbove > 0 && search.looks.header_line_color !== undefined
                        x: search.looks.icon_inset ?? 9
                        y: Math.floor(row.gapAbove / 2)
                        width: parent.width - 2 * x
                        height: 1
                        color: ThemeValues.color(search.looks.header_line_color ?? "#00000000")
                    }

                    SearchText {
                        visible: row.headingAbove > 0
                        face: search.theme.fonts.search_heading ?? search.theme.fonts.menu
                        x: search.looks.icon_inset ?? 9
                        y: row.gapAbove
                        height: row.headingAbove
                        verticalAlignment: Text.AlignVCenter
                        text: row.modelData.heading
                        color: ThemeValues.color(search.looks.heading_color ?? "#808080")
                    }

                    Item {
                        y: row.gapAbove + row.headingAbove
                        width: parent.width
                        height: search.rowHeight

                        Fill {
                            anchors.fill: parent
                            visible: row.isMarked
                            fill: search.markFill
                            themeDirectory: search.themeDirectory
                        }
                        SearchText {
                            visible: !search.headingsAbove
                            face: search.theme.fonts.search_heading ?? search.theme.fonts.menu
                            width: Math.max(0, search.headingWidth - (search.looks.heading_gap ?? 8))
                            horizontalAlignment: Text.AlignRight
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData.heading
                            color: row.isMarked ? search.markTextColor
                                : ThemeValues.color(search.looks.heading_color ?? "#808080")
                        }
                        Image {
                            x: search.headingWidth + (search.looks.icon_inset ?? 9)
                            anchors.verticalCenter: parent.verticalCenter
                            width: search.iconSize
                            height: search.iconSize
                            sourceSize: Qt.size(search.iconSize, search.iconSize)
                            source: row.modelData.icon
                        }
                        SearchText {
                            x: search.headingWidth + (search.looks.name_inset ?? 33)
                            width: parent.width - x - (search.looks.name_right ?? 10)
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData.name
                            color: row.isMarked ? search.markTextColor
                                : ThemeValues.color(search.menuLooks.text_color)
                        }
                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            onPositionChanged: search.marked = row.index
                            onClicked: {
                                search.marked = row.index
                                search.openMarked()
                            }
                        }
                    }
                }
            }
        }

        // --- Embedded Preview Pane ---
        Rectangle {
            visible: search.previewVisible
            x: boxWindow.baseBoxW
            y: header.height
            width: 1
            height: box.height - header.height
            color: ThemeValues.color(search.looks.preview?.divider_color ?? "#00000018")
        }

        Item {
            id: previewPane
            visible: search.previewVisible
            x: boxWindow.baseBoxW + 1
            y: header.height
            width: search.previewWidth - 1
            height: box.height - header.height
            clip: true

            readonly property var row: search.markedRow
            readonly property var fp: search.markedFilePreview
            readonly property color fg: ThemeValues.color(search.menuLooks.text_color)
            readonly property color subFg: ThemeValues.color(search.looks.preview?.secondary_text_color ?? search.looks.heading_color ?? "#707070")

            Column {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                Item {
                    width: parent.width
                    height: (previewPane.fp?.isImage ?? false) ? 104 : 56

                    Image {
                        visible: previewPane.fp?.isImage ?? false
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectFit
                        source: (previewPane.fp?.isImage ?? false) ? ("file://" + previewPane.fp.path) : ""
                        asynchronous: true
                    }
                    Image {
                        visible: !(previewPane.fp?.isImage ?? false)
                        anchors.centerIn: parent
                        width: 48
                        height: 48
                        sourceSize: Qt.size(96, 96)
                        source: previewPane.row?.icon ?? ""
                    }
                }

                SearchText {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: previewPane.row?.name ?? ""
                    font.bold: true
                    color: previewPane.fg
                }

                SearchText {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    visible: text !== ""
                    text: previewPane.fp?.exists ? (previewPane.fp.mimeType + " • " + previewPane.fp.sizeText) : (previewPane.row?.subtitle ?? "")
                    color: previewPane.subFg
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: ThemeValues.color(search.looks.preview?.divider_color ?? "#00000018")
                }

                // File metadata
                Column {
                    visible: previewPane.fp?.exists ?? false
                    width: parent.width
                    spacing: 3

                    SearchText {
                        width: parent.width
                        text: "Modified: " + (previewPane.fp?.modifiedText ?? "")
                        color: previewPane.subFg
                    }
                    SearchText {
                        width: parent.width
                        text: "Where: " + (previewPane.fp?.parentDir ?? "")
                        color: previewPane.subFg
                    }
                }

                // Text preview / detail text
                Rectangle {
                    visible: previewText.text !== ""
                    width: parent.width
                    height: Math.min(110, Math.max(40, previewText.implicitHeight + 12))
                    radius: 6
                    color: ThemeValues.color("#0000000e")
                    clip: true

                    Text {
                        id: previewText
                        anchors.fill: parent
                        anchors.margins: 6
                        wrapMode: Text.WrapAnywhere
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        font.family: (previewPane.fp?.textSnippet ?? "") !== "" ? "monospace" : search.theme.fonts.menu.family
                        font.pixelSize: 10
                        color: previewPane.fg
                        text: (previewPane.fp?.textSnippet ?? "") !== ""
                            ? previewPane.fp.textSnippet
                            : (previewPane.row?.detailText ?? "")
                    }
                }

                Row {
                    visible: previewPane.fp?.exists || previewPane.row?.kind === "calc" || previewPane.row?.kind === "clipboard"
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 6

                    Rectangle {
                        visible: previewPane.fp?.exists ?? false
                        width: revLbl.implicitWidth + 16
                        height: 22
                        radius: 6
                        color: ThemeValues.color("#00000018")
                        Text {
                            id: revLbl
                            anchors.centerIn: parent
                            text: "Reveal in Finder"
                            font.family: search.theme.fonts.menu.family
                            font.pixelSize: 10
                            color: previewPane.fg
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                const target = previewPane.fp.isDir ? previewPane.fp.path : previewPane.fp.parentDir
                                Quickshell.execDetached(["mavernix-finder", target])
                                search.open = false
                            }
                        }
                    }

                    Rectangle {
                        visible: previewPane.fp?.exists || previewPane.row?.kind === "calc" || previewPane.row?.kind === "clipboard"
                        width: cpLbl.implicitWidth + 16
                        height: 22
                        radius: 6
                        color: ThemeValues.color("#00000018")
                        Text {
                            id: cpLbl
                            anchors.centerIn: parent
                            text: previewPane.row?.kind === "calc" ? "Copy Result" : (previewPane.fp?.exists ? "Copy Path" : "Copy")
                            font.family: search.theme.fonts.menu.family
                            font.pixelSize: 10
                            color: previewPane.fg
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                const txt = previewPane.fp?.exists ? previewPane.fp.path : (previewPane.row?.detailText ?? "")
                                if (txt !== "") {
                                    if (search.clipboardHistory) search.clipboardHistory.copyText(txt)
                                    else clipboardHelper.copyText(txt)
                                }
                                search.open = false
                            }
                        }
                    }
                }
            }
        }
    }
    }
}
