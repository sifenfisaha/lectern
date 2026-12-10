// SPDX-License-Identifier: GPL-3.0-or-later
// A row of a Menu: an icon, a label and the shortcut that does the same thing.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.MenuItem {
    id: control

    property string iconName
    property string shortcut
    property bool danger: false
    /// For one choice of a set, such as the theme in use: true shows a check mark and false
    /// leaves its place empty. Unlike `checked`, a click does not flip it, so it always shows
    /// what it is bound to. Leave it unset for a row that is not a choice.
    property var mark: undefined
    readonly property color foreground: !enabled ? Theme.textFaint : danger ? Theme.danger : Theme.text

    // The icon, its gap, the label, the gap the label keeps to the shortcut column, and the shortcut.
    implicitWidth: leftPadding + 16 + 10 + label.implicitWidth + 12 + (shortcut !== "" ? 16 + keys.implicitWidth : 0) + rightPadding
    implicitHeight: Theme.control
    leftPadding: 12
    rightPadding: 14
    hoverEnabled: true
    font.pixelSize: Theme.fontMd

    contentItem: Item {
        Icon {
            id: glyph
            anchors.verticalCenter: parent.verticalCenter
            name: control.mark !== undefined ? (control.mark ? "check" : "")
                : control.checkable ? (control.checked ? "check" : "") : control.iconName
            size: 16
            color: control.danger ? Theme.danger : control.highlighted ? Theme.text : Theme.textMuted
        }
        Text {
            id: label
            anchors.left: glyph.right
            anchors.leftMargin: 10
            anchors.right: keys.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: control.text
            font: control.font
            color: control.foreground
            elide: Text.ElideRight
        }
        Text {
            id: keys
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: control.shortcut
            font.pixelSize: Theme.fontSm
            color: Theme.textFaint
        }
    }
    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: 0
            anchors.rightMargin: 0
            radius: Theme.radius
            color: control.highlighted && control.enabled ? (Theme.highContrast ? Theme.pressed : Theme.hover) : "transparent"
        }
    }
}
