// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T
import Lectern

T.CheckBox {
    id: control

    implicitHeight: 22
    implicitWidth: 18 + (text !== "" ? 8 + label.implicitWidth : 0)
    hoverEnabled: true
    font.pixelSize: Theme.fontMd

    indicator: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 18
        height: 18
        radius: Theme.radiusSm
        color: control.checked ? Theme.primary : Theme.sunken
        border.width: control.checked ? 0 : 1
        border.color: control.hovered ? Theme.textFaint : Theme.borderStrong
        Icon {
            anchors.centerIn: parent
            visible: control.checked
            name: "check-fat"
            filled: true
            size: 11
            color: Theme.primaryText
        }
        FocusRing { visible: control.visualFocus }
    }
    contentItem: Text {
        id: label
        leftPadding: 26
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        text: control.text
        font: control.font
        color: control.enabled ? Theme.text : Theme.textFaint
    }
}
