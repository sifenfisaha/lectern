// SPDX-License-Identifier: GPL-3.0-or-later
// Time spent on a page is recorded and shows in the library.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var tracker: null
    property var steps: [
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => {
            tracker = Driver.find("document-page").tracker
            view.goToPage(2)
        },
        // A press stops a glide, so wait for the page before touching the view.
        () => () => view.currentPage === 2 && !view.moving,
        () => { Driver.clickItem(view) },
        () => 1500,
        () => { Driver.check(tracker.active, "the tracker runs while the document is in front") },
        () => 3200,
        () => {
            Driver.check(tracker.seconds >= 3, "the tracker counts the seconds on the page, " + tracker.seconds)
            // Leaving the tab writes the time down.
            App.openPage("home")
        },
        () => 600,
        () => {
            const entry = App.library.find(d => d.title === "The Lectern Handbook")
            Driver.check(entry !== undefined && entry.seconds >= 3, "the library shows at least 3 seconds read, got " + (entry ? entry.seconds : "no entry"))
            Driver.check(entry !== undefined && entry.page === 2, "and remembers the page, got " + (entry ? entry.page : "none"))
            Driver.shot("reading-library")
        }
    ]
}
