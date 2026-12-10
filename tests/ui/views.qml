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
    /// Whether the toolbar is too narrow to show the three view buttons.
    function narrow() {
        return Driver.find("viewmode-" + ViewModes.Grid) === null
    }
    /// What a wide toolbar shows as buttons and a narrow one keeps in its More menu.
    readonly property var barButtons: ["viewmode-" + ViewModes.Single, "viewmode-" + ViewModes.Continuous, "viewmode-" + ViewModes.Grid,
                                       "tool-pan", "tool-strikeout", "undo", "redo"]
    property var steps: [
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => 600,
        () => {
            Driver.check(view.viewMode === ViewModes.Continuous, "a document opens in continuous view")
            const first = view.pageRectInView(0)
            const fitsWidth = first.x >= 0 && first.x + first.width <= view.width && first.width > view.width - 80
            // Which layout a window gets is decided here by its width, not by what the app chose
            // to show: a toolbar that hid its buttons in a wide window must fail.
            const width = view.Window.width
            const onBar = barButtons.filter(name => Driver.find(name) !== null)
            if (width >= 1300) {
                Driver.check(Math.abs(view.zoom - 1.25) < 0.01,
                             "in a window " + width + " wide a first look opens at 125%, got " + Math.round(view.zoom * 100) + "%")
                Driver.check(onBar.length === barButtons.length,
                             "and the toolbar has a button for each view, Pan, Strike through, Undo and Redo: " + onBar.length + " of " + barButtons.length)
            } else {
                Driver.check(Math.abs(view.zoom - 1.25) < 0.01 || (view.zoom < 1.25 && fitsWidth),
                             "a first look opens at 125%, or at the width of the window when that is smaller, got " + Math.round(view.zoom * 100) + "%")
            }
            if (width <= 800) {
                Driver.check(onBar.length === 0 && Driver.find("more-button") !== null,
                             "a window " + width + " wide keeps the views, Pan, Strike through, Undo and Redo in the More menu, " + onBar.length + " left on the bar")
            }
            Driver.check(view.pageCount === 16, "book.pdf has 16 pages, got " + view.pageCount)
            Driver.shot("views-continuous")
        },
        // Grid: four whole pages, two by two. A narrow toolbar keeps the view modes in its More menu.
        () => { Driver.clickName(narrow() ? "more-button" : "viewmode-" + ViewModes.Grid) },
        () => 400,
        () => {
            if (narrow()) {
                Driver.check(Driver.find("more-view-continuous").mark === true && Driver.find("more-view-grid").mark === false,
                             "the More menu marks the view in use")
                Driver.shot("views-more-menu")
                Driver.clickName("more-view-grid")
            }
        },
        () => 700,
        () => {
            Driver.check(view.viewMode === ViewModes.Grid, "the toolbar switches to grid view")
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
        () => { Driver.clickName(narrow() ? "more-button" : "viewmode-" + ViewModes.Single) },
        () => 400,
        () => {
            if (narrow())
                Driver.clickName("more-view-single")
        },
        () => 700,
        () => {
            Driver.check(view.viewMode === ViewModes.Single, "the toolbar switches to single view")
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
        },
        // Every tool is within reach of the pointer. A toolbar with no room for a button offers
        // it in the More menu.
        () => { Driver.clickName(Driver.find("tool-pan") ? "tool-pan" : "more-button") },
        () => 300,
        () => {
            if (Driver.find("more-tool-pan"))
                Driver.clickName("more-tool-pan")
        },
        () => 300,
        () => {
            Driver.check(view.tool === PdfView.Pan, "the pan tool can be picked with the pointer")
            Driver.clickName(Driver.find("tool-strikeout") ? "tool-strikeout" : "more-button")
        },
        () => 300,
        () => {
            if (Driver.find("more-tool-strikeout"))
                Driver.clickName("more-tool-strikeout")
        },
        () => 300,
        () => {
            Driver.check(view.tool === PdfView.Strikeout, "and so can the strike through tool")
            Driver.clickName("tool-select")
        },
        () => 300,
        () => Driver.check(view.tool === PdfView.Select, "the select button returns to selecting")
    ]
}
