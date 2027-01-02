// Status item: modern macOS Control Center popover.

import QtQuick
import ".."

StatusItem {
    id: ccStatusItem

    pictureSource: Qt.resolvedUrl("control-center.svg")
    pictureHeight: statusLooks.icon_size ?? 16
    pictureTinted: true

    Component {
        id: ccPopoverComponent
        ControlCenterPopover {
            panel: ccStatusItem.panel
            confirmDialog: ccStatusItem.panel?.confirmDialog ?? null
        }
    }

    popover: ccPopoverComponent
}
