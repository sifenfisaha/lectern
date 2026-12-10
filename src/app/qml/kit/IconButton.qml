// SPDX-License-Identifier: GPL-3.0-or-later
// A square button that shows one icon. Give it a `tip`: an icon alone does not say what it does.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.AbstractButton {
    id: control

    property string iconName
    property string tip
    /// A click is the answer the tip was offering, so the tip stays away until the pointer comes back.
    property bool tipSpent: false
    onPressed: tipSpent = true
    onHoveredChanged: if (!hovered) tipSpent = false
    /// The key combination shown beside the tip, for example "Ctrl+F".
    property string shortcut
    property real iconSize: 17
    property color iconColor: !enabled ? Theme.textFaint : checked ? Theme.selectedText : hovered ? Theme.text : Theme.textMuted
    /// Draws the filled icon while checked.
    property bool fillWhenChecked: true

    implicitWidth: Theme.control
    implicitHeight: Theme.control
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : 0.5

    contentItem: Icon {
        name: control.iconName
        size: control.iconSize
        color: control.iconColor
        filled: control.checked && control.fillWhenChecked
    }
    background: Rectangle {
        radius: Theme.radius
        color: control.checked ? Theme.selected : control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent"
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
