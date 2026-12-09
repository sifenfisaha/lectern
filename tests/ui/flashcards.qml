// SPDX-License-Identifier: GPL-3.0-or-later
// Flashcards end to end: a card from selected text, a fill-in-the-blank card, a study session,
// the card browser (search, edit, delete, open), and an export for Anki.
import QtQuick
import Lectern

QtObject {
    id: scenario

    property var view: null
    property var page: null
    property int dueBefore: 0
    property real scrollBefore: 0
    property int tabBefore: 0
    readonly property string quote: "The quick brown fox jumps over the lazy dog"
    readonly property string question: "What does the quick brown fox jump over?"
    readonly property string clozeFront: "The quick brown _____ jumps over the lazy dog"
    readonly property string deck: "Two Column Sample"
    readonly property string exportPath: Driver.outputPath("two-column-sample.txt")

    /// A point of twocol.pdf, in PDF points, as window coordinates. The one page sits centred
    /// on the canvas with an 18 px margin, so the canvas height gives its scale.
    function point(x, y) {
        const scale = (view.contentHeight - 36) / 841.92
        const width = 594.96 * scale
        const left = (Math.max(view.width, width + 36) - width) / 2 - view.scrollX
        const top = 18 - view.scrollY
        return Driver.at(view, left + x * scale, top + y * scale)
    }

    /// The visible items with this name in reading order: top to bottom, then left to right.
    function ordered(name) {
        return Driver.findAll(name).sort((a, b) => {
            const p = Driver.center(a), q = Driver.center(b)
            return Math.abs(p.y - q.y) > 4 ? p.y - q.y : p.x - q.x
        })
    }

    function texts(name) {
        return ordered(name).map(item => item.text)
    }

    function themed(name, theme) {
        return [
            () => { App.theme = theme },
            () => 450,
            () => { Driver.shot(name + "-" + theme) },
            () => { App.theme = "light" },
            () => 450
        ]
    }

    property var steps: [].concat(
        // ---- Before any card ----
        [
            () => { App.theme = "light"; App.openPage("flashcards") },
            () => () => Driver.find("flashcards-empty") !== null,
            () => 300,
            () => {
                page = Driver.find("flashcards-page")
                Driver.check(Driver.find("flashcards-today") === null, "with no cards the page shows the empty state, not the study panel")
                Driver.shot("flashcards-0-empty-light")
            }
        ],
        themed("flashcards-0-empty", "dark"),

        // ---- A card from selected text ----
        [
            () => { App.openFile(Driver.fixture("twocol.pdf")) },
            () => () => { view = Driver.find("pdf-view"); return view !== null && view.pageCount > 0 },
            () => 900,
            () => {
                Driver.note("view " + view.width + "x" + view.height + " content " + view.contentWidth + "x" + view.contentHeight
                            + " zoom " + view.zoom + " scroll " + view.scrollX + "," + view.scrollY)
                // From "The quick" at the end of one line to "lazy dog" on the next.
                const from = point(241, 146.3)
                const to = point(233.5, 160.5)
                Driver.drag(from.x, from.y, to.x, to.y)
            },
            () => () => Driver.find("selection-bar") !== null,
            () => 250,
            () => {
                Driver.note("selected: " + JSON.stringify(view.selectedText))
                Driver.check(view.selectedText.startsWith("The quick") && view.selectedText.endsWith("lazy dog"),
                             "the drag selects “The quick … lazy dog”, got " + JSON.stringify(view.selectedText))
                scrollBefore = view.scrollY
                tabBefore = App.currentTab
                Driver.clickName("selection-card")
            },
            () => () => Driver.find("composer-front") !== null,
            () => 300,
            () => {
                Driver.check(Driver.find("composer-quote").text === quote,
                             "the editor shows the quote with the line break tidied away, got " + JSON.stringify(Driver.find("composer-quote").text))
                Driver.check(Driver.find("composer-back").text === quote, "the answer starts as the quote")
                Driver.check(Driver.find("composer-front").activeFocus, "typing starts in the question")
                Driver.check(Driver.find("composer-deck").text === deck, "the deck starts as the document's title, got " + Driver.find("composer-deck").text)
                Driver.check(Driver.find("composer-source").text.includes("page 1"), "the editor says where the quote is from")
                Driver.type(question)
            },
            () => 200,
            () => { Driver.shot("flashcards-1-composer-light") }
        ],
        themed("flashcards-1-composer", "dark"),
        [
            () => { Driver.key("Ctrl+Return") },
            () => () => Driver.find("composer-front") === null,
            () => 100,
            () => {
                const overview = Flashcards.overview()
                Driver.check(overview.total === 1, "Ctrl+Enter saves the card, total " + overview.total)
                Driver.check(Driver.find("toast") !== null && Driver.find("toast").message.includes(deck), "a toast confirms the card and names its deck")
                Driver.check(App.currentTab === tabBefore && view.activeFocus, "the reader is back in the document, ready for the keyboard")
                Driver.check(view.scrollY === scrollBefore && view.hasSelection, "the place and the selection are kept")
            },

            // ---- A fill-in-the-blank card, saved with "Save and add another" ----
            () => { Driver.key("Ctrl+E") },
            () => () => Driver.find("composer-quote") !== null,
            () => 300,
            () => {
                const field = Driver.find("composer-quote")
                const rect = field.positionToRectangle(quote.indexOf("fox") + 1)
                const at = Driver.at(field, rect.x, rect.y + rect.height / 2)
                Driver.doubleClick(at.x, at.y)
            },
            () => 200,
            () => {
                Driver.check(Driver.find("composer-quote").selectedText === "fox", "a double click selects a word of the quote")
                Driver.check(Driver.find("composer-blank").enabled, "Blank out is offered for the selection")
                Driver.clickName("composer-blank")
            },
            () => 200,
            () => {
                Driver.check(Driver.find("composer-front").text === clozeFront, "the front becomes the quote with a blank, got " + Driver.find("composer-front").text)
                Driver.check(Driver.find("composer-back").text === "fox", "the hidden word becomes the answer")
                Driver.shot("flashcards-2-composer-blank-light")
                Driver.clickName("composer-save-another")
            },
            () => 250,
            () => {
                Driver.check(Flashcards.overview().total === 2, "Save and add another saves the card")
                Driver.check(Driver.find("composer-added") !== null, "the editor counts what it added")
                Driver.check(Driver.find("composer-front").text === "" && Driver.find("composer-back").text === quote
                             && Driver.find("composer-front").activeFocus, "and is ready for one more card from the same quote")
                // Saving without a question is refused, with a reason.
                Driver.key("Ctrl+Return")
            },
            () => 150,
            () => {
                Driver.check(Flashcards.overview().total === 2 && Driver.find("composer-front") !== null, "a card without a question is not saved")
                Driver.check(Driver.find("composer-front-box").invalid, "the empty question is marked")
                Driver.key("Escape")
            },
            () => () => Driver.find("composer-front") === null,
            () => {
                Driver.check(Flashcards.overview().total === 2, "Esc closes the editor without saving")
            },

            // ---- The decks ----
            () => { App.openPage("flashcards") },
            () => () => Driver.find("flashcards-today") !== null,
            () => 300,
            () => {
                dueBefore = Flashcards.overview().due
                Driver.check(dueBefore === 2, "both new cards are due, got " + dueBefore)
                Driver.check(Driver.find("flashcards-due").text === "2", "the panel shows two cards to study")
                Driver.check(texts("deck-name").join() === deck, "the deck is listed, got " + texts("deck-name").join())
                Driver.shot("flashcards-3-decks-light")
            }
        ],
        themed("flashcards-3-decks", "dark"),

        // ---- Study ----
        [
            () => { Driver.clickName("flashcards-study-all") },
            () => () => Driver.find("study-front") !== null,
            () => 350,
            () => {
                Driver.check(Driver.find("study-front").text === question, "the oldest card comes first, question side up")
                Driver.check(Driver.find("study-back") === null, "the answer stays hidden until the card turns")
                Driver.check(Driver.find("study-left").text === "2 cards left", "the session counts what is left")
                Driver.shot("flashcards-4-study-front-light")
            }
        ],
        themed("flashcards-4-study-front", "dark"),
        [
            () => { Driver.key("Space") },
            () => () => Driver.find("study-back") !== null,
            () => 300,
            () => {
                Driver.check(Driver.find("study-back").text === quote, "Space turns the card to its answer")
                const intervals = texts("grade-interval")
                Driver.note("intervals: " + intervals.join(" | "))
                Driver.check(intervals.length === 4 && intervals[0] === "1 min" && intervals[1] === "5 min" && intervals[2] === "10 min"
                             && intervals[3].endsWith("days"), "each grade shows when the card would return")
                Driver.check(Driver.find("study-source") !== null, "the answer links to its page")
                Driver.shot("flashcards-5-study-back-light")
            }
        ],
        themed("flashcards-5-study-back", "dark"),
        themed("flashcards-5-study-back", "contrast"),
        [
            () => { Driver.clickName("grade-good") },
            () => 300,
            () => {
                const due = Flashcards.overview().due
                Driver.check(due === dueBefore - 1, "grading Good takes the card off the due list, " + dueBefore + " → " + due)
                Driver.check(Driver.find("study-left").text === "1 card left", "one card is left")
                Driver.check(Driver.find("study-front").text.includes("_____"), "the fill-in-the-blank card shows its blank")
                Driver.key("Space")
            },
            () => 300,
            () => {
                Driver.check(Driver.find("study-back").text.includes(">fox<"), "its answer is the sentence with the hidden word marked")
                Driver.shot("flashcards-6-study-cloze-light")
                Driver.key("1")
            },
            () => 300,
            () => {
                Driver.check(Driver.find("study-front") !== null && Driver.find("study-front").text.includes("_____")
                             && Driver.find("study-left").text === "1 card left", "a card graded Again comes back in the same session")
                Driver.key("Space")
            },
            () => 300,
            () => { Driver.key("4") },
            () => () => Driver.find("study-finished") !== null,
            () => 300,
            () => {
                Driver.check(Flashcards.overview().due === 0, "nothing is due after the session")
                Driver.check(Driver.find("study-summary").text === "You studied 2 cards.", "the summary counts cards, not grades: " + Driver.find("study-summary").text)
                Driver.shot("flashcards-7-finished-light")
                Driver.clickName("study-done")
            },
            () => () => Driver.find("flashcards-caught-up") !== null,
            () => 300,
            () => { Driver.shot("flashcards-8-caught-up-light") },

            // ---- The card browser ----
            () => { Driver.clickName("flashcards-view-cards") },
            () => () => Driver.find("cards-list") !== null && Driver.findAll("card-row").length === 2,
            () => 300,
            () => {
                Driver.check(texts("card-front").join(" | ") === clozeFront + " | " + question, "the browser lists both cards, newest first")
                Driver.shot("flashcards-9-browser-light")
            }
        ],
        themed("flashcards-9-browser", "dark"),
        [
            () => { Driver.clickName("cards-search") },
            () => { Driver.type("what does") },
            () => 200,
            () => {
                Driver.check(texts("card-front").join() === question, "a search narrows the list")
                Driver.key("Escape")
            },
            () => 200,
            () => {
                Driver.check(Driver.findAll("card-row").length === 2, "Esc in the search shows every card again")
                // Edit the older card.
                Driver.clickItem(ordered("card-edit")[1])
            },
            () => () => Driver.find("composer-front") !== null,
            () => 250,
            () => {
                Driver.check(Driver.find("composer-front").text === question, "Edit opens the card in the editor")
                Driver.key("Ctrl+A")
                Driver.type("What does the fox jump over?")
                Driver.key("Ctrl+Return")
            },
            () => () => Driver.find("composer-front") === null,
            () => 200,
            () => {
                Driver.check(texts("card-front")[1] === "What does the fox jump over?", "the edit shows in the list")
                Driver.clickItem(ordered("card-delete")[0])
            },
            () => () => Driver.find("delete-confirm") !== null,
            () => 250,
            () => {
                Driver.shot("flashcards-10-delete-light")
                Driver.clickName("delete-confirm")
            },
            () => 300,
            () => {
                Driver.check(Flashcards.overview().total === 1 && Driver.findAll("card-row").length === 1, "Delete removes the card after asking")
            },

            // ---- Export for Anki ----
            () => {
                Driver.check(page.exportDeck(deck, exportPath), "the deck is written to a file")
            },
            () => 100,
            () => {
                const expected = "#separator:tab\n#html:true\n#deck column:3\n"
                    + "What does the fox jump over?\t" + quote + "\t" + deck + "\n"
                const written = Driver.readFile(exportPath)
                Driver.check(written === expected, "the file is Anki's tab-separated text, got " + JSON.stringify(written))
            },

            // ---- Open a card's page ----
            () => { Driver.clickItem(ordered("card-open")[0]) },
            () => () => App.currentTab === tabBefore,
            () => { Driver.check(App.currentTab === tabBefore, "Open in document switches to the document's tab") },

            // ---- A card of one's own, with no document ----
            () => { App.openPage("flashcards") },
            () => 300,
            () => { Driver.clickName("flashcards-new") },
            () => () => Driver.find("composer-front") !== null,
            () => 250,
            () => {
                Driver.check(Driver.find("composer-quote") === null && Driver.find("composer-source") === null, "a card of one's own has no quote and no source")
                Driver.type("Capital of Ethiopia?")
                Driver.key("Tab")
                Driver.type("Addis Ababa")
            },
            () => { Driver.shot("flashcards-11-new-card-light") },
            () => { Driver.key("Ctrl+Return") },
            () => () => Driver.find("composer-front") === null,
            () => 200,
            () => {
                const overview = Flashcards.overview()
                Driver.check(overview.total === 2 && overview.due === 1, "the new card is saved and due")
                Driver.check(Flashcards.tidyQuote("hyphen-\nated words\n  and  ﬁne\nlines") === "hyphenated words and fine lines",
                             "selected text is tidied: broken words joined, ligatures spelled out, lines joined")
            }
        ]
    )
}
