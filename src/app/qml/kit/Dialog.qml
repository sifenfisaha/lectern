// SPDX-License-Identifier: GPL-3.0-or-later
// A modal sheet in the middle of the window: a title, a body, and a row of buttons.
//
//   Dialog {
//       title: "Delete this card?"
//       Label { text: "This cannot be undone." }
//       actions: [ Button { text: "Cancel"; onClicked: close() }, Button { kind: "primary"; text: "Delete" } ]
//   }
import QtQuick
import QtQuick.Templates as T
import Lectern

Popover {
    id: control

    property string title
    default property alias body: bodyColumn.data
    property alias actions: actionRow.data
    /// Width of the body. The sheet adds its padding around it.
    property real bodyWidth: 420

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    padding: 20
    closePolicy: T.Popup.CloseOnEscape

    T.Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    contentItem: Column {
        spacing: 16
        Text {
            visible: control.title !== ""
            width: control.bodyWidth
            textFormat: Text.PlainText
            text: control.title
            color: Theme.text
            font.pixelSize: Theme.fontLg
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Column {
            id: bodyColumn
            width: control.bodyWidth
            spacing: 12
        }
        Row {
            id: actionRow
            visible: children.length > 0
            anchors.right: parent.right
            spacing: 8
        }
    }
}
