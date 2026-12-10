// SPDX-License-Identifier: GPL-3.0-or-later
// Attached files: the files a PDF carries inside it. A PDF opens in a tab, text and pictures
// open in a preview, and anything else goes to another app once the reader agrees.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import Lectern

Item {
    id: panel
    objectName: "attachments-panel"

    required property DocumentSession session
    /// The list and its actions. Scenarios call it with explicit paths instead of file dialogs.
    readonly property alias attachments: attachments
    readonly property int status: session ? session.status : DocumentSession.Loading

    function view(row) {
        list.currentIndex = row
        attachments.view(row)
    }

    function saveAs(row) {
        saveDialog.row = row
        saveDialog.currentFolder = attachments.suggestedFolder()
        saveDialog.selectedFile = attachments.suggestedUrl(row)
        saveDialog.open()
    }

    function saveAll() {
        folderDialog.currentFolder = attachments.suggestedFolder()
        folderDialog.open()
    }

    function confirmOpen(row, mismatched) {
        openDialog.row = row
        openDialog.mismatched = mismatched === true
        openDialog.open()
    }

    AttachmentList {
        id: attachments
        session: panel.session
        onPreviewReady: preview => previewDialog.show(preview)
        onConfirmOpen: (row, mismatched) => panel.confirmOpen(row, mismatched)
        onConflict: (row, path) => {
            replaceDialog.row = row
            replaceDialog.path = path
            replaceDialog.open()
        }
    }

    // ---- States before there is a list ----

    DocPanelMessage {
        visible: panel.status === DocumentSession.Loading
        busy: true
        title: qsTr("Opening the document…")
    }
    DocPanelMessage {
        visible: panel.status === DocumentSession.NeedsPassword
        iconName: "lock-key"
        title: qsTr("This document is locked")
        text: qsTr("Unlock it to see the files it carries.")
    }
    DocPanelMessage {
        visible: panel.status === DocumentSession.Failed
        iconName: "file-x"
        title: qsTr("This file could not be opened")
    }
    DocPanelMessage {
        objectName: "attachments-empty"
        visible: panel.status === DocumentSession.Ready && attachments.count === 0
        iconName: "paperclip"
        title: qsTr("No attached files")
        text: qsTr("A PDF can carry other files inside it, such as data, sources or forms. This one carries none.")
    }

    // ---- The list ----

    Item {
        id: header
        visible: attachments.count > 0
        width: parent.width
        height: 40

        Text {
            objectName: "attachments-summary"
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: saveAllButton.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: attachments.summary
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            elide: Text.ElideRight
        }
        Button {
            id: saveAllButton
            objectName: "attachments-save-all"
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            implicitHeight: 26
            leftPadding: 8
            rightPadding: 8
            kind: "ghost"
            iconName: attachments.savingAll ? "circle-notch" : "download-simple"
            text: qsTr("Save all")
            tip: qsTr("Save every attached file in a folder")
            enabled: !attachments.savingAll
            onClicked: panel.saveAll()
        }
    }

    ListView {
        id: list
        objectName: "attachments-list"
        visible: attachments.count > 0
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 6
        anchors.topMargin: 0
        model: attachments
        spacing: 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        activeFocusOnTab: true
        highlightMoveDuration: 0
        T.ScrollBar.vertical: ScrollBar {}

        Keys.onReturnPressed: panel.view(currentIndex)
        Keys.onEnterPressed: panel.view(currentIndex)
        Keys.onSpacePressed: panel.view(currentIndex)
        Keys.onMenuPressed: rowMenu.openFor(currentIndex, currentItem)

        delegate: T.ItemDelegate {
            id: row

            required property int index
            required property string name
            required property string description
            required property string typeLabel
            required property string iconName
            required property string sizeText
            required property bool viewable
            required property bool working
            readonly property bool focused: ListView.isCurrentItem && list.activeFocus
            readonly property bool showActions: hovered || focused || (rowMenu.opened && rowMenu.row === index)

            objectName: "attachment-row"
            width: list.width
            height: Math.max(56, lines.implicitHeight + 20)
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            onClicked: panel.view(index)

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: rowMenu.openFor(row.index, row)
            }

            background: Rectangle {
                radius: Theme.radius
                color: row.down ? Theme.pressed : row.hovered || row.focused ? Theme.hover : "transparent"
                FocusRing { visible: row.focused }
            }
            contentItem: Item {
                AttachmentTile {
                    id: tile
                    x: 4
                    y: 10
                    iconName: row.iconName
                    working: row.working
                }
                Column {
                    id: lines
                    anchors.left: tile.right
                    anchors.leftMargin: 10
                    anchors.right: actions.left
                    anchors.rightMargin: 4
                    y: 10
                    spacing: 2
                    Text {
                        objectName: "attachment-name"
                        width: parent.width
                        textFormat: Text.PlainText
                        text: row.name
                        color: Theme.text
                        font.pixelSize: Theme.fontMd
                        font.weight: Font.Medium
                        elide: Text.ElideMiddle
                    }
                    Text {
                        objectName: "attachment-meta"
                        width: parent.width
                        textFormat: Text.PlainText
                        text: [row.sizeText, row.typeLabel].filter(part => part !== "").join(" · ")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: row.description !== ""
                        width: parent.width
                        topPadding: 2
                        textFormat: Text.PlainText
                        text: row.description
                        color: Theme.textFaint
                        font.pixelSize: Theme.fontSm
                        lineHeight: 1.2
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }
                Row {
                    id: actions
                    anchors.right: parent.right
                    anchors.verticalCenter: tile.verticalCenter
                    opacity: row.showActions ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.fast } }
                    IconButton {
                        objectName: "attachment-view"
                        width: 28
                        height: 28
                        iconSize: 16
                        iconName: row.viewable ? "eye" : "arrow-square-out"
                        tip: row.viewable ? qsTr("View") : qsTr("Open with another app")
                        enabled: !row.working
                        onClicked: panel.view(row.index)
                    }
                    IconButton {
                        objectName: "attachment-save"
                        width: 28
                        height: 28
                        iconSize: 16
                        iconName: "download-simple"
                        tip: qsTr("Save as…")
                        enabled: !row.working
                        onClicked: panel.saveAs(row.index)
                    }
                }
            }
        }
    }

    Menu {
        id: rowMenu
        objectName: "attachment-menu"
        property int row: -1
        readonly property var file: row >= 0 ? attachments.info(row) : ({})
        readonly property bool viewable: file.viewable === true

        function openFor(index, item) {
            if (index < 0)
                return
            row = index
            list.currentIndex = index
            popup(item, item.width - 12, item.height / 2)
        }

        MenuItem {
            iconName: rowMenu.viewable ? "eye" : "arrow-square-out"
            text: rowMenu.viewable ? qsTr("View") : qsTr("Open with another app…")
            onTriggered: panel.view(rowMenu.row)
        }
        MenuItem {
            iconName: "download-simple"
            text: qsTr("Save as…")
            onTriggered: panel.saveAs(rowMenu.row)
        }
        MenuItem {
            visible: rowMenu.viewable
            height: visible ? implicitHeight : 0
            iconName: "arrow-square-out"
            text: qsTr("Open with another app…")
            onTriggered: panel.confirmOpen(rowMenu.row, false)
        }
        MenuSeparator {}
        MenuItem {
            iconName: "folder-open"
            text: qsTr("Save all…")
            onTriggered: panel.saveAll()
        }
    }

    // ---- Dialogs ----

    FileDialog {
        id: saveDialog
        property int row: -1
        title: qsTr("Save attached file")
        fileMode: FileDialog.SaveFile
        // The panel asks itself, with the choice to keep both files.
        options: FileDialog.DontConfirmOverwrite
        onAccepted: attachments.saveAs(row, selectedFile.toString(), false)
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Save all attached files in")
        onAccepted: attachments.saveAll(selectedFolder.toString())
    }

    AttachmentPreviewDialog {
        id: previewDialog
        onSaveRequested: row => panel.saveAs(row)
    }

    Dialog {
        id: openDialog
        objectName: "attachment-open-dialog"
        property int row: -1
        property bool mismatched: false
        readonly property var file: row >= 0 ? attachments.info(row) : ({})
        title: qsTr("Open “%1” with another app?").arg(file.safeName ?? "")
        bodyWidth: 400

        Row {
            width: parent.width
            spacing: 12
            AttachmentTile {
                iconName: openDialog.file.iconName ?? "file"
            }
            Column {
                width: parent.width - 48
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: openDialog.file.name ?? ""
                    color: Theme.text
                    font.pixelSize: Theme.fontMd
                    font.weight: Font.Medium
                    elide: Text.ElideMiddle
                }
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: [openDialog.file.sizeText ?? "", openDialog.file.typeLabel ?? ""].filter(part => part !== "").join(" · ")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                    elide: Text.ElideRight
                }
            }
        }
        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: (openDialog.mismatched
                   ? qsTr("This file is not the %1 it claims to be, so Lectern will not show it.").arg((openDialog.file.typeLabel ?? "").toLowerCase())
                   : qsTr("Lectern cannot show this kind of file itself."))
                + " " + qsTr("An attached file can hold anything, programs included, so open it only if you trust where this document came from.")
            color: Theme.textMuted
            font.pixelSize: Theme.fontMd
            lineHeight: 1.3
            wrapMode: Text.Wrap
        }
        actions: [
            Button {
                objectName: "attachment-open-cancel"
                text: qsTr("Cancel")
                onClicked: openDialog.close()
            },
            Button {
                objectName: "attachment-open-confirm"
                kind: "primary"
                iconName: "arrow-square-out"
                text: qsTr("Open")
                onClicked: {
                    openDialog.close()
                    attachments.openExternally(openDialog.row)
                }
            }
        ]
    }

    Dialog {
        id: replaceDialog
        objectName: "attachment-replace-dialog"
        property int row: -1
        property string path
        readonly property string folder: path.substring(0, path.lastIndexOf("/"))
        title: qsTr("Replace “%1”?").arg(App.fileName(path))
        bodyWidth: 400

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("A file with this name is already in %1. Replacing it overwrites what it holds.").arg(App.fileName(replaceDialog.folder) || replaceDialog.folder)
            color: Theme.textMuted
            font.pixelSize: Theme.fontMd
            lineHeight: 1.3
            wrapMode: Text.Wrap
        }
        actions: [
            Button {
                objectName: "attachment-replace-cancel"
                text: qsTr("Cancel")
                onClicked: replaceDialog.close()
            },
            Button {
                objectName: "attachment-keep-both"
                text: qsTr("Keep both")
                onClicked: {
                    replaceDialog.close()
                    attachments.saveBeside(replaceDialog.row, replaceDialog.path)
                }
            },
            Button {
                objectName: "attachment-replace"
                kind: "danger"
                text: qsTr("Replace")
                onClicked: {
                    replaceDialog.close()
                    attachments.saveAs(replaceDialog.row, replaceDialog.path, true)
                }
            }
        ]
    }
}
