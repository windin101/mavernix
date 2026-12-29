// Status item: opens and closes the list of past notifications.
// Option/Alt-click toggles Do Not Disturb.

import QtQuick
import ".."

StatusItem {
    iconName: "preferences-system-notifications"
    opacity: (panel.shell?.doNotDisturbActive ?? false) ? 0.45 : 1.0
    onActivated: panel.shell.run("notification_list")
    onAltActivated: panel.shell.toggleDoNotDisturb()
}
