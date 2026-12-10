// SPDX-License-Identifier: GPL-3.0-or-later
// Shows an attached text or picture without leaving the document.
import QtQuick
import QtQuick.Templates as T
import Lectern

Dialog {
    id: dialog
    objectName: "attachment-preview"

    /// From AttachmentList.previewReady: kind, row, name, typeLabel, sizeText, description, and
    /// text, monospace and truncated, or source.
    property var preview: ({})
    readonly property bool isText: preview.kind === "text"
    readonly property bool isImage: preview.kind === "image"
    /// The tallest the content may be: the window less the dialog's own rows.
    readonly property real tallest: Math.max(200, Math.min((parent ? parent.height : 800) - 280, 640))
    signal saveRequested(int row)

    function show(attachment) {
        preview = attachment
        textArea.contentY = 0
        textArea.contentX = 0
        open()
    }

    title: preview.name ?? ""
    bodyWidth: Math.min((parent ? parent.width : 1000) - 96, isImage ? 880 : 760)
    onClosed: preview = ({ kind: "" })

    Text {
        objectName: "attachment-preview-meta"
        width: parent.width
        textFormat: Text.PlainText
        text: [dialog.preview.sizeText ?? "", dialog.preview.typeLabel ?? "", dialog.preview.description ?? ""]
            .filter(part => part !== "").join(" · ")
        color: Theme.textMuted
        font.pixelSize: Theme.fontSm
        wrapMode: Text.Wrap
        maximumLineCount: 2
        elide: Text.ElideRight
    }

    Rectangle {
        width: parent.width
        // As tall as the content, so a short note does not sit in a large empty box.
        height: Math.min(dialog.tallest, Math.max(120, dialog.isText ? textEdit.height + 2 : picture.implicitHeight + 34))
        radius: Theme.radius
        color: Theme.sunken
        border.width: 1
        border.color: Theme.border
        clip: true

        Flickable {
            id: textArea
            visible: dialog.isText
            anchors.fill: parent
            anchors.margins: 1
            contentWidth: Math.max(width, textEdit.width)
            contentHeight: textEdit.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            pixelAligned: true
            T.ScrollBar.vertical: ScrollBar {}
            T.ScrollBar.horizontal: ScrollBar {}

            TextEdit {
                id: textEdit
                objectName: "attachment-preview-text"
                readonly property bool monospace: dialog.preview.monospace === true
                // Unwrapped text takes its own width, its longest line, and scrolls sideways.
                width: monospace ? undefined : textArea.width
                padding: 16
                readOnly: true
                selectByMouse: true
                textFormat: TextEdit.PlainText
                wrapMode: monospace ? TextEdit.NoWrap : TextEdit.Wrap
                text: dialog.isText ? dialog.preview.text : ""
                color: Theme.text
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
                font.family: monospace ? "monospace" : Qt.application.font.family
                font.pixelSize: monospace ? Theme.fontSm : Theme.fontMd
            }
        }

        Image {
            id: picture
            objectName: "attachment-preview-image"
            visible: dialog.isImage
            anchors.centerIn: parent
            // A huge picture is decoded smaller to spare memory. A small one keeps its own size
            // and is never scaled up, so it stays sharp.
            readonly property real pixelWidth: dialog.preview.pixelWidth ?? 0
            readonly property real pixelHeight: dialog.preview.pixelHeight ?? 0
            readonly property real shrink: Math.min(1, 2400 / Math.max(1, pixelWidth, pixelHeight))
            width: Math.min(parent.width - 32, implicitWidth)
            height: Math.min(parent.height - 32, implicitHeight)
            source: dialog.isImage ? dialog.preview.source : ""
            sourceSize.width: Math.round(pixelWidth * shrink)
            sourceSize.height: Math.round(pixelHeight * shrink)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            smooth: true
            mipmap: true
        }
        Spinner {
            anchors.centerIn: parent
            visible: dialog.isImage && picture.status === Image.Loading
        }
        Text {
            anchors.centerIn: parent
            visible: dialog.isImage && picture.status === Image.Error
            textFormat: Text.PlainText
            text: qsTr("This picture could not be shown.")
            color: Theme.textMuted
            font.pixelSize: Theme.fontMd
        }
    }

    Text {
        visible: dialog.preview.truncated === true
        width: parent.width
        textFormat: Text.PlainText
        text: qsTr("This shows the first 256 KB. Save the file to see all of it.")
        color: Theme.textFaint
        font.pixelSize: Theme.fontXs
    }

    actions: [
        Button {
            objectName: "attachment-preview-save"
            iconName: "download-simple"
            text: qsTr("Save as…")
            onClicked: {
                const row = dialog.preview.row
                dialog.close()
                dialog.saveRequested(row)
            }
        },
        Button {
            objectName: "attachment-preview-close"
            kind: "primary"
            text: qsTr("Close")
            onClicked: dialog.close()
        }
    ]
}
