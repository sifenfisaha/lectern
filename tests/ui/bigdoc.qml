// A 3008-page file opens at once, scrolls smoothly and jumps anywhere.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property double started: 0
    property var steps: [
        () => { started = Date.now(); App.openFile(Driver.fixture("big.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => {
            const opened = Date.now() - started
            Driver.check(view.pageCount === 3008, "big.pdf has 3008 pages, got " + view.pageCount)
            Driver.check(opened < 1500, "the document is ready " + opened + " ms after asking for it")
        },
        () => () => {
            // The first page is drawn once its paper stops being blank.
            const page = view.pageRectInView(0)
            const p = Driver.at(view, page.x, page.y)
            return Driver.countColor(p.x, p.y, page.width, Math.min(page.height, view.height), "#000000", 90) > 200
        },
        () => {
            Driver.check(Date.now() - started < 2500, "the first page is drawn " + (Date.now() - started) + " ms after asking")
            Driver.clickItem(view)
            Driver.startFrameLog()
        },
        // Sixty wheel notches in a second and a half, as a hand on a wheel does.
        () => { wheelLeft = 60; return 20 },
        () => () => {
            const p = Driver.center(view)
            Driver.wheel(p.x, p.y, -1)
            return --wheelLeft <= 0
        },
        () => () => !view.moving,
        () => {
            const stats = Driver.frameStats()
            Driver.note("wheel scrolling: " + stats.frames + " frames, average " + stats.average.toFixed(1) + " ms, 95th percentile "
                        + stats.p95.toFixed(1) + " ms, longest " + stats.max.toFixed(1) + " ms")
            Driver.check(stats.frames > 60, "frames kept coming while scrolling")
            Driver.check(stats.p95 < 34, "95% of frames arrived within two refresh intervals (" + stats.p95.toFixed(1) + " ms)")
            Driver.check(view.currentPage > 3, "the wheel moved through the document, now on page " + (view.currentPage + 1))
            Driver.shot("bigdoc-scrolled")
            Driver.startFrameLog()
        },
        // Hold Page Down.
        () => { keysLeft = 40; return 20 },
        () => () => { Driver.key("PgDown"); return --keysLeft <= 0 },
        () => () => !view.moving,
        () => {
            const stats = Driver.frameStats()
            Driver.note("Page Down held: " + stats.frames + " frames, average " + stats.average.toFixed(1) + " ms, 95th percentile "
                        + stats.p95.toFixed(1) + " ms, longest " + stats.max.toFixed(1) + " ms")
            Driver.check(stats.p95 < 34, "paging stays smooth (" + stats.p95.toFixed(1) + " ms at the 95th percentile)")
        },
        // Jump far by page number.
        () => { Driver.key("Ctrl+G") },
        () => () => Driver.find("page-field").activeFocus,
        () => { started = Date.now(); Driver.type("2500"); Driver.key("Return") },
        () => () => view.currentPage === 2499 && !view.moving,
        () => () => {
            const page = view.pageRectInView(2499)
            const p = Driver.at(view, Math.max(page.x, 0), Math.max(page.y, 0))
            return Driver.countColor(p.x, p.y, page.width, 400, "#000000", 90) > 100
        },
        () => {
            Driver.check(true, "page 2500 is on screen and drawn " + (Date.now() - started) + " ms after pressing Enter")
            Driver.shot("bigdoc-page-2500")
            Driver.startFrameLog()
            dragFrom = view.scrollY
        },
        // Drag the scroll bar across a thousand pages.
        () => {
            const x = Driver.at(view, view.width - 6, 0).x
            const y0 = Driver.at(view, 0, view.height * (view.scrollY / view.contentHeight) + 4).y
            Driver.drag(x, y0, x, y0 - 300, 60)
        },
        () => () => !view.moving,
        () => 300,
        () => {
            const stats = Driver.frameStats()
            Driver.note("scroll bar drag: " + stats.frames + " frames, longest " + stats.max.toFixed(1) + " ms; moved from page 2500 to page " + (view.currentPage + 1))
            Driver.check(view.currentPage < 2000, "dragging the scroll bar crosses hundreds of pages, now on page " + (view.currentPage + 1))
            Driver.key("End")
        },
        () => () => view.currentPage === 3007,
        () => { Driver.check(true, "End goes to the last page") }
    ]
    property int wheelLeft: 0
    property int keysLeft: 0
    property real dragFrom: 0
}
