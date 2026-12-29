// Status item: modern macOS Control Center popover.

import QtQuick
import ".."

StatusItem {
    id: item

    pictureSource: Qt.resolvedUrl("control-center.svg")
    pictureHeight: statusLooks.icon_size ?? 16
    pictureTinted: true

    popover: Component {
        ControlCenterPopover {
            panel: item.panel
        }
    }
}
