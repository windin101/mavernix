// Status item: Focus / Do Not Disturb mode picker.

import QtQuick
import Quickshell
import ".."

StatusItem {
    id: item

    readonly property string focusMode: panel.choices?.value("notifications", "focus_mode") ?? ""
    readonly property bool dndActive: panel.shell?.doNotDisturbActive ?? false

    iconName: dndActive ? "weather-clear-night" : "notifications-disabled"
    opacity: dndActive ? 1.0 : 0.72

    readonly property var profiles: [
        { id: "dnd", label: "Do Not Disturb" },
        { id: "work", label: "Work" },
        { id: "personal", label: "Personal" },
        { id: "sleep", label: "Sleep" }
    ]

    function row(id, label, enabled, checked) {
        return {
            id: id,
            label: label,
            enabled: enabled,
            separator: false,
            checkable: checked !== undefined,
            checked: checked ?? false,
            shortcut: [],
            children: []
        }
    }

    menuItems: {
        const activeId = focusMode !== "" ? focusMode : (dndActive ? "dnd" : "")
        const items = [
            row(1, "Focus Off", true, !dndActive),
            { id: 0, label: "", enabled: false, separator: true, checkable: false, checked: false, shortcut: [], children: [] }
        ]
        for (let i = 0; i < profiles.length; i++) {
            const p = profiles[i]
            items.push(row(10 + i, p.label, true, activeId === p.id))
        }
        items.push(
            { id: 0, label: "", enabled: false, separator: true, checkable: false, checked: false, shortcut: [], children: [] },
            row(99, "Focus Settings…", true)
        )
        return items
    }

    onChosen: id => {
        if (id === 1) {
            panel.choices?.set("notifications", "focus_mode", "")
            panel.choices?.set("notifications", "do_not_disturb", false)
        } else if (id >= 10 && id < 10 + profiles.length) {
            const chosen = profiles[id - 10].id
            panel.choices?.set("notifications", "focus_mode", chosen)
            panel.choices?.set("notifications", "do_not_disturb", true)
        } else if (id === 99) {
            Quickshell.execDetached(["mavernix-settings", "notifications"])
        }
    }
}
