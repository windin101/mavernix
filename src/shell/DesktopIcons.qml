// The files on the desktop: the user's Desktop folder as icons with their
// names, in columns from the screen's far top corner. Icons can be picked,
// opened, dragged, dropped on and renamed; an icon dragged on the desktop
// stays where it was put.
//
// The shell only shows and picks; whatever is done to a file is done by the
// commands in the config's [desktop_files] (`gio` by default). Looks: the
// theme's [desktop.icons] table; a theme without it shows no files.

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Shell.Native
import "DroppedFiles.js" as DroppedFiles
import "ThemeValues.js" as ThemeValues
import "widgets/WidgetLayout.js" as WidgetLayout

Item {
    id: icons

    IconSource {
        id: themeIcons
    }

    property var sounds: null
    property var shellRoot: null

    // The shell's UserChoices keep the chosen order; the screen is for the menu's window.
    required property var settings
    required property var userChoices
    required property var screen

    readonly property var looks: (settings.theme.desktop ?? ({})).icons ?? null
    readonly property color menuBg: ThemeValues.color(settings.theme?.menu?.background ?? "#f4f4f6")
    readonly property bool isDarkDesktop: (0.299 * menuBg.r + 0.587 * menuBg.g + 0.114 * menuBg.b) < 0.5
    readonly property string iconStyle: {
        const s = String(userChoices.value("appearance", "icon_style") ?? "default").trim().toLowerCase()
        return (s === "dark" || s === "clear" || s === "tinted") ? s : "default"
    }
    readonly property string iconTonePref:
        String(userChoices.value("appearance", "icon_style_tone") ?? "").trim().toLowerCase()
    readonly property bool iconStyleDark:
        ThemeValues.resolveIconToneIsDark(iconStyle, iconTonePref, isDarkDesktop)
    readonly property color accentColor:
        ThemeValues.resolveAccentColor(userChoices, settings, iconStyleDark || isDarkDesktop)
    readonly property bool squircleMask: settings.theme?.icons?.squircle_mask === true
    readonly property real squircleRadiusRatio: settings.theme?.icons?.squircle_radius_ratio ?? 0.2237
    readonly property var folderStyle: (settings.theme.desktop ?? ({})).folder_style ?? ({})
    readonly property string userFolderColor:
        String(userChoices.value("appearance", "folder_color") ?? "default").trim().toLowerCase()
    readonly property color folderTintColor: {
        const named = {
            blue: isDarkDesktop ? "#0a84ff" : "#007aff",
            purple: isDarkDesktop ? "#bf5af2" : "#953d96",
            pink: isDarkDesktop ? "#ff375f" : "#f74f9e",
            red: isDarkDesktop ? "#ff453a" : "#e0383e",
            orange: isDarkDesktop ? "#ff9f0a" : "#f7821b",
            yellow: isDarkDesktop ? "#e0a800" : "#d69800",
            green: isDarkDesktop ? "#30d158" : "#62ba46",
            graphite: isDarkDesktop ? "#98989d" : "#8e8e93",
        }
        if (userFolderColor === "accent") return accentColor
        if (named[userFolderColor] !== undefined) return ThemeValues.color(named[userFolderColor])
        if (userFolderColor.startsWith("#")) return ThemeValues.color(userFolderColor)
        if (folderStyle.follow_accent === true) return accentColor
        return folderStyle.tint_color ? ThemeValues.color(folderStyle.tint_color) : "transparent"
    }
    readonly property real folderTintStrength: {
        if (userFolderColor === "accent") return 0.42
        if (userFolderColor !== "" && userFolderColor !== "default") return 0.45
        return Number(folderStyle.tint_strength ?? 0.0)
    }
    readonly property var wishes: settings.config.desktop_files ?? ({})
    readonly property var words: wishes.words ?? ({})
    readonly property var fonts: settings.theme.fonts
    readonly property string themeDirectory: settings.theme_directory

    // The settings' Desktop / Finder panes can toggle files and volume kinds live.
    readonly property bool showFiles: userChoices.value("desktop_files", "show") ?? false
    readonly property bool showHardDisks: userChoices.value("desktop_files", "show_hard_disks") ?? false
    readonly property bool showExternalDisks: userChoices.value("desktop_files", "show_external_disks") ?? true
    readonly property bool showOpticalDisks: userChoices.value("desktop_files", "show_optical_disks") ?? true
    readonly property bool showConnectedServers: userChoices.value("desktop_files", "show_connected_servers") ?? false
    readonly property bool showAnyVolume: showHardDisks || showExternalDisks || showOpticalDisks || showConnectedServers
    readonly property bool stageHidesIcons:
        (userChoices.value("stage_manager", "enabled") === true) &&
        ((userChoices.value("stage_manager", "show_desktop_items") ?? true) === false) &&
        !(shellRoot?.desktopRevealed ?? false)
    readonly property bool shown: looks !== null && (showFiles || showAnyVolume) && !stageHidesIcons
    visible: shown

    // Desktop Stacks state & classification
    readonly property bool useStacks: userChoices.value("desktop_files", "use_stacks") ?? false
    readonly property var stackLooks: (settings.theme.desktop ?? ({})).stacks ?? ({})
    property string expandedStackKind: ""
    function stackKindForEntry(entry) {
        if (entry.isVolume || entry.isFolder) return ""
        const name = String(entry.name ?? "").toLowerCase()
        const dot = name.lastIndexOf(".")
        const ext = dot >= 0 ? name.substring(dot + 1) : ""
        if (["png", "jpg", "jpeg", "gif", "webp", "svg", "heic", "bmp", "tif", "tiff"].includes(ext)) return "Images"
        if (ext === "pdf") return "PDFs"
        if (["doc", "docx", "odt", "rtf", "txt", "md", "pages", "xls", "xlsx", "csv", "ppt", "pptx"].includes(ext)) return "Documents"
        if (["zip", "tar", "gz", "xz", "bz2", "7z", "rar", "zst"].includes(ext)) return "Archives"
        if (["mp4", "mkv", "mov", "avi", "webm", "mp3", "wav", "flac", "ogg", "m4a", "opus"].includes(ext)) return "Media"
        if (["cpp", "hpp", "c", "h", "py", "js", "ts", "qml", "rs", "go", "json", "toml", "yaml", "yml", "sh", "html", "css"].includes(ext)) return "Code"
        return "Other"
    }

    // The config's folder, "~" standing for the home folder.
    readonly property string folder: {
        const wanted = wishes.folder ?? "~/Desktop"
        return wanted.startsWith("~") ? Quickshell.env("HOME") + wanted.substring(1) : wanted
    }
    readonly property string order: userChoices.value("desktop_files", "order") ?? "name"

    FolderContents {
        id: contents
        path: (icons.looks !== null && icons.showFiles) ? icons.folder : ""
        order: icons.order
    }
    DesktopVolumes {
        id: desktopVolumes
        active: icons.looks !== null && icons.showAnyVolume
    }
    readonly property var visibleVolumes: desktopVolumes.volumes.filter(v => {
        if (v.volumeKind === "hard_disk") return icons.showHardDisks
        if (v.volumeKind === "external_disk") return icons.showExternalDisks
        if (v.volumeKind === "optical_disk") return icons.showOpticalDisks
        if (v.volumeKind === "connected_server") return icons.showConnectedServers
        return false
    })
    readonly property var rawEntries: visibleVolumes.concat(showFiles ? contents.entries : [])
    readonly property var entries: {
        if (!useStacks) return rawEntries
        const out = []
        const buckets = {}
        const order = []
        for (const e of rawEntries) {
            const kind = stackKindForEntry(e)
            if (kind === "") {
                out.push(e)
                continue
            }
            if (!buckets[kind]) {
                buckets[kind] = []
                order.push(kind)
            }
            buckets[kind].push(e)
        }
        for (const kind of order) {
            const list = buckets[kind]
            if (list.length < 2) {
                out.push(list[0])
            } else if (expandedStackKind === kind) {
                out.push({
                    isStackHeader: true,
                    stackKind: kind,
                    name: "‹ " + kind,
                    path: "stack://" + kind,
                    icon: "go-previous",
                    genericIcon: "folder",
                    isFolder: false,
                    isVolume: false,
                    stackCount: list.length
                })
                for (const child of list) out.push(child)
            } else {
                out.push({
                    isStack: true,
                    stackKind: kind,
                    name: kind,
                    path: "stack://" + kind,
                    icon: list[0].icon,
                    genericIcon: list[0].genericIcon ?? "folder",
                    isFolder: false,
                    isVolume: false,
                    stackCount: list.length,
                    stackMembers: list
                })
            }
        }
        return out
    }

    function entryKey(entry) {
        return entry.isVolume ? ("vol:" + entry.path) : entry.name
    }
    function entryForPath(path) {
        return entries.find(entry => entry.path === path) ?? null
    }
    function isVolumePath(path) {
        return entryForPath(path)?.isVolume === true
    }

    // --- Where the icons go ---------------------------------------------------------

    readonly property real topRoom:
        (settings.config.panel?.position ?? "top") === "top" ? (settings.theme.panel?.height ?? 0) : 0
    readonly property real iconSize: looks?.icon_size ?? 48
    readonly property real rowPitch: looks?.row_pitch ?? 96
    readonly property real columnPitch: looks?.column_pitch ?? 96
    // The rows that fit between the panel and the room kept free at the bottom.
    readonly property int rows: Math.max(1, Math.floor(
        (height - topRoom - (looks?.top ?? 8) - (looks?.bottom_room ?? 100)) / rowPitch))
    readonly property int columns: Math.max(1, Math.floor(
        (width - (looks?.edge_to_icon_middle ?? 60) + columnPitch / 2) / columnPitch))

    readonly property bool widgetsEnabled: (userChoices.value("desktop_widgets", "enabled") ?? true) !== false
    readonly property var widgetRects: {
        if (!widgetsEnabled) {
            return []
        }
        const raw = userChoices.value("desktop_widgets", "items")
        if (!Array.isArray(raw)) {
            return []
        }
        const pad = 8
        const out = []
        for (const w of raw) {
            if (w.screen && w.screen !== icons.screen.name) {
                continue
            }
            const dims = WidgetLayout.widgetDimensions(w.size)
            out.push({
                x: (w.x ?? 0) - pad,
                y: (w.y ?? 0) - pad,
                w: dims.width + 2 * pad,
                h: dims.height + 2 * pad
            })
        }
        return out
    }

    // The top left corner of the icon in a slot. Slots are counted down the
    // columns, the first column at the screen's far side.
    function slotX(slot) {
        const column = Math.floor(slot / rows)
        return width - (looks?.edge_to_icon_middle ?? 60) - column * columnPitch - iconSize / 2
    }
    function slotY(slot) {
        return topRoom + (looks?.top ?? 8) + (slot % rows) * rowPitch
    }
    function slotAt(x, y) {
        const column = Math.max(0, Math.round(
            (width - (looks?.edge_to_icon_middle ?? 60) - iconSize / 2 - x) / columnPitch))
        const row = Math.max(0, Math.min(rows - 1, Math.round((y - topRoom - (looks?.top ?? 8)) / rowPitch)))
        return column * rows + row
    }

    // Files put by hand: name -> offset of the icon's left edge from the
    // screen's far side and its top from the screen's top. Measured from the
    // far side so the icons stay beside that edge on other screen sizes.
    readonly property var putByHand: userChoices.value("desktop_files", "places") ?? ({})

    // Whether an icon at (x, y) covers any of a slot: each takes a box one
    // pitch square, centred across on its picture.
    function coversSlot(x, y, slot) {
        const halfGap = (columnPitch - iconSize) / 2
        const left = x - halfGap
        const slotLeft = slotX(slot) - halfGap
        return left < slotLeft + columnPitch && slotLeft < left + columnPitch
            && y < slotY(slot) + rowPitch && slotY(slot) < y + rowPitch
    }

    function boxOverlapsWidget(x, y) {
        if (widgetRects.length === 0) {
            return false
        }
        const halfGap = (columnPitch - iconSize) / 2
        const left = x - halfGap
        const right = left + columnPitch
        const top = y
        const bottom = y + rowPitch
        for (const wr of widgetRects) {
            if (left < wr.x + wr.w && wr.x < right && top < wr.y + wr.h && wr.y < bottom) {
                return true
            }
        }
        return false
    }

    function slotOverlapsWidget(slot) {
        return boxOverlapsWidget(slotX(slot), slotY(slot))
    }

    function findNearestFreeSlot(x, y, taken) {
        const maxSlots = Math.max(columns * rows, entries.length + 32)
        const preferred = slotAt(x, y)
        if (preferred >= 0 && preferred < maxSlots && !taken[preferred] && !slotOverlapsWidget(preferred)) {
            return preferred
        }
        let best = -1
        let bestDist = Infinity
        for (let s = 0; s < maxSlots; s++) {
            if (taken[s] || slotOverlapsWidget(s)) {
                continue
            }
            const dx = slotX(s) - x
            const dy = slotY(s) - y
            const d2 = dx * dx + dy * dy
            if (d2 < bestDist) {
                bestDist = d2
                best = s
            }
        }
        if (best >= 0) {
            return best
        }
        let s = 0
        while (taken[s]) {
            s++
        }
        return s
    }

    // Where every file's icon is, in the order of `entries`: where it was put
    // by hand (unless a widget now covers it), else the next slot no
    // hand-placed icon or widget covers.
    readonly property var places: {
        const result = []
        const putPlaces = []
        const displaced = {}
        for (let index = 0; index < entries.length; index++) {
            const entry = entries[index]
            const put = putByHand[entryKey(entry)]
            if (put !== undefined) {
                const place = Qt.point(width - put[0], put[1])
                if (!boxOverlapsWidget(place.x, place.y)) {
                    putPlaces.push(place)
                    result.push(place)
                } else {
                    displaced[index] = place
                    result.push(null)
                }
            } else {
                result.push(null)
            }
        }
        const taken = {}
        const maxSlots = Math.max(columns * rows, entries.length + 4 * putPlaces.length + 32)
        for (let slot = 0; slot < maxSlots; slot++) {
            if (slotOverlapsWidget(slot)) {
                taken[slot] = true
                continue
            }
            for (const place of putPlaces) {
                if (coversSlot(place.x, place.y, slot)) {
                    taken[slot] = true
                    break
                }
            }
        }
        // Reflow hand-placed icons that a widget was moved onto to the nearest free slot.
        for (let index = 0; index < result.length; index++) {
            if (displaced[index] === undefined) {
                continue
            }
            const s = findNearestFreeSlot(displaced[index].x, displaced[index].y, taken)
            taken[s] = true
            result[index] = Qt.point(slotX(s), slotY(s))
        }
        let slot = 0
        for (let index = 0; index < result.length; index++) {
            if (result[index] !== null) {
                continue
            }
            while (taken[slot] || (slot < maxSlots + 64 && slotOverlapsWidget(slot))) {
                slot++
            }
            taken[slot] = true
            result[index] = Qt.point(slotX(slot), slotY(slot))
            slot++
        }
        return result
    }
    function iconX(index) {
        return places[index]?.x ?? 0
    }
    function iconY(index) {
        return places[index]?.y ?? 0
    }

    // Remembers places put by hand ({ key: Qt.point(left, top) }) and drops
    // entries that are gone.
    function rememberPlaces(moved) {
        const next = {}
        for (const entry of entries) {
            const key = entryKey(entry)
            const place = moved[key]
            if (place !== undefined) {
                next[key] = [Math.round(width - place.x), Math.round(place.y)]
            } else if (putByHand[key] !== undefined) {
                next[key] = putByHand[key]
            }
        }
        userChoices.set("desktop_files", "places", next)
    }

    // Moves the picked icons so the dragged one has its middle at a place,
    // keeping them on the screen, under the panel, and clear of widgets.
    function movePicked(draggedPath, middleX, middleY) {
        const draggedIndex = entries.findIndex(entry => entry.path === draggedPath)
        if (draggedIndex < 0) {
            return
        }
        const byX = middleX - iconSize / 2 - iconX(draggedIndex)
        const byY = middleY - iconSize / 2 - iconY(draggedIndex)
        const usedSlots = {}
        const maxSlots = Math.max(columns * rows, entries.length + 32)
        for (let index = 0; index < entries.length; index++) {
            if (isPicked(entries[index].path)) {
                continue
            }
            const key = entryKey(entries[index])
            if (putByHand[key] === undefined) {
                continue
            }
            const px = iconX(index)
            const py = iconY(index)
            for (let s = 0; s < maxSlots; s++) {
                if (coversSlot(px, py, s)) {
                    usedSlots[s] = true
                }
            }
        }
        const moved = {}
        for (let index = 0; index < entries.length; index++) {
            if (!isPicked(entries[index].path)) {
                continue
            }
            const key = entryKey(entries[index])
            let nx = Math.max(0, Math.min(width - iconSize, iconX(index) + byX))
            let ny = Math.max(topRoom, Math.min(height - iconSize, iconY(index) + byY))
            if (boxOverlapsWidget(nx, ny)) {
                const s = findNearestFreeSlot(nx, ny, usedSlots)
                usedSlots[s] = true
                nx = slotX(s)
                ny = slotY(s)
            }
            moved[key] = Qt.point(nx, ny)
        }
        rememberPlaces(moved)
    }

    // Snaps every hand-placed icon to its nearest free non-widget slot.
    function cleanUp() {
        const moved = {}
        const taken = {}
        for (let index = 0; index < entries.length; index++) {
            const key = entryKey(entries[index])
            if (putByHand[key] === undefined) {
                continue
            }
            const s = findNearestFreeSlot(iconX(index), iconY(index), taken)
            taken[s] = true
            moved[key] = Qt.point(slotX(s), slotY(s))
        }
        rememberPlaces(moved)
    }

    // --- What is picked ---------------------------------------------------------------

    property var pickedPaths: []

    function isPicked(path) {
        return pickedPaths.includes(path)
    }
    function pickOnly(path) {
        pickedPaths = [path]
    }
    function togglePicked(path) {
        pickedPaths = isPicked(path) ? pickedPaths.filter(other => other !== path) : pickedPaths.concat([path])
    }
    function pickNone() {
        pickedPaths = []
    }
    onEntriesChanged: {
        const there = entries.map(entry => entry.path)
        pickedPaths = pickedPaths.filter(path => there.includes(path))
    }

    // --- What is done to files ------------------------------------------------------------

    function run(command, more) {
        if ((command ?? []).length > 0) {
            Quickshell.execDetached(command.concat(more))
        }
    }
    // An executable .desktop file is started, with any files given to it.
    function isLauncher(path) {
        return entries.some(entry => entry.path === path && entry.isLauncher)
    }
    function launch(launcher, files) {
        Quickshell.execDetached(["gio", "launch", launcher].concat(files ?? []))
    }
    function openPicked() {
        const launchers = pickedPaths.filter(path => isLauncher(path))
        const files = pickedPaths.filter(path => !isLauncher(path))
        for (const launcher of launchers) {
            launch(launcher)
        }
        if (files.length > 0) {
            run(wishes.open_command, files)
        }
    }
    function trashPicked() {
        const files = pickedPaths.filter(path => !isVolumePath(path))
        if (files.length > 0) {
            run(wishes.trash_command, files)
            icons.sounds?.play("file-trash")
        }
    }
    function duplicatePicked() {
        const files = pickedPaths.filter(path => !isVolumePath(path))
        if (files.length > 0) {
            run(wishes.duplicate_command, files)
        }
    }
    function ejectPicked() {
        for (const path of pickedPaths) {
            const e = entryForPath(path)
            if (e && e.isVolume && e.ejectable) {
                desktopVolumes.eject(e.path, e.device ?? "")
            }
        }
    }

    function quickLook() {
        if (quickLookPreview.open) {
            quickLookPreview.close()
        } else if (pickedPaths.length >= 1 && !isVolumePath(pickedPaths[0])) {
            quickLookPreview.showPath(pickedPaths[0], entries)
        }
    }

    property string renamingPath: ""
    function startRenaming() {
        if (pickedPaths.length === 1 && !isVolumePath(pickedPaths[0]) && (wishes.rename_command ?? []).length > 0) {
            renamingPath = pickedPaths[0]
        }
    }
    function finishRenaming(newName) {
        const path = renamingPath
        renamingPath = ""
        const oldName = path.substring(path.lastIndexOf("/") + 1)
        if (newName !== "" && newName !== oldName) {
            if (putByHand[oldName] !== undefined) {
                const places = Object.assign({}, putByHand)
                places[newName] = places[oldName]
                delete places[oldName]
                userChoices.set("desktop_files", "places", places)
            }
            run(wishes.rename_command, [path, newName])
        }
    }

    function newFolder() {
        run(wishes.new_folder_command, [folder, words.new_folder_name ?? "New Folder"])
    }
    function takeIn(paths) {
        if (paths.length > 0) {
            run(wishes.move_in_command, [folder].concat(paths))
        }
    }

    // --- The bare desktop: the band, the desktop's menu, dropped files ---------------------

    // The band: where the press was, where the pointer is, and what was picked
    // before it began (kept with Control or Shift).
    property bool banding: false
    property point bandFrom: Qt.point(0, 0)
    property point bandTo: Qt.point(0, 0)
    property var pickedBeforeBand: []
    readonly property rect band: Qt.rect(Math.min(bandFrom.x, bandTo.x), Math.min(bandFrom.y, bandTo.y),
                                         Math.abs(bandTo.x - bandFrom.x), Math.abs(bandTo.y - bandFrom.y))

    function pickInBand() {
        const reach = looks?.picked_reach ?? 4
        const touched = []
        for (let index = 0; index < entries.length; index++) {
            const left = iconX(index) - reach
            const top = iconY(index) - reach
            const side = iconSize + 2 * reach
            const apart = left > band.x + band.width || left + side < band.x
                || top > band.y + band.height || top + side < band.y
            if (!apart) {
                touched.push(entries[index].path)
            }
        }
        pickedPaths = pickedBeforeBand.filter(path => !touched.includes(path)).concat(touched)
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        onPressed: mouse => {
            icons.forceActiveFocus()
            if (mouse.button === Qt.RightButton) {
                icons.pickNone()
                icons.openMenu("desktop", mouse.x, mouse.y)
                return
            }
            if (mouse.button === Qt.LeftButton && icons.pickedPaths.length === 0 &&
                icons.shellRoot && icons.shellRoot.maybeRevealFromWallpaper) {
                icons.shellRoot.maybeRevealFromWallpaper()
            }
            const adding = (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) !== 0
            icons.pickedBeforeBand = adding ? icons.pickedPaths : []
            if (!adding) {
                icons.pickNone()
            }
            icons.bandFrom = Qt.point(mouse.x, mouse.y)
            icons.bandTo = icons.bandFrom
            icons.banding = true
        }
        onPositionChanged: mouse => {
            if (icons.banding) {
                icons.bandTo = Qt.point(mouse.x, mouse.y)
                icons.pickInBand()
            }
        }
        onReleased: icons.banding = false
    }

    property string carriedPath: ""

    DropArea {
        anchors.fill: parent
        onEntered: drag => {
            if (!DroppedFiles.canDrop(drag)) {
                drag.accepted = false
            }
        }
        onDropped: drop => {
            const paths = DroppedFiles.paths(drop)
            if (paths.length === 0) {
                drop.accepted = false
                return
            }
            // The desktop's own icon dropped here is placed; other files are moved in.
            if (icons.carriedPath !== "" && paths.includes(icons.carriedPath)) {
                icons.movePicked(icons.carriedPath, drop.x, drop.y)
            } else if (icons.showFiles) {
                icons.takeIn(paths)
            } else {
                drop.accepted = false
                return
            }
            drop.accept(Qt.MoveAction)
        }
    }

    focus: true
    Keys.onDeletePressed: trashPicked()
    Keys.onEscapePressed: pickNone()
    Keys.onSpacePressed: quickLook()
    Keys.onReturnPressed: startRenaming()

    // --- The icons -------------------------------------------------------------------------

    Repeater {
        model: icons.entries

        Item {
            id: fileItem
            required property var modelData
            required property int index
            readonly property bool picked: icons.isPicked(modelData.path)
            readonly property var name: icons.looks?.name ?? ({})

            x: icons.iconX(index)
            y: icons.iconY(index)
            width: icons.iconSize
            height: icons.iconSize

            Fill {
                readonly property real reach: icons.looks?.picked_reach ?? 4
                visible: fileItem.picked
                anchors.fill: parent
                anchors.margins: -reach
                fill: icons.looks?.picked ?? ({ color: "#00000040", radius: 4 })
                themeDirectory: icons.themeDirectory
            }
            // A picture is shown as itself, small, in the theme's frame; everything
            // else by the icon for its kind.
            readonly property bool isPicture: modelData.icon.startsWith("image-")
            readonly property string iconSource: themeIcons.path(modelData.icon, modelData.genericIcon)
            Rectangle {
                visible: fileItem.modelData.isStack === true
                x: icons.stackLooks.stack_offset ?? 4
                y: -(icons.stackLooks.stack_offset ?? 4)
                width: parent.width
                height: parent.height
                radius: 6
                color: Qt.rgba(1, 1, 1, 0.25)
                border.width: 1
                border.color: Qt.rgba(0, 0, 0, 0.2)
            }
            Rectangle {
                visible: fileItem.modelData.isStack === true
                z: 4
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: -4
                height: 18
                width: Math.max(18, stackCntTxt.implicitWidth + 10)
                radius: 9
                color: ThemeValues.color(icons.stackLooks.badge_background ?? "#3a6ea5")
                Text {
                    id: stackCntTxt
                    anchors.centerIn: parent
                    text: String(fileItem.modelData.stackCount ?? 0)
                    color: ThemeValues.color(icons.stackLooks.badge_text ?? "#ffffff")
                    font.pixelSize: 10
                    font.bold: true
                }
            }
            FramedPicture {
                id: preview
                anchors.fill: parent
                visible: fileItem.isPicture && !failed
                source: fileItem.isPicture ? "file://" + encodeURI(fileItem.modelData.path) : ""
                frame: icons.looks?.preview_frame ?? null
            }
            StyledIcon {
                id: picture
                anchors.fill: parent
                // Also for a picture in a format that cannot be read.
                visible: !preview.visible
                source: fileItem.iconSource
                iconStyle: icons.iconStyle
                iconStyleDark: icons.iconStyleDark
                accentColor: icons.accentColor
                squircleMask: icons.squircleMask && !fileItem.modelData.isFolder
                squircleRadiusRatio: icons.squircleRadiusRatio
                folderTint: fileItem.modelData.isFolder ? icons.folderTintColor : "transparent"
                folderTintStrength: fileItem.modelData.isFolder ? icons.folderTintStrength : 0.0
            }

            Item {
                id: namePlate
                width: Math.min(label.implicitWidth, fileItem.name.most_width ?? 110) + 2 * (fileItem.name.padding ?? 6)
                height: fileItem.name.height ?? 18
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height + (fileItem.name.gap ?? 4)

                Fill {
                    visible: fileItem.picked
                    anchors.fill: parent
                    fill: fileItem.name.picked_background ?? ({ color: "#3a6ea5", radius: 4 })
                    themeDirectory: icons.themeDirectory
                }
                Text {
                    id: label
                    textFormat: Text.PlainText
                    visible: icons.renamingPath !== fileItem.modelData.path
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, fileItem.name.most_width ?? 110)
                    elide: Text.ElideMiddle
                    text: fileItem.modelData.name
                    color: ThemeValues.color(fileItem.name.color ?? "#ffffff")
                    // A dark edge under the letters, readable on any picture.
                    style: fileItem.name.shadow_color !== undefined ? Text.Raised : Text.Normal
                    styleColor: ThemeValues.color(fileItem.name.shadow_color ?? "#00000000")
                    readonly property var face: icons.fonts.desktop_icon ?? icons.fonts.interface
                    font.family: face.family
                    font.pixelSize: face.size
                    font.bold: face.bold ?? false
                }
            }

            // Drag data: the picked files' addresses, and their paths as plain text for
            // programs that take only text. Qt needs an item to move while dragging.
            Item {
                id: carried
                Drag.active: press.drag.active
                Drag.onActiveChanged: {
                    if (Drag.active) {
                        icons.carriedPath = fileItem.modelData.path
                    }
                }
                Drag.dragType: Drag.Automatic
                Drag.supportedActions: Qt.CopyAction | Qt.MoveAction | Qt.LinkAction
                Drag.mimeData: ({
                    "text/uri-list": icons.pickedPaths.map(path => "file://" + encodeURI(path)).join("\r\n") + "\r\n",
                    "text/plain": icons.pickedPaths.join("\n")
                })
                // What follows the pointer: a snapshot of the icon taken on press, else the
                // icon for the file's kind.
                Drag.imageSource: fileItem.dragPicture !== "" ? fileItem.dragPicture : fileItem.iconSource
                Drag.imageSourceSize: Qt.size(icons.iconSize, icons.iconSize)
                Drag.hotSpot: fileItem.dragPicture !== "" ? fileItem.dragHold
                                                          : Qt.point(icons.iconSize / 2, icons.iconSize / 2)
                Drag.onDragFinished: {
                    x = 0
                    y = 0
                    icons.carriedPath = ""
                }
            }

            property string dragPicture: ""
            property point dragHold: Qt.point(0, 0)
            function takeDragPicture(holdX, holdY) {
                dragHold = Qt.point(Math.max(0, Math.min(width, holdX)), Math.max(0, Math.min(height, holdY)))
                fileItem.grabToImage(result => { fileItem.dragPicture = result.url })
            }

            // Files dropped on a program launcher are given to its program; files
            // dropped on a folder are moved into it.
            DropArea {
                id: fileDrop
                enabled: fileItem.modelData.isLauncher || fileItem.modelData.isFolder
                anchors.fill: parent
                // An icon dragged over itself is left to the desktop, which places it.
                // Never drop a mounted volume icon into a desktop folder.
                onEntered: drag => {
                    if ((icons.carriedPath !== "" && (fileItem.picked || icons.isVolumePath(icons.carriedPath)))
                        || !DroppedFiles.canDrop(drag)) {
                        drag.accepted = false
                    }
                }
                onDropped: drop => {
                    const paths = DroppedFiles.paths(drop)
                        .filter(path => path !== fileItem.modelData.path)
                    if (paths.length === 0) {
                        drop.accepted = false
                        return
                    }
                    if (fileItem.modelData.isLauncher) {
                        icons.launch(fileItem.modelData.path, paths)
                        drop.accept(Qt.CopyAction)
                    } else {
                        icons.run(icons.wishes.move_in_command, [fileItem.modelData.path].concat(paths))
                        drop.accept(Qt.MoveAction)
                    }
                }
            }
            Fill {
                readonly property real reach: icons.looks?.picked_reach ?? 4
                visible: fileDrop.containsDrag
                anchors.fill: parent
                anchors.margins: -reach
                fill: icons.looks?.picked ?? ({ color: "#00000040", radius: 4 })
                themeDirectory: icons.themeDirectory
            }

            MouseArea {
                id: press
                x: Math.min(0, namePlate.x)
                width: Math.max(parent.width, namePlate.width)
                height: namePlate.y + namePlate.height
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                drag.target: carried

                onPressed: mouse => {
                    icons.forceActiveFocus()
                    const path = fileItem.modelData.path
                    if (mouse.button === Qt.LeftButton) {
                        if (fileItem.modelData.isStack === true) {
                            icons.expandedStackKind = fileItem.modelData.stackKind
                            return
                        }
                        if (fileItem.modelData.isStackHeader === true) {
                            icons.expandedStackKind = ""
                            return
                        }
                        const held = mapToItem(fileItem, mouse.x, mouse.y)
                        fileItem.takeDragPicture(held.x, held.y)
                    }
                    if (mouse.button === Qt.RightButton) {
                        // A file that is not picked becomes the only one picked.
                        if (!fileItem.picked) {
                            icons.pickOnly(path)
                        }
                        const place = mapToItem(icons, mouse.x, mouse.y)
                        icons.openFileMenu(path, fileItem.modelData.isFolder, place.x, place.y)
                    } else if ((mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) !== 0) {
                        icons.togglePicked(path)
                    } else if (!fileItem.picked) {
                        icons.pickOnly(path)
                    }
                }
                // A press on one of several picked files keeps them all picked so they can
                // be dragged together; released without a drag, it picks that file alone.
                onClicked: mouse => {
                    if (mouse.button === Qt.LeftButton
                        && (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) === 0) {
                        icons.pickOnly(fileItem.modelData.path)
                    }
                }
                onDoubleClicked: mouse => {
                    if (mouse.button === Qt.LeftButton) {
                        icons.openPicked()
                    }
                }
            }
        }
    }

    Rectangle {
        visible: icons.banding && (icons.band.width > 0 || icons.band.height > 0)
        x: icons.band.x
        y: icons.band.y
        width: icons.band.width
        height: icons.band.height
        color: ThemeValues.color(icons.looks?.band?.color ?? "#ffffff30")
        border.width: icons.looks?.band?.border_width ?? 1
        border.color: ThemeValues.color(icons.looks?.band?.border_color ?? "#ffffff90")
    }

    // --- Typing a new name ----------------------------------------------------------------
    //
    // The field for a new name: Return takes it, Escape or a press elsewhere
    // keeps the old one. It is a window of its own above the desktop because
    // the compositor gives the keyboard on request only to the layers in front,
    // and the background layer gets it only from a press.

    readonly property int renamingIndex: entries.findIndex(entry => entry.path === renamingPath)

    PanelWindow {
        screen: icons.screen
        visible: icons.renamingPath !== "" && icons.renamingIndex >= 0
        anchors {
            left: true
            right: true
            top: true
            bottom: true
        }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: visible ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
        WlrLayershell.namespace: "desktop-rename"
        color: "transparent"

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: icons.finishRenaming("")
        }

        Loader {
            active: parent.visible
            sourceComponent: Rectangle {
                readonly property var field: icons.looks?.name_field ?? ({})
                readonly property var name: icons.looks?.name ?? ({})
                readonly property var face: icons.fonts.desktop_icon ?? icons.fonts.interface
                x: icons.iconX(icons.renamingIndex) + icons.iconSize / 2 - width / 2
                y: icons.iconY(icons.renamingIndex) + icons.iconSize + (name.gap ?? 4)
                width: Math.max(input.implicitWidth + 10, 60)
                height: name.height ?? 18
                color: ThemeValues.color(field.color ?? "#ffffff")
                border.width: 1
                border.color: ThemeValues.color(field.border_color ?? "#808080")

                TextInput {
                    id: input
                    anchors.centerIn: parent
                    focus: true
                    text: icons.entries[icons.renamingIndex]?.name ?? ""
                    color: ThemeValues.color(parent.field.text_color ?? "#000000")
                    selectionColor: ThemeValues.color(parent.field.selection_color ?? "#b4d5fe")
                    selectedTextColor: color
                    font.family: parent.face.family
                    font.pixelSize: parent.face.size
                    onAccepted: icons.finishRenaming(text)
                    Keys.onEscapePressed: icons.finishRenaming("")
                    // The name without its ending is selected, ready to be typed over; again
                    // when the keyboard arrives, since its arrival clears the selection.
                    function markStem() {
                        const dot = text.lastIndexOf(".")
                        select(0, dot > 0 ? dot : text.length)
                    }
                    Component.onCompleted: {
                        forceActiveFocus()
                        markStem()
                    }
                    onActiveFocusChanged: {
                        if (activeFocus) {
                            markStem()
                        }
                    }
                }
            }
        }
    }

    // --- The menus ---------------------------------------------------------------------------

    property string menuKind: ""
    property point menuAt: Qt.point(0, 0)

    function openMenu(kind, x, y) {
        menuAt = Qt.point(x, y)
        menuKind = kind
    }

    function openFileMenu(path, isFolder, x, y) {
        menuAt = Qt.point(x, y)
        menuKind = "file"
    }

    // The orders the desktop's menu offers, as the folder listing names them.
    readonly property var orders: ["name", "kind", "modified", "added"]
    readonly property int idNewFolder: 1
    readonly property int idBackground: 2
    readonly property int idOpen: 3
    readonly property int idTrash: 4
    readonly property int idCleanUp: 5
    readonly property int idDuplicate: 6
    readonly property int idRename: 7
    readonly property int idQuickLook: 8
    readonly property int idEditWidgets: 9
    readonly property int idEject: 10
    readonly property int idUseStacks: 11
    readonly property int orderBase: 100

    signal editWidgetsRequested()

    readonly property var menuItems: {
        // Every field the menu's box reads has to be there.
        const separator = { id: 0, label: "", separator: true, enabled: false,
                            checkable: false, checked: false, shortcut: [], children: [] }
        const entry = (id, label, checked) =>
            ({ id: id, label: label, separator: false, enabled: true,
               checkable: checked !== undefined, checked: checked ?? false, shortcut: [], children: [] })
        if (menuKind === "file") {
            const anyVolume = pickedPaths.some(p => isVolumePath(p))
            if (anyVolume) {
                const items = [entry(idOpen, words.open ?? "Open")]
                const ejectable = pickedPaths
                    .map(p => entryForPath(p))
                    .filter(e => e && e.isVolume && e.ejectable)
                if (ejectable.length > 0) {
                    items.push(separator)
                    const label = ejectable.length === 1
                        ? ((words.eject ?? "Eject") + " “" + ejectable[0].name + "”")
                        : (words.eject ?? "Eject")
                    items.push(entry(idEject, label))
                }
                return items
            }
            const items = [entry(idOpen, words.open ?? "Open")]
            if (pickedPaths.length === 1) {
                items.push(entry(idQuickLook, words.quick_look ?? "Quick Look"))
            }
            items.push(separator)
            if (pickedPaths.length === 1 && (wishes.rename_command ?? []).length > 0) {
                items.push(entry(idRename, words.rename ?? "Rename"))
            }
            items.push(entry(idTrash, words.trash ?? "Move to Trash"))
            if ((wishes.duplicate_command ?? []).length > 0) {
                items.push(separator)
                items.push(entry(idDuplicate, words.duplicate ?? "Duplicate"))
            }
            return items
        }
        const items = []
        if (icons.showFiles) {
            items.push(entry(idNewFolder, words.new_folder ?? "New Folder"))
        }
        if ((wishes.background_command ?? []).length > 0) {
            if (items.length > 0) {
                items.push(separator)
            }
            items.push(entry(idBackground, words.change_background ?? "Change Background…"))
        }
        items.push(entry(idEditWidgets, words.edit_widgets ?? "Edit Widgets…"))
        items.push(entry(idUseStacks, "Use Stacks", icons.useStacks))
        items.push(separator)
        if (words.clean_up !== undefined) {
            items.push(entry(idCleanUp, words.clean_up))
        }
        for (let number = 0; number < orders.length; number++) {
            const word = words["sort_by_" + orders[number]]
            if (word !== undefined) {
                items.push(entry(orderBase + number, word, icons.order === orders[number]))
            }
        }
        return items
    }

    function menuChosen(id) {
        menuKind = ""
        if (id === idNewFolder) {
            newFolder()
        } else if (id === idUseStacks) {
            icons.expandedStackKind = ""
            icons.userChoices.set("desktop_files", "use_stacks", !icons.useStacks)
        } else if (id === idBackground) {
            run(wishes.background_command, [])
        } else if (id === idEditWidgets) {
            editWidgetsRequested()
        } else if (id === idOpen) {
            openPicked()
        } else if (id === idEject) {
            ejectPicked()
        } else if (id === idQuickLook) {
            quickLook()
        } else if (id === idTrash) {
            trashPicked()
        } else if (id === idCleanUp) {
            cleanUp()
        } else if (id === idDuplicate) {
            duplicatePicked()
        } else if (id === idRename) {
            startRenaming()
        } else if (id >= orderBase) {
            userChoices.set("desktop_files", "places", ({}))
            userChoices.set("desktop_files", "order", orders[id - orderBase])
        }
    }

    MenuOverlay {
        screen: icons.screen
        settings: icons.settings
        open: icons.menuKind !== ""
        items: icons.menuItems
        menuX: Math.max(0, Math.min(icons.menuAt.x, icons.width - menuWidth))
        menuY: Math.max(0, Math.min(icons.menuAt.y, icons.height - menuHeight))
        onChosen: id => icons.menuChosen(id)
        onDismissed: icons.menuKind = ""
    }

    QuickLook {
        id: quickLookPreview
        screen: icons.screen
        settings: icons.settings
    }
}
