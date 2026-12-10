// SPDX-License-Identifier: GPL-3.0-or-later
// One Phosphor icon, by name: Icon { name: "book-open" }.
import QtQuick
import Lectern

Text {
    property string name
    property real size: 16
    property bool filled: false

    width: size
    height: size
    textFormat: Text.PlainText
    text: App.glyph(name)
    font.family: filled ? "Phosphor-Fill" : "Phosphor"
    font.pixelSize: size
    color: Theme.textMuted
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
}
