// SPDX-License-Identifier: GPL-3.0-or-later
// The details of a hovered bar: a title and one line of numbers.
import QtQuick
import Lectern

Rectangle {
    id: tip

    property string title
    property string detail

    width: Math.max(titleText.implicitWidth, detailText.implicitWidth) + 20
    height: column.implicitHeight + 14
    radius: Theme.radius
    color: Theme.tip

    Column {
        id: column
        x: 10
        y: 7
        spacing: 2
        Text {
            id: titleText
            textFormat: Text.PlainText
            text: tip.title
            color: Theme.tipText
            font.pixelSize: Theme.fontSm
            font.weight: Font.DemiBold
        }
        Text {
            id: detailText
            textFormat: Text.PlainText
            text: tip.detail
            color: Theme.tipText
            opacity: 0.78
            font.pixelSize: Theme.fontSm
            font.features: { "tnum": 1 }
        }
    }
}
