// SPDX-License-Identifier: GPL-3.0-or-later
// A drop-down list. `model` is a list of strings, or of objects when `textRole` names the label.
import QtQuick
import QtQuick.Templates as T
import Lectern

T.ComboBox {
    id: control

    implicitWidth: 200
    implicitHeight: Theme.control
    leftPadding: 10
    rightPadding: 30
    hoverEnabled: true
    font.pixelSize: Theme.fontMd

    delegate: T.ItemDelegate {
        id: option
        required property var model
        required property int index
        width: ListView.view.width
        height: Theme.control
        leftPadding: 10
        rightPadding: 10
        hoverEnabled: true
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            textFormat: Text.PlainText
            text: control.textRole ? (Array.isArray(control.model) ? control.model[option.index][control.textRole] : option.model[control.textRole]) : option.model.modelData
            color: Theme.text
            font.pixelSize: Theme.fontMd
            font.weight: control.currentIndex === option.index ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: Theme.radius
            color: option.highlighted ? Theme.hover : "transparent"
        }
    }
    indicator: Icon {
        x: control.width - width - 9
        anchors.verticalCenter: parent.verticalCenter
        name: "caret-up-down"
        size: 14
        color: Theme.textMuted
    }
    contentItem: Text {
        textFormat: Text.PlainText
        text: control.displayText
        color: Theme.text
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: Theme.radius
        color: control.down ? Theme.pressed : control.hovered ? Theme.hover : Theme.surface
        border.width: 1
        border.color: Theme.borderStrong
        FocusRing { visible: control.visualFocus }
    }
    popup: Popover {
        y: control.height + 4
        width: Math.max(control.width, 160)
        padding: 4
        contentItem: ListView {
            implicitHeight: Math.min(contentHeight, 320)
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: ScrollBar {}
        }
    }
}
