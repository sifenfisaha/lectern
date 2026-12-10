// SPDX-License-Identifier: GPL-3.0-or-later
// A one-line text field.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.TextField {
    id: control

    /// Draws the field without its own box, for use inside a larger field.
    property bool bare: false
    property bool invalid: false

    implicitWidth: 220
    implicitHeight: Theme.control
    leftPadding: bare ? 0 : 10
    rightPadding: bare ? 0 : 10
    verticalAlignment: TextInput.AlignVCenter
    color: Theme.text
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    placeholderTextColor: Theme.textFaint
    font.pixelSize: Theme.fontMd
    selectByMouse: true

    Text {
        x: control.leftPadding
        width: control.width - control.leftPadding - control.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        visible: control.length === 0 && control.preeditText === ""
        textFormat: Text.PlainText
        text: control.placeholderText
        color: control.placeholderTextColor
        font: control.font
        elide: Text.ElideRight
    }
    background: Rectangle {
        visible: !control.bare
        radius: Theme.radius
        color: Theme.sunken
        border.width: control.activeFocus ? Theme.focusRing : 1
        border.color: control.invalid ? Theme.danger : control.activeFocus ? Theme.accent : Theme.border
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
    }
}
