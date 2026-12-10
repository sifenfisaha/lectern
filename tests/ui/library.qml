// SPDX-License-Identifier: GPL-3.0-or-later
// The library lists what was opened, with covers, and the tab keys move between tabs.
import QtQuick
import Lectern

QtObject {
    property var view: null
    readonly property var names: ["Color-And-Contrast.pdf", "Flashcard-Design.pdf", "Memory-Models.pdf", "Reading-Speed.pdf", "Spaced-Repetition.pdf", "Typography-Basics.pdf"]
    function ready(name) {
        const images = Driver.findAll(name)
        return images.length > 0 && images.every(image => image.status === Image.Ready)
    }
    property var steps: [
        () => { App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount === 1 },
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount === 16 },
        // Page thumbnails in the sidebar.
        () => { Driver.clickName("sidebar-toggle") },
        () => 300,
        () => { Driver.clickName("sidebar-panel-pages") },
        () => () => ready("page-thumbnail"),
        () => {
            Driver.check(Driver.findAll("page-thumbnail").length >= 4, "the pages panel shows thumbnails, " + Driver.findAll("page-thumbnail").length + " loaded")
            Driver.shot("library-page-thumbnails")
            Driver.clickName("sidebar-toggle")
        },
        // Tab keys.
        () => { Driver.clickItem(view); Driver.key("Alt+1") },
        () => 300,
        () => {
            Driver.check(App.currentTab === 0, "Alt+1 goes to the first tab, now at " + (App.currentTab + 1))
            Driver.key("Alt+3")
        },
        () => 300,
        () => {
            Driver.check(App.currentTab === 2, "Alt+3 goes to the third tab, now at " + (App.currentTab + 1))
            Driver.key("Ctrl+Tab")
        },
        () => 300,
        () => {
            Driver.check(App.currentTab === 0, "Ctrl+Tab wraps around to the first tab")
            Driver.key("Ctrl+Shift+Tab")
        },
        () => 300,
        () => { Driver.check(App.currentTab === 2, "Ctrl+Shift+Tab goes back") },
        // Six more documents, so the library is large enough to offer its filter.
        () => { for (const name of names) App.openFile(Driver.fixture("library/" + name)) },
        () => () => App.library.length === 8,
        () => { Driver.key("Alt+1") },
        // The library page.
        () => () => Driver.findAll("library-thumbnail").length === 8 && ready("library-thumbnail"),
        () => 300,
        () => {
            Driver.check(Driver.findAll("library-card").length === 8, "the library shows all eight documents, got " + Driver.findAll("library-card").length)
            Driver.check(ready("library-thumbnail"), "each card shows its cover")
            Driver.shot("library-cards")
            Driver.clickName("library-filter")
            Driver.type("handbook")
        },
        () => 400,
        () => {
            Driver.check(Driver.findAll("library-card").length === 1, "typing filters the library, got " + Driver.findAll("library-card").length)
            Driver.clickItem(Driver.findAll("library-card")[0])
        },
        () => 500,
        () => {
            Driver.check(App.currentTab === 2 && App.tabs.count === 9, "clicking a card goes to the tab that already shows the document")
            Driver.key("Ctrl+W")
        },
        () => 400,
        () => {
            Driver.check(App.tabs.count === 8, "Ctrl+W closes the tab")
            // The command palette finds a document by a few letters.
            Driver.key("Ctrl+K")
        },
        () => () => Driver.find("palette-field") !== null && Driver.find("palette-field").activeFocus,
        () => { Driver.type("lect hand") },
        () => 400,
        () => { Driver.shot("library-palette"); Driver.key("Return") },
        () => () => { view = Driver.find("pdf-view"); return App.tabs.count === 9 && view && view.pageCount === 16 },
        () => {
            Driver.check(App.tabs.count === 9 && view !== null && view.pageCount === 16,
                         "the command palette opens a library document from a few typed letters")
        }
    ]
}
