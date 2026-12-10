// SPDX-License-Identifier: GPL-3.0-or-later
// The card editor. It opens on selected text with the quote in place (App.flashcardRequested),
// on an existing card (Flashcards.editRequested), and with nothing at all for a card of one's own.
import QtQuick
import QtQuick.Templates as T
import Lectern

Item {
    id: composer

    Connections {
        target: App
        function onFlashcardRequested(session, page, quote) {
            sheet.compose(session, page, quote)
        }
    }
    Connections {
        target: Flashcards
        function onEditRequested(id) {
            sheet.editCard(id)
        }
        function onChanged() {
            composer.showDue()
        }
    }

    // The number of cards due sits on the rail's flashcards button. Cards fall due as time
    // passes, so it is counted again every minute.
    function showDue() {
        App.setBadge("flashcards", Flashcards.overview().due ?? 0)
    }
    Timer {
        interval: 60000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: composer.showDue()
    }

    // A bordered box with a text area that scrolls once it reaches its height.
    component Area: Rectangle {
        id: box

        property alias field: area
        property int minHeight: 64
        property int maxHeight: 150
        property bool invalid: false

        implicitHeight: Math.min(Math.max(minHeight, area.contentHeight + 20), maxHeight)
        radius: Theme.radius
        color: Theme.sunken
        border.width: area.activeFocus ? Theme.focusRing : 1
        border.color: invalid ? Theme.danger : area.activeFocus ? Theme.accent : Theme.border
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }

        Scroller {
            id: scroll
            anchors.fill: parent
            anchors.margins: 1
            contentHeight: area.height

            function reveal(rect) {
                if (contentY > rect.y)
                    contentY = rect.y
                else if (contentY + height < rect.y + rect.height + 10)
                    contentY = rect.y + rect.height + 10 - height
            }

            TextArea {
                id: area
                width: scroll.width
                height: Math.max(scroll.height, contentHeight + topPadding + bottomPadding)
                bare: true
                padding: 9
                rightPadding: 14
                onCursorRectangleChanged: scroll.reveal(cursorRectangle)
                // In a form, Tab goes to the next field rather than into the text.
                Keys.onTabPressed: area.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                Keys.onBacktabPressed: area.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
            }
        }
    }

    component FieldLabel: Text {
        textFormat: Text.PlainText
        color: Theme.textMuted
        font.pixelSize: Theme.fontSm
        font.weight: Font.Medium
    }

    Popover {
        id: sheet
        objectName: "card-composer"

        /// The card being edited, or 0 for a new card.
        property real cardId: 0
        property real docId: 0
        property int page: -1
        property string docTitle
        property string quote
        /// Cards saved with "Save and add another" since the editor opened.
        property int added: 0
        property var deckNames: []
        /// What the reader typed in the deck field, to narrow the deck choices.
        property string deckFilter
        /// "front" or "back" while that side is missing on an attempt to save.
        property string missing
        readonly property bool editing: cardId > 0
        readonly property string blankMark: Flashcards.blankMark
        readonly property string selectedQuote: quoteBox.field.selectedText.trim()
        readonly property string deckName: deckField.text.trim()
        readonly property bool newDeck: deckName !== "" && !deckNames.some(name => name.toLowerCase() === deckName.toLowerCase())
        readonly property var deckChoices: {
            const needle = deckFilter.trim().toLowerCase()
            return deckNames.filter(name => needle === "" || name.toLowerCase().includes(needle)).slice(0, 12)
        }

        parent: T.Overlay.overlay
        x: Math.round((parent.width - width) / 2)
        y: Math.round(Math.max(24, Math.min(parent.height * 0.1, parent.height - height - 24)))
        width: Math.min(600, parent.width - 48)
        padding: 0
        modal: true
        dim: true
        focus: true
        closePolicy: T.Popup.CloseOnEscape

        T.Overlay.modal: Rectangle {
            color: Theme.scrim
        }

        function reset(card) {
            added = 0
            missing = ""
            deckFilter = ""
            deckNames = Flashcards.decks()
            frontBox.field.text = card.front
            backBox.field.text = card.back
            deckField.text = card.deck
            quoteBox.field.deselect()
            body.contentY = 0
            open()
            frontBox.field.forceActiveFocus()
            frontBox.field.cursorPosition = frontBox.field.length
        }

        function compose(session, pageNumber, text) {
            cardId = 0
            docId = session ? App.docId(session) : 0
            page = session ? pageNumber : -1
            docTitle = session ? session.title : ""
            quote = Flashcards.tidyQuote(text)
            reset({ front: "", back: quote, deck: Flashcards.defaultDeck(docId, docTitle) })
        }

        function editCard(id) {
            const card = Flashcards.card(id)
            if (card.id === undefined)
                return
            cardId = card.id
            docId = card.doc
            page = card.page
            docTitle = card.docTitle
            quote = card.quote
            reset(card)
        }

        /// Hides the words selected in the quote: the front becomes the quote with a blank and
        /// the back the hidden words.
        function blank() {
            const field = quoteBox.field
            const chosen = field.text.slice(field.selectionStart, field.selectionEnd)
            const hidden = chosen.trim()
            if (hidden === "")
                return
            const start = field.selectionStart + chosen.search(/\S/)
            const end = start + hidden.length
            frontBox.field.text = field.text.slice(0, start) + blankMark + field.text.slice(end)
            backBox.field.text = hidden
            missing = ""
            frontBox.field.forceActiveFocus()
            frontBox.field.cursorPosition = start + blankMark.length
        }

        function save(another) {
            const front = frontBox.field.text.trim()
            const back = backBox.field.text.trim()
            if (front === "" || back === "") {
                missing = front === "" ? "front" : "back"
                const box = front === "" ? frontBox : backBox
                box.field.forceActiveFocus()
                return
            }
            // A deck typed in other letter case is the deck that exists.
            const existing = deckNames.find(name => name.toLowerCase() === deckName.toLowerCase())
            const deck = existing ?? (deckName !== "" ? deckName : Flashcards.defaultDeck(docId, docTitle))
            if (editing) {
                if (!Flashcards.updateCard(cardId, front, back, deck)) {
                    App.toast(qsTr("The card could not be saved"), "error")
                    return
                }
                close()
                App.toast(qsTr("Card saved"), "success")
                return
            }
            if (Flashcards.addCard(docId, page, front, back, quote, deck) === 0) {
                App.toast(qsTr("The card could not be saved"), "error")
                return
            }
            if (another) {
                added += 1
                missing = ""
                deckNames = Flashcards.decks()
                deckField.text = deck
                frontBox.field.text = ""
                backBox.field.text = quote
                quoteBox.field.deselect()
                frontBox.field.forceActiveFocus()
            } else {
                close()
                App.toast(qsTr("Card added to %1").arg(deck), "success")
            }
        }

        // Back to the page the reader came from, ready for the keyboard again.
        onClosed: {
            if (App.activeView)
                App.activeView.forceActiveFocus()
        }

        contentItem: Column {
            Shortcut {
                sequences: ["Ctrl+Return", "Ctrl+Enter"]
                enabled: sheet.opened
                onActivated: sheet.save(false)
            }
            Shortcut {
                sequences: ["Ctrl+Shift+Return", "Ctrl+Shift+Enter"]
                enabled: sheet.opened && !sheet.editing
                onActivated: sheet.save(true)
            }
            Shortcut {
                sequence: "Ctrl+B"
                enabled: sheet.opened && sheet.selectedQuote !== ""
                onActivated: sheet.blank()
            }

            // ---- Header ----
            Item {
                id: header
                width: parent.width
                height: 64
                Rectangle {
                    id: badge
                    x: 20
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 32
                    radius: Theme.radius
                    color: Theme.accentSoft
                    Icon {
                        anchors.centerIn: parent
                        name: sheet.editing ? "pencil-simple" : "cards"
                        size: 17
                        color: Theme.accent
                    }
                }
                Column {
                    anchors.left: badge.right
                    anchors.leftMargin: 12
                    anchors.right: closeButton.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text {
                        textFormat: Text.PlainText
                        text: sheet.editing ? qsTr("Edit flashcard") : qsTr("New flashcard")
                        color: Theme.text
                        font.pixelSize: Theme.fontLg
                        font.weight: Font.DemiBold
                    }
                    Text {
                        objectName: "composer-source"
                        width: parent.width
                        visible: sheet.docTitle !== ""
                        textFormat: Text.PlainText
                        text: sheet.page >= 0 ? qsTr("%1  ·  page %2").arg(sheet.docTitle).arg(sheet.page + 1) : sheet.docTitle
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                        elide: Text.ElideMiddle
                    }
                }
                IconButton {
                    id: closeButton
                    objectName: "composer-close"
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "x"
                    tip: qsTr("Close without saving")
                    shortcut: "Esc"
                    onClicked: sheet.close()
                }
            }

            // ---- The card ----
            Scroller {
                id: body
                width: parent.width
                height: Math.min(form.implicitHeight, (sheet.parent ? sheet.parent.height : 0) - 48 - header.height - footer.height)
                contentHeight: form.implicitHeight

                Column {
                    id: form
                    x: 20
                    width: body.width - 40
                    topPadding: 2
                    bottomPadding: 20
                    spacing: 16

                    Column {
                        width: parent.width
                        visible: sheet.quote !== ""
                        spacing: 8

                        Area {
                            id: quoteBox
                            objectName: "composer-quote-box"
                            width: parent.width
                            minHeight: 0
                            maxHeight: 128
                            color: Theme.highContrast ? Theme.sunken : Qt.alpha(Theme.accentSoft, Theme.dark ? 0.55 : 0.6)
                            border.width: field.activeFocus ? Theme.focusRing : 0
                            field.objectName: "composer-quote"
                            field.text: sheet.quote
                            field.readOnly: true
                            field.selectByKeyboard: true
                            field.persistentSelection: true
                            field.leftPadding: 16
                            field.color: Theme.text
                            field.font.italic: true
                            Rectangle {
                                x: 6
                                y: 9
                                width: 3
                                height: parent.height - 18
                                radius: 1.5
                                color: Theme.accent
                                opacity: 0.7
                            }
                        }
                        Item {
                            width: parent.width
                            height: Theme.control
                            Button {
                                id: blankButton
                                objectName: "composer-blank"
                                anchors.verticalCenter: parent.verticalCenter
                                enabled: sheet.selectedQuote !== ""
                                iconName: "brackets-square"
                                text: qsTr("Blank out")
                                tip: qsTr("Hide the selected words to make a fill-in-the-blank card")
                                shortcut: "Ctrl+B"
                                onClicked: sheet.blank()
                            }
                            Text {
                                anchors.left: blankButton.right
                                anchors.leftMargin: 12
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: sheet.selectedQuote === ""
                                    ? qsTr("Select words in the quote to hide them on the front")
                                    : qsTr("“%1” becomes the answer").arg(sheet.selectedQuote)
                                color: sheet.selectedQuote === "" ? Theme.textFaint : Theme.textMuted
                                font.pixelSize: Theme.fontSm
                                elide: Text.ElideMiddle
                            }
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 6
                        FieldLabel { text: qsTr("Question") }
                        Area {
                            id: frontBox
                            objectName: "composer-front-box"
                            width: parent.width
                            invalid: sheet.missing === "front" && field.text.trim() === ""
                            field.objectName: "composer-front"
                            field.placeholderText: qsTr("What should this card ask?")
                            field.font.pixelSize: Theme.fontLg
                        }
                        Text {
                            visible: frontBox.invalid
                            textFormat: Text.PlainText
                            text: qsTr("Write a question, or blank out words of the quote.")
                            color: Theme.danger
                            font.pixelSize: Theme.fontSm
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 6
                        FieldLabel { text: qsTr("Answer") }
                        Area {
                            id: backBox
                            objectName: "composer-back-box"
                            width: parent.width
                            invalid: sheet.missing === "back" && field.text.trim() === ""
                            maxHeight: 170
                            field.objectName: "composer-back"
                            field.placeholderText: qsTr("What the card should bring back to mind")
                        }
                        Text {
                            visible: backBox.invalid
                            textFormat: Text.PlainText
                            text: qsTr("A card needs an answer.")
                            color: Theme.danger
                            font.pixelSize: Theme.fontSm
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 6
                        FieldLabel { text: qsTr("Deck") }
                        TextField {
                            id: deckField
                            objectName: "composer-deck"
                            width: parent.width
                            rightPadding: newDeckTag.visible ? newDeckTag.width + 16 : 10
                            placeholderText: qsTr("Deck name")
                            onTextEdited: sheet.deckFilter = text
                            onAccepted: sheet.save(false)
                            Rectangle {
                                id: newDeckTag
                                anchors.right: parent.right
                                anchors.rightMargin: 6
                                anchors.verticalCenter: parent.verticalCenter
                                visible: sheet.newDeck
                                width: newDeckText.implicitWidth + 14
                                height: 20
                                radius: 10
                                color: Theme.accentSoft
                                Text {
                                    id: newDeckText
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: qsTr("New deck")
                                    color: Theme.accent
                                    font.pixelSize: Theme.fontXs
                                    font.weight: Font.Medium
                                }
                            }
                        }
                        Flow {
                            width: parent.width
                            visible: sheet.deckChoices.length > 0
                            spacing: 6
                            topPadding: 2
                            Repeater {
                                model: sheet.deckChoices
                                Chip {
                                    required property string modelData
                                    objectName: "composer-deck-choice"
                                    text: modelData
                                    iconName: "cards"
                                    checked: modelData.toLowerCase() === sheet.deckName.toLowerCase()
                                    onClicked: {
                                        deckField.text = modelData
                                        sheet.deckFilter = ""
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ---- Actions ----
            Item {
                id: footer
                width: parent.width
                height: 60
                Divider {
                    width: parent.width
                }
                Row {
                    x: 20
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    visible: sheet.added === 0
                    Kbd { anchors.verticalCenter: parent.verticalCenter; text: "Ctrl+Enter" }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        rightPadding: 8
                        textFormat: Text.PlainText
                        text: qsTr("save")
                        color: Theme.textFaint
                        font.pixelSize: Theme.fontSm
                    }
                    Kbd { anchors.verticalCenter: parent.verticalCenter; text: "Esc" }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("cancel")
                        color: Theme.textFaint
                        font.pixelSize: Theme.fontSm
                    }
                }
                Row {
                    objectName: "composer-added"
                    x: 20
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    visible: sheet.added > 0
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "check-circle"
                        filled: true
                        size: 16
                        color: Theme.success
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: sheet.added === 1 ? qsTr("1 card added") : qsTr("%1 cards added").arg(sheet.added)
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Button {
                        objectName: "composer-save-another"
                        visible: !sheet.editing
                        text: qsTr("Save and add another")
                        tip: qsTr("Keep the quote for one more card")
                        shortcut: "Ctrl+Shift+Enter"
                        onClicked: sheet.save(true)
                    }
                    Button {
                        objectName: "composer-save"
                        kind: "primary"
                        text: sheet.editing ? qsTr("Save changes") : qsTr("Save card")
                        shortcut: "Ctrl+Enter"
                        onClicked: sheet.save(false)
                    }
                }
            }
        }
    }
}
