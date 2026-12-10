// SPDX-License-Identifier: GPL-3.0-or-later
// Opens on an annotation: its quoted text, a note to edit, its colour, and delete.
import QtQuick
import QtQuick.Templates as T
import Lectern

Popover {
    id: popover

    required property Item page
    readonly property PdfView view: page.view
    property string annotationId
    property var info: ({})
    readonly property string kind: info.kind ?? ""
    readonly property bool isMarkup: kind === "highlight" || kind === "underline" || kind === "strikeout" || kind === "squiggly"

    width: 320
    padding: 12
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    function show(id, rect, editing) {
        commit()
        annotationId = id
        info = view.annotationInfo(id)
        note.text = info.text ?? ""
        x = Math.round(Math.max(8, Math.min(rect.x + rect.width / 2 - width / 2, parent.width - width - 8)))
        const below = rect.y + rect.height + 8
        y = Math.round(below + 200 < parent.height ? below : Math.max(8, rect.y - implicitHeight - 8))
        open()
        if (editing || kind === "note")
            note.forceActiveFocus()
    }

    function commit() {
        if (annotationId !== "" && note.text !== (info.text ?? ""))
            view.setAnnotationText(annotationId, note.text)
    }

    function title() {
        switch (kind) {
        case "highlight": return qsTr("Highlight")
        case "underline": return qsTr("Underline")
        case "strikeout": return qsTr("Strike-through")
        case "squiggly": return qsTr("Squiggly underline")
        case "ink": return qsTr("Drawing")
        case "note": return qsTr("Note")
        }
        return ""
    }

    onClosed: {
        commit()
        annotationId = ""
        view.forceActiveFocus()
    }

    contentItem: Column {
        spacing: 10

        Item {
            width: parent.width
            height: 24
            Rectangle {
                id: swatch
                anchors.verticalCenter: parent.verticalCenter
                width: 10
                height: 10
                radius: 5
                color: popover.info.color ?? "transparent"
            }
            Text {
                anchors.left: swatch.right
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("%1 · page %2").arg(popover.title()).arg((popover.info.page ?? 0) + 1)
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                font.weight: Font.Medium
            }
            IconButton {
                objectName: "annotation-delete"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 26
                height: 26
                iconSize: 15
                iconName: "trash"
                tip: qsTr("Delete")
                onClicked: {
                    const id = popover.annotationId
                    popover.annotationId = ""
                    popover.close()
                    popover.page.session.removeAnnotation(id)
                }
            }
        }
        Text {
            objectName: "annotation-quote"
            visible: (popover.info.quote ?? "") !== ""
            width: parent.width
            textFormat: Text.PlainText
            text: popover.info.quoteExcerpt ?? ""
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            font.italic: true
            lineHeight: 1.25
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
            leftPadding: 10
            Rectangle {
                width: 3
                height: parent.height
                radius: 1.5
                color: popover.info.color ?? Theme.border
            }
        }
        TextArea {
            id: note
            objectName: "annotation-note"
            width: parent.width
            implicitHeight: Math.min(Math.max(72, contentHeight + topPadding + bottomPadding), 220)
            placeholderText: qsTr("Add a note")
            Keys.onPressed: event => {
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ControlModifier)) {
                    popover.close()
                    event.accepted = true
                }
            }
        }
        Item {
            width: parent.width
            height: 26
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Repeater {
                    model: popover.kind === "ink" ? Theme.inkColors : Theme.highlightColors
                    ColorDot {
                        required property string modelData
                        anchors.verticalCenter: parent.verticalCenter
                        color: modelData
                        checked: popover.info.color !== undefined && Qt.colorEqual(popover.info.color, modelData)
                        onClicked: {
                            popover.view.setAnnotationColor(popover.annotationId, modelData)
                            popover.info = popover.view.annotationInfo(popover.annotationId)
                        }
                    }
                }
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                IconButton {
                    visible: popover.isMarkup
                    width: 26
                    height: 26
                    iconSize: 15
                    iconName: "copy"
                    tip: qsTr("Copy the quoted text")
                    onClicked: {
                        App.copyText(popover.info.quote ?? "")
                        App.toast(qsTr("Copied"))
                    }
                }
                IconButton {
                    objectName: "annotation-card"
                    visible: popover.isMarkup
                    width: 26
                    height: 26
                    iconSize: 15
                    iconName: "cards"
                    tip: qsTr("Make a flashcard")
                    onClicked: {
                        const quote = popover.info.quote ?? ""
                        const pageNumber = popover.info.page ?? 0
                        popover.close()
                        App.requestFlashcard(popover.page.session, pageNumber, quote)
                    }
                }
            }
        }
    }
}
