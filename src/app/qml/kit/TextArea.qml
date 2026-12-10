// SPDX-License-Identifier: GPL-3.0-or-later
// A text field of several lines. It grows with its text; put it in a Scroller to cap its height.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.TextArea {
    id: control

    property bool bare: false

    implicitWidth: 260
    implicitHeight: Math.max(64, contentHeight + topPadding + bottomPadding)
    padding: bare ? 0 : 10
    color: Theme.text
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    placeholderTextColor: Theme.textFaint
    font.pixelSize: Theme.fontMd
    wrapMode: TextEdit.Wrap
    selectByMouse: true

    Text {
        x: control.leftPadding
        y: control.topPadding
        width: control.width - control.leftPadding - control.rightPadding
        visible: control.length === 0 && control.preeditText === ""
        textFormat: Text.PlainText
        text: control.placeholderText
        color: control.placeholderTextColor
        font: control.font
        wrapMode: Text.Wrap
    }
    background: Rectangle {
        visible: !control.bare
        radius: Theme.radius
        color: Theme.sunken
        border.width: control.activeFocus ? Theme.focusRing : 1
        border.color: control.activeFocus ? Theme.accent : Theme.border
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
    }
}
