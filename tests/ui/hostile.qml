// SPDX-License-Identifier: GPL-3.0-or-later
// Text that a PDF brings with it cannot restyle the window or flood it.
//
// markup.pdf: its title, outline entry, notes and attachment say <font color="#ff0000">. Wherever
// they are shown, no pixel may come out red. An error toast is drawn first to prove the pixel
// count can see red at all.
// long.pdf: every string is over 5,000 characters. Labels are cut to 300, descriptions to 2,000
// and excerpts to 500, while the note itself stays whole because the reader may edit it.
// See tests/fixtures/hostile/make.py.
import QtQuick
import Lectern

QtObject {
    id: scenario

    property var view: null
    property double last: Date.now()
    property double worst: 0
    property Timer beat: Timer {
        interval: 5; repeat: true; running: true
        onTriggered: { const now = Date.now(); scenario.worst = Math.max(scenario.worst, now - scenario.last); scenario.last = now }
    }
    /// The longest the interface thread went without a turn since the last call, in ms.
    function stall() {
        const now = Date.now()
        const longest = Math.max(worst, now - last)
        worst = 0
        last = now
        return Math.round(longest)
    }
    function windowSize() {
        let root = Driver.find("tab-strip")
        while (root.parent)
            root = root.parent
        return Qt.size(root.width, root.height)
    }
    function redPixels() {
        const size = windowSize()
        return Driver.countColor(0, 0, size.width, size.height, "#ff0000", 100)
    }
    /// The longest text any visible Text item holds, as "length: start of the text".
    function longestText() {
        let longest = ""
        for (const item of Driver.findAllType("QQuickText")) {
            if (item.text.length > longest.length)
                longest = item.text
        }
        return longest
    }
    function checkNoRed(where) {
        const red = redPixels()
        Driver.check(red === 0, "markup in the PDF's strings is not drawn " + where + " (" + red + " red pixels)")
    }
    function checkBounded(where, limit) {
        const text = longestText()
        Driver.check(text.length <= limit + 1 && text.length > 0,
                     "no text " + where + " is longer than " + limit + " characters (longest " + text.length + ": " + text.slice(0, 24) + ")")
    }
    function activeName() {
        return App.activeView && App.activeView.session ? App.activeView.session.fileName : ""
    }
    function clickTextOnPage(words) {
        const r = view.rectOfText(0, words)
        const p = Driver.at(view, r.x + r.width / 2, r.y + r.height / 2)
        Driver.click(p.x, p.y)
    }

    property var steps: [
        // ---- The pixel count sees red ----
        () => { App.toast("The check must see this icon", "error") },
        () => () => Driver.find("toast") !== null,
        () => 400,
        () => { Driver.check(redPixels() > 0, "an error toast's icon counts as red (" + redPixels() + " pixels), so the next checks can fail") },
        () => () => Driver.find("toast") === null,

        // ---- A PDF whose strings carry markup ----
        () => { stall(); App.openFile(Driver.fixture("hostile/markup.pdf")) },
        () => () => activeName() === "markup.pdf" && App.activeView.pageCount > 0,
        () => 500,
        () => {
            view = App.activeView
            Driver.check(view.session.title.includes("<b>Bold</b>"), "the title keeps its characters: " + view.session.title)
            checkNoRed("in the tab")
            Driver.clickName("sidebar-toggle")
        },
        () => 400,
        () => { Driver.clickName("sidebar-panel-outline") },
        () => () => Driver.findAll("outline-row").length === 1,
        () => 300,
        () => { checkNoRed("in the outline"); Driver.shot("hostile-markup-outline"); Driver.clickName("sidebar-panel-annotations") },
        () => () => Driver.findAll("annotation-row").length === 2,
        () => 300,
        () => { checkNoRed("in the list of notes"); Driver.clickName("sidebar-panel-attachments") },
        () => () => Driver.findAll("attachment-row").length === 1,
        () => 300,
        () => { checkNoRed("in the list of attached files"); Driver.clickName("more-button") },
        () => () => Driver.find("more-details") !== null,
        () => { Driver.clickName("more-details") },
        () => () => Driver.find("details-close") !== null,
        () => 400,
        () => { checkNoRed("in the details dialog"); Driver.shot("hostile-markup-details"); Driver.key("Escape") },
        () => 400,
        () => { Driver.key("Ctrl+K") },
        () => () => Driver.find("palette-field") !== null && Driver.find("palette-field").activeFocus,
        () => { Driver.type("bold") },
        () => 500,
        () => { checkNoRed("in the command palette"); Driver.key("Escape") },
        () => 300,
        () => { App.openPage("home") },
        () => () => Driver.findAll("library-card").length === 1,
        () => 500,
        () => { checkNoRed("on the library card"); Driver.shot("hostile-markup-library") },

        // ---- A PDF whose strings are very long ----
        () => { stall(); App.openFile(Driver.fixture("hostile/long.pdf")) },
        () => () => activeName() === "long.pdf" && App.activeView.pageCount > 0,
        () => 500,
        () => {
            view = App.activeView
            Driver.note("opening long.pdf: longest stall " + stall() + " ms")
            Driver.check(view.session.title.length === 301 && view.session.title.startsWith("Title word"),
                         "the title is cut to 300 characters, got " + view.session.title.length)
            checkBounded("in the tabs", 300)
            Driver.clickName("sidebar-panel-outline")
        },
        () => () => Driver.findAll("outline-row").length === 1,
        () => 300,
        () => { checkBounded("in the outline", 300); Driver.clickName("sidebar-panel-annotations") },
        () => () => Driver.findAll("annotation-row").length === 2,
        () => 300,
        () => { checkBounded("in the list of notes", 500); Driver.clickName("sidebar-panel-attachments") },
        () => () => Driver.findAll("attachment-row").length === 1,
        () => 300,
        () => {
            const name = Driver.findAll("attachment-row")[0].name
            Driver.check(name.length === 301 && name.startsWith("nnn"), "the attached file's name is cut to 300 characters, got " + name.length)
            checkBounded("in the list of attached files", 2000)
            Driver.note("the three sidebar lists: longest stall " + stall() + " ms")
            Driver.clickName("sidebar-toggle")
        },
        () => 400,
        // The link's address is what the reader would open, so it is whole. What is shown of it is not.
        () => {
            const r = view.rectOfText(0, "A link sits")
            const p = Driver.at(view, r.x + 20, r.y + r.height / 2)
            Driver.move(p.x - 3, p.y)
            Driver.move(p.x, p.y)
        },
        () => () => Driver.find("link-chip") !== null,
        () => { checkBounded("where a link leads", 300); Driver.shot("hostile-long-link") },
        // A note is the reader's to edit: the editor holds all of it, the quote above it is an excerpt.
        () => { clickTextOnPage("Hostile strings") },
        () => () => Driver.find("annotation-note") !== null,
        () => 300,
        () => {
            Driver.check(Driver.find("annotation-note").text.length === 5008,
                         "the note's editor holds the whole comment, " + Driver.find("annotation-note").text.length + " characters")
            checkBounded("beside the editor", 500)
            Driver.key("Escape")
        },
        () => 300,
        () => { Driver.clickName("more-button") },
        () => () => Driver.find("more-details") !== null,
        () => { Driver.clickName("more-details") },
        () => () => Driver.find("details-close") !== null,
        () => 400,
        () => { checkBounded("in the details dialog", 2000); Driver.shot("hostile-long-details"); Driver.key("Escape") },
        () => 400,
        () => { Driver.key("Ctrl+K") },
        () => () => Driver.find("palette-field") !== null && Driver.find("palette-field").activeFocus,
        () => { Driver.type("title word") },
        () => 500,
        () => { checkBounded("in the command palette", 300); Driver.key("Escape") },
        () => 300,
        () => { stall(); App.openPage("home") },
        () => () => Driver.findAll("library-card").length === 2,
        () => 500,
        () => {
            checkBounded("on the library page", 300)
            Driver.note("the library page: longest stall " + stall() + " ms")
            // A notice from anywhere is short.
            App.toast("notice " + "word ".repeat(2000))
        },
        () => () => Driver.find("toast") !== null,
        () => { checkBounded("in a notice", 300); Driver.shot("hostile-long-library") },
    ]
}
