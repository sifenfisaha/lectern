// SPDX-License-Identifier: GPL-3.0-or-later
// A PDF made of page images gets its text read automatically, so it can be searched and selected.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var page: null
    property int waited: 0
    property var steps: [
        () => { App.openFile(Driver.fixture("scanned.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => {
            page = Driver.find("document-page")
            Driver.check(Driver.run("pdftotext", [Driver.fixture("scanned.pdf"), "-"]).trim() === "", "the fixture has no text layer of its own")
        },
        () => 1200,
        () => { Driver.shot("ocr-reading"); waited = 0 },
        // Reading a scanned page takes about a second on an idle machine. Nothing asks for the
        // second page: the document is read through on its own.
        () => () => page.session.text.complete || ++waited > 200,
        () => () => page.session.text.complete || ++waited > 400,
        () => () => page.session.text.complete,
        () => {
            Driver.check(page.session.text.scanned, "the document is recognised as scanned")
            Driver.check(page.session.text.indexedPages === view.pageCount, "every page was read: " + page.session.text.indexedPages + " of " + view.pageCount)
            Driver.clickItem(view)
            Driver.key("Ctrl+F")
        },
        () => () => Driver.find("find-field") !== null && Driver.find("find-field").activeFocus,
        () => { Driver.type("report") },
        () => () => page.finder.count > 0 && !page.finder.busy,
        () => 600,
        () => {
            Driver.check(page.finder.count >= 1, "a word of the scan is found: " + page.finder.count + " matches")
            Driver.shot("ocr-search")
            Driver.key("Escape")
            view.selectAll()
        },
        () => 500,
        () => {
            const text = view.selectedText
            Driver.check(text.length > 200, "the scanned page's text can be selected, " + text.length + " characters")
            Driver.note("first words read from the scan: " + text.slice(0, 90).replace(/\n/g, " "))
            Driver.shot("ocr-selected")
        }
    ]
}
