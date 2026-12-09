// SPDX-License-Identifier: GPL-3.0-or-later
// A thin scroll bar that shows while its view moves or the pointer is over it.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.ScrollBar {
    id: control

    implicitWidth: 12
    implicitHeight: 12
    padding: 3
    minimumSize: 0.06
    hoverEnabled: true
    visible: size < 1.0 && policy !== T.ScrollBar.AlwaysOff

    contentItem: Rectangle {
        implicitWidth: 6
        implicitHeight: 6
        radius: 3
        color: Theme.highContrast ? Theme.text : Theme.textFaint
        opacity: control.pressed ? 0.95 : control.hovered ? 0.8 : control.active ? 0.55 : 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }
}
