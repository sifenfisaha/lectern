// SPDX-License-Identifier: GPL-3.0-or-later
// A row of a list: an icon, a title, a second line, and a short note at the right.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.ItemDelegate {
    id: control

    property string iconName
    property color iconColor: Theme.textMuted
    property string title
    property string subtitle
    property string trailing
    property bool selected: false
    property int indent: 0

    implicitHeight: subtitle !== "" ? 46 : Theme.control
    implicitWidth: 240
    leftPadding: 10 + indent
    rightPadding: 10
    hoverEnabled: true

    contentItem: Item {
        Icon {
            id: glyph
            visible: control.iconName !== ""
            anchors.verticalCenter: parent.verticalCenter
            name: control.iconName
            size: 16
            color: control.iconColor
        }
        Column {
            anchors.left: glyph.visible ? glyph.right : parent.left
            anchors.leftMargin: glyph.visible ? 10 : 0
            anchors.right: note.left
            anchors.rightMargin: control.trailing !== "" ? 10 : 0
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: control.title
                color: control.selected ? Theme.selectedText : Theme.text
                font.pixelSize: Theme.fontMd
                font.weight: control.selected ? Font.Medium : Font.Normal
                elide: Text.ElideRight
            }
            Text {
                visible: control.subtitle !== ""
                width: parent.width
                textFormat: Text.PlainText
                text: control.subtitle
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                elide: Text.ElideRight
            }
        }
        Text {
            id: note
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: control.trailing
            color: Theme.textFaint
            font.pixelSize: Theme.fontSm
        }
    }
    background: Rectangle {
        radius: Theme.radius
        color: control.selected ? Theme.selected : control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent"
        FocusRing { visible: control.visualFocus }
    }
}
