// The "about this computer" window: a picture (or the system's name in
// large type), a line about the system that changes when pressed, rows
// saying what the machine is made of, two buttons and a few closing lines.
//
// Every colour, size and picture is the desktop theme's [about] table
// (docs/themes/programs.md, "About This Computer"); every word, which rows there are and
// what the buttons start is the desktop config's [about] table. The
// window's frame and title bar are the compositor's, like any window's.

import QtQuick
import QtQuick.Effects
import QtQuick.Window
// The shell's components for theme values: Fill draws any "fill" of a
// theme, PushButton a button from a theme's table, ThemeValues reads its
// colours.
import "../../../shell" as Shell
import "../../../shell/ThemeValues.js" as ThemeValues

Window {
    id: window

    // `settingsWatcher`, `machine` and `launcher` come from main.cpp.
    readonly property var settings: settingsWatcher.settings
    readonly property var theme: settings.theme
    readonly property var looks: theme.about ?? ({})
    readonly property var fonts: theme.fonts
    readonly property var wishes: settings.config.about ?? ({})
    readonly property var words: wishes.words ?? ({})
    readonly property string themeDirectory: settings.theme_directory

    // A type the theme names for this window, or its ordinary one.
    function typeFor(name) {
        return fonts[name] ?? fonts.interface
    }

    // --- What is shown ------------------------------------------------------------

    // A line of the config with the machine's facts put in: "{kernel}"
    // becomes the kernel's version. A line that asks for a fact this
    // machine does not tell comes back empty, and is then left out.
    function filled(line) {
        let missing = false
        const text = line.replace(/\{([a-z_]+)\}/g, function (whole, name) {
            const fact = window.factFor(name)
            if (fact === "") {
                missing = true
            }
            return fact
        })
        return missing ? "" : text
    }

    // A fact as the config fixes it ([about.values]), or as the machine
    // tells it.
    function factFor(name) {
        const fixed = (wishes.values ?? ({}))[name]
        return fixed !== undefined ? fixed : machine.fact(name)
    }

    function filledLines(lines) {
        const result = []
        for (const line of lines ?? []) {
            const text = filled(line)
            if (text !== "") {
                result.push(text)
            }
        }
        return result
    }

    // The lines under the picture, of which one is shown at a time; a
    // press goes on to the next.
    readonly property var versionLines: filledLines(wishes.version_lines ?? ["{os_name}", "{kernel}"])
    property int versionIndex: 0

    // Whether the further rows have been asked for with the second button.
    property bool showsMore: false

    // The rows: for each name the config lists, its label and the fact.
    // Rows whose fact this machine does not tell are left out.
    readonly property var rows: {
        let names = wishes.rows ?? ["processor", "memory"]
        if (showsMore) {
            names = names.concat(wishes.more_rows ?? [])
        }
        const result = []
        for (const name of names) {
            const value = factFor(name)
            if (value !== "") {
                result.push({ label: words[name] ?? name, value: value })
            }
        }
        return result
    }

    readonly property var footerLines: filledLines(wishes.footer ?? [])

    // What the second button does: start the config's program, or, when
    // there is none, show the further rows (once).
    readonly property bool moreStartsProgram: (wishes.more_command ?? []).length > 0
    readonly property bool moreHasRows: (wishes.more_rows ?? []).length > 0 && !showsMore
    // A button with nothing to do is left out, and what is under it moves
    // up; or it stays, greyed, if the config wants that.
    readonly property bool keepsIdleButtons: wishes.keep_idle_buttons ?? false

    // --- Places, from the top down ---------------------------------------------------

    readonly property bool hasPicture: looks.picture !== undefined
    readonly property real sideMargin: looks.side_margin ?? 20
    // Without the first button the rows begin where it would have been.
    readonly property real rowsTop: updateButton.visible ? (looks.rows_top ?? 150) : updateButton.y
    readonly property real rowPitch: looks.row_pitch ?? 24
    readonly property real rowHeight: looks.row_height ?? 16
    readonly property real rowsBottom: rowsTop + Math.max(0, rows.length - 1) * rowPitch + rowHeight
    readonly property real footerPitch: looks.footer_pitch ?? 16

    title: wishes.name ?? "About"
    readonly property bool cardLayout: looks.layout === "card"
    readonly property bool tabbed: looks.layout === "tabs"
    readonly property bool frameless: tabbed || cardLayout
    flags: frameless ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
    color: frameless ? "transparent" : ThemeValues.color(looks.background ?? "#f4f4f4")
    // The window cannot be resized: it is as large as what it shows.
    // (The smallest and largest sizes are tied to what is wanted, not to
    // `width` and `height`: those are also set by the compositor, and a
    // size it sets once would then stay for good.)
    FontMetrics {
        id: cardLabelMetrics
        font.family: window.typeFor("about_label").family
        font.pixelSize: window.typeFor("about_label").size
        font.bold: true
    }
    FontMetrics {
        id: cardValueMetrics
        font.family: window.typeFor("about_value").family
        font.pixelSize: window.typeFor("about_value").size
    }
    FontMetrics {
        id: classicLabelMetrics
        font.family: window.typeFor("about_label").family
        font.pixelSize: window.typeFor("about_label").size
        font.bold: window.typeFor("about_label").bold ?? true
    }
    FontMetrics {
        id: classicValueMetrics
        font.family: window.typeFor("about_value").family
        font.pixelSize: window.typeFor("about_value").size
    }

    function measureTextWidth(metrics, text) {
        return Math.ceil(Math.max(metrics.advanceWidth(text), metrics.boundingRect(text).width))
    }

    readonly property real cardLabelWidth: {
        let w = 0
        for (const row of rows) {
            w = Math.max(w, measureTextWidth(cardLabelMetrics, row.label))
        }
        return w
    }
    readonly property real cardValueWidth: {
        let w = 0
        for (const row of rows) {
            w = Math.max(w, measureTextWidth(cardValueMetrics, row.value))
        }
        return w
    }
    readonly property real classicLabelWidth: {
        let w = 0
        for (const row of rows) {
            w = Math.max(w, measureTextWidth(classicLabelMetrics, row.label))
        }
        return w
    }
    readonly property real classicValueWidth: {
        let w = 0
        for (const row of rows) {
            w = Math.max(w, measureTextWidth(classicValueMetrics, row.value))
        }
        return w
    }

    readonly property string desktopPictureUrl: {
        const pic = (settings.config.desktop?.picture ?? "").trim()
        if (pic === "") {
            return ""
        }
        return pic.startsWith("file://") ? pic : ("file://" + pic)
    }

    readonly property real maxAdaptiveWidth: 410
    readonly property real cardRowGap: 10
    readonly property real cardSidePadding: 22
    readonly property real classicRowGap: looks.row_gap ?? 6
    readonly property real wantedWidth: cardLayout
        ? Math.max(looks.width ?? 300, Math.min(maxAdaptiveWidth, cardLabelWidth + cardRowGap + cardValueWidth + 2 * cardSidePadding))
        : (tabbed
            ? (looks.width ?? 586)
            : Math.max(looks.width ?? 320, Math.min(maxAdaptiveWidth, classicLabelWidth + classicRowGap + classicValueWidth + 2 * sideMargin)))
    readonly property real wantedHeight: cardLayout
        ? Math.max(looks.height ?? 446, cardContentColumn.y + cardContentColumn.implicitHeight + cardFooter.implicitHeight + 34)
        : (tabbed ? (looks.height ?? 354)
                  : (footer.y + footerLines.length * footerPitch + (looks.bottom_gap ?? 16)))
    property int activeTab: 0
    readonly property var tabNames: [
        words.tab_overview ?? "Overview",
        words.tab_displays ?? "Displays",
        words.tab_storage ?? "Storage",
        words.tab_memory ?? "Memory",
        words.tab_support ?? "Support",
        words.tab_service ?? "Service"
    ]
    readonly property bool isDark: ThemeValues.color(looks.background ?? "#f4f4f4").hslLightness < 0.5
    function formatStorageSize(gb) {
        const value = gb ?? 0
        if (value >= 1000) {
            return (value / 1000).toFixed(2).replace(/\.?0+$/, "") + " TB"
        }
        if (value >= 1) {
            return value.toFixed(1) + " GB"
        }
        return Math.round(value * 1000) + " MB"
    }

    readonly property var displayList: machine.displays()
    readonly property var storageVolumes: machine.storageVolumes()
    readonly property var storageInfo: machine.storageStats()
    readonly property var memoryInfo: machine.memoryDetails()
    width: wantedWidth
    height: wantedHeight
    minimumWidth: wantedWidth
    maximumWidth: wantedWidth
    minimumHeight: wantedHeight
    maximumHeight: wantedHeight
    visible: true

    // --- Yosemite-Catalina tabbed layout -----------------------------------------
    Rectangle {
        id: tabbedRoot
        visible: window.tabbed
        anchors.fill: parent
        readonly property real cornerRadius: theme.window?.frame?.corner_radius ?? 6
        radius: cornerRadius
        color: ThemeValues.color(looks.background ?? "#f4f4f4")

        // Top toolbar strip with traffic lights and centered segmented tab bar.
        Rectangle {
            id: tabToolbar
            width: parent.width
            height: 38
            topLeftRadius: tabbedRoot.cornerRadius
            topRightRadius: tabbedRoot.cornerRadius
            color: ThemeValues.color(looks.toolbar_bg ?? looks.background ?? "#ececec")

            MouseArea {
                anchors.fill: parent
                onPressed: window.startSystemMove()
            }

            Row {
                id: trafficLights
                readonly property var btnLooks: theme.window?.buttons ?? ({})
                readonly property int btnW: btnLooks.size?.[0] ?? 16
                readonly property int btnH: btnLooks.size?.[1] ?? 16
                readonly property bool hoverTogether: btnLooks.hover_together ?? true
                property bool groupHovered: false
                x: (btnLooks.edge_inset ?? 8) + 4
                anchors.verticalCenter: parent.verticalCenter
                spacing: btnLooks.spacing ?? 4

                function buttonImage(kind, hovered, pressed, enabled) {
                    const spec = btnLooks[kind] ?? ({})
                    let entry = null
                    if (!enabled) {
                        entry = spec.disabled ?? spec.inactive ?? spec.normal
                    } else if (!window.active) {
                        entry = spec.inactive ?? spec.normal
                    } else if (pressed) {
                        entry = spec.pressed ?? spec.hover ?? spec.normal
                    } else if (hovered || (hoverTogether && groupHovered)) {
                        entry = spec.hover ?? spec.normal
                    } else {
                        entry = spec.normal
                    }
                    const rel = entry?.image ?? ""
                    return rel !== "" ? ("file://" + window.themeDirectory + "/" + rel) : ""
                }

                Item {
                    width: trafficLights.btnW
                    height: trafficLights.btnH
                    Image {
                        anchors.fill: parent
                        source: trafficLights.buttonImage("close", closeArea.containsMouse, closeArea.pressed, true)
                    }
                    MouseArea {
                        id: closeArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: trafficLights.groupHovered = true
                        onExited: trafficLights.groupHovered = minimizeArea.containsMouse
                        onClicked: window.close()
                    }
                }
                Item {
                    width: trafficLights.btnW
                    height: trafficLights.btnH
                    Image {
                        anchors.fill: parent
                        source: trafficLights.buttonImage("minimize", minimizeArea.containsMouse, minimizeArea.pressed, true)
                    }
                    MouseArea {
                        id: minimizeArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: trafficLights.groupHovered = true
                        onExited: trafficLights.groupHovered = closeArea.containsMouse
                        onClicked: window.showMinimized()
                    }
                }
                Item {
                    width: trafficLights.btnW
                    height: trafficLights.btnH
                    Image {
                        anchors.fill: parent
                        source: trafficLights.buttonImage("maximize", false, false, false)
                    }
                }
            }

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: ThemeValues.color(looks.separator_color ?? "#c8c8c8")
            }

            Rectangle {
                id: segmentedControl
                anchors.centerIn: parent
                width: tabRow.width + 2
                height: 24
                radius: 5
                color: ThemeValues.color(looks.tab_bg ?? "#e0e0e0")
                border.width: 1
                border.color: ThemeValues.color(looks.tab_border ?? "#bdbdbd")

                Row {
                    id: tabRow
                    x: 1
                    y: 1
                    height: 22

                    Repeater {
                        model: window.tabNames

                        Rectangle {
                            required property string modelData
                            required property int index
                            readonly property bool selected: window.activeTab === index
                            width: Math.max(58, tabLabel.implicitWidth + 16)
                            height: 22
                            radius: 4
                            color: selected
                                ? ThemeValues.color(looks.tab_active_bg ?? "#ffffff")
                                : "transparent"

                            Text {
                                id: tabLabel
                                anchors.centerIn: parent
                                text: modelData
                                color: ThemeValues.color(selected
                                    ? (looks.tab_active_text_color ?? looks.text_color ?? "#000000")
                                    : (looks.tab_text_color ?? looks.text_color ?? "#000000"))
                                font.family: window.typeFor("about_button").family
                                font.pixelSize: window.typeFor("about_button").size
                                font.bold: selected
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: window.activeTab = index
                            }
                        }
                    }
                }
            }
        }

        // Tab 0: Overview (circle OS badge on left, OS name + hardware + buttons on right).
        Item {
            visible: window.activeTab === 0
            anchors.top: tabToolbar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: tabbedFooter.top

            Item {
                id: osBadge
                x: 42
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -4
                width: 152
                height: 152

                Rectangle {
                    id: circleMask
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: width / 2
                    visible: false
                    layer.enabled: true
                }
                Shell.Fill {
                    id: badgeWallpaper
                    anchors.fill: circleMask
                    visible: false
                    layer.enabled: true
                    themeDirectory: window.themeDirectory
                    fill: window.theme.desktop?.background ?? ({ color: "#3d6b99" })
                }
                Image {
                    id: badgePicture
                    anchors.fill: circleMask
                    visible: false
                    layer.enabled: true
                    source: window.desktopPictureUrl
                    fillMode: Image.PreserveAspectCrop
                    sourceSize: Qt.size(304, 304)
                    asynchronous: true
                }
                MultiEffect {
                    anchors.fill: circleMask
                    source: badgePicture.status === Image.Ready ? badgePicture : badgeWallpaper
                    maskEnabled: true
                    maskSource: circleMask
                }
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.width: 4
                    border.color: ThemeValues.color(looks.circle_border ?? "#ffffff")
                }
            }

            Column {
                id: overviewColumn
                x: 226
                y: 26
                width: window.wantedWidth - x - 26
                spacing: 2

                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: window.filled(wishes.heading ?? "{os_name}")
                    color: ThemeValues.color(looks.text_color ?? "#000000")
                    font.family: window.typeFor("about_heading").family
                    font.pixelSize: 25
                    font.bold: true
                }

                Text {
                    id: tabbedVersion
                    width: parent.width
                    elide: Text.ElideRight
                    text: window.versionLines.length > 0
                        ? window.versionLines[window.versionIndex % window.versionLines.length] : ""
                    color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#666666")
                    font.family: window.typeFor("about_version").family
                    font.pixelSize: window.typeFor("about_version").size

                    MouseArea {
                        anchors.fill: parent
                        onClicked: window.versionIndex += 1
                    }
                }

                Item { width: 1; height: 10 }

                Text {
                    visible: window.factFor("computer") !== ""
                    width: parent.width
                    elide: Text.ElideRight
                    text: window.factFor("computer")
                    color: ThemeValues.color(looks.text_color ?? "#000000")
                    font.family: window.typeFor("about_label").family
                    font.pixelSize: 12
                    font.bold: true
                }

                Item { width: 1; height: 4 }

                Repeater {
                    model: window.rows

                    Row {
                        required property var modelData
                        width: overviewColumn.width
                        height: 20
                        spacing: 6

                        Text {
                            text: modelData.label
                            color: ThemeValues.color(looks.text_color ?? "#000000")
                            font.family: window.typeFor("about_label").family
                            font.pixelSize: window.typeFor("about_label").size
                            font.bold: true
                        }
                        Text {
                            width: overviewColumn.width - x
                            elide: Text.ElideRight
                            text: modelData.value
                            color: ThemeValues.color(looks.text_color ?? "#000000")
                            font.family: window.typeFor("about_value").family
                            font.pixelSize: window.typeFor("about_value").size
                        }
                    }
                }

                Item { width: 1; height: 12 }

                Row {
                    spacing: 10

                    Shell.PushButton {
                        looks: window.looks
                        fonts: window.fonts
                        labelFont: window.typeFor("about_button")
                        themeDirectory: window.themeDirectory
                        text: words.more ?? "System Report…"
                        width: Math.max(wantedWidth, looks.button_width ?? 128)
                        enabled: window.moreStartsProgram || window.moreHasRows
                        visible: enabled || window.keepsIdleButtons || window.showsMore
                        onClicked: {
                            if (window.moreStartsProgram) {
                                launcher.run(wishes.more_command)
                            } else {
                                window.showsMore = true
                            }
                        }
                    }

                    Shell.PushButton {
                        looks: window.looks
                        fonts: window.fonts
                        labelFont: window.typeFor("about_button")
                        themeDirectory: window.themeDirectory
                        text: words.update ?? "Software Update…"
                        width: Math.max(wantedWidth, looks.button_width ?? 128)
                        enabled: (wishes.update_command ?? []).length > 0
                        visible: enabled || window.keepsIdleButtons
                        onClicked: launcher.run(wishes.update_command)
                    }
                }
            }
        }

        // Tab 1: Displays
        Item {
            visible: window.activeTab === 1
            anchors.top: tabToolbar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: tabbedFooter.top

            Flickable {
                anchors.fill: parent
                anchors.leftMargin: 36
                anchors.rightMargin: 36
                anchors.topMargin: 16
                anchors.bottomMargin: 12
                contentWidth: width
                contentHeight: displaysCol.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Column {
                    id: displaysCol
                    width: parent.width
                    y: displaysCol.implicitHeight < parent.height
                        ? Math.round((parent.height - displaysCol.implicitHeight) / 2)
                        : 0
                    spacing: 14

                    Repeater {
                        model: window.displayList

                        Rectangle {
                            required property var modelData
                            width: parent.width
                            height: 68
                            radius: 8
                            color: ThemeValues.color(looks.card_bg ?? "#14000000")
                            border.width: 1
                            border.color: ThemeValues.color(looks.separator_color ?? "#20000000")

                            Row {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 16

                                Rectangle {
                                    width: 58
                                    height: 38
                                    anchors.verticalCenter: parent.verticalCenter
                                    radius: 4
                                    color: ThemeValues.color(looks.accent_color ?? theme?.controls?.highlight_color ?? "#2478d8")
                                    border.width: 2
                                    border.color: ThemeValues.color(looks.circle_border ?? "#ffffff")
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 74
                                    spacing: 3

                                    Text {
                                        width: parent.width
                                        elide: Text.ElideRight
                                        text: modelData.title + (modelData.device_pixel_ratio > 1 ? "  (Retina)" : "")
                                        color: ThemeValues.color(looks.text_color ?? "#000000")
                                        font.family: window.typeFor("about_label").family
                                        font.pixelSize: 13
                                        font.bold: true
                                    }
                                    Text {
                                        width: parent.width
                                        elide: Text.ElideRight
                                        readonly property string baseRes: modelData.device_pixel_ratio > 1
                                            ? modelData.pixel_width + " × " + modelData.pixel_height
                                              + " (" + modelData.logical_width + " × " + modelData.logical_height + " logical)"
                                            : modelData.pixel_width + " × " + modelData.pixel_height
                                        readonly property string hzSuffix: modelData.refresh_rate > 0
                                            ? " @ " + Math.round(modelData.refresh_rate) + " Hz"
                                            : ""
                                        text: baseRes + hzSuffix
                                        color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#666666")
                                        font.family: window.typeFor("about_value").family
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Tab 2: Storage
        Item {
            visible: window.activeTab === 2
            anchors.top: tabToolbar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: tabbedFooter.top

            Flickable {
                anchors.fill: parent
                anchors.leftMargin: 32
                anchors.rightMargin: 32
                anchors.topMargin: 14
                anchors.bottomMargin: 10
                contentWidth: width
                contentHeight: storageCol.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Column {
                    id: storageCol
                    width: parent.width
                    y: storageCol.implicitHeight < parent.height
                        ? Math.round((parent.height - storageCol.implicitHeight) / 2)
                        : 0
                    spacing: 8

                    Repeater {
                        model: window.storageVolumes

                        Rectangle {
                            required property var modelData
                            width: parent.width
                            height: 76
                            radius: 8
                            color: ThemeValues.color(looks.card_bg ?? "#14000000")
                            border.width: 1
                            border.color: ThemeValues.color(looks.separator_color ?? "#20000000")

                            Column {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                anchors.topMargin: 10
                                anchors.bottomMargin: 10
                                spacing: 6

                                Row {
                                    width: parent.width

                                    Text {
                                        textFormat: Text.PlainText
                                        width: parent.width * 0.52
                                        elide: Text.ElideRight
                                        text: modelData.name || "Storage"
                                        color: ThemeValues.color(looks.text_color ?? "#000000")
                                        font.family: window.typeFor("about_label").family
                                        font.pixelSize: 13
                                        font.bold: true
                                    }
                                    Text {
                                        width: parent.width * 0.48
                                        horizontalAlignment: Text.AlignRight
                                        elide: Text.ElideLeft
                                        text: modelData.mounted
                                            ? window.formatStorageSize(modelData.available_gb) + " available of "
                                              + window.formatStorageSize(modelData.total_gb)
                                            : window.formatStorageSize(modelData.total_gb) + " (Not Mounted)"
                                        color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#666666")
                                        font.family: window.typeFor("about_value").family
                                        font.pixelSize: 11
                                    }
                                }

                                Rectangle {
                                    width: parent.width
                                    height: 14
                                    radius: 4
                                    color: ThemeValues.color(looks.tab_bg ?? "#dcdcdc")
                                    border.width: 1
                                    border.color: ThemeValues.color(looks.tab_border ?? "#bdbdbd")

                                    Rectangle {
                                        visible: modelData.mounted
                                        x: 1
                                        y: 1
                                        height: parent.height - 2
                                        width: Math.max(4, (parent.width - 2) * Math.min(1, Math.max(0, modelData.used_fraction ?? 0)))
                                        radius: 3
                                        color: ThemeValues.color(looks.accent_color ?? theme?.controls?.highlight_color ?? "#2478d8")
                                    }
                                }

                                Row {
                                    width: parent.width

                                    Text {
                                        textFormat: Text.PlainText
                                        width: modelData.model !== "" && modelData.model !== modelData.name
                                            ? parent.width * 0.65
                                            : parent.width
                                        elide: Text.ElideRight
                                        text: modelData.mounted
                                            ? window.formatStorageSize(modelData.used_gb) + " used · "
                                              + modelData.mount_point
                                              + (modelData.fs_type !== "" ? " (" + modelData.fs_type + ")" : "")
                                            : "Unmounted disk · " + modelData.device
                                        color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#666666")
                                        font.family: window.typeFor("about_value").family
                                        font.pixelSize: 11
                                    }
                                    Text {
                                        visible: modelData.model !== "" && modelData.model !== modelData.name
                                        width: parent.width * 0.35
                                        horizontalAlignment: Text.AlignRight
                                        elide: Text.ElideRight
                                        text: modelData.model
                                        color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#666666")
                                        font.family: window.typeFor("about_value").family
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Tab 3: Memory
        Item {
            id: memoryTab
            visible: window.activeTab === 3
            anchors.top: tabToolbar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: tabbedFooter.top

            readonly property int slotCount: window.memoryInfo.slot_count ?? 0
            readonly property int usedSlots: window.memoryInfo.used_slots ?? 0
            readonly property int totalInstalledGb: Math.round(window.memoryInfo.total_installed_gb ?? 0)
            readonly property string memSpeed: window.memoryInfo.speed_mts ?? ""
            readonly property string memType: window.memoryInfo.type ?? ""
            readonly property string memFormFactorRaw: window.memoryInfo.form_factor ?? ""
            readonly property string memFormFactor: memFormFactorRaw === "SODIMM" ? "SO-DIMM" : memFormFactorRaw
            readonly property var slotItems: window.memoryInfo.slots ?? []
            readonly property string specDescriptor: {
                const parts = []
                if (memSpeed !== "") {
                    parts.push(memSpeed + " MHz")
                }
                if (memType !== "") {
                    parts.push(memType)
                }
                if (memFormFactor !== "") {
                    parts.push(memFormFactor)
                }
                return parts.join(" ")
            }
            readonly property string slotSummaryLine: {
                if (slotCount <= 0) {
                    const fallback = window.memoryInfo.total_text ?? ""
                    return fallback !== ""
                        ? (fallback + " installed.")
                        : "Memory slot details are not available on this system."
                }
                const slotWord = slotCount === 1 ? "memory slot" : "memory slots"
                if (specDescriptor !== "") {
                    return "Your PC contains " + slotCount + " " + slotWord
                        + ", each of which accepts a " + specDescriptor + " memory module."
                }
                return "Your PC contains " + slotCount + " " + slotWord + "."
            }
            readonly property string slotUsageLine: {
                if (slotCount <= 0) {
                    return ""
                }
                if (usedSlots >= slotCount) {
                    return "All memory slots are currently in use."
                }
                return usedSlots + " of " + slotCount + " memory slots are currently in use."
            }
            property string hoveredSlotDetail: ""

            // Top summary row: blue installed-memory badge + slot descriptions.
            Row {
                id: memorySummaryRow
                anchors.top: parent.top
                anchors.topMargin: 22
                anchors.left: parent.left
                anchors.leftMargin: 36
                anchors.right: parent.right
                anchors.rightMargin: 36
                spacing: 24

                Rectangle {
                    id: memoryBadge
                    width: 102
                    height: 68
                    radius: 7
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#2496cf" }
                        GradientStop { position: 1.0; color: "#136996" }
                    }

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 3
                        radius: 5
                        color: "transparent"
                        border.width: 1.5
                        border.color: "#d8ffffff"
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 1

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: memoryTab.totalInstalledGb > 0
                                ? (memoryTab.totalInstalledGb + " GB")
                                : (window.memoryInfo.total_text || "—")
                            color: "#ffffff"
                            font.family: window.typeFor("about_heading").family
                            font.pixelSize: 22
                            font.bold: true
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: words.memory_installed ?? "Installed"
                            color: "#f2ffffff"
                            font.family: window.typeFor("about_label").family
                            font.pixelSize: 12
                            font.bold: true
                        }
                    }
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: memorySummaryRow.width - memoryBadge.width - memorySummaryRow.spacing
                    spacing: 10

                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: memoryTab.slotSummaryLine
                        color: ThemeValues.color(looks.text_color ?? "#000000")
                        font.family: window.typeFor("about_value").family
                        font.pixelSize: 13
                    }
                    Text {
                        visible: memoryTab.slotUsageLine !== ""
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: memoryTab.slotUsageLine
                        color: ThemeValues.color(looks.text_color ?? "#000000")
                        font.family: window.typeFor("about_value").family
                        font.pixelSize: 13
                    }
                }
            }

            // Middle 2-column DIMM slot grid.
            Flickable {
                id: memoryGridFlickable
                anchors.top: memorySummaryRow.bottom
                anchors.topMargin: 24
                anchors.left: parent.left
                anchors.leftMargin: 36
                anchors.right: parent.right
                anchors.rightMargin: 36
                anchors.bottom: memoryDetailsBar.top
                anchors.bottomMargin: 12
                contentWidth: width
                contentHeight: memorySlotGrid.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Grid {
                    id: memorySlotGrid
                    width: memoryGridFlickable.width
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 14

                    readonly property real cellWidth: Math.floor((width - columnSpacing) / 2)

                    Repeater {
                        model: memoryTab.slotItems

                        Rectangle {
                            required property var modelData
                            readonly property bool populated: modelData.populated === true
                            readonly property string detailText: {
                                const locParts = []
                                if ((modelData.bank_locator ?? "") !== "") {
                                    locParts.push(modelData.bank_locator)
                                }
                                if ((modelData.locator ?? "") !== "") {
                                    locParts.push(modelData.locator)
                                }
                                const hwParts = []
                                if ((modelData.manufacturer ?? "") !== "") {
                                    hwParts.push(modelData.manufacturer)
                                }
                                if ((modelData.part_number ?? "") !== "") {
                                    hwParts.push(modelData.part_number)
                                }
                                const head = locParts.join(" · ")
                                const tail = hwParts.join(" ")
                                if (head !== "" && tail !== "") {
                                    return head + " — " + tail
                                }
                                return head !== "" ? head : tail
                            }
                            width: memorySlotGrid.cellWidth
                            height: 44
                            radius: 6
                            color: populated
                                ? (window.isDark ? "#5c5c60" : "#7d7d7d")
                                : (window.isDark ? "#2e2e32" : "#e2e2e4")
                            border.width: populated ? 0 : 1
                            border.color: window.isDark ? "#444448" : "#c8c8cc"

                            Text {
                                anchors.centerIn: parent
                                text: populated ? (modelData.size_text ?? "") : "Empty"
                                color: populated
                                    ? "#ffffff"
                                    : (window.isDark ? "#98989d" : "#787880")
                                font.family: window.typeFor("about_label").family
                                font.pixelSize: 15
                                font.bold: true
                            }

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                onEntered: memoryTab.hoveredSlotDetail = detailText
                                onExited: {
                                    if (memoryTab.hoveredSlotDetail === detailText) {
                                        memoryTab.hoveredSlotDetail = ""
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Bottom bar: subtle hovered slot locator/part info on left, Memory Details link on right.
            Item {
                id: memoryDetailsBar
                anchors.left: parent.left
                anchors.leftMargin: 36
                anchors.right: parent.right
                anchors.rightMargin: 36
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                height: 22

                Text {
                    anchors.left: parent.left
                    anchors.right: memoryDetailsLink.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: memoryTab.hoveredSlotDetail
                    color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#666666")
                    font.family: window.typeFor("about_value").family
                    font.pixelSize: 11
                }

                Row {
                    id: memoryDetailsLink
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    opacity: window.moreStartsProgram ? 1.0 : 0.45

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 9
                        anchors.verticalCenter: parent.verticalCenter
                        color: window.isDark ? "#8e8e93" : "#787878"

                        Text {
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -0.5
                            text: "→"
                            color: "#ffffff"
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: words.memory_details ?? "Memory Details…"
                        color: ThemeValues.color(looks.text_color ?? "#000000")
                        font.family: window.typeFor("about_button").family
                        font.pixelSize: 12
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: window.moreStartsProgram
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: launcher.run(wishes.more_command)
                    }
                }
            }
        }

        // Tab 4: Support & Tab 5: Service
        Item {
            visible: window.activeTab === 4 || window.activeTab === 5
            anchors.top: tabToolbar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: tabbedFooter.top

            Rectangle {
                anchors.centerIn: parent
                width: window.wantedWidth - 80
                height: 180
                radius: 8
                color: ThemeValues.color(looks.card_bg ?? "#14000000")
                border.width: 1
                border.color: ThemeValues.color(looks.separator_color ?? "#20000000")

                Column {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 8

                    Text {
                        text: window.activeTab === 4
                            ? (words.support_heading ?? "System & Software Support")
                            : (words.service_heading ?? "Hardware & System Service")
                        color: ThemeValues.color(looks.text_color ?? "#000000")
                        font.family: window.typeFor("about_label").family
                        font.pixelSize: 14
                        font.bold: true
                    }

                    Repeater {
                        model: window.activeTab === 4
                            ? [
                                { label: "Operating System:", value: window.factFor("os_name") + (window.factFor("os_version") !== "" ? " " + window.factFor("os_version") : "") },
                                { label: "Kernel:", value: window.factFor("kernel") },
                                { label: "Host Name:", value: window.factFor("host_name") },
                                { label: "Desktop:", value: "Mavernix" }
                              ]
                            : [
                                { label: "Model:", value: window.factFor("computer") },
                                { label: "Processor:", value: window.factFor("processor") },
                                { label: "Memory:", value: window.factFor("memory") },
                                { label: "Graphics:", value: window.factFor("graphics") }
                              ]

                        Row {
                            required property var modelData
                            visible: modelData.value !== ""
                            width: parent.width
                            spacing: 8

                            Text {
                                width: 130
                                text: modelData.label
                                color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#666666")
                                font.family: window.typeFor("about_label").family
                                font.pixelSize: 11
                                font.bold: true
                            }
                            Text {
                                width: parent.width - 138
                                elide: Text.ElideRight
                                text: modelData.value
                                color: ThemeValues.color(looks.text_color ?? "#000000")
                                font.family: window.typeFor("about_value").family
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }

        Text {
            id: tabbedFooter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: window.footerLines.join("  ·  ")
            color: ThemeValues.color(looks.footer_color ?? looks.text_color ?? "#666666")
            font.family: window.typeFor("about_footer").family
            font.pixelSize: window.typeFor("about_footer").size
        }

        Rectangle {
            anchors.fill: parent
            radius: tabbedRoot.cornerRadius
            color: "transparent"
            border.width: 1
            border.color: ThemeValues.color(
                window.active
                    ? (theme.window?.frame?.rim?.[0] ?? "#00000040")
                    : (theme.window?.frame?.rim_inactive?.[0] ?? "#00000028"))
        }
    }

    // --- Ventura-Sequoia vertical card layout -----------------------------------
    Rectangle {
        id: cardRoot
        visible: window.cardLayout
        anchors.fill: parent
        readonly property real cornerRadius: theme.window?.frame?.corner_radius ?? 12
        radius: cornerRadius
        color: ThemeValues.color(looks.background ?? "#f4f4f4")

        Item {
            id: cardTitleStrip
            width: parent.width
            height: 34

            MouseArea {
                anchors.fill: parent
                onPressed: window.startSystemMove()
            }

            Row {
                id: cardTrafficLights
                readonly property var btnLooks: theme.window?.buttons ?? ({})
                readonly property int btnW: btnLooks.size?.[0] ?? 14
                readonly property int btnH: btnLooks.size?.[1] ?? 14
                readonly property bool hoverTogether: btnLooks.hover_together ?? true
                property bool groupHovered: false
                x: (btnLooks.edge_inset ?? 8) + 4
                anchors.verticalCenter: parent.verticalCenter
                spacing: btnLooks.spacing ?? 4

                function buttonImage(kind, hovered, pressed, enabled) {
                    const spec = btnLooks[kind] ?? ({})
                    let entry = null
                    if (!enabled) {
                        entry = spec.disabled ?? spec.inactive ?? spec.normal
                    } else if (!window.active) {
                        entry = spec.inactive ?? spec.normal
                    } else if (pressed) {
                        entry = spec.pressed ?? spec.hover ?? spec.normal
                    } else if (hovered || (hoverTogether && groupHovered)) {
                        entry = spec.hover ?? spec.normal
                    } else {
                        entry = spec.normal
                    }
                    const rel = entry?.image ?? ""
                    return rel !== "" ? ("file://" + window.themeDirectory + "/" + rel) : ""
                }

                Item {
                    width: cardTrafficLights.btnW
                    height: cardTrafficLights.btnH
                    Image {
                        anchors.fill: parent
                        source: cardTrafficLights.buttonImage("close", cardCloseArea.containsMouse, cardCloseArea.pressed, true)
                    }
                    MouseArea {
                        id: cardCloseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: cardTrafficLights.groupHovered = true
                        onExited: cardTrafficLights.groupHovered = cardMinArea.containsMouse
                        onClicked: window.close()
                    }
                }
                Item {
                    width: cardTrafficLights.btnW
                    height: cardTrafficLights.btnH
                    Image {
                        anchors.fill: parent
                        source: cardTrafficLights.buttonImage("minimize", cardMinArea.containsMouse, cardMinArea.pressed, true)
                    }
                    MouseArea {
                        id: cardMinArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: cardTrafficLights.groupHovered = true
                        onExited: cardTrafficLights.groupHovered = cardCloseArea.containsMouse
                        onClicked: window.showMinimized()
                    }
                }
                Item {
                    width: cardTrafficLights.btnW
                    height: cardTrafficLights.btnH
                    Image {
                        anchors.fill: parent
                        source: cardTrafficLights.buttonImage("maximize", false, false, false)
                    }
                }
            }
        }

        Column {
            id: cardContentColumn
            anchors.top: cardTitleStrip.bottom
            anchors.topMargin: 10
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: window.cardSidePadding
            anchors.rightMargin: window.cardSidePadding
            spacing: 0

            // Centered 112x112 circular wallpaper emblem.
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 112
                height: 112

                Rectangle {
                    id: cardMask
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: width / 2
                    visible: false
                    layer.enabled: true
                }
                Shell.Fill {
                    id: cardWallpaper
                    anchors.fill: cardMask
                    visible: false
                    layer.enabled: true
                    themeDirectory: window.themeDirectory
                    fill: window.theme.desktop?.background ?? ({ color: "#2d6a4f" })
                }
                Image {
                    id: cardPicture
                    anchors.fill: cardMask
                    visible: false
                    layer.enabled: true
                    source: window.desktopPictureUrl
                    fillMode: Image.PreserveAspectCrop
                    sourceSize: Qt.size(224, 224)
                    asynchronous: true
                }
                MultiEffect {
                    anchors.fill: cardMask
                    source: cardPicture.status === Image.Ready ? cardPicture : cardWallpaper
                    maskEnabled: true
                    maskSource: cardMask
                }
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.width: 3
                    border.color: ThemeValues.color(looks.circle_border ?? "#ffffff40")
                }
            }

            Item { width: 1; height: 18 }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: window.factFor("host_name") || window.factFor("computer") || window.filled(wishes.heading ?? "{os_name}")
                color: ThemeValues.color(looks.text_color ?? "#000000")
                font.family: window.typeFor("about_heading").family
                font.pixelSize: 20
                font.bold: true
            }

            Item { width: 1; height: 3 }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: window.versionLines.length > 0 ? window.versionLines[window.versionIndex % window.versionLines.length] : ""
                color: ThemeValues.color(looks.version_color ?? "#808080")
                font.family: window.typeFor("about_version").family
                font.pixelSize: window.typeFor("about_version").size

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: window.versionIndex += 1
                }
            }

            Item { width: 1; height: 22 }

            // Centered two-column spec table.
            Column {
                id: cardRows
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property real maxAvailable: Math.max(0, window.wantedWidth - 2 * window.cardSidePadding)
                readonly property real shownValueWidth: Math.max(0, Math.min(window.cardValueWidth, maxAvailable - window.cardLabelWidth - window.cardRowGap))
                width: Math.min(maxAvailable, window.cardLabelWidth + window.cardRowGap + shownValueWidth)
                spacing: 6

                Repeater {
                    model: window.rows
                    Row {
                        required property var modelData
                        width: cardRows.width
                        spacing: window.cardRowGap

                        Text {
                            width: window.cardLabelWidth
                            horizontalAlignment: Text.AlignRight
                            text: modelData.label
                            color: ThemeValues.color(looks.text_color ?? "#000000")
                            font.family: window.typeFor("about_label").family
                            font.pixelSize: window.typeFor("about_label").size
                            font.bold: true
                        }
                        Text {
                            width: cardRows.shownValueWidth
                            horizontalAlignment: Text.AlignLeft
                            text: modelData.value
                            color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#606060")
                            font.family: window.typeFor("about_value").family
                            font.pixelSize: window.typeFor("about_value").size
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            Item { width: 1; height: 24 }

            Shell.PushButton {
                anchors.horizontalCenter: parent.horizontalCenter
                looks: window.looks
                fonts: window.fonts
                labelFont: window.typeFor("about_button")
                themeDirectory: window.themeDirectory
                text: words.more ?? "More Info…"
                width: Math.max(wantedWidth, looks.button_width ?? 116)
                enabled: window.moreStartsProgram || window.moreHasRows
                visible: enabled || window.keepsIdleButtons || window.showsMore
                onClicked: {
                    if (window.moreStartsProgram) {
                        launcher.run(wishes.more_command)
                    } else {
                        window.showsMore = true
                    }
                }
            }
        }

        Column {
            id: cardFooter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 14
            width: parent.width
            spacing: 2

            Repeater {
                model: window.footerLines
                Text {
                    required property string modelData
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData
                    color: ThemeValues.color(looks.footer_color ?? looks.text_color ?? "#707070")
                    font.family: window.typeFor("about_footer").family
                    font.pixelSize: window.typeFor("about_footer").size
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: cardRoot.cornerRadius
            color: "transparent"
            border.width: 1
            border.color: ThemeValues.color(
                window.active
                    ? (theme.window?.frame?.rim?.[0] ?? "#00000040")
                    : (theme.window?.frame?.rim_inactive?.[0] ?? "#00000028"))
        }
    }

    // --- Classic vertical layout (Mavericks / Sea Lion) -------------------------
    Item {
        visible: !window.tabbed && !window.cardLayout
        anchors.fill: parent

    // The picture, where the theme has one.
    Shell.Fill {
        visible: window.hasPicture
        width: (looks.picture_size ?? [128, 128])[0]
        height: (looks.picture_size ?? [128, 128])[1]
        x: Math.round((window.wantedWidth - width) / 2)
        y: looks.picture_top ?? 24
        themeDirectory: window.themeDirectory
        fill: window.hasPicture ? ({ image: looks.picture }) : ({})
    }

    // Without a picture, the config's heading in large type in its place.
    Text {
        visible: !window.hasPicture
        anchors.horizontalCenter: parent.horizontalCenter
        y: looks.heading_top ?? 28
        text: window.filled(wishes.heading ?? "{os_name}")
        color: ThemeValues.color(looks.text_color ?? "#000000")
        font.family: window.typeFor("about_heading").family
        font.pixelSize: window.typeFor("about_heading").size
        font.bold: window.typeFor("about_heading").bold ?? false
    }

    // The line about the system. A press shows the next of its lines.
    Text {
        id: version
        anchors.horizontalCenter: parent.horizontalCenter
        y: looks.version_top ?? 84
        text: window.versionLines.length > 0 ? window.versionLines[window.versionIndex % window.versionLines.length] : ""
        color: ThemeValues.color(looks.version_color ?? looks.text_color ?? "#000000")
        font.family: window.typeFor("about_version").family
        font.pixelSize: window.typeFor("about_version").size

        MouseArea {
            anchors.fill: parent
            onClicked: window.versionIndex += 1
        }
    }

    Shell.PushButton {
        id: updateButton
        looks: window.looks
        fonts: window.fonts
        labelFont: window.typeFor("about_button")
        themeDirectory: window.themeDirectory
        text: words.update ?? "Update…"
        width: Math.max(wantedWidth, looks.button_width ?? 0)
        x: Math.round((window.wantedWidth - width) / 2)
        y: looks.update_button_top ?? 112
        enabled: (wishes.update_command ?? []).length > 0
        visible: enabled || window.keepsIdleButtons
        onClicked: launcher.run(wishes.update_command)
    }

    // The rows: labels in one column with their ends in line, the facts
    // in a second column, and the two columns together in the window's
    // middle. A fact too long for the window is cut short with dots.
    Item {
        id: rowsBlock

        readonly property real gap: looks.row_gap ?? 6
        // The columns are as wide as their widest text.
        property real labelWidth: 0
        property real widestValue: 0
        readonly property real valueWidth:
            Math.min(widestValue, window.width - 2 * window.sideMargin - labelWidth - gap)

        x: Math.round((window.width - (labelWidth + gap + valueWidth)) / 2)
        y: window.rowsTop

        function measure() {
            let label = 0
            let value = 0
            for (let index = 0; index < rowTexts.count; index++) {
                const row = rowTexts.itemAt(index)
                if (row === null) {
                    continue
                }
                label = Math.max(label, Math.ceil(row.labelText.implicitWidth))
                value = Math.max(value, Math.ceil(row.valueText.implicitWidth))
            }
            labelWidth = label
            widestValue = value
        }

        Repeater {
            id: rowTexts
            model: window.rows
            onCountChanged: rowsBlock.measure()

            Item {
                required property var modelData
                required property int index
                readonly property alias labelText: label
                readonly property alias valueText: value

                y: index * window.rowPitch

                Text {
                    id: label
                    width: rowsBlock.labelWidth
                    horizontalAlignment: Text.AlignRight
                    text: modelData.label
                    color: ThemeValues.color(looks.text_color ?? "#000000")
                    font.family: window.typeFor("about_label").family
                    font.pixelSize: window.typeFor("about_label").size
                    font.bold: window.typeFor("about_label").bold ?? true
                    onImplicitWidthChanged: rowsBlock.measure()
                }
                Text {
                    id: value
                    x: rowsBlock.labelWidth + rowsBlock.gap
                    width: rowsBlock.valueWidth
                    elide: Text.ElideRight
                    text: modelData.value
                    color: label.color
                    font.family: window.typeFor("about_value").family
                    font.pixelSize: window.typeFor("about_value").size
                    onImplicitWidthChanged: rowsBlock.measure()
                }
            }
        }
    }

    Shell.PushButton {
        id: moreButton
        looks: window.looks
        fonts: window.fonts
        labelFont: window.typeFor("about_button")
        themeDirectory: window.themeDirectory
        text: words.more ?? "More…"
        width: Math.max(wantedWidth, looks.button_width ?? 0)
        x: Math.round((window.wantedWidth - width) / 2)
        y: window.rowsBottom + (looks.more_button_gap ?? 12)
        enabled: window.moreStartsProgram || window.moreHasRows
        // Once it has shown the further rows it stays, greyed: the window
        // should not lose a button under the pointer that pressed it.
        visible: enabled || window.keepsIdleButtons || window.showsMore
        onClicked: {
            if (window.moreStartsProgram) {
                launcher.run(wishes.more_command)
            } else {
                window.showsMore = true
            }
        }
    }

    // The closing lines.
    Column {
        id: footer
        y: (moreButton.visible ? moreButton.y + moreButton.height : window.rowsBottom) + (looks.footer_gap ?? 12)
        width: window.width

        Repeater {
            model: window.footerLines

            Text {
                required property string modelData
                width: footer.width
                height: window.footerPitch
                horizontalAlignment: Text.AlignHCenter
                text: modelData
                color: ThemeValues.color(looks.footer_color ?? looks.text_color ?? "#000000")
                font.family: window.typeFor("about_footer").family
                font.pixelSize: window.typeFor("about_footer").size
            }
        }
    }
    }
}
