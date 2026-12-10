// SPDX-License-Identifier: GPL-3.0-or-later
// A small pill: a filter that toggles, or a tag.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.AbstractButton {
    id: control

    property string iconName

    implicitHeight: 24
    implicitWidth: row.implicitWidth + 20
    hoverEnabled: true
    font.pixelSize: Theme.fontSm
    font.weight: Font.Medium

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 5
            Icon {
                visible: control.iconName !== ""
                anchors.verticalCenter: parent.verticalCenter
                name: control.iconName
                size: 13
                color: label.color
            }
            Text {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: control.text
                font: control.font
                color: control.checked ? Theme.selectedText : control.hovered ? Theme.text : Theme.textMuted
            }
        }
    }
    background: Rectangle {
        radius: height / 2
        color: control.checked ? Theme.selected : control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent"
        border.width: 1
        border.color: control.checked ? Theme.textFaint : Theme.border
        FocusRing { visible: control.visualFocus; radius: parent.radius + Theme.focusRing }
    }
}
