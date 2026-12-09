// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T
import Lectern

T.Slider {
    id: control

    implicitWidth: 160
    implicitHeight: 20
    hoverEnabled: true

    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + Math.round((control.availableHeight - height) / 2)
        width: control.availableWidth
        height: 4
        radius: 2
        color: Theme.highContrast ? Theme.textFaint : Theme.borderStrong
        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: Theme.accent
        }
    }
    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + Math.round((control.availableHeight - height) / 2)
        width: 14
        height: 14
        radius: 7
        color: Theme.highContrast ? Theme.accent : "#ffffff"
        border.width: 1
        border.color: Theme.dark ? "#00000000" : Theme.borderStrong
        scale: control.pressed ? 1.15 : control.hovered ? 1.08 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast } }
        FocusRing { visible: control.visualFocus; radius: 9 }
    }
}
