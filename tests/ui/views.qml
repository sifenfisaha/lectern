// SPDX-License-Identifier: GPL-3.0-or-later
// Single, continuous and 2x2 grid views, and zoom.
import QtQuick
import Lectern

QtObject {
    property var view: null
    function pagesInView() {
        let count = 0
        for (let p = 0; p < view.pageCount; ++p) {
            const r = view.pageRectInView(p)
            // A page counts when more than a sliver of it shows.
            if (r.width > 0 && r.x + r.width > 4 && r.y + r.height > 4 && r.x < view.width - 4 && r.y < view.height - 4)
                ++count
        }
        return count
    }
    property var steps: [
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => 600,
        () => {
            Driver.check(view.viewMode === ViewModes.Continuous, "a document opens in continuous view")
            Driver.check(Math.abs(view.zoom - 1.25) < 0.01, "a first look opens at 125% when fitting the width would be larger, got " + Math.round(view.zoom * 100) + "%")
            Driver.check(view.pageCount === 16, "book.pdf has 16 pages, got " + view.pageCount)
            Driver.shot("views-continuous")
        },
        // Grid: four whole pages, two by two.
        () => { Driver.clickName("viewmode-" + ViewModes.Grid) },
        () => 700,
        () => {
            Driver.check(view.viewMode === ViewModes.Grid, "the grid button switches to grid view")
            view.zoomMode = ViewModes.FitPage
            view.scrollToStart()
        },
        () => 700,
        () => {
            const a = view.pageRectInView(0), b = view.pageRectInView(1), c = view.pageRectInView(2), d = view.pageRectInView(3)
            Driver.check(Math.abs(a.y - b.y) < 1 && b.x > a.x + a.width - 1, "pages 1 and 2 sit side by side")
            Driver.check(Math.abs(c.x - a.x) < 1 && c.y > a.y + a.height - 1, "page 3 sits under page 1")
            Driver.check(d.y + d.height <= view.height + 1 && a.y >= -1, "fit page shows all four pages of the grid at once")
            Driver.check(pagesInView() === 4, "exactly four pages are in view, got " + pagesInView())
            Driver.shot("views-grid")
        },
        // Single: one page, and the keys turn pages.
        () => { Driver.clickName("viewmode-" + ViewModes.Single) },
        () => 700,
        () => {
            Driver.check(view.viewMode === ViewModes.Single, "the single page button switches to single view")
            Driver.check(pagesInView() === 1, "one page is in view, got " + pagesInView())
            Driver.shot("views-single")
            Driver.clickItem(view)
            Driver.key("PgDown")
        },
        () => 500,
        () => {
            Driver.check(view.currentPage === 1, "Page Down turns to page 2 in single view, at " + (view.currentPage + 1))
            Driver.check(pagesInView() === 1, "still one page in view")
            Driver.key("Ctrl+2")
        },
        () => 600,
        () => {
            Driver.check(view.viewMode === ViewModes.Continuous, "Ctrl+2 returns to continuous view")
            Driver.check(view.currentPage === 1, "changing the view keeps the page, at " + (view.currentPage + 1))
        },
        // Zoom with the buttons, the menu and Ctrl+wheel.
        () => { view.zoom = 1.0 },
        () => 500,
        () => { Driver.clickName("zoom-in") },
        () => 500,
        () => {
            Driver.check(Math.abs(view.zoom - 1.1) < 0.01, "zoom in steps to 110%, got " + view.zoom)
            const p = Driver.center(view)
            Driver.wheel(p.x, p.y, 1, Qt.ControlModifier)
        },
        () => 600,
        () => {
            Driver.check(view.zoom > 1.25, "Ctrl+wheel zooms in, got " + view.zoom)
            Driver.clickName("zoom-label")
        },
        () => 400,
        () => { Driver.shot("views-zoom-menu"); Driver.clickName("zoom-fit-width") },
        () => 600,
        () => {
            Driver.check(view.zoomMode === ViewModes.FitWidth, "the zoom menu sets fit width")
            const r = view.pageRectInView(view.currentPage)
            Driver.check(r.width > view.width - 60 && r.width <= view.width, "fit width fills the view, page is " + Math.round(r.width) + " of " + Math.round(view.width))
        }
    ]
}
