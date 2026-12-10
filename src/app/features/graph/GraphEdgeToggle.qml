// SPDX-License-Identifier: GPL-3.0-or-later
// Shows or hides one kind of connection. It is also the legend: it draws the line the graph
// uses for that kind.
import QtQuick
import QtQuick.Shapes
import QtQuick.Templates as T
import Lectern

T.AbstractButton {
    id: control

    /// "solid", "dotted" or "dashed", as GraphView draws the kind.
    property string pattern: "solid"
    /// Whether the line ends in an arrow, for kinds that point from one document to another.
    property bool directed: true
    property int count: 0
    property string tip

    readonly property color ink: checked ? Theme.text : Theme.textFaint

    checkable: true
    checked: true
    implicitHeight: 26
    implicitWidth: row.implicitWidth + 20
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    font.pixelSize: Theme.fontSm
    font.weight: Font.Medium

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 7
            Shape {
                width: 20
                height: 8
                anchors.verticalCenter: parent.verticalCenter
                opacity: control.checked ? 1 : 0.5
                ShapePath {
                    strokeColor: control.checked ? Theme.textMuted : Theme.textFaint
                    strokeWidth: control.pattern === "dotted" ? 1.8 : 1.4
                    strokeStyle: control.pattern === "solid" ? ShapePath.SolidLine : ShapePath.DashLine
                    dashPattern: control.pattern === "dotted" ? [0.7, 1.6] : [2.6, 1.9]
                    capStyle: ShapePath.FlatCap
                    fillColor: "transparent"
                    startX: 0
                    startY: 4
                    PathLine { x: control.directed ? 15 : 20; y: 4 }
                }
                ShapePath {
                    strokeColor: "transparent"
                    fillColor: control.directed ? (control.checked ? Theme.textMuted : Theme.textFaint) : "transparent"
                    startX: 20
                    startY: 4
                    PathLine { x: 14; y: 0.8 }
                    PathLine { x: 14; y: 7.2 }
                    PathLine { x: 20; y: 4 }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: control.text
                font: control.font
                color: control.ink
                Behavior on color { ColorAnimation { duration: Theme.fast } }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: control.count
                color: Theme.textFaint
                font.pixelSize: Theme.fontXs
                font.features: { "tnum": 1 }
            }
        }
    }
    background: Rectangle {
        radius: height / 2
        color: control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent"
        border.width: 1
        border.color: control.checked ? Theme.borderStrong : Theme.border
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        FocusRing { visible: control.visualFocus; radius: parent.radius + Theme.focusRing }
    }
    Loader {
        active: control.tip !== "" && control.hovered && !control.down
        sourceComponent: Tip {
            parent: control
            visible: true
            text: control.tip
        }
    }
}
