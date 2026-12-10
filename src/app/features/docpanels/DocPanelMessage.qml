// SPDX-License-Identifier: GPL-3.0-or-later
// What a sidebar panel shows across its whole area: what it is doing, or what belongs here and
// how to get it. Matches the messages of the sidebar's own panels.
import QtQuick
import Lectern

Column {
    id: message

    property string iconName
    property string title
    property string text
    property bool busy: false
    property string actionText
    property string actionIcon
    property string actionName
    signal action()

    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 48 : 240, 280)
    spacing: 8

    Spinner {
        visible: message.busy
        anchors.horizontalCenter: parent.horizontalCenter
        size: 22
    }
    Icon {
        visible: !message.busy && message.iconName !== ""
        anchors.horizontalCenter: parent.horizontalCenter
        name: message.iconName
        size: 28
        color: Theme.textFaint
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: message.title
        color: Theme.text
        font.pixelSize: Theme.fontMd
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
    Text {
        visible: message.text !== ""
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: message.text
        color: Theme.textMuted
        font.pixelSize: Theme.fontSm
        lineHeight: 1.3
        wrapMode: Text.Wrap
    }
    Item {
        visible: message.actionText !== ""
        width: 1
        height: 4
    }
    Button {
        objectName: message.actionName
        visible: message.actionText !== ""
        anchors.horizontalCenter: parent.horizontalCenter
        kind: "primary"
        text: message.actionText
        iconName: message.actionIcon
        onClicked: message.action()
    }
}
