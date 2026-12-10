// SPDX-License-Identifier: GPL-3.0-or-later
// The home page: every document the reader has opened, with where they left off.
import QtQuick
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: page

    property bool active: false
    property string filter
    readonly property var documents: {
        const needle = filter.trim().toLowerCase()
        const all = App.library
        if (needle === "")
            return all
        return all.filter(doc => doc.title.toLowerCase().includes(needle) || doc.author.toLowerCase().includes(needle)
                                 || doc.path.toLowerCase().includes(needle))
    }

    color: Theme.window

    Scroller {
        id: scroller
        anchors.fill: parent
        contentHeight: content.height + 64

        Column {
            id: content
            x: Math.round((scroller.width - width) / 2)
            y: 40
            width: Math.min(1080, scroller.width - 64)
            spacing: 24

            Item {
                width: parent.width
                height: 44
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Library")
                        color: Theme.text
                        font.pixelSize: Theme.font2xl
                        font.letterSpacing: -0.4
                        font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: App.library.length === 1 ? qsTr("1 document") : qsTr("%1 documents").arg(App.library.length)
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    TextField {
                        objectName: "library-filter"
                        visible: App.library.length > 6
                        width: 220
                        placeholderText: qsTr("Filter by title or author")
                        onTextEdited: page.filter = text
                    }
                    Button {
                        objectName: "library-open"
                        kind: "primary"
                        iconName: "folder-open"
                        text: qsTr("Open PDF")
                        shortcut: "Ctrl+O"
                        onClicked: page.Window.window.chooseFiles()
                    }
                }
            }

            Card {
                visible: App.library.length === 0
                width: parent.width
                height: 320
                EmptyState {
                    anchors.centerIn: parent
                    iconName: "books"
                    title: qsTr("Your library is empty")
                    text: qsTr("Open a PDF, or drop one on this window. Lectern remembers each document, your place in it, and how long you read.")
                    actionText: qsTr("Open PDF")
                    actionIcon: "folder-open"
                    onAction: page.Window.window.chooseFiles()
                }
            }

            Flow {
                id: grid
                visible: page.documents.length > 0
                width: parent.width
                spacing: 16
                readonly property int columns: Math.max(2, Math.floor((width + spacing) / 196))
                readonly property real cellWidth: Math.floor((width - (columns - 1) * spacing) / columns)

                Repeater {
                    model: page.documents

                    T.AbstractButton {
                        id: card
                        required property var modelData
                        readonly property bool missing: !modelData.exists

                        objectName: "library-card"
                        width: grid.cellWidth
                        height: cover.height + 76
                        hoverEnabled: true
                        onClicked: {
                            if (missing)
                                App.toast(qsTr("%1 is no longer at %2").arg(modelData.title).arg(modelData.path), "error")
                            else
                                App.openFile(modelData.path)
                        }

                        background: Rectangle {
                            radius: Theme.radiusLg
                            color: Theme.surface
                            border.width: 1
                            border.color: card.hovered ? Theme.borderStrong : Theme.border
                            FocusRing { visible: card.visualFocus }
                        }
                        contentItem: Item {
                            Rectangle {
                                id: cover
                                x: 10
                                y: 10
                                width: parent.width - 20
                                height: Math.round(width * 1.18)
                                radius: Theme.radius
                                color: Theme.sunken
                                clip: true
                                Image {
                                    id: picture
                                    objectName: "library-thumbnail"
                                    anchors.fill: parent
                                    source: card.missing ? "" : App.thumbnail(card.modelData.path, 0)
                                    sourceSize.width: 400
                                    fillMode: Image.PreserveAspectCrop
                                    verticalAlignment: Image.AlignTop
                                    asynchronous: true
                                    opacity: status === Image.Ready ? (Theme.dark ? 0.86 : 1) : 0
                                    Behavior on opacity { NumberAnimation { duration: Theme.slow } }
                                }
                                Icon {
                                    anchors.centerIn: parent
                                    visible: picture.status !== Image.Ready
                                    name: card.missing ? "file-x" : "file-text"
                                    size: 34
                                    color: Theme.textFaint
                                }
                                ProgressBar {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 3
                                    radius: 0
                                    visible: card.modelData.progress > 0
                                    value: card.modelData.progress
                                }
                            }
                            Text {
                                id: titleText
                                anchors.top: cover.bottom
                                anchors.topMargin: 10
                                x: 12
                                width: parent.width - 24
                                textFormat: Text.PlainText
                                text: card.modelData.title
                                color: card.missing ? Theme.textFaint : Theme.text
                                font.pixelSize: Theme.fontMd
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Text {
                                anchors.top: titleText.bottom
                                anchors.topMargin: 3
                                x: 12
                                width: parent.width - 24
                                textFormat: Text.PlainText
                                text: {
                                    if (card.missing)
                                        return qsTr("File not found")
                                    const parts = []
                                    if (card.modelData.pageCount > 0)
                                        parts.push(qsTr("Page %1 of %2").arg(card.modelData.page + 1).arg(card.modelData.pageCount))
                                    if (card.modelData.seconds >= 60)
                                        parts.push(App.formatDuration(card.modelData.seconds))
                                    return parts.join("  ·  ")
                                }
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSm
                                elide: Text.ElideRight
                            }
                            Text {
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 10
                                x: 12
                                width: parent.width - 48
                                textFormat: Text.PlainText
                                text: App.formatWhen(card.modelData.lastOpened)
                                color: Theme.textFaint
                                font.pixelSize: Theme.fontXs
                                elide: Text.ElideRight
                            }
                            IconButton {
                                anchors.right: parent.right
                                anchors.rightMargin: 6
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 5
                                width: 24
                                height: 24
                                iconSize: 14
                                iconName: "dots-three"
                                opacity: card.hovered || cardMenu.visible ? 1 : 0
                                tip: qsTr("More")
                                onClicked: cardMenu.open()
                                Menu {
                                    id: cardMenu
                                    y: parent.height + 2
                                    MenuItem { iconName: "book-open"; text: qsTr("Open"); enabled: !card.missing; onTriggered: App.openFile(card.modelData.path) }
                                    MenuItem { iconName: "copy"; text: qsTr("Copy file path"); onTriggered: App.copyText(card.modelData.path) }
                                    MenuSeparator {}
                                    MenuItem { iconName: "trash"; danger: true; text: qsTr("Remove from library"); onTriggered: App.removeFromLibrary(card.modelData.id) }
                                }
                            }
                        }
                    }
                }
            }

            Text {
                visible: App.library.length > 0 && page.documents.length === 0
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                topPadding: 40
                textFormat: Text.PlainText
                text: qsTr("No document matches “%1”").arg(page.filter)
                color: Theme.textMuted
                font.pixelSize: Theme.fontMd
            }
        }
    }
}
