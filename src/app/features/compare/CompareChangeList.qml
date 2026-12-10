// SPDX-License-Identifier: GPL-3.0-or-later
// The list beside a comparison: every change with a few words before and after it. A click
// brings the change into view on both sides.
import QtQuick
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: panel

    required property CompareController controller

    color: Theme.surface
    clip: true

    function escapeHtml(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    /// One side of a change as styled text: muted context around the changed words.
    function snippet(lead, changed, tail, removed) {
        const color = removed ? Theme.danger : Theme.success
        let middle = "<font color=\"" + color + "\">" + escapeHtml(changed) + "</font>"
        if (removed)
            middle = "<s>" + middle + "</s>"
        return escapeHtml(lead) + (lead !== "" ? " " : "") + middle + (tail !== "" ? " " : "") + escapeHtml(tail)
    }

    Divider {
        anchors.right: parent.right
        height: parent.height
        z: 2
    }

    Item {
        id: header
        width: parent.width
        height: 44
        Text {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: qsTr("Changes")
            color: Theme.text
            font.pixelSize: Theme.fontMd
            font.weight: Font.DemiBold
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.controller.count > 0
            textFormat: Text.PlainText
            text: Number(panel.controller.count).toLocaleString(Qt.locale(), "f", 0)
            color: Theme.textFaint
            font.pixelSize: Theme.fontSm
            font.weight: Font.Medium
        }
        Divider {
            anchors.bottom: parent.bottom
            width: parent.width
        }
    }

    ListView {
        id: list
        objectName: "compare-change-list"
        WheelSteps {
            view: list
        }
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 6
        model: panel.controller
        spacing: 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: panel.controller.current
        highlightMoveDuration: 0
        T.ScrollBar.vertical: ScrollBar {}
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

        delegate: T.ItemDelegate {
            id: row
            required property int index
            required property string kind
            required property int leftPage
            required property int rightPage
            required property string beforeLead
            required property string beforeText
            required property string beforeTail
            required property string afterLead
            required property string afterText
            required property string afterTail
            readonly property bool current: index === panel.controller.current

            objectName: "compare-change-row"
            width: list.width
            height: content.implicitHeight + 20
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            onClicked: panel.controller.activate(index)

            background: Rectangle {
                radius: Theme.radius
                color: row.current ? Theme.selected : row.down ? Theme.pressed : row.hovered ? Theme.hover : "transparent"
            }
            contentItem: Item {
                Column {
                    id: content
                    x: 10
                    y: 10
                    width: parent.width - 20
                    spacing: 6

                    Item {
                        width: parent.width
                        height: 16
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: row.kind === "added" ? qsTr("Added") : row.kind === "removed" ? qsTr("Removed") : qsTr("Changed")
                            color: row.current ? Theme.selectedText : Theme.textMuted
                            font.pixelSize: Theme.fontXs
                            font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: {
                                if (row.kind === "removed")
                                    return qsTr("Page %1").arg(row.leftPage + 1)
                                if (row.kind === "added" || row.leftPage === row.rightPage)
                                    return qsTr("Page %1").arg(row.rightPage + 1)
                                return qsTr("Page %1 → %2").arg(row.leftPage + 1).arg(row.rightPage + 1)
                            }
                            color: Theme.textFaint
                            font.pixelSize: Theme.fontXs
                            font.weight: Font.Medium
                        }
                    }
                    Repeater {
                        // The left side's words, then the right side's, each where it has some.
                        model: [
                            { removed: true, shown: row.kind !== "added", lead: row.beforeLead, changed: row.beforeText, tail: row.beforeTail },
                            { removed: false, shown: row.kind !== "removed", lead: row.afterLead, changed: row.afterText, tail: row.afterTail }
                        ]
                        Item {
                            required property var modelData
                            width: content.width
                            height: line.implicitHeight
                            visible: modelData.shown
                            Text {
                                id: sign
                                width: 12
                                textFormat: Text.PlainText
                                text: modelData.removed ? "−" : "+"
                                color: modelData.removed ? Theme.danger : Theme.success
                                font.pixelSize: Theme.fontSm
                                font.weight: Font.DemiBold
                            }
                            Text {
                                id: line
                                anchors.left: sign.right
                                anchors.right: parent.right
                                textFormat: Text.StyledText
                                text: panel.snippet(modelData.lead, modelData.changed, modelData.tail, modelData.removed)
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSm
                                lineHeight: 1.25
                                wrapMode: Text.Wrap
                                maximumLineCount: 3
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- When there is nothing to list ----

    Column {
        objectName: "compare-list-message"
        anchors.centerIn: list
        width: parent.width - 48
        spacing: 8
        visible: panel.controller.count === 0

        readonly property int phase: panel.controller.phase
        readonly property bool waiting: phase === CompareController.Opening || phase === CompareController.Reading
            || phase === CompareController.Comparing

        Spinner {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: parent.waiting
            size: 22
        }
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !parent.waiting
            name: parent.phase === CompareController.Ready ? "check-circle" : "warning-circle"
            size: 28
            color: parent.phase === CompareController.Ready ? Theme.success : Theme.textFaint
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: parent.waiting ? qsTr("Looking for changes")
                : parent.phase === CompareController.Ready ? qsTr("No differences")
                : qsTr("Nothing to compare yet")
            color: Theme.text
            font.pixelSize: Theme.fontMd
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: parent.waiting ? qsTr("The list fills in once the text of both documents has been read.")
                : parent.phase === CompareController.Ready
                    ? qsTr("Both documents have the same words in the same order. Layout, pictures and fonts are not compared.")
                : parent.phase === CompareController.NoText
                    ? qsTr("Only text is compared, and a scanned page without readable text has none.")
                : qsTr("Both documents have to open before they can be compared.")
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            lineHeight: 1.3
            wrapMode: Text.Wrap
        }
    }
}
