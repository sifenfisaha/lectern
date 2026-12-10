// SPDX-License-Identifier: GPL-3.0-or-later
// Every card in one list: search it, narrow it to a deck, edit, delete, or open a card's page.
import QtQuick
import QtQuick.Templates as T
import Lectern

Item {
    id: view

    required property Item page
    readonly property FlashcardList cards: page.cards
    readonly property var deckChoices: [qsTr("All decks")].concat(page.deckNames)

    /// Shows one deck's cards, or every card when `deck` is empty.
    function showDeck(deck) {
        cards.deck = deck
        deckBox.currentIndex = Math.max(0, deckChoices.indexOf(deck))
    }

    // A deck that lost its last card is no longer a choice.
    onDeckChoicesChanged: {
        if (cards.deck !== "" && !page.deckNames.includes(cards.deck))
            showDeck("")
        else
            deckBox.currentIndex = cards.deck === "" ? 0 : deckChoices.indexOf(cards.deck)
    }

    Item {
        id: toolbar
        x: Math.round((view.width - width) / 2)
        width: view.page.columnWidth
        height: Theme.control

        TextField {
            id: search
            objectName: "cards-search"
            width: Math.min(300, parent.width * 0.4)
            leftPadding: 32
            placeholderText: qsTr("Search cards")
            onTextChanged: view.cards.search = text
            Keys.onEscapePressed: event => {
                if (text === "") {
                    event.accepted = false
                    return
                }
                clear()
            }
            Icon {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                name: "magnifying-glass"
                size: 15
                color: Theme.textFaint
            }
        }
        ComboBox {
            id: deckBox
            objectName: "cards-deck"
            anchors.left: search.right
            anchors.leftMargin: 8
            width: 200
            model: view.deckChoices
            onActivated: index => view.cards.deck = index === 0 ? "" : view.deckChoices[index]
        }
        Text {
            objectName: "cards-count"
            // On a narrow window the count gives way to the controls.
            visible: x > deckBox.x + deckBox.width + 12
            anchors.right: exportButton.left
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: view.cards.count === 1 ? qsTr("1 card") : qsTr("%1 cards").arg(view.cards.count)
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
        }
        Button {
            id: exportButton
            objectName: "cards-export"
            anchors.right: parent.right
            enabled: view.cards.count > 0
            iconName: "export"
            text: qsTr("Export for Anki")
            tip: view.cards.deck === "" ? qsTr("Every card, in a file Anki imports") : qsTr("The cards of “%1”, in a file Anki imports").arg(view.cards.deck)
            onClicked: view.page.chooseExport(view.cards.deck)
        }
    }

    Card {
        id: frame
        x: toolbar.x
        y: toolbar.height + 16
        width: toolbar.width
        // As tall as its cards, up to the bottom of the page; room for a message when it has none.
        height: Math.min(list.count > 0 ? list.contentHeight + list.topMargin + list.bottomMargin + 2 : 280,
                         view.height - y - 32)
        clip: true

        ListView {
            id: list
            objectName: "cards-list"
            WheelSteps {
                view: list
            }
            anchors.fill: parent
            anchors.margins: 1
            topMargin: 4
            bottomMargin: 4
            model: view.cards
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            T.ScrollBar.vertical: ScrollBar {}

            delegate: T.ItemDelegate {
                id: row
                required property int index
                required property real cardId
                required property string front
                required property string back
                required property string deck
                required property int page
                required property string docTitle
                required property string docPath
                required property string dueText
                required property bool dueNow
                readonly property bool showActions: hovered || activeFocus || openButton.activeFocus || editButton.activeFocus || deleteButton.activeFocus

                objectName: "card-row"
                x: 4
                width: list.width - 8
                height: 64
                hoverEnabled: true
                onClicked: Flashcards.edit(cardId)

                background: Rectangle {
                    radius: Theme.radius
                    color: row.down ? Theme.pressed : row.hovered ? Theme.hover : "transparent"
                    FocusRing { visible: row.visualFocus }
                    Rectangle {
                        visible: row.index > 0
                        x: 12
                        width: parent.width - 24
                        height: 1
                        color: Theme.border
                    }
                }
                contentItem: Item {
                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: meta.left
                        anchors.rightMargin: 20
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Text {
                            objectName: "card-front"
                            width: parent.width
                            text: row.front
                            color: Theme.text
                            font.pixelSize: Theme.fontMd
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            maximumLineCount: 1
                            textFormat: Text.PlainText
                        }
                        Text {
                            width: parent.width
                            text: row.back
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSm
                            elide: Text.ElideRight
                            maximumLineCount: 1
                            textFormat: Text.PlainText
                        }
                    }
                    Column {
                        id: meta
                        anchors.right: actions.left
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 180
                        spacing: 3
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: row.deck
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSm
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: row.dueText
                            color: row.dueNow ? Theme.accent : Theme.textFaint
                            font.pixelSize: Theme.fontXs
                            font.weight: row.dueNow ? Font.DemiBold : Font.Normal
                        }
                    }
                    Row {
                        id: actions
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        opacity: row.showActions ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
                        IconButton {
                            id: openButton
                            objectName: "card-open"
                            enabled: row.docPath !== ""
                            iconName: "arrow-square-out"
                            tip: row.docPath !== "" ? qsTr("Open page %1 of %2").arg(row.page + 1).arg(row.docTitle) : qsTr("Not made from a document")
                            onClicked: App.openFile(row.docPath, row.page)
                        }
                        IconButton {
                            id: editButton
                            objectName: "card-edit"
                            iconName: "pencil-simple"
                            tip: qsTr("Edit")
                            onClicked: Flashcards.edit(row.cardId)
                        }
                        IconButton {
                            id: deleteButton
                            objectName: "card-delete"
                            iconName: "trash"
                            tip: qsTr("Delete")
                            onClicked: view.page.confirmDelete(row.cardId, row.front)
                        }
                    }
                }
            }
        }

        EmptyState {
            anchors.centerIn: parent
            visible: view.page.overview.total === 0
            iconName: "cards"
            title: qsTr("No flashcards yet")
            text: qsTr("Select text in a document and press Ctrl+E to make a card from it.")
            actionText: qsTr("New card")
            actionIcon: "plus"
            onAction: view.page.newCard()
        }
        Column {
            objectName: "cards-no-match"
            anchors.centerIn: parent
            visible: view.page.overview.total > 0 && view.cards.count === 0
            spacing: 6
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                textFormat: Text.PlainText
                text: search.text !== "" ? qsTr("No card matches “%1”").arg(search.text) : qsTr("This deck has no cards")
                color: Theme.textMuted
                font.pixelSize: Theme.fontMd
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: search.text !== "" || view.cards.deck !== ""
                kind: "ghost"
                text: qsTr("Show every card")
                onClicked: {
                    search.clear()
                    view.showDeck("")
                }
            }
        }
    }
}
