// SPDX-License-Identifier: GPL-3.0-or-later
// A thin bar filled to `value` (0 to 1).
import QtQuick
import Lectern

Rectangle {
    id: control

    property real value: 0
    property color fillColor: Theme.accent

    implicitWidth: 120
    implicitHeight: 4
    radius: height / 2
    color: Theme.highContrast ? Theme.textFaint : Theme.border

    Rectangle {
        width: Math.round(Math.max(0, Math.min(1, control.value)) * parent.width)
        height: parent.height
        radius: parent.radius
        color: control.fillColor
        Behavior on width { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }
}
