// macOS-style Help menu popover with live fuzzy search across every menu
// item of the active application.

import QtQuick
import "ThemeValues.js" as ThemeValues

Item {
    id: root

    required property var panel
    required property var applicationMenus
    property var helpItems: []
    property var syntheticActionHandler: null

    readonly property var looks: panel.settings.theme.menu
    readonly property var controlsLooks: panel.settings.theme.controls ?? ({})
    readonly property var searchLooks: panel.settings.theme.help_search ?? ({})
    readonly property bool isDarkMenu: {
        if (controlsLooks.dark === true) return true
        const bg = ThemeValues.color(looks.background ?? "#f4f4f6")
        return (0.299 * bg.r + 0.587 * bg.g + 0.114 * bg.b) < 0.5
    }
    readonly property color searchBg: ThemeValues.color(searchLooks.background ?? (isDarkMenu ? "#323236" : "#ffffff"))
    readonly property color searchBorder: ThemeValues.color(searchLooks.border_color ?? (looks.separator_color ?? (isDarkMenu ? "#48484e" : "#c8c8cd")))
    readonly property color searchFocusBorder: ThemeValues.color(searchLooks.focus_border_color ?? (controlsLooks.highlight_color ?? "#007aff"))
    readonly property color searchText: ThemeValues.color(searchLooks.text_color ?? (looks.text_color ?? (isDarkMenu ? "#f2f2f7" : "#1d1d1f")))
    readonly property color searchPlaceholder: ThemeValues.color(searchLooks.placeholder_color ?? (looks.disabled_text_color ?? (isDarkMenu ? "#8e8e93" : "#808080")))
    readonly property real searchRadius: searchLooks.radius ?? 4
    readonly property var menuFont: panel.settings.theme.fonts.menu
    readonly property real rowHeight: looks.item_height ?? 22
    readonly property real pad: looks.padding ?? 4
    readonly property real headerHeight: 30
    readonly property int maxVisibleHeight: 380

    property int selectedIndex: 0

    function shortcutText(keys) {
        let text = ""
        const symbols = root.looks.key_symbols ?? ({})
        for (const key of (keys ?? [])) {
            text += symbols[key] ?? key
        }
        return text
    }

    function collectLeaves(menus, trail, out) {
        for (const item of (menus ?? [])) {
            if (item === null || item === undefined || item.separator) {
                continue
            }
            const label = (item.label ?? "").trim()
            const hasChildren = (item.children?.length ?? 0) > 0
            if (hasChildren) {
                const nextTrail = label !== "" ? trail.concat([label]) : trail
                collectLeaves(item.children, nextTrail, out)
            } else if (item.enabled && !(item.hasSubmenu ?? false) && label !== "") {
                out.push({
                    id: item.id,
                    label: label,
                    path: trail.join(" ▸ "),
                    shortcut: item.shortcut ?? []
                })
            }
        }
    }

    readonly property var allLeaves: {
        const out = []
        collectLeaves(root.applicationMenus, [], out)
        return out
    }

    readonly property string query: searchInput.text.trim().toLowerCase()

    readonly property var filteredMatches: {
        if (query === "") {
            return []
        }
        const matches = allLeaves.filter(entry =>
            entry.label.toLowerCase().includes(query) || entry.path.toLowerCase().includes(query))
        matches.sort((a, b) => {
            const aStarts = a.label.toLowerCase().startsWith(query)
            const bStarts = b.label.toLowerCase().startsWith(query)
            if (aStarts !== bStarts) {
                return aStarts ? -1 : 1
            }
            return a.label.localeCompare(b.label)
        })
        return matches.slice(0, 12)
    }

    readonly property var fallbackHelpRows: {
        const out = []
        for (const item of (root.helpItems ?? [])) {
            if (item === null || item === undefined || item.separator) {
                continue
            }
            const label = (item.label ?? "").trim()
            if (item.enabled && !(item.hasSubmenu ?? false) && (item.children?.length ?? 0) === 0 && label !== "") {
                out.push({
                    id: item.id,
                    label: label,
                    path: "",
                    shortcut: item.shortcut ?? []
                })
            }
        }
        return out
    }

    readonly property var displayRows: query !== "" ? filteredMatches : fallbackHelpRows

    readonly property real listContentHeight: displayRows.length > 0
        ? displayRows.length * (query !== "" ? Math.max(rowHeight, 32) : rowHeight) + 2 * pad
        : rowHeight + 2 * pad

    implicitWidth: 300
    implicitHeight: Math.min(maxVisibleHeight, headerHeight + 1 + listContentHeight)

    function activateRow(row) {
        if (row === undefined || row === null) {
            return
        }
        const id = row.id
        panel.closeMenu()
        if (id <= 0 && root.syntheticActionHandler !== null) {
            if (root.syntheticActionHandler(id)) {
                return
            }
        }
        panel.applicationMenu?.activate(id)
    }

    function resetAndFocus() {
        searchInput.text = ""
        selectedIndex = 0
        Qt.callLater(() => searchInput.forceActiveFocus())
    }

    Component.onCompleted: resetAndFocus()
    onVisibleChanged: {
        if (visible) {
            resetAndFocus()
        }
    }
    Connections {
        target: root.panel
        function onOpenTitleChanged() {
            if (root.panel.openTitle !== null && root.visible) {
                root.resetAndFocus()
            }
        }
    }

    // Search header.
    Item {
        id: header
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        height: root.headerHeight

        Text {
            id: searchLabel
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: "Search"
            color: ThemeValues.color(root.looks.text_color)
            font.family: root.menuFont.family
            font.pixelSize: root.menuFont.size
        }

        Rectangle {
            anchors {
                left: searchLabel.right
                leftMargin: 8
                right: parent.right
                rightMargin: 8
                verticalCenter: parent.verticalCenter
            }
            height: 20
            radius: root.searchRadius
            color: root.searchBg
            border.width: 1
            border.color: searchInput.activeFocus ? root.searchFocusBorder : root.searchBorder

            Text {
                anchors {
                    fill: parent
                    leftMargin: 6
                    rightMargin: 6
                }
                verticalAlignment: Text.AlignVCenter
                text: "Search menus…"
                visible: searchInput.text === ""
                color: root.searchPlaceholder
                font.family: root.menuFont.family
                font.pixelSize: Math.max(10, root.menuFont.size - 1)
                elide: Text.ElideRight
            }

            TextInput {
                id: searchInput
                anchors {
                    fill: parent
                    leftMargin: 6
                    rightMargin: 6
                }
                verticalAlignment: Text.AlignVCenter
                clip: true
                selectByMouse: true
                color: root.searchText
                selectionColor: root.searchFocusBorder
                selectedTextColor: "#ffffff"
                font.family: root.menuFont.family
                font.pixelSize: Math.max(10, root.menuFont.size - 1)

                onTextChanged: root.selectedIndex = 0
                Keys.onEscapePressed: event => {
                    root.panel.closeMenu()
                    event.accepted = true
                }
                Keys.onDownPressed: event => {
                    if (root.displayRows.length > 0) {
                        root.selectedIndex = (root.selectedIndex + 1) % root.displayRows.length
                    }
                    event.accepted = true
                }
                Keys.onUpPressed: event => {
                    if (root.displayRows.length > 0) {
                        root.selectedIndex = (root.selectedIndex - 1 + root.displayRows.length) % root.displayRows.length
                    }
                    event.accepted = true
                }
                Keys.onReturnPressed: event => {
                    root.activateRow(root.displayRows[root.selectedIndex])
                    event.accepted = true
                }
                Keys.onEnterPressed: event => {
                    root.activateRow(root.displayRows[root.selectedIndex])
                    event.accepted = true
                }
                Keys.onLeftPressed: event => {
                    if (searchInput.text === "") {
                        root.panel.openNeighbour(-1)
                        event.accepted = true
                    }
                }
                Keys.onRightPressed: event => {
                    if (searchInput.text === "") {
                        root.panel.openNeighbour(1)
                        event.accepted = true
                    }
                }
            }
        }
    }

    Rectangle {
        id: divider
        anchors {
            top: header.bottom
            left: parent.left
            right: parent.right
        }
        height: 1
        color: ThemeValues.color(root.looks.separator_color)
    }

    Flickable {
        anchors {
            top: divider.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        contentHeight: resultsCol.height + 2 * root.pad
        clip: true

        Column {
            id: resultsCol
            y: root.pad
            width: parent.width

            Text {
                visible: root.displayRows.length === 0
                width: parent.width
                height: root.rowHeight
                leftPadding: 12
                verticalAlignment: Text.AlignVCenter
                text: root.query !== "" ? "No matching menu items" : "Type to search menu commands…"
                color: ThemeValues.color(root.looks.disabled_text_color)
                font.family: root.menuFont.family
                font.pixelSize: Math.max(10, root.menuFont.size - 1)
                elide: Text.ElideRight
            }

            Repeater {
                model: root.displayRows

                Item {
                    id: rowItem
                    required property int index
                    required property var modelData
                    readonly property bool selected: root.selectedIndex === index
                    readonly property bool showPath: root.query !== "" && modelData.path !== ""
                    readonly property color textColor: ThemeValues.color(
                        selected ? root.looks.highlight_text_color : root.looks.text_color)

                    width: resultsCol.width
                    height: showPath ? Math.max(root.rowHeight, 32) : root.rowHeight

                    Fill {
                        anchors.fill: parent
                        visible: rowItem.selected
                        fill: root.looks.highlight
                        themeDirectory: root.panel.themeDirectory
                    }

                    Text {
                        id: rowTitle
                        x: 12
                        y: rowItem.showPath ? 3 : (parent.height - implicitHeight) / 2
                        width: parent.width - 24 - (shortcutLbl.implicitWidth > 0 ? shortcutLbl.implicitWidth + 10 : 0)
                        text: rowItem.modelData.label
                        color: rowItem.textColor
                        font.family: root.menuFont.family
                        font.pixelSize: root.menuFont.size
                        elide: Text.ElideRight
                    }

                    Text {
                        visible: rowItem.showPath
                        x: 12
                        y: rowTitle.y + rowTitle.implicitHeight - 1
                        width: rowTitle.width
                        text: rowItem.modelData.path
                        color: rowItem.selected
                            ? ThemeValues.color(root.looks.highlight_text_color)
                            : ThemeValues.color(root.looks.disabled_text_color)
                        font.family: root.menuFont.family
                        font.pixelSize: Math.max(9, root.menuFont.size - 3)
                        elide: Text.ElideRight
                        opacity: rowItem.selected ? 0.85 : 1.0
                    }

                    Text {
                        id: shortcutLbl
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.shortcutText(rowItem.modelData.shortcut)
                        color: rowItem.textColor
                        font.family: root.menuFont.family
                        font.pixelSize: root.menuFont.size
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: root.selectedIndex = rowItem.index
                        onClicked: root.activateRow(rowItem.modelData)
                    }
                }
            }
        }
    }
}
