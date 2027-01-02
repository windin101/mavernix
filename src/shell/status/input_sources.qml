// Status item: Keyboard input source indicator and switcher.

import QtQuick
import Quickshell
import ".."

StatusItem {
    id: item

    readonly property var rawLayouts: panel.choices?.value("keyboard", "layouts")
        ?? panel.settings.config.keyboard?.layouts
        ?? ["us"]
    readonly property var layouts: Array.isArray(rawLayouts) && rawLayouts.length > 0
        ? rawLayouts.map(v => String(v))
        : [String(rawLayouts || "us")]
    readonly property string activeLayout: layouts[0] ?? "us"

    shown: layouts.length > 0
    iconName: ""
    text: activeLayout.slice(0, 2).toUpperCase()

    menuItems: {
        const items = []
        for (let i = 0; i < layouts.length; i++) {
            const code = layouts[i]
            items.push({
                id: 10 + i,
                label: code.toUpperCase(),
                enabled: true,
                separator: false,
                checkable: true,
                checked: i === 0,
                shortcut: [],
                children: []
            })
        }
        items.push(
            { id: 0, label: "", enabled: false, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
            { id: 99, label: "Keyboard Settings…", enabled: true, separator: false, checkable: false, checked: false, shortcut: [], children: [] }
        )
        return items
    }

    onChosen: id => {
        if (id >= 10 && id < 10 + layouts.length) {
            const idx = id - 10
            if (idx > 0) {
                const picked = layouts[idx]
                const next = [picked].concat(layouts.filter((_, i) => i !== idx))
                panel.choices?.set("keyboard", "layouts", next)
                Quickshell.execDetached(["mavernix-reconfigure"])
            }
        } else if (id === 99) {
            Quickshell.execDetached(["mavernix-settings", "keyboard"])
        }
    }
}
