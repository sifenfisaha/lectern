// SPDX-License-Identifier: GPL-3.0-or-later
// A tooltip. IconButton and Button show one for their `tip`.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.ToolTip {
    id: control

    property string shortcut

    delay: 500
    timeout: 8000
    popupType: T.Popup.Item
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? parent.height + 6 : 0
    margins: 6
    padding: 6
    leftPadding: 9
    rightPadding: 9
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    contentItem: Row {
        spacing: 8
        Text {
            textFormat: Text.PlainText
            text: control.text
            color: Theme.tipText
            font.pixelSize: Theme.fontSm
        }
        Text {
            visible: control.shortcut !== ""
            textFormat: Text.PlainText
            text: control.shortcut
            color: Theme.tipText
            opacity: 0.6
            font.pixelSize: Theme.fontSm
        }
    }
    background: Rectangle {
        color: Theme.tip
        radius: Theme.radius
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast }
    }
}
