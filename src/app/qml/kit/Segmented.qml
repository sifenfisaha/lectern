// SPDX-License-Identifier: GPL-3.0-or-later
// A row of exclusive choices. `options` is a list of { value, icon, text, tip }.
import QtQuick
import QtQuick.Templates as T
import Lectern

Item {
    id: control

    property var options: []
    property var value
    signal activated(var value)

    readonly property Item currentSegment: {
        for (let i = 0; i < repeater.count; ++i) {
            if (options[i].value === value)
                return repeater.itemAt(i)
        }
        return null
    }

    implicitHeight: Theme.control
    implicitWidth: row.implicitWidth + 4

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.sunken
        border.width: Theme.highContrast ? 1 : 0
        border.color: Theme.border
    }
    Rectangle {
        visible: control.currentSegment !== null
        x: control.currentSegment ? control.currentSegment.x + 2 : 0
        y: 2
        width: control.currentSegment ? control.currentSegment.width : 0
        height: parent.height - 4
        radius: Theme.radius - 2
        color: Theme.highContrast ? Theme.accent : Theme.surface
        border.width: Theme.highContrast ? 0 : 1
        border.color: Theme.border
        Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        Behavior on width { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }
    Row {
        id: row
        x: 2
        y: 2
        height: parent.height - 4
        Repeater {
            id: repeater
            model: control.options
            T.AbstractButton {
                id: segment
                required property var modelData
                readonly property bool current: control.value === modelData.value
                readonly property color foreground: current
                    ? (Theme.highContrast ? Theme.accentText : Theme.text) : hovered ? Theme.text : Theme.textMuted

                objectName: control.objectName !== "" ? control.objectName + "-" + modelData.value : ""
                height: row.height
                implicitWidth: content.implicitWidth + 18
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                onClicked: control.activated(modelData.value)

                contentItem: Item {
                    Row {
                        id: content
                        anchors.centerIn: parent
                        spacing: 6
                        Icon {
                            visible: !!segment.modelData.icon
                            anchors.verticalCenter: parent.verticalCenter
                            name: segment.modelData.icon ?? ""
                            size: 16
                            color: segment.foreground
                        }
                        Text {
                            visible: !!segment.modelData.text
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: segment.modelData.text ?? ""
                            color: segment.foreground
                            font.pixelSize: Theme.fontSm
                            font.weight: Font.Medium
                        }
                    }
                }
                background: Item {
                    FocusRing { visible: segment.visualFocus }
                }
                Loader {
                    active: !!segment.modelData.tip && segment.hovered
                    sourceComponent: Tip {
                        parent: segment
                        visible: true
                        text: segment.modelData.tip
                        shortcut: segment.modelData.shortcut ?? ""
                    }
                }
            }
        }
    }
}
