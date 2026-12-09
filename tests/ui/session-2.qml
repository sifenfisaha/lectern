// SPDX-License-Identifier: GPL-3.0-or-later
// Second half: a fresh start brings back the tabs and each document's place.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var steps: [
        () => () => { view = Driver.find("pdf-view"); return App.tabs.count === 3 && view && view.pageCount === 16 },
        () => 900,
        () => {
            Driver.check(App.tabs.count === 3, "the three tabs came back")
            Driver.check(App.tabs.get(1).title === "Two Column Sample" && App.tabs.get(2).title === "The Lectern Handbook", "in the same order")
            Driver.check(App.currentTab === 2, "with the same tab in front")
            Driver.check(view.viewMode === ViewModes.Grid, "the book is in grid view again")
            Driver.check(Math.abs(view.zoom - 0.8) < 0.01, "at 80% zoom, got " + view.zoom.toFixed(3))
            Driver.check(view.currentPage === 8, "on page 9, got page " + (view.currentPage + 1))
            const left = JSON.parse(Driver.readFile(App.dataDirectory() + "/session-check.json"))
            Driver.check(Math.abs(view.scrollY - left.scrollY) < 1.5, "at the same scroll position: " + view.scrollY.toFixed(1) + " against " + left.scrollY.toFixed(1))
            Driver.shot("session-after")
            App.currentTab = 1
        },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount === 1 },
        () => 400,
        () => {
            Driver.check(view.viewMode === ViewModes.Continuous, "the other document kept its own view")
            Driver.check(App.library.length === 2, "the library lists both documents, got " + App.library.length)
        }
    ]
}
