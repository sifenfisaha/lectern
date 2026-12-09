// SPDX-License-Identifier: GPL-3.0-or-later
// A round colour swatch that can be picked.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.AbstractButton {
    id: control

    property color color: "#ffd43b"
    property string tip
    property real dotSize: 16

    implicitWidth: 24
    implicitHeight: 24
    hoverEnabled: true

    background: Rectangle {
        radius: width / 2
        color: "transparent"
        border.width: control.checked ? 2 : 0
        border.color: Theme.text
    }
    contentItem: Item {
        Rectangle {
            anchors.centerIn: parent
            width: control.dotSize
            height: control.dotSize
            radius: width / 2
            color: control.color
            border.width: 1
            border.color: Qt.darker(control.color, 1.25)
            scale: control.down ? 0.9 : control.hovered ? 1.12 : 1
            Behavior on scale { NumberAnimation { duration: Theme.fast } }
        }
    }
    Loader {
        active: control.tip !== "" && control.hovered
        sourceComponent: Tip {
            parent: control
            visible: true
            text: control.tip
        }
    }
}
