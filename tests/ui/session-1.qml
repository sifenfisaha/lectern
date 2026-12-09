// SPDX-License-Identifier: GPL-3.0-or-later
// First half of the restore check: leave two documents open in a particular state.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var steps: [
        () => { App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount === 1 },
        () => 300,
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount === 16 },
        () => 400,
        () => { view.viewMode = ViewModes.Grid; view.zoom = 0.8 },
        () => 500,
        () => { view.goToPage(8) },
        () => 900,
        () => {
            Driver.check(App.tabs.count === 3 && App.currentTab === 2, "three tabs are open with the book in front")
            Driver.check(view.currentPage === 8 && Math.abs(view.zoom - 0.8) < 0.01 && view.viewMode === ViewModes.Grid,
                         "the book is in grid view at 80% on page 9")
            // The second run compares against this.
            App.writeTextFile(App.dataDirectory() + "/session-check.json",
                              JSON.stringify({ scrollY: view.scrollY, scrollX: view.scrollX, page: view.currentPage }))
            Driver.note("left at scroll " + view.scrollY.toFixed(1))
            Driver.shot("session-before")
        },
        () => 900
    ]
}
