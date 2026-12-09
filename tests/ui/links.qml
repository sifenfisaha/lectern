// SPDX-License-Identifier: GPL-3.0-or-later
// Links inside the document jump, and back and forward retrace the jumps.
import QtQuick
import Lectern

QtObject {
    property var view: null
    function clickText(page, words) {
        const r = view.rectOfText(page, words)
        const p = Driver.at(view, r.x + r.width / 2, r.y + r.height / 2)
        Driver.click(p.x, p.y)
        return r.width > 0
    }
    property var steps: [
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => { view.viewMode = ViewModes.Single; view.zoomMode = ViewModes.FitPage; view.goToPage(1) },
        () => () => view.currentPage === 1 && view.rectOfText(1, "Chapter 3. Structure").width > 0,
        () => 500,
        () => {
            const r = view.rectOfText(1, "Chapter 3. Structure")
            const p = Driver.at(view, r.x + r.width / 2, r.y + r.height / 2)
            Driver.move(p.x, p.y)
        },
        () => 300,
        () => {
            Driver.check(Driver.find("link-chip") !== null, "hovering a link shows where it leads")
            Driver.shot("links-hover")
            Driver.check(clickText(1, "Chapter 3. Structure"), "the contents page lists chapter 3")
        },
        () => 700,
        () => {
            Driver.check(view.currentPage === 9, "the link opens chapter 3 on page 10, now on page " + (view.currentPage + 1))
            Driver.check(view.canGoBack, "back is available after following a link")
            Driver.clickName("nav-back")
        },
        () => 700,
        () => {
            Driver.check(view.currentPage === 1, "back returns to the contents page, now on page " + (view.currentPage + 1))
            Driver.check(view.canGoForward, "forward is available after going back")
            Driver.key("Alt+Right")
        },
        () => 700,
        () => {
            Driver.check(view.currentPage === 9, "Alt+Right goes forward to chapter 3 again, now on page " + (view.currentPage + 1))
            Driver.key("Alt+Left")
        },
        () => 700,
        () => {
            Driver.check(view.currentPage === 1, "Alt+Left goes back")
            Driver.check(clickText(1, "Chapter 4. Listening"), "the contents page lists chapter 4")
        },
        () => 700,
        () => {
            Driver.check(view.currentPage === 12, "a second link opens chapter 4 on page 13, now on page " + (view.currentPage + 1))
            Driver.check(!view.canGoForward, "following a new link drops the forward history")
            view.goBack()
        },
        () => 600,
        // A web link is handed to the desktop. A scripted run only reports it.
        () => { Driver.check(clickText(1, "Project home page"), "the contents page has a web link") },
        () => () => Driver.find("toast") !== null,
        () => {
            Driver.check(view.currentPage === 1, "a web link does not move the page")
            Driver.shot("links-web")
        }
    ]
}
