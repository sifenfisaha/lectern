// SPDX-License-Identifier: GPL-3.0-or-later
// What the pointer rests on, in full: a heading's whole title, or the whole passage of a
// highlight with the reader's comment, and the page it is on.
import QtQuick
import QtQuick.Effects
import Lectern

Item {
    id: card

    /// The MindMapNode to describe, or null.
    property Item node: null

    readonly property bool isMark: node !== null && (node.kind === "note" || node.kind === "highlight")
    implicitWidth: Math.min(340, Math.max(column.widest, 160)) + 24
    implicitHeight: column.implicitHeight + 20
    width: implicitWidth
    height: implicitHeight

    RectangularShadow {
        anchors.fill: panel
        radius: panel.radius
        blur: 24
        offset: Qt.vector2d(0, 8)
        color: Theme.shadow
        visible: !Theme.highContrast
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.highContrast ? Theme.border : Theme.borderStrong
    }

    Column {
        id: column
        readonly property real widest: Math.max(heading.implicitWidth, body.implicitWidth, note.implicitWidth, footer.implicitWidth)
        x: 12
        y: 10
        width: card.width - 24
        spacing: 6

        Row {
            id: heading
            visible: card.isMark
            spacing: 6
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 10
                height: 10
                radius: 3
                color: card.node ? card.node.markColor : "transparent"
            }
            Text {
                textFormat: Text.PlainText
                text: card.node && card.node.kind === "highlight" ? qsTr("Highlight") : qsTr("Note")
                color: Theme.textMuted
                font.pixelSize: Theme.fontXs
                font.weight: Font.DemiBold
            }
        }
        Text {
            id: body
            width: Math.min(implicitWidth, column.width)
            text: card.node ? (card.isMark ? card.node.fullText : card.node.title) : ""
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: Theme.fontMd
            font.weight: card.isMark ? Font.Normal : Font.DemiBold
            lineHeight: 1.25
            wrapMode: Text.Wrap
            maximumLineCount: 12
            elide: Text.ElideRight
        }
        Text {
            id: note
            visible: text !== ""
            width: Math.min(implicitWidth, column.width)
            text: card.node ? card.node.comment : ""
            textFormat: Text.PlainText
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            font.italic: true
            lineHeight: 1.2
            wrapMode: Text.Wrap
            maximumLineCount: 6
            elide: Text.ElideRight
        }
        Text {
            id: footer
            textFormat: Text.PlainText
            text: {
                if (!card.node)
                    return ""
                const parts = [card.node.page >= 0 ? qsTr("Page %1").arg(card.node.page + 1) : qsTr("Start of the document")]
                if (card.node.folded)
                    parts.push(card.node.hiddenCount === 1 ? qsTr("1 more inside") : qsTr("%1 more inside").arg(card.node.hiddenCount))
                parts.push(qsTr("Click to open"))
                return parts.join("  ·  ")
            }
            color: Theme.textFaint
            font.pixelSize: Theme.fontXs
        }
    }
}
