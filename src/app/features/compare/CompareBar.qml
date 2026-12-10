// SPDX-License-Identifier: GPL-3.0-or-later
// The bar above a comparison: stepping through the changes, what changed in numbers or how far
// the reading has come, and the controls both sides share.
import QtQuick
import Lectern

Rectangle {
    id: bar

    /// The ComparePage this bar belongs to.
    required property Item page
    readonly property CompareController controller: page.controller
    /// Zoom acts on the left view. The controller gives the right one the same zoom.
    readonly property PdfView view: page.leftPane.view
    readonly property bool cramped: width < 900
    readonly property bool ready: controller.phase === CompareController.Ready

    implicitHeight: 44
    color: Theme.surface

    function words(count, one, many) {
        return count === 1 ? one : many.arg(Number(count).toLocaleString(Qt.locale(), "f", 0))
    }

    component Separator: Item {
        width: 13
        height: 30
        Rectangle {
            anchors.centerIn: parent
            width: 1
            height: 18
            color: Theme.border
        }
    }
    component Swatch: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 10
        height: 10
        radius: 3
        border.width: 1
        border.color: Theme.borderStrong
    }
    component Status: Text {
        textFormat: Text.PlainText
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.textMuted
        font.pixelSize: Theme.fontSm
    }

    Divider {
        anchors.bottom: parent.bottom
        width: parent.width
    }

    Row {
        id: left
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        IconButton {
            objectName: "compare-list-toggle"
            iconName: "list-bullets"
            checked: bar.page.listOpen
            tip: qsTr("List of changes")
            shortcut: "Ctrl+B"
            onClicked: bar.page.listOpen = !bar.page.listOpen
        }
        Separator {}
        IconButton {
            objectName: "compare-previous"
            iconName: "caret-up"
            enabled: bar.controller.count > 0
            tip: qsTr("Previous change")
            shortcut: "Shift+F7"
            onClicked: bar.controller.previous()
        }
        IconButton {
            objectName: "compare-next"
            iconName: "caret-down"
            enabled: bar.controller.count > 0
            tip: qsTr("Next change")
            shortcut: "F7"
            onClicked: bar.controller.next()
        }
        Text {
            objectName: "compare-position"
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 8
            visible: bar.ready && bar.controller.count > 0
            textFormat: Text.PlainText
            text: bar.controller.current >= 0
                ? qsTr("Change %1 of %2").arg(bar.controller.current + 1).arg(bar.controller.count)
                : bar.words(bar.controller.count, qsTr("1 change"), qsTr("%1 changes"))
            color: Theme.text
            font.pixelSize: Theme.fontSm
            font.weight: Font.Medium
            font.features: ({ "tnum": 1 })
        }
    }

    // What changed, or what the comparison is waiting for. One of these rows shows at a time.
    Item {
        id: status
        objectName: "compare-status"
        anchors.verticalCenter: parent.verticalCenter
        width: [counts, identical, busy, problem].reduce((widest, row) => row.visible ? Math.max(widest, row.width) : widest, 0)
        height: 30
        x: Math.max(left.x + left.width + 16, Math.min(Math.round((parent.width - width) / 2), right.x - width - 16))

        Row {
            id: counts
            objectName: "compare-counts"
            height: parent.height
            spacing: 16
            visible: bar.ready && bar.controller.count > 0
            Row {
                height: parent.height
                spacing: 7
                Swatch { color: bar.page.removedSwatch }
                Status {
                    objectName: "compare-removed-count"
                    text: bar.words(bar.controller.removedWords, qsTr("1 word removed"), qsTr("%1 words removed"))
                    color: Theme.text
                }
            }
            Row {
                height: parent.height
                spacing: 7
                Swatch { color: bar.page.addedSwatch }
                Status {
                    objectName: "compare-added-count"
                    text: bar.words(bar.controller.addedWords, qsTr("1 word added"), qsTr("%1 words added"))
                    color: Theme.text
                }
            }
        }
        Row {
            id: identical
            objectName: "compare-identical"
            height: parent.height
            spacing: 7
            visible: bar.ready && bar.controller.count === 0
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "check-circle"
                size: 16
                color: Theme.success
            }
            Status {
                text: qsTr("No differences")
                color: Theme.text
                font.weight: Font.Medium
            }
        }
        Row {
            id: busy
            objectName: "compare-busy"
            height: parent.height
            spacing: 8
            visible: bar.controller.phase === CompareController.Opening
                || bar.controller.phase === CompareController.Reading
                || bar.controller.phase === CompareController.Comparing
            Spinner {
                anchors.verticalCenter: parent.verticalCenter
                size: 14
            }
            Status {
                text: {
                    switch (bar.controller.phase) {
                    case CompareController.Opening: return qsTr("Opening the documents")
                    case CompareController.Comparing: return qsTr("Comparing")
                    }
                    const scan = bar.page.scanningFile
                    return scan !== "" ? qsTr("Reading scanned pages of %1").arg(scan) : qsTr("Reading the text")
                }
            }
            ProgressBar {
                anchors.verticalCenter: parent.verticalCenter
                visible: bar.controller.phase === CompareController.Reading
                width: 120
                value: bar.controller.progress
            }
        }
        Row {
            id: problem
            objectName: "compare-problem"
            height: parent.height
            spacing: 7
            visible: bar.controller.phase === CompareController.Locked
                || bar.controller.phase === CompareController.Failed
                || bar.controller.phase === CompareController.NoText
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: bar.controller.phase === CompareController.Locked ? "lock-key" : "warning-circle"
                size: 16
                color: bar.controller.phase === CompareController.Failed ? Theme.danger
                    : bar.controller.phase === CompareController.NoText ? Theme.warning : Theme.textMuted
            }
            Status {
                readonly property string file: bar.controller.problemFile
                text: {
                    switch (bar.controller.phase) {
                    case CompareController.Locked:
                        return file !== "" ? qsTr("Unlock %1 to compare").arg(file) : qsTr("Unlock both documents to compare")
                    case CompareController.Failed:
                        return file !== "" ? qsTr("%1 could not be opened").arg(file) : qsTr("Neither document could be opened")
                    }
                    return file !== "" ? qsTr("%1 has no text to compare").arg(file) : qsTr("Neither document has text to compare")
                }
                color: Theme.text
            }
        }
    }

    Row {
        id: right
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        IconButton {
            objectName: "compare-sync"
            iconName: bar.controller.scrollTogether ? "link-simple" : "link-simple-break"
            checked: bar.controller.scrollTogether
            fillWhenChecked: false
            tip: bar.controller.scrollTogether ? qsTr("Scrolling together. Click to scroll each side on its own")
                                               : qsTr("Scroll both sides together")
            onClicked: bar.controller.scrollTogether = !bar.controller.scrollTogether
        }
        Separator {}
        IconButton {
            objectName: "compare-zoom-out"
            iconName: "minus"
            tip: qsTr("Zoom out")
            shortcut: "Ctrl+−"
            onClicked: bar.view.zoomOut()
        }
        Button {
            objectName: "compare-zoom"
            kind: "ghost"
            width: 62
            leftPadding: 4
            rightPadding: 4
            text: bar.view.zoomMode === ViewModes.FitWidth && bar.cramped ? qsTr("Fit") : Math.round(bar.view.zoom * 100) + "%"
            tip: qsTr("Zoom both sides")
            onClicked: zoomMenu.open()

            Menu {
                id: zoomMenu
                y: parent.height + 4
                MenuItem { objectName: "compare-fit-width"; text: qsTr("Fit width"); mark: bar.view.zoomMode === ViewModes.FitWidth; onTriggered: bar.view.zoomMode = ViewModes.FitWidth }
                MenuItem { objectName: "compare-fit-page"; text: qsTr("Fit page"); mark: bar.view.zoomMode === ViewModes.FitPage; onTriggered: bar.view.zoomMode = ViewModes.FitPage }
                MenuSeparator {}
                Repeater {
                    model: [50, 75, 100, 125, 150, 200, 300]
                    MenuItem {
                        required property int modelData
                        text: modelData + "%"
                        shortcut: modelData === 100 ? "Ctrl+0" : ""
                        onTriggered: bar.view.zoom = modelData / 100
                    }
                }
            }
        }
        IconButton {
            objectName: "compare-zoom-in"
            iconName: "plus"
            tip: qsTr("Zoom in")
            shortcut: "Ctrl++"
            onClicked: bar.view.zoomIn()
        }
        Separator {}
        IconButton {
            objectName: "compare-swap"
            iconName: "arrows-left-right"
            tip: qsTr("Swap sides")
            onClicked: bar.controller.swapped = !bar.controller.swapped
        }
    }
}
