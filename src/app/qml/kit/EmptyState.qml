// SPDX-License-Identifier: GPL-3.0-or-later
// What a screen shows when it has nothing yet: what belongs here and how to get it.
import QtQuick
import Lectern

Column {
    id: control

    property string iconName
    property string title
    property string text
    property string actionText
    property string actionIcon
    signal action()

    spacing: 10
    width: 360

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 56
        height: 56
        radius: 28
        color: Theme.accentSoft
        Icon {
            anchors.centerIn: parent
            name: control.iconName
            size: 26
            color: Theme.accent
        }
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: control.title
        color: Theme.text
        font.pixelSize: Theme.fontLg
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        visible: control.text !== ""
        textFormat: Text.PlainText
        text: control.text
        color: Theme.textMuted
        font.pixelSize: Theme.fontMd
        lineHeight: 1.3
        wrapMode: Text.Wrap
    }
    Item {
        width: 1
        height: 2
        visible: control.actionText !== ""
    }
    Button {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: control.actionText !== ""
        kind: "primary"
        text: control.actionText
        iconName: control.actionIcon
        onClicked: control.action()
    }
}
