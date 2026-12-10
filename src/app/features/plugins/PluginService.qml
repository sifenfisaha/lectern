// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the plugins for the whole window: starts the host, binds the commands' shortcuts, and
// shows what plugins hand back (a side panel, a file to save).
import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Effects
import Lectern

Item {
    id: service

    property string panelTitle
    property string panelText
    property string panelHtml
    /// The panel shows only the start of panelText.
    property bool panelCut: false
    property bool panelOpen: false
    property string pendingText

    Component.onCompleted: PluginManager.start()

    Connections {
        target: PluginManager
        function onPanelRequested(title, text, html, cut) {
            service.panelTitle = title
            service.panelText = text
            service.panelHtml = html
            service.panelCut = cut
            service.panelOpen = true
            panelScroller.contentY = 0
        }
        function onSaveRequested(suggestedName, text) {
            service.pendingText = text
            saveDialog.selectedFile = saveDialog.currentFolder + "/" + suggestedName
            saveDialog.open()
        }
    }

    Repeater {
        model: PluginManager.shortcuts
        Item {
            id: binding
            required property var modelData
            Shortcut {
                sequence: binding.modelData.sequence
                onActivated: PluginManager.run(binding.modelData.command)
            }
        }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Save")
        fileMode: FileDialog.SaveFile
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: {
            if (App.writeTextFile(selectedFile, service.pendingText))
                App.toast(qsTr("Saved %1").arg(App.fileName(App.localPath(selectedFile))), "success")
            else
                App.toast(qsTr("Could not save %1").arg(App.localPath(selectedFile)), "error")
            service.pendingText = ""
        }
        onRejected: service.pendingText = ""
    }

    // What a plugin showed with lectern.show_panel. It floats over the right edge of the page,
    // below the tab strip, and leaves the rest of the window to the reader.
    RectangularShadow {
        anchors.fill: panel
        visible: panel.visible && !Theme.highContrast
        radius: panel.radius
        blur: 28
        offset: Qt.vector2d(0, 10)
        color: Theme.shadow
    }
    Rectangle {
        id: panel
        objectName: "plugin-panel"
        width: Math.min(420, service.width - 120)
        anchors.top: parent.top
        anchors.topMargin: 52
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        x: service.panelOpen ? service.width - width - 12 : service.width + 24
        visible: x < service.width
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.highContrast ? Theme.border : Theme.borderStrong
        Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

        Keys.onEscapePressed: service.panelOpen = false

        // Clicks on the panel stay on it.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = false
        }

        Item {
            id: panelHeader
            width: parent.width
            height: 48
            Icon {
                id: panelIcon
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                name: "puzzle-piece"
                size: 16
                color: Theme.accent
            }
            Text {
                anchors.left: panelIcon.right
                anchors.leftMargin: 10
                anchors.right: panelActions.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: service.panelTitle
                color: Theme.text
                font.pixelSize: Theme.fontLg
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Row {
                id: panelActions
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                IconButton {
                    objectName: "plugin-panel-copy"
                    iconName: "copy"
                    tip: qsTr("Copy the text")
                    onClicked: {
                        App.copyText(service.panelText)
                        App.toast(qsTr("Copied"))
                    }
                }
                IconButton {
                    objectName: "plugin-panel-close"
                    iconName: "x"
                    tip: qsTr("Close")
                    shortcut: "Esc"
                    onClicked: service.panelOpen = false
                }
            }
            Divider {
                anchors.bottom: parent.bottom
                width: parent.width
            }
        }

        Scroller {
            id: panelScroller
            anchors.top: panelHeader.bottom
            anchors.bottom: panelMore.top
            anchors.bottomMargin: 4
            width: parent.width
            contentHeight: panelBody.implicitHeight + 32

            TextEdit {
                id: panelBody
                objectName: "plugin-panel-text"
                x: 20
                y: 16
                width: panelScroller.width - 40
                text: service.panelHtml
                textFormat: TextEdit.RichText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                color: Theme.text
                selectionColor: Theme.accentSoft
                selectedTextColor: Theme.text
                font.pixelSize: Theme.fontMd
                onLinkActivated: link => {
                    const address = App.addressToOpen(link)
                    if (address === "") {
                        App.openUrl(link) // Says why it does not open.
                        return
                    }
                    linkDialog.address = address
                    linkDialog.open()
                }
            }
        }

        // Drawing a long text can hold the window for seconds, so the panel shows its start.
        Item {
            id: panelMore
            objectName: "plugin-panel-more"
            anchors.bottom: parent.bottom
            width: parent.width
            height: visible ? moreText.implicitHeight + 24 : 0
            visible: service.panelCut
            Divider {
                width: parent.width
            }
            Text {
                id: moreText
                x: 20
                width: parent.width - 40
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("The panel shows the start of this text. Copy gives all of it.")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                wrapMode: Text.Wrap
            }
        }
    }

    // A plugin reads the document, and an address can carry what it read. The reader sees the
    // whole address, as it is sent, before it opens.
    Dialog {
        id: linkDialog
        property string address
        title: qsTr("Open this link?")
        bodyWidth: 440
        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("A plugin put this link in its panel. Opening it sends the whole address to the site.")
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            wrapMode: Text.Wrap
        }
        Scroller {
            id: addressScroller
            width: parent.width
            height: Math.min(addressText.implicitHeight, 160)
            contentHeight: addressText.implicitHeight
            Text {
                id: addressText
                objectName: "panel-link-address"
                width: addressScroller.width
                textFormat: Text.PlainText
                text: linkDialog.address
                color: Theme.text
                font.pixelSize: Theme.fontSm
                font.family: "monospace"
                wrapMode: Text.WrapAnywhere
            }
        }
        actions: [
            Button {
                objectName: "panel-link-cancel"
                text: qsTr("Cancel")
                onClicked: linkDialog.close()
            },
            Button {
                objectName: "panel-link-open"
                kind: "primary"
                text: qsTr("Open link")
                onClicked: {
                    linkDialog.close()
                    App.openUrl(linkDialog.address)
                }
            }
        ]
    }
}
