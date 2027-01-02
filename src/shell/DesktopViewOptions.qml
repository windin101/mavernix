// Era-themed floating Desktop View Options inspector matching macOS Desktop View Options.
// Reads/writes live desktop_files.* preferences in UserChoices.

import QtQuick
import QtQuick.Controls
import Quickshell
import Quickshell.Wayland
import "ThemeValues.js" as ThemeValues

PanelWindow {
    id: win

    required property var settings
    required property var userChoices
    property bool open: false
    signal closeRequested()

    visible: open
    anchors { left: true; right: true; top: true; bottom: true }
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.namespace: "desktop-view-options"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: open ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None
    color: "transparent"

    mask: Region {
        item: card
    }

    // Theme tokens with clean fallbacks across all 22 eras.
    readonly property var voLooks: settings.theme?.finder?.view_options ?? ({})
    readonly property var menuLooks: settings.theme?.menu ?? ({})
    readonly property var controlsLooks: settings.theme?.controls ?? ({})
    readonly property var face: settings.theme?.fonts?.interface ?? ({ family: "Sans", size: 12 })

    readonly property color bgColor: ThemeValues.color(voLooks.background ?? menuLooks.background ?? "#f4f4f6")
    readonly property bool isDark: (0.299 * bgColor.r + 0.587 * bgColor.g + 0.114 * bgColor.b) < 0.5
    readonly property color borderColor: ThemeValues.color(voLooks.border ?? menuLooks.rim ?? (isDark ? "#ffffff28" : "#00000024"))
    readonly property color textPrimary: ThemeValues.color(menuLooks.text_color ?? (isDark ? "#f2f2f7" : "#1d1d1f"))
    readonly property color textMuted: ThemeValues.color(voLooks.section_text ?? (isDark ? "#a0a0a8" : "#6e6e73"))
    readonly property color dividerColor: isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.10)
    readonly property color accentColor: ThemeValues.resolveAccentColor(userChoices, settings, isDark)
    readonly property color fieldBg: isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(1, 1, 1, 0.90)
    readonly property color fieldBorder: isDark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.18)
    readonly property real cornerRadius: voLooks.corner_radius ?? 10

    // Live bound UserChoices values.
    readonly property bool useStacks: userChoices.value("desktop_files", "use_stacks") ?? false
    readonly property string stackBy: String(userChoices.value("desktop_files", "stack_by") ?? "kind").toLowerCase()
    readonly property string sortBy: String(userChoices.value("desktop_files", "sort_by") ?? "grid").toLowerCase()
    readonly property int iconSize: Math.round(userChoices.value("desktop_files", "icon_size") ?? (settings.theme?.desktop?.icons?.icon_size ?? 48))
    readonly property int gridSpacing: Math.round(userChoices.value("desktop_files", "grid_spacing") ?? 24)
    readonly property int textSize: Math.round(userChoices.value("desktop_files", "text_size") ?? (settings.theme?.fonts?.desktop_icon?.size ?? face.size))
    readonly property string labelPosition: String(userChoices.value("desktop_files", "label_position") ?? "bottom").toLowerCase()
    readonly property bool showItemInfo: userChoices.value("desktop_files", "show_item_info") === true
    readonly property bool showIconPreview: (userChoices.value("desktop_files", "show_icon_preview") ?? true) !== false

    readonly property var stackOptions: [
        { label: "None", value: "none" },
        { label: "Kind", value: "kind" },
        { label: "Date Modified", value: "modified" },
        { label: "Date Added", value: "added" },
        { label: "Date Created", value: "created" },
        { label: "Tags", value: "tags" }
    ]
    readonly property var sortOptions: [
        { label: "None", value: "none" },
        { label: "Snap to Grid", value: "grid" },
        { label: "Name", value: "name" },
        { label: "Kind", value: "kind" },
        { label: "Date Modified", value: "modified" },
        { label: "Date Added", value: "added" },
        { label: "Date Created", value: "created" },
        { label: "Size", value: "size" },
        { label: "Tags", value: "tags" }
    ]
    readonly property var textSizes: [10, 11, 12, 13, 14, 15, 16]

    function currentStackValue() {
        return useStacks ? (stackBy || "kind") : "none"
    }

    function indexFor(list, value) {
        const idx = list.findIndex(o => o.value === value)
        return idx >= 0 ? idx : 0
    }

    // Draggable position (defaults near top-right like macOS Desktop View Options).
    property real cardX: -1
    property real cardY: 64
    onOpenChanged: {
        if (open && (cardX < 0 || cardX > width - 100)) {
            cardX = Math.max(20, width - card.width - 28)
            cardY = Math.max(40, (settings.theme?.panel?.height ?? 28) + 28)
        }
    }

    Item {
        id: keyCatcher
        anchors.fill: parent
        focus: win.open
        Keys.onEscapePressed: win.closeRequested()
    }

    component StyledCombo: ComboBox {
        id: cb
        implicitHeight: 24
        font.family: win.face.family
        font.pixelSize: 12
        background: Rectangle {
            radius: 5
            color: win.fieldBg
            border.width: 1
            border.color: win.fieldBorder
        }
        contentItem: Text {
            leftPadding: 8
            rightPadding: 20
            text: cb.displayText
            font: cb.font
            color: win.textPrimary
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        indicator: Text {
            x: cb.width - width - 6
            y: (cb.height - height) / 2
            text: "▾"
            font.pixelSize: 10
            color: win.textMuted
        }
        popup: Popup {
            y: cb.height + 2
            width: cb.width
            implicitHeight: Math.min(240, contentItem.implicitHeight + 6)
            padding: 3
            contentItem: ListView {
                clip: true
                implicitHeight: contentHeight
                model: cb.popup.visible ? cb.delegateModel : null
                currentIndex: cb.highlightedIndex
            }
            background: Rectangle {
                radius: 6
                color: win.isDark ? "#2c2c30" : "#ffffff"
                border.width: 1
                border.color: win.borderColor
            }
        }
        delegate: ItemDelegate {
            width: cb.width - 6
            height: 22
            highlighted: cb.highlightedIndex === index
            contentItem: Text {
                text: cb.textRole ? modelData[cb.textRole] : modelData
                font.family: win.face.family
                font.pixelSize: 12
                color: highlighted ? "#ffffff" : win.textPrimary
                verticalAlignment: Text.AlignVCenter
                leftPadding: 6
            }
            background: Rectangle {
                radius: 4
                color: highlighted ? win.accentColor : "transparent"
            }
        }
    }

    component GridGlyph: Grid {
        id: glyphRoot
        property int count: 2
        property real cellSize: 4
        columns: count
        spacing: count === 2 ? 2 : 1.5
        Repeater {
            model: glyphRoot.count * glyphRoot.count
            Rectangle {
                width: glyphRoot.cellSize
                height: glyphRoot.cellSize
                radius: 1
                color: "transparent"
                border.width: 1
                border.color: win.textMuted
            }
        }
    }

    component StyledCheck: CheckBox {
        id: chk
        font.family: win.face.family
        font.pixelSize: 12
        indicator: Rectangle {
            implicitWidth: 15
            implicitHeight: 15
            x: 0
            y: (chk.height - height) / 2
            radius: 3.5
            color: chk.checked ? win.accentColor : win.fieldBg
            border.width: 1
            border.color: chk.checked ? win.accentColor : win.fieldBorder
            Text {
                anchors.centerIn: parent
                visible: chk.checked
                text: "✓"
                color: "#ffffff"
                font.pixelSize: 10
                font.bold: true
            }
        }
        contentItem: Text {
            text: chk.text
            font: chk.font
            color: win.textPrimary
            verticalAlignment: Text.AlignVCenter
            leftPadding: chk.indicator.width + 7
        }
    }

    component StyledSlider: Slider {
        id: sl
        implicitHeight: 20
        background: Rectangle {
            x: sl.leftPadding
            y: sl.topPadding + sl.availableHeight / 2 - height / 2
            implicitWidth: 160
            implicitHeight: 4
            width: sl.availableWidth
            height: 4
            radius: 2
            color: win.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.16)

            Rectangle {
                width: sl.visualPosition * parent.width
                height: parent.height
                radius: 2
                color: win.accentColor
            }
        }
        handle: Rectangle {
            x: sl.leftPadding + sl.visualPosition * (sl.availableWidth - width)
            y: sl.topPadding + sl.availableHeight / 2 - height / 2
            implicitWidth: 14
            implicitHeight: 14
            width: 14
            height: 14
            radius: 7
            color: sl.pressed ? Qt.darker("#ffffff", 1.08) : "#ffffff"
            border.width: 1
            border.color: win.isDark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(0, 0, 0, 0.22)
        }
    }

    Rectangle {
        id: card
        x: Math.max(8, Math.min(win.cardX, win.width - width - 8))
        y: Math.max(8, Math.min(win.cardY, win.height - height - 8))
        width: 288
        height: titleBar.height + 10 + contentCol.implicitHeight + 16
        radius: win.cornerRadius
        color: Qt.rgba(win.bgColor.r, win.bgColor.g, win.bgColor.b, win.isDark ? 0.94 : 0.96)
        border.width: 1
        border.color: win.borderColor

        // Draggable title bar.
        Item {
            id: titleBar
            width: parent.width
            height: 30

            MouseArea {
                anchors.fill: parent
                property real startX: 0
                property real startY: 0
                property real origX: 0
                property real origY: 0
                onPressed: mouse => {
                    startX = mouse.x + card.x
                    startY = mouse.y + card.y
                    origX = card.x
                    origY = card.y
                }
                onPositionChanged: mouse => {
                    if (pressed) {
                        win.cardX = origX + (mouse.x + card.x - startX)
                        win.cardY = origY + (mouse.y + card.y - startY)
                    }
                }
            }

            Rectangle {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 12
                height: 12
                radius: 6
                color: closeMouse.containsMouse ? "#ff5f57" : (win.isDark ? "#5a5a5e" : "#d0d0d4")
                border.width: 0.5
                border.color: Qt.rgba(0, 0, 0, 0.25)
                Text {
                    anchors.centerIn: parent
                    visible: closeMouse.containsMouse
                    text: "×"
                    font.pixelSize: 9
                    color: "#4a0000"
                }
                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: win.closeRequested()
                }
            }

            Text {
                anchors.centerIn: parent
                text: "Desktop"
                font.family: win.face.family
                font.pixelSize: 12
                font.bold: true
                color: win.textPrimary
            }

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: win.dividerColor
            }
        }

        Column {
            id: contentCol
            x: 16
            y: titleBar.height + 10
            width: parent.width - 32
            spacing: 11

            // Stack By & Sort By
            Row {
                width: parent.width
                spacing: 8
                Text {
                    width: 66
                    height: 24
                    text: "Stack By:"
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    font.family: win.face.family
                    font.pixelSize: 12
                    color: win.textPrimary
                }
                StyledCombo {
                    width: parent.width - 74
                    model: win.stackOptions
                    textRole: "label"
                    currentIndex: win.indexFor(win.stackOptions, win.currentStackValue())
                    onActivated: idx => {
                        const val = win.stackOptions[idx].value
                        if (val === "none") {
                            win.userChoices.set("desktop_files", "use_stacks", false)
                        } else {
                            win.userChoices.set("desktop_files", "stack_by", val)
                            win.userChoices.set("desktop_files", "use_stacks", true)
                        }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 8
                Text {
                    width: 66
                    height: 24
                    text: "Sort By:"
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    font.family: win.face.family
                    font.pixelSize: 12
                    color: win.textPrimary
                }
                StyledCombo {
                    width: parent.width - 74
                    model: win.sortOptions
                    textRole: "label"
                    currentIndex: win.indexFor(win.sortOptions, win.sortBy)
                    onActivated: idx => {
                        const val = win.sortOptions[idx].value
                        win.userChoices.set("desktop_files", "sort_by", val)
                        if (val !== "none" && val !== "grid") {
                            win.userChoices.set("desktop_files", "order", val)
                        }
                    }
                }
            }

            Rectangle { width: parent.width; height: 1; color: win.dividerColor }

            // Icon size
            Column {
                width: parent.width
                spacing: 4
                Text {
                    text: "Icon size:  " + win.iconSize + "×" + win.iconSize
                    font.family: win.face.family
                    font.pixelSize: 12
                    color: win.textPrimary
                }
                Row {
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 11
                        height: 14
                        radius: 2
                        color: "transparent"
                        border.width: 1
                        border.color: win.textMuted
                    }
                    StyledSlider {
                        id: iconSlider
                        width: parent.width - 36
                        from: 32
                        to: 128
                        stepSize: 4
                        value: win.iconSize
                        onMoved: win.userChoices.set("desktop_files", "icon_size", Math.round(value))
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16
                        height: 20
                        radius: 2.5
                        color: "transparent"
                        border.width: 1.2
                        border.color: win.textMuted
                    }
                }
            }

            // Grid spacing
            Column {
                width: parent.width
                spacing: 4
                Text {
                    text: "Grid spacing:  " + win.gridSpacing + " px"
                    font.family: win.face.family
                    font.pixelSize: 12
                    color: win.textPrimary
                }
                Row {
                    width: parent.width
                    spacing: 8
                    GridGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        count: 2
                        cellSize: 4.5
                    }
                    StyledSlider {
                        id: gridSlider
                        width: parent.width - 38
                        from: 8
                        to: 80
                        stepSize: 4
                        value: win.gridSpacing
                        onMoved: win.userChoices.set("desktop_files", "grid_spacing", Math.round(value))
                    }
                    GridGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        count: 3
                        cellSize: 4
                    }
                }
            }

            Rectangle { width: parent.width; height: 1; color: win.dividerColor }

            // Text size
            Row {
                width: parent.width
                spacing: 8
                Text {
                    width: 66
                    height: 24
                    text: "Text size:"
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    font.family: win.face.family
                    font.pixelSize: 12
                    color: win.textPrimary
                }
                StyledCombo {
                    width: 72
                    model: win.textSizes
                    currentIndex: Math.max(0, win.textSizes.indexOf(win.textSize))
                    onActivated: idx => win.userChoices.set("desktop_files", "text_size", win.textSizes[idx])
                }
            }

            // Label position: Bottom / Right
            Column {
                width: parent.width
                spacing: 4
                Text {
                    text: "Label position:"
                    font.family: win.face.family
                    font.pixelSize: 12
                    color: win.textPrimary
                }
                Row {
                    spacing: 18
                    Repeater {
                        model: [{ label: "Bottom", value: "bottom" }, { label: "Right", value: "right" }]
                        Item {
                            required property var modelData
                            readonly property bool chosen: win.labelPosition === modelData.value
                            width: radioLbl.implicitWidth + 22
                            height: 20

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 14
                                height: 14
                                radius: 7
                                color: chosen ? win.accentColor : win.fieldBg
                                border.width: 1
                                border.color: chosen ? win.accentColor : win.fieldBorder
                                Rectangle {
                                    anchors.centerIn: parent
                                    visible: chosen
                                    width: 5
                                    height: 5
                                    radius: 2.5
                                    color: "#ffffff"
                                }
                            }
                            Text {
                                id: radioLbl
                                x: 20
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.label
                                font.family: win.face.family
                                font.pixelSize: 12
                                color: win.textPrimary
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: win.userChoices.set("desktop_files", "label_position", modelData.value)
                            }
                        }
                    }
                }
            }

            Rectangle { width: parent.width; height: 1; color: win.dividerColor }

            StyledCheck {
                text: "Show item info"
                checked: win.showItemInfo
                onToggled: win.userChoices.set("desktop_files", "show_item_info", checked)
            }
            StyledCheck {
                text: "Show icon preview"
                checked: win.showIconPreview
                onToggled: win.userChoices.set("desktop_files", "show_icon_preview", checked)
            }

            Rectangle { width: parent.width; height: 1; color: win.dividerColor }

            Rectangle {
                width: parent.width
                height: 26
                radius: 6
                color: resetMouse.containsMouse ? (win.isDark ? "#ffffff22" : "#00000014") : win.fieldBg
                border.width: 1
                border.color: win.fieldBorder
                Text {
                    anchors.centerIn: parent
                    text: "Use Theme Defaults"
                    font.family: win.face.family
                    font.pixelSize: 12
                    color: win.textPrimary
                }
                MouseArea {
                    id: resetMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        win.userChoices.set("desktop_files", "icon_size", undefined)
                        win.userChoices.set("desktop_files", "grid_spacing", undefined)
                        win.userChoices.set("desktop_files", "text_size", undefined)
                        win.userChoices.set("desktop_files", "label_position", "bottom")
                        win.userChoices.set("desktop_files", "show_item_info", false)
                        win.userChoices.set("desktop_files", "show_icon_preview", true)
                        win.userChoices.set("desktop_files", "sort_by", "grid")
                    }
                }
            }
        }
    }
}
