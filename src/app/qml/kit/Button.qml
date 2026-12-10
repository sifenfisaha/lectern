// SPDX-License-Identifier: GPL-3.0-or-later
// A button with a label, an icon, or both. `kind` is "primary", "secondary", "ghost" or "danger".
import QtQuick
import QtQuick.Templates as T
import Lectern

T.Button {
    id: control

    property string kind: "secondary"
    property string iconName
    property string tip
    /// A click is the answer the tip was offering, so the tip stays away until the pointer comes back.
    property bool tipSpent: false
    onPressed: tipSpent = true
    onHoveredChanged: if (!hovered) tipSpent = false
    property string shortcut
    readonly property color foreground: !enabled ? Theme.textFaint
        : kind === "primary" ? Theme.primaryText : kind === "danger" ? Theme.danger : Theme.text

    implicitHeight: Theme.control
    implicitWidth: Math.max(implicitHeight, row.implicitWidth + leftPadding + rightPadding)
    leftPadding: 12
    rightPadding: 12
    hoverEnabled: true
    font.pixelSize: Theme.fontMd
    font.weight: Font.Medium

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6
            Icon {
                visible: control.iconName !== ""
                anchors.verticalCenter: parent.verticalCenter
                name: control.iconName
                size: 15
                color: control.foreground
            }
            Text {
                visible: control.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: control.text
                font: control.font
                color: control.foreground
            }
        }
    }
    background: Rectangle {
        radius: Theme.radius
        color: {
            if (control.kind === "primary")
                return !control.enabled ? Theme.sunken : control.down || control.hovered ? Theme.primaryHover : Theme.primary
            if (control.down)
                return Theme.pressed
            if (control.hovered)
                return Theme.hover
            return control.kind === "secondary" ? Theme.surface : "transparent"
        }
        border.width: control.kind === "secondary" || (Theme.highContrast && control.kind !== "primary") ? 1 : 0
        border.color: Theme.borderStrong
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        FocusRing { visible: control.visualFocus }
    }
    Loader {
        active: control.tip !== "" && control.hovered && !control.down && !control.tipSpent
        sourceComponent: Tip {
            parent: control
            visible: true
            text: control.tip
            shortcut: control.shortcut
        }
    }
}
