// SPDX-License-Identifier: GPL-3.0-or-later
// A key or key combination, drawn as a key cap: Kbd { text: "Ctrl+K" }.
import QtQuick
import Lectern

Rectangle {
    property alias text: label.text

    implicitWidth: label.implicitWidth + 10
    implicitHeight: 20
    radius: Theme.radiusSm
    color: Theme.sunken
    border.width: 1
    border.color: Theme.border

    Text {
        id: label
        textFormat: Text.PlainText
        anchors.centerIn: parent
        color: Theme.textMuted
        font.pixelSize: Theme.fontXs
        font.weight: Font.Medium
    }
}
