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
    readonly property string stackBy: String(userChoices.value("desktop_files", "stack_by") ?? "kind").toLowerCase()
    readonly property string sortBy: String(userChoices.value("desktop_files", "sort_by") ?? "grid").toLowerCase()
    readonly property var stackLooks: (settings.theme.desktop ?? ({})).stacks ?? ({})
    property string expandedStackKind: ""
    readonly property var tagPalette: [
        { name: "Red", color: "#ff3b30" },
        { name: "Orange", color: "#ff9500" },
        { name: "Yellow", color: "#ffcc00" },
        { name: "Green", color: "#34c759" },
        { name: "Blue", color: "#007aff" },
        { name: "Purple", color: "#af52de" },
        { name: "Grey", color: "#8e8e93" }
    ]
    function colorForTag(name) {
        const lower = String(name ?? "").toLowerCase()
        const hit = tagPalette.find(t => t.name.toLowerCase() === lower)
        return hit ? hit.color : "#8e8e93"
    }
    function dateBucketForMs(ms) {
        if (!ms || ms <= 0) return "Earlier"
        const now = new Date()
        const startToday = new Date(now.getFullYear(), now.getMonth(), now.getDate()).getTime()
        const dayMs = 86400000
        if (ms >= startToday) return "Today"
        if (ms >= startToday - dayMs) return "Yesterday"
        if (ms >= startToday - 7 * dayMs) return "Previous 7 Days"
        if (ms >= startToday - 30 * dayMs) return "Previous 30 Days"
        return "Earlier"
    }
    function stackKindForEntry(entry) {
        if (entry.isVolume) return ""
        if (stackBy === "modified") return dateBucketForMs(entry.modifiedMs)
        if (stackBy === "added") return dateBucketForMs(entry.addedMs)
        if (stackBy === "created") return dateBucketForMs(entry.createdMs)
        if (stackBy === "tags") {
            const tags = entry.tags ?? []
            return tags.length > 0 ? String(tags[0]) : "No Tags"
        }
        if (entry.isFolder) return ""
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
    DesktopFileOps {
        id: fileOps
        onTagsChanged: contents.refresh()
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
    readonly property real rawIconPref: userChoices.value("desktop_files", "icon_size") ?? -1
    readonly property real rawSpacingPref: userChoices.value("desktop_files", "grid_spacing") ?? -1
    readonly property real rawTextSizePref: userChoices.value("desktop_files", "text_size") ?? -1
    readonly property string labelPosition:
        String(userChoices.value("desktop_files", "label_position") ?? "bottom").toLowerCase()
    readonly property bool rightLabel: labelPosition === "right"
    readonly property bool showItemInfo: userChoices.value("desktop_files", "show_item_info") === true
    readonly property bool showIconPreview: (userChoices.value("desktop_files", "show_icon_preview") ?? true) !== false
    readonly property real iconSize: rawIconPref >= 32 ? rawIconPref : (looks?.icon_size ?? 48)
    readonly property real gridSpacing: rawSpacingPref >= 8 ? rawSpacingPref : 24
    readonly property real textSize: rawTextSizePref >= 9 ? rawTextSizePref
        : ((icons.fonts.desktop_icon ?? icons.fonts.interface).size)
    readonly property bool hasCustomGrid:
        rawIconPref >= 32 || rawSpacingPref >= 8 || rawTextSizePref >= 9 || rightLabel || showItemInfo
    readonly property real labelWidthLimit: rightLabel ? 124 : Math.max(looks?.name?.most_width ?? 96, iconSize + 36)
    readonly property real infoLineHeight: showItemInfo ? (textSize + 4) : 0
    readonly property real rowPitch: hasCustomGrid
        ? (rightLabel
           ? Math.max(iconSize, textSize + 6 + infoLineHeight) + Math.max(10, Math.round(gridSpacing * 0.55))
           : iconSize + (looks?.name?.gap ?? 4) + (textSize + 8) + infoLineHeight + Math.max(10, Math.round(gridSpacing * 0.6)))
        : (looks?.row_pitch ?? 96)
    readonly property real columnPitch: hasCustomGrid
        ? (rightLabel
           ? iconSize + 10 + labelWidthLimit + Math.max(14, gridSpacing)
           : Math.max(iconSize + 24, labelWidthLimit) + Math.max(12, gridSpacing))
        : (looks?.column_pitch ?? 96)
    readonly property real edgeToIconMiddle: rightLabel
        ? (Math.round(columnPitch / 2) + 8)
        : Math.max(looks?.edge_to_icon_middle ?? 60, Math.round(columnPitch / 2))
    readonly property real column0Left: rightLabel
        ? Math.max(8, width - 16 - labelWidthLimit - 6 - iconSize)
        : Math.max(8, width - edgeToIconMiddle - iconSize / 2)
    readonly property real columnLastLeft: rightLabel
        ? 16
        : Math.max(12, Math.round((labelWidthLimit - iconSize) / 2) + 8)
    readonly property real spanX: Math.max(0, column0Left - columnLastLeft)
    // The rows that fit between the panel and the room kept free at the bottom.
    readonly property int rows: Math.max(1, Math.floor(
        (height - topRoom - (looks?.top ?? 8) - (looks?.bottom_room ?? 100)) / rowPitch))
    readonly property int columns: Math.max(1, Math.floor(spanX / columnPitch) + 1)
    readonly property real effectiveColumnPitch: columns > 1 ? (spanX / (columns - 1)) : columnPitch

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
        return Math.max(columnLastLeft, column0Left - column * effectiveColumnPitch)
    }
    function slotY(slot) {
        return topRoom + (looks?.top ?? 8) + (slot % rows) * rowPitch
    }
    function slotAt(x, y) {
        const column = Math.max(0, Math.min(Math.max(0, columns - 1), Math.round((column0Left - x) / effectiveColumnPitch)))
        const row = Math.max(0, Math.min(Math.max(0, rows - 1), Math.round((y - topRoom - (looks?.top ?? 8)) / rowPitch)))
        return column * rows + row
    }
    function putEntryToPoint(put) {
        if (Array.isArray(put)) {
            return Qt.point(width - put[0], put[1])
        }
        if (put && typeof put === "object" && put.col !== undefined && put.row !== undefined) {
            const c = Math.max(0, Math.min(Math.max(0, columns - 1), Math.round(put.col)))
            const r = Math.max(0, Math.min(Math.max(0, rows - 1), Math.round(put.row)))
            const s = c * rows + r
            return Qt.point(slotX(s), slotY(s))
        }
        return null
    }

    // Files put by hand: name -> offset of the icon's left edge from the
    // screen's far side and its top from the screen's top. Measured from the
    // far side so the icons stay beside that edge on other screen sizes.
    readonly property var putByHand: userChoices.value("desktop_files", "places") ?? ({})

    // Whether an icon at (x, y) covers any of a slot: each takes a box one
    // pitch square, centred across on its picture.
    function coversSlot(x, y, slot) {
        const halfGap = (effectiveColumnPitch - iconSize) / 2
        const left = x - halfGap
        const slotLeft = slotX(slot) - halfGap
        return left < slotLeft + effectiveColumnPitch && slotLeft < left + effectiveColumnPitch
            && y < slotY(slot) + rowPitch && slotY(slot) < y + rowPitch
    }

    function boxOverlapsWidget(x, y) {
        if (widgetRects.length === 0) {
            return false
        }
        const halfGap = (effectiveColumnPitch - iconSize) / 2
        const left = x - halfGap
        const right = left + effectiveColumnPitch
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

    readonly property bool autoSorted: sortBy !== "none" && sortBy !== "grid"

    // Where every file's icon is, in the order of `entries`:
    // - autoSorted: sequential free non-widget slots.
    // - sortBy === "grid": snap every putByHand entry onto a unique free grid slot.
    // - sortBy === "none": legacy freeform positions, reflowing only widget overlaps.
    readonly property var places: {
        const result = []
        const taken = {}
        const maxSlots = Math.max(columns * rows, entries.length + 64)
        for (let slot = 0; slot < maxSlots; slot++) {
            if (slotOverlapsWidget(slot)) {
                taken[slot] = true
            }
        }

        if (sortBy === "grid") {
            for (let index = 0; index < entries.length; index++) {
                result.push(null)
            }
            for (let index = 0; index < entries.length; index++) {
                const put = putByHand[entryKey(entries[index])]
                if (put === undefined) continue
                const pt = putEntryToPoint(put)
                if (pt === null) continue
                const s = findNearestFreeSlot(pt.x, pt.y, taken)
                taken[s] = true
                result[index] = Qt.point(slotX(s), slotY(s))
            }
            let slot = 0
            for (let index = 0; index < result.length; index++) {
                if (result[index] !== null) continue
                while (taken[slot] || (slot < maxSlots + 64 && slotOverlapsWidget(slot))) {
                    slot++
                }
                taken[slot] = true
                result[index] = Qt.point(slotX(slot), slotY(slot))
                slot++
            }
            return result
        }

        const putPlaces = []
        const displaced = {}
        for (let index = 0; index < entries.length; index++) {
            const entry = entries[index]
            const put = autoSorted ? undefined : putByHand[entryKey(entry)]
            const place = put !== undefined ? putEntryToPoint(put) : null
            if (place !== null) {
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
        for (let slot = 0; slot < maxSlots; slot++) {
            if (taken[slot]) continue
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

    // Remembers places put by hand ({ key: { col, row } or Qt.point(left, top) })
    // and drops entries that are gone.
    function rememberPlaces(moved) {
        const next = {}
        for (const entry of entries) {
            const key = entryKey(entry)
            const place = moved[key]
            if (place !== undefined) {
                if (place && typeof place === "object" && place.col !== undefined && place.row !== undefined) {
                    next[key] = { col: Math.round(place.col), row: Math.round(place.row) }
                } else {
                    next[key] = [Math.round(width - place.x), Math.round(place.y)]
                }
            } else if (putByHand[key] !== undefined) {
                next[key] = putByHand[key]
            }
        }
        userChoices.set("desktop_files", "places", next)
    }

    // Moves the picked icons so the dragged one has its middle at a place,
    // keeping them on the screen, under the panel, and clear of widgets & other icons.
    function movePicked(draggedPath, middleX, middleY) {
        const draggedIndex = entries.findIndex(entry => entry.path === draggedPath)
        if (draggedIndex < 0) {
            return
        }
        const byX = middleX - iconSize / 2 - iconX(draggedIndex)
        const byY = middleY - iconSize / 2 - iconY(draggedIndex)
        const usedSlots = {}
        const maxSlots = Math.max(columns * rows, entries.length + 64)
        for (let index = 0; index < entries.length; index++) {
            if (isPicked(entries[index].path)) {
                continue
            }
            const px = iconX(index)
            const py = iconY(index)
            if (sortBy === "grid") {
                usedSlots[slotAt(px, py)] = true
            } else {
                for (let s = 0; s < maxSlots; s++) {
                    if (coversSlot(px, py, s)) {
                        usedSlots[s] = true
                    }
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
            if (sortBy === "grid" || boxOverlapsWidget(nx, ny)) {
                const s = findNearestFreeSlot(nx, ny, usedSlots)
                usedSlots[s] = true
                moved[key] = { col: Math.floor(s / rows), row: s % rows }
            } else {
                moved[key] = Qt.point(nx, ny)
            }
        }
        rememberPlaces(moved)
    }

    // Snaps every desktop icon to its nearest free non-widget grid slot.
    function cleanUp() {
        const moved = {}
        const taken = {}
        for (let index = 0; index < entries.length; index++) {
            const key = entryKey(entries[index])
            const s = findNearestFreeSlot(iconX(index), iconY(index), taken)
            taken[s] = true
            moved[key] = { col: Math.floor(s / rows), row: s % rows }
        }
        rememberPlaces(moved)
    }

    function cleanUpBy(sortKey) {
        userChoices.set("desktop_files", "places", ({}))
        userChoices.set("desktop_files", "order", sortKey)
        userChoices.set("desktop_files", "sort_by", "grid")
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
    function compressPicked() {
        const files = pickedPaths.filter(path => !isVolumePath(path))
        if (files.length > 0) {
            Quickshell.execDetached(["mavernix-file-action", "compress"].concat(files))
        }
    }
    function makeAliasPicked() {
        const files = pickedPaths.filter(path => !isVolumePath(path))
        if (files.length > 0) {
            Quickshell.execDetached(["mavernix-file-action", "make-alias"].concat(files))
        }
    }
    function getInfoFor(targetPath) {
        if (targetPath && targetPath !== "" && !String(targetPath).startsWith("stack://")) {
            Quickshell.execDetached(["mavernix-finder", "--get-info", targetPath])
        }
    }
    function copyPicked() {
        const files = pickedPaths.filter(path => !isVolumePath(path) && !String(path).startsWith("stack://"))
        if (files.length > 0) {
            fileOps.copyPathsToClipboard(files)
        }
    }
    function pasteHere() {
        fileOps.pasteClipboardTo(folder)
    }
    function toggleViewOptions() {
        if (icons.shellRoot && "desktopViewOptionsOpen" in icons.shellRoot) {
            icons.shellRoot.desktopViewOptionsOpen = !icons.shellRoot.desktopViewOptionsOpen
        } else {
            viewOptionsDialog.open = !viewOptionsDialog.open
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
    Keys.onPressed: event => {
        const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        const shift = (event.modifiers & Qt.ShiftModifier) !== 0
        if (ctrl && !shift && event.key === Qt.Key_I) {
            getInfoFor(pickedPaths.length > 0 ? pickedPaths[0] : folder)
            event.accepted = true
        } else if (ctrl && !shift && event.key === Qt.Key_J) {
            toggleViewOptions()
            event.accepted = true
        } else if (ctrl && !shift && event.key === Qt.Key_C) {
            copyPicked()
            event.accepted = true
        } else if (ctrl && !shift && event.key === Qt.Key_V) {
            pasteHere()
            event.accepted = true
        } else if (ctrl && shift && event.key === Qt.Key_N) {
            newFolder()
            event.accepted = true
        }
    }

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
                visible: icons.showIconPreview && fileItem.isPicture && !failed
                source: (icons.showIconPreview && fileItem.isPicture) ? "file://" + encodeURI(fileItem.modelData.path) : ""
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

            readonly property var entryTags: fileItem.modelData.tags ?? []
            readonly property string infoLine: {
                if (!icons.showItemInfo) return ""
                if (fileItem.modelData.isStack === true) {
                    const c = fileItem.modelData.stackCount ?? 0
                    return c === 1 ? "1 item" : (c + " items")
                }
                return String(fileItem.modelData.infoText ?? "")
            }

            Item {
                id: namePlate
                readonly property real padH: fileItem.name.padding ?? 6
                readonly property real tagDotsW: fileItem.entryTags.length > 0
                    ? (Math.min(3, fileItem.entryTags.length) * 6 + 6) : 0
                readonly property real textW: Math.min(Math.max(label.implicitWidth, infoTextItem.implicitWidth),
                                                       icons.labelWidthLimit - tagDotsW)
                width: Math.min(icons.labelWidthLimit, textW + tagDotsW) + 2 * padH
                height: (icons.textSize + 6) + (icons.showItemInfo && fileItem.infoLine !== "" ? (icons.textSize + 3) : 0)
                x: icons.rightLabel ? (parent.width + 6) : ((parent.width - width) / 2)
                y: icons.rightLabel ? ((parent.height - height) / 2) : (parent.height + (fileItem.name.gap ?? 4))

                Fill {
                    visible: fileItem.picked
                    anchors.fill: parent
                    fill: fileItem.name.picked_background ?? ({ color: "#3a6ea5", radius: 4 })
                    themeDirectory: icons.themeDirectory
                }

                Column {
                    anchors.centerIn: parent
                    width: parent.width - 2 * namePlate.padH
                    spacing: 1

                    Row {
                        anchors.horizontalCenter: icons.rightLabel ? undefined : parent.horizontalCenter
                        spacing: 4

                        Row {
                            visible: fileItem.entryTags.length > 0
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: -2
                            Repeater {
                                model: fileItem.entryTags.slice(0, 3)
                                Rectangle {
                                    required property var modelData
                                    width: 7
                                    height: 7
                                    radius: 3.5
                                    color: icons.colorForTag(modelData)
                                    border.width: 0.75
                                    border.color: Qt.rgba(0, 0, 0, 0.35)
                                }
                            }
                        }

                        Text {
                            id: label
                            textFormat: Text.PlainText
                            visible: icons.renamingPath !== fileItem.modelData.path
                            width: Math.min(implicitWidth, icons.labelWidthLimit - namePlate.tagDotsW)
                            elide: Text.ElideMiddle
                            text: fileItem.modelData.name
                            color: ThemeValues.color(fileItem.name.color ?? "#ffffff")
                            style: fileItem.name.shadow_color !== undefined ? Text.Raised : Text.Normal
                            styleColor: ThemeValues.color(fileItem.name.shadow_color ?? "#00000000")
                            readonly property var face: icons.fonts.desktop_icon ?? icons.fonts.interface
                            font.family: face.family
                            font.pixelSize: icons.textSize
                            font.bold: face.bold ?? false
                        }
                    }

                    Text {
                        id: infoTextItem
                        visible: icons.showItemInfo && fileItem.infoLine !== "" && icons.renamingPath !== fileItem.modelData.path
                        anchors.horizontalCenter: icons.rightLabel ? undefined : parent.horizontalCenter
                        width: Math.min(implicitWidth, icons.labelWidthLimit)
                        elide: Text.ElideRight
                        text: fileItem.infoLine
                        textFormat: Text.PlainText
                        color: ThemeValues.color(fileItem.name.info_color ?? "#d8e6f8")
                        style: fileItem.name.shadow_color !== undefined ? Text.Raised : Text.Normal
                        styleColor: ThemeValues.color(fileItem.name.shadow_color ?? "#00000000")
                        readonly property var face: icons.fonts.desktop_icon ?? icons.fonts.interface
                        font.family: face.family
                        font.pixelSize: Math.max(9, icons.textSize - 2)
                    }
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
                y: Math.min(0, namePlate.y)
                width: Math.max(parent.width, namePlate.x + namePlate.width) - Math.min(0, namePlate.x)
                height: Math.max(parent.height, namePlate.y + namePlate.height) - Math.min(0, namePlate.y)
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
    readonly property var orders: ["name", "kind", "modified", "added", "created", "size", "tags"]
    readonly property var stackModes: [
        { key: "kind", label: "Kind" },
        { key: "modified", label: "Date Modified" },
        { key: "added", label: "Date Added" },
        { key: "created", label: "Date Created" },
        { key: "tags", label: "Tags" }
    ]
    readonly property var sortChoices: [
        { key: "none", label: "None" },
        { key: "grid", label: "Snap to Grid" },
        { key: "name", label: "Name" },
        { key: "kind", label: "Kind" },
        { key: "modified", label: "Date Modified" },
        { key: "added", label: "Date Added" },
        { key: "created", label: "Date Created" },
        { key: "size", label: "Size" },
        { key: "tags", label: "Tags" }
    ]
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
    readonly property int idGetInfo: 12
    readonly property int idCompress: 13
    readonly property int idMakeAlias: 14
    readonly property int idCopy: 15
    readonly property int idPaste: 16
    readonly property int idTagsDialog: 17
    readonly property int idViewOptions: 18
    readonly property int idDesktopInfo: 19
    readonly property int orderBase: 100
    readonly property int stackByBase: 200
    readonly property int sortByBase: 300
    readonly property int cleanUpByBase: 400
    readonly property int tagBase: 500

    signal editWidgetsRequested()

    readonly property var menuItems: {
        // Every field the menu's box reads has to be there.
        const separator = { id: 0, label: "", separator: true, enabled: false,
                            checkable: false, checked: false, shortcut: [], children: [] }
        const entry = (id, label, checked, extra) =>
            Object.assign({ id: id, label: label, separator: false, enabled: true,
                            checkable: checked !== undefined, checked: checked ?? false,
                            shortcut: [], children: [] }, extra ?? {})
        if (menuKind === "file") {
            const anyVolume = pickedPaths.some(p => isVolumePath(p))
            if (anyVolume) {
                const items = [entry(idOpen, words.open ?? "Open")]
                items.push(entry(idGetInfo, "Get Info"))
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
            const files = pickedPaths.filter(p => !isVolumePath(p) && !String(p).startsWith("stack://"))
            const firstEntry = files.length > 0 ? entryForPath(files[0]) : null
            const compressLabel = files.length === 1 && firstEntry
                ? ("Compress “" + firstEntry.name + "”")
                : ("Compress " + files.length + " Items")
            const items = [entry(idOpen, words.open ?? "Open")]
            items.push(entry(idTrash, words.trash ?? "Move to Trash"))
            items.push(separator)
            if (files.length >= 1) {
                items.push(entry(idGetInfo, "Get Info"))
            }
            if (files.length === 1 && (wishes.rename_command ?? []).length > 0) {
                items.push(entry(idRename, words.rename ?? "Rename"))
            }
            if (files.length >= 1) {
                items.push(entry(idCompress, compressLabel))
            }
            if ((wishes.duplicate_command ?? []).length > 0 && files.length >= 1) {
                items.push(entry(idDuplicate, words.duplicate ?? "Duplicate"))
            }
            if (files.length >= 1) {
                items.push(entry(idMakeAlias, "Make Alias"))
            }
            if (files.length === 1) {
                items.push(entry(idQuickLook, words.quick_look ?? "Quick Look"))
            }
            if (files.length >= 1) {
                items.push(separator)
                items.push(entry(idCopy, "Copy"))
                const dots = icons.tagPalette.map((t, idx) => ({
                    id: tagBase + idx,
                    name: t.name,
                    color: t.color,
                    active: files.every(fp => (entryForPath(fp)?.tags ?? []).some(x => x.toLowerCase() === t.name.toLowerCase()))
                }))
                items.push({ id: 0, label: "Tags", separator: false, enabled: true,
                             checkable: false, checked: false, shortcut: [], children: [], tagDots: dots })
                items.push(entry(idTagsDialog, "Tags…"))
            }
            return items
        }
        const items = []
        if (icons.showFiles) {
            items.push(entry(idNewFolder, words.new_folder ?? "New Folder"))
        }
        items.push(separator)
        if (icons.showFiles) {
            items.push(entry(idDesktopInfo, "Get Info"))
        }
        if ((wishes.background_command ?? []).length > 0) {
            items.push(entry(idBackground, words.change_background ?? "Change Wallpaper…"))
        }
        items.push(entry(idEditWidgets, words.edit_widgets ?? "Edit Widgets…"))
        items.push(separator)
        items.push(entry(idUseStacks, "Use Stacks", icons.useStacks))
        items.push(entry(0, "Group Stacks By", undefined, {
            children: stackModes.map((m, idx) => entry(stackByBase + idx, m.label, icons.stackBy === m.key, { toggleType: "radio" }))
        }))
        items.push(entry(0, "Sort By", undefined, {
            children: sortChoices.map((s, idx) => entry(sortByBase + idx, s.label, icons.sortBy === s.key, { toggleType: "radio" }))
        }))
        if (words.clean_up !== undefined) {
            items.push(entry(idCleanUp, words.clean_up))
        }
        items.push(entry(0, "Clean Up By", undefined, {
            children: [
                entry(cleanUpByBase + 0, "Name"),
                entry(cleanUpByBase + 1, "Kind"),
                entry(cleanUpByBase + 2, "Date Modified"),
                entry(cleanUpByBase + 3, "Size")
            ]
        }))
        if (icons.showFiles && fileOps.clipboardFilePaths().length > 0) {
            const c = fileOps.clipboardFilePaths().length
            items.push(entry(idPaste, c === 1 ? "Paste Item" : ("Paste " + c + " Items")))
        }
        items.push(separator)
        items.push(entry(idViewOptions, "Show View Options"))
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
        } else if (id === idGetInfo) {
            if (pickedPaths.length > 0) getInfoFor(pickedPaths[0])
        } else if (id === idDesktopInfo) {
            getInfoFor(folder)
        } else if (id === idTagsDialog) {
            if (pickedPaths.length > 0) getInfoFor(pickedPaths[0])
        } else if (id === idCompress) {
            compressPicked()
        } else if (id === idMakeAlias) {
            makeAliasPicked()
        } else if (id === idCopy) {
            copyPicked()
        } else if (id === idPaste) {
            pasteHere()
        } else if (id === idViewOptions) {
            toggleViewOptions()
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
        } else if (id >= tagBase && id < tagBase + tagPalette.length) {
            const files = pickedPaths.filter(p => !isVolumePath(p) && !String(p).startsWith("stack://"))
            if (files.length > 0) {
                fileOps.toggleTag(files, tagPalette[id - tagBase].name)
            }
        } else if (id >= cleanUpByBase && id < cleanUpByBase + 10) {
            const keys = ["name", "kind", "modified", "size"]
            const k = keys[id - cleanUpByBase]
            if (k) cleanUpBy(k)
        } else if (id >= sortByBase && id < sortByBase + sortChoices.length) {
            const chosen = sortChoices[id - sortByBase].key
            userChoices.set("desktop_files", "sort_by", chosen)
            if (chosen !== "none" && chosen !== "grid") {
                userChoices.set("desktop_files", "order", chosen)
            }
        } else if (id >= stackByBase && id < stackByBase + stackModes.length) {
            icons.expandedStackKind = ""
            userChoices.set("desktop_files", "stack_by", stackModes[id - stackByBase].key)
            userChoices.set("desktop_files", "use_stacks", true)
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

    DesktopViewOptions {
        id: viewOptionsDialog
        screen: icons.screen
        settings: icons.settings
        userChoices: icons.userChoices
        open: icons.shellRoot?.desktopViewOptionsOpen ?? false
        onCloseRequested: {
            if (icons.shellRoot && "desktopViewOptionsOpen" in icons.shellRoot) {
                icons.shellRoot.desktopViewOptionsOpen = false
            }
        }
    }
}
