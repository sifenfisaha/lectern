// SPDX-License-Identifier: GPL-3.0-or-later
// One node of the mind map: the document in the middle, a heading, a highlight or a note. Its
// place comes from the model; the connectors and the lines under headings are MindMapEdges.
import QtQuick
import Lectern

Item {
    id: node

    required property int index
    required property string kind
    required property string title
    required property string fullText
    required property string comment
    required property int page
    required property real offset
    required property int depth
    required property int branch
    required property bool leftSide
    required property bool hasChildren
    required property bool folded
    required property int hiddenCount
    required property color markColor
    required property rect fromRect
    required property rect toRect
    required property real fromOpacity
    required property real toOpacity

    property MindMapModel map
    property bool selected: false
    /// Draws the selection ring: the reader is moving with the keyboard.
    property bool showSelection: false
    /// Drawn into an image: only what the map says, nothing about the pointer or the selection.
    property bool still: false
    readonly property alias hovered: hover.hovered
    readonly property Item foldButton: foldLoader.item

    readonly property var m: map ? map.metrics : ({})
    readonly property real t: map ? map.progress : 1
    readonly property bool isRoot: kind === "root"
    readonly property bool isBranch: kind === "heading" && depth === 1
    readonly property bool isTopic: kind === "heading" && depth >= 2
    readonly property bool isMark: kind === "note" || kind === "highlight"
    readonly property color branchColor: Theme.dataColors[branch % Theme.dataColors.length]
    /// Where children join: the middle of the outer edge, or the line under a heading.
    readonly property real joinY: isTopic ? height - 1 : height / 2

    signal activated()

    objectName: "mindmap-node"
    x: fromRect.x + (toRect.x - fromRect.x) * t
    y: fromRect.y + (toRect.y - fromRect.y) * t
    width: fromRect.width + (toRect.width - fromRect.width) * t
    height: fromRect.height + (toRect.height - fromRect.height) * t
    opacity: fromOpacity + (toOpacity - fromOpacity) * t
    // A node folding away no longer takes input.
    enabled: toOpacity > 0

    Accessible.role: Accessible.Button
    Accessible.name: title

    function tinted(color, amount) {
        return Qt.tint(Theme.surface, Qt.rgba(color.r, color.g, color.b, amount))
    }

    Rectangle {
        id: shape
        anchors.fill: parent
        radius: node.isRoot || node.isBranch ? height / 2 : node.isMark ? Theme.radius : Theme.radiusSm
        color: {
            if (node.isRoot)
                return hover.hovered ? Theme.accentHover : Theme.accent
            if (node.isBranch)
                return node.tinted(node.branchColor, (Theme.dark ? 0.2 : 0.12) + (hover.hovered ? 0.08 : 0))
            if (node.isMark)
                return Theme.surface
            return hover.hovered ? Theme.hover : "transparent"
        }
        border.width: node.isBranch ? 1.5 : node.isMark ? 1 : 0
        border.color: node.isBranch ? node.branchColor : hover.hovered || Theme.highContrast ? Theme.borderStrong : Theme.border
    }

    // The document's icon on the root; a chip in the mark's own colour on highlights and notes.
    // Headings have neither, so a big map builds none.
    Loader {
        active: node.isRoot || node.isMark
        x: node.isRoot ? node.m.rootPadding : node.m.markPaddingX
        y: node.isRoot ? (parent.height - height) / 2 : Math.round(node.m.markPaddingY + (label.lineHeightPx - height) / 2)
        width: node.isRoot ? node.m.rootIcon : node.m.markIcon
        height: width
        sourceComponent: Rectangle {
            radius: Theme.radiusSm
            color: node.isMark ? node.markColor : "transparent"
            Icon {
                anchors.centerIn: parent
                renderType: Text.QtRendering
                name: node.isRoot ? "book-open-text" : node.kind === "highlight" ? "highlighter" : "note-pencil"
                size: node.isRoot ? node.m.rootIcon : 12
                color: node.isRoot ? Theme.accentText : node.markColor.hslLightness > 0.55 ? "#cc000000" : "#f0ffffff"
            }
        }
    }

    Text {
        id: label
        readonly property real lineHeightPx: lineCount > 0 ? contentHeight / lineCount : font.pixelSize * 1.2
        x: node.isRoot ? node.m.rootPadding + node.m.rootIcon + node.m.rootGap
         : node.isBranch ? node.m.branchPadding
         : node.isTopic ? node.m.topicPadding
         : node.m.markPaddingX + node.m.markIcon + node.m.markGap
        y: node.isMark ? node.m.markPaddingY : Math.round((parent.height - (node.isTopic ? 2 : 0) - height) / 2)
        width: Math.max(0, parent.width - x - (node.isRoot ? node.m.rootPadding : node.isBranch ? node.m.branchPadding
                                                : node.isTopic ? node.m.topicPadding : node.m.markPaddingX))
        text: node.title
        textFormat: Text.PlainText
        renderType: Text.QtRendering
        elide: Text.ElideRight
        wrapMode: node.isMark ? Text.Wrap : Text.NoWrap
        maximumLineCount: node.isMark ? node.m.markMaxLines : 1
        color: node.isRoot ? Theme.accentText : node.depth >= 3 && node.isTopic ? Theme.textMuted : Theme.text
        font.pixelSize: node.isRoot ? node.m.rootFont : node.isBranch ? node.m.branchFont : node.isTopic ? node.m.topicFont : node.m.markFont
        font.weight: node.isRoot || node.isBranch ? Font.DemiBold : node.isTopic && node.depth === 2 ? Font.Medium : Font.Normal
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -4
        visible: node.selected && node.showSelection && !node.still
        radius: shape.radius + 4
        color: "transparent"
        border.width: Theme.focusRing
        border.color: Theme.accent
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: node.activated()
    }

    // Folds and unfolds the branch. It shows how much a fold hides, and otherwise appears on hover.
    // Only nodes with children build one.
    Loader {
        id: foldLoader
        active: node.hasChildren && !node.isRoot
        x: node.leftSide ? -width : node.width
        y: node.joinY - height / 2
        width: 28
        height: 24
        sourceComponent: Item {
            id: foldButton
            objectName: "mindmap-fold"
            readonly property bool shown: node.folded
                                          || (!node.still && (hover.hovered || foldHover.hovered || (node.selected && node.showSelection)))
            opacity: shown ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                x: node.leftSide ? parent.width - width - 4 : 4
                width: node.folded ? Math.max(18, count.implicitWidth + 10) : 18
                height: 18
                radius: 9
                color: node.folded ? node.branchColor : foldHover.hovered ? node.tinted(node.branchColor, 0.25) : Theme.surface
                border.width: node.folded ? 0 : 1.5
                border.color: node.branchColor
                Text {
                    id: count
                    anchors.centerIn: parent
                    visible: node.folded
                    textFormat: Text.PlainText
                    text: node.hiddenCount > 99 ? "99+" : node.hiddenCount
                    renderType: Text.QtRendering
                    color: Theme.dark ? Theme.window : "#ffffff"
                    font.pixelSize: Theme.fontXs
                    font.weight: Font.DemiBold
                }
                // A minus: the branch is open and folds on a click.
                Rectangle {
                    anchors.centerIn: parent
                    visible: !node.folded
                    width: 8
                    height: 1.5
                    radius: 0.75
                    color: node.branchColor
                }
            }
            HoverHandler {
                id: foldHover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: {
                    node.map.select(node.index)
                    node.map.toggle(node.index)
                }
            }
        }
    }
}
