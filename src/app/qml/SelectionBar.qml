// SPDX-License-Identifier: GPL-3.0-or-later
// The small bar that appears by selected text: mark it, copy it, turn it into a card.
import QtQuick
import QtQuick.Effects
import Lectern

Item {
    id: bar

    required property Item page
    readonly property PdfView view: page.view
    property bool shown: false
    readonly property rect target: view.selectionRect
    readonly property bool placed: shown && target.width > 0 && target.height > 0

    width: row.implicitWidth + 12
    height: 38
    x: Math.round(Math.max(8, Math.min(target.x + target.width / 2 - width / 2, parent.width - width - 8)))
    y: Math.round(target.y - height - 10 >= 8 ? target.y - height - 10 : Math.min(target.y + target.height + 10, parent.height - height - 8))
    opacity: placed ? 1 : 0
    visible: opacity > 0
    scale: placed ? 1 : 0.96
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    Behavior on scale { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

    function mark(color, kind) {
        const id = view.markSelection(color, kind)
        shown = false
        return id
    }

    RectangularShadow {
        anchors.fill: panel
        radius: panel.radius
        blur: 22
        offset: Qt.vector2d(0, 6)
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
    // Clicks on the bar must not reach the page under it.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 1

        Repeater {
            model: Theme.highlightColors
            ColorDot {
                required property string modelData
                required property int index
                objectName: "selection-color-" + index
                anchors.verticalCenter: parent.verticalCenter
                color: modelData
                tip: index === 0 ? qsTr("Highlight") : ""
                onClicked: {
                    bar.page.markColor = modelData
                    bar.mark(modelData, PdfView.Highlight)
                }
            }
        }
        Item { width: 6; height: 1 }
        Rectangle { width: 1; height: 18; color: Theme.border; anchors.verticalCenter: parent.verticalCenter }
        Item { width: 4; height: 1 }
        IconButton { objectName: "selection-underline"; iconName: "text-underline"; tip: qsTr("Underline"); onClicked: bar.mark(bar.page.markColor, PdfView.Underline) }
        IconButton { objectName: "selection-strikeout"; iconName: "text-strikethrough"; tip: qsTr("Strike through"); onClicked: bar.mark("#e03131", PdfView.Strikeout) }
        IconButton {
            objectName: "selection-note"
            iconName: "note-pencil"
            tip: qsTr("Highlight and add a note")
            onClicked: {
                const rect = bar.view.selectionRect
                const id = bar.mark(bar.page.markColor, PdfView.Highlight)
                if (id !== "")
                    bar.page.editAnnotation(id, rect, true)
            }
        }
        Item { width: 4; height: 1 }
        Rectangle { width: 1; height: 18; color: Theme.border; anchors.verticalCenter: parent.verticalCenter }
        Item { width: 4; height: 1 }
        IconButton {
            objectName: "selection-copy"
            iconName: "copy"
            tip: qsTr("Copy")
            shortcut: "Ctrl+C"
            onClicked: bar.page.copySelection()
        }
        IconButton {
            objectName: "selection-card"
            iconName: "cards"
            tip: qsTr("Make a flashcard")
            shortcut: "Ctrl+E"
            onClicked: bar.page.makeFlashcard()
        }
        IconButton {
            objectName: "selection-speak"
            iconName: "speaker-high"
            tip: qsTr("Read aloud from here")
            onClicked: {
                bar.page.speakFromSelection()
                bar.shown = false
            }
        }
        IconButton {
            objectName: "selection-find"
            iconName: "magnifying-glass"
            tip: qsTr("Find this in the document")
            onClicked: bar.page.findSelection()
        }
    }
}
