// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T
import Lectern

T.Switch {
    id: control

    implicitWidth: 34
    implicitHeight: 20
    hoverEnabled: true

    indicator: Rectangle {
        width: 34
        height: 20
        radius: 10
        color: control.checked ? Theme.primary : Theme.highContrast ? Theme.sunken : Theme.borderStrong
        border.width: Theme.highContrast ? 1 : 0
        border.color: Theme.border
        Behavior on color { ColorAnimation { duration: Theme.normal } }
        Rectangle {
            x: control.checked ? parent.width - width - 3 : 3
            anchors.verticalCenter: parent.verticalCenter
            width: 14
            height: 14
            radius: 7
            color: control.checked ? Theme.primaryText : Theme.highContrast ? Theme.text : "#ffffff"
            Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        }
        FocusRing { visible: control.visualFocus; radius: 12 }
    }
}
