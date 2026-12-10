// SPDX-License-Identifier: GPL-3.0-or-later
// One number of the stats screen: a label, the value with its units set small, and a caption.
import QtQuick
import Lectern

Card {
    id: tile

    property string label
    property string iconName
    /// The value as text, such as "2 h 5 min". Numbers are set large and the words between
    /// them small, so "2 h 5 min" reads as two figures.
    property string value
    property string caption
    property color captionColor: Theme.textMuted
    property string captionIcon

    implicitHeight: 112

    Row {
        x: 16
        y: 14
        spacing: 6
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: tile.iconName
            size: 14
            color: Theme.textFaint
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: tile.label
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            font.weight: Font.Medium
        }
    }

    Row {
        x: 16
        y: 36
        width: parent.width - 32
        height: 36
        clip: true
        Repeater {
            model: tile.value.split(/(\d[\d.,]*)/).map(part => part.trim()).filter(part => part !== "")
            Text {
                required property string modelData
                readonly property bool figure: /^\d/.test(modelData)
                // Figures and units share one baseline.
                y: 30 - baselineOffset
                textFormat: Text.PlainText
                text: modelData
                color: figure ? Theme.text : Theme.textMuted
                font.pixelSize: figure ? Theme.font2xl + 4 : Theme.fontMd
                font.weight: figure ? Font.DemiBold : Font.Medium
                font.features: { "tnum": 1 }
                leftPadding: figure ? 0 : 3
                rightPadding: figure ? 0 : 7
            }
        }
    }

    Row {
        x: 16
        y: parent.height - 14 - height
        width: parent.width - 32
        spacing: 4
        Icon {
            visible: tile.captionIcon !== ""
            anchors.verticalCenter: parent.verticalCenter
            name: tile.captionIcon
            size: 13
            color: tile.captionColor
        }
        Text {
            width: parent.width - (tile.captionIcon !== "" ? 17 : 0)
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: tile.caption
            color: tile.captionColor
            font.pixelSize: Theme.fontSm
            elide: Text.ElideRight
        }
    }
}
