// SPDX-License-Identifier: GPL-3.0-or-later
// The Flashcards tab: the decks and what is due in each, a study session, and every card to
// search, edit, delete or export.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: page

    property bool active: false
    /// "decks", "cards" or "study".
    property string mode: "decks"
    /// Flashcards.overview(), read again whenever cards change.
    property var overview: ({ total: 0, due: 0, fresh: 0, reviewedToday: 0, nextDue: -1, decks: [] })
    readonly property var deckNames: overview.decks.map(deck => deck.name)
    readonly property alias review: review
    readonly property alias cards: cardList
    /// Where the column of content sits, shared by the views.
    readonly property real columnWidth: Math.min(960, width - 64)

    objectName: "flashcards-page"
    color: Theme.window

    function refresh() {
        overview = Flashcards.overview()
    }

    function newCard() {
        App.requestFlashcard(null, -1, "")
    }

    function study(deck) {
        review.start(deck)
        mode = "study"
    }

    function browse(deck) {
        browseView.showDeck(deck)
        mode = "cards"
    }

    function deckSize(deck) {
        if (deck === "")
            return overview.total
        const found = overview.decks.find(entry => entry.name === deck)
        return found ? found.total : 0
    }

    /// Writes a deck (every deck when empty) as a file Anki imports. The dialog calls it with
    /// the chosen file; scripted runs call it with a path.
    function exportDeck(deck, path) {
        const count = deckSize(deck)
        if (!App.writeTextFile(path, Flashcards.ankiText(deck))) {
            App.toast(qsTr("%1 could not be written").arg(App.fileName(App.localPath(path))), "error")
            return false
        }
        App.toast(count === 1 ? qsTr("Exported 1 card to %1").arg(App.fileName(App.localPath(path)))
                              : qsTr("Exported %1 cards to %2").arg(count).arg(App.fileName(App.localPath(path))), "success")
        return true
    }

    function chooseExport(deck) {
        exportDialog.deck = deck
        exportDialog.open()
    }

    function confirmDelete(id, front) {
        deleteDialog.cardId = id
        deleteDialog.front = front
        deleteDialog.open()
    }

    Component.onCompleted: refresh()
    onActiveChanged: {
        if (!active)
            return
        refresh()
        cardList.reload()
    }

    Connections {
        target: Flashcards
        function onChanged() {
            page.refresh()
        }
    }
    // Cards fall due while the page is open.
    Timer {
        interval: 60000
        repeat: true
        running: page.active && page.mode !== "study"
        onTriggered: {
            page.refresh()
            cardList.reload()
        }
    }

    FlashcardReview {
        id: review
    }
    FlashcardList {
        id: cardList
    }

    // ---- Header ----

    Item {
        id: header
        x: Math.round((page.width - page.columnWidth) / 2)
        y: 40
        width: page.columnWidth
        height: 44
        visible: page.mode !== "study"

        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                textFormat: Text.PlainText
                text: qsTr("Flashcards")
                color: Theme.text
                font.pixelSize: Theme.font2xl
                font.letterSpacing: -0.4
                font.weight: Font.DemiBold
            }
            Text {
                objectName: "flashcards-summary"
                textFormat: Text.PlainText
                text: {
                    const total = page.overview.total
                    const decks = page.overview.decks.length
                    if (total === 0)
                        return qsTr("Cards you make from what you read")
                    const cards = total === 1 ? qsTr("1 card") : qsTr("%1 cards").arg(total)
                    return decks === 1 ? qsTr("%1 in 1 deck").arg(cards) : qsTr("%1 in %2 decks").arg(cards).arg(decks)
                }
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
            }
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Segmented {
                objectName: "flashcards-view"
                visible: page.overview.total > 0
                value: page.mode
                options: [
                    { value: "decks", icon: "stack", text: qsTr("Decks") },
                    { value: "cards", icon: "list-bullets", text: qsTr("All cards") }
                ]
                onActivated: value => page.mode = value
            }
            Button {
                objectName: "flashcards-new"
                iconName: "plus"
                text: qsTr("New card")
                onClicked: page.newCard()
            }
        }
    }

    // ---- Views ----

    FlashcardsDeckView {
        id: deckView
        objectName: "flashcards-decks"
        page: page
        anchors.fill: parent
        anchors.topMargin: header.y + header.height + 24
        visible: page.mode === "decks"
    }

    FlashcardsBrowseView {
        id: browseView
        objectName: "flashcards-cards"
        page: page
        anchors.fill: parent
        anchors.topMargin: header.y + header.height + 24
        visible: page.mode === "cards"
    }

    FlashcardsStudyView {
        id: studyView
        objectName: "flashcards-study"
        page: page
        anchors.fill: parent
        visible: page.mode === "study"
    }

    // ---- Dialogs ----

    Dialog {
        id: deleteDialog
        objectName: "delete-dialog"

        property real cardId: 0
        property string front

        title: qsTr("Delete this card?")
        bodyWidth: 380

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: "“" + deleteDialog.front + "”"
            color: Theme.text
            font.pixelSize: Theme.fontMd
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("Its review history goes with it. This cannot be undone.")
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            wrapMode: Text.Wrap
        }
        Shortcut {
            sequences: ["Return", "Enter"]
            enabled: deleteDialog.opened
            onActivated: deleteConfirm.clicked()
        }
        actions: [
            Button {
                objectName: "delete-cancel"
                text: qsTr("Cancel")
                onClicked: deleteDialog.close()
            },
            Button {
                id: deleteConfirm
                objectName: "delete-confirm"
                kind: "danger"
                iconName: "trash"
                text: qsTr("Delete")
                onClicked: {
                    deleteDialog.close()
                    if (Flashcards.removeCard(deleteDialog.cardId))
                        App.toast(qsTr("Card deleted"))
                    else
                        App.toast(qsTr("The card could not be deleted"), "error")
                }
            }
        ]
    }

    FileDialog {
        id: exportDialog
        property string deck
        title: deck === "" ? qsTr("Export every card for Anki") : qsTr("Export “%1” for Anki").arg(deck)
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text files for Anki (*.txt)"), qsTr("All files (*)")]
        onAccepted: page.exportDeck(deck, selectedFile)
    }
}
