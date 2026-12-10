// SPDX-License-Identifier: GPL-3.0-or-later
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
        },
        // Sixty wheel notches in two and a half seconds, as a hand on a wheel does. Frames are
        // timed from the first notch to the last, while the view is in motion the whole time:
        // a gap between two frames of a window at rest is not a late frame.
        () => { wheelLeft = 60; return 20 },
        () => () => {
            const p = Driver.center(view)
            Driver.wheel(p.x, p.y, -1)
            if (wheelLeft === 60) {
                Driver.startFrameLog()
                view.resetPaintStats()
            }
            if (--wheelLeft > 0)
                return false
            stats = Driver.frameStats()
            painted = view.paintStats()
            return true
        },
        () => () => !view.moving,
        () => {
            Driver.note("wheel scrolling: " + stats.frames + " frames, average " + stats.average.toFixed(1) + " ms, 95th percentile "
                        + stats.p95.toFixed(1) + " ms, longest " + stats.max.toFixed(1) + " ms")
            Driver.check(stats.frames > 60, "frames kept coming while scrolling")
            Driver.check(stats.p95 < 20, "95% of frames arrived within 20 ms (" + stats.p95.toFixed(1) + " ms)")
            Driver.check(stats.max < 50, "no frame took longer than 50 ms (" + stats.max.toFixed(1) + " ms)")
            Driver.note("what those frames showed: " + painted.sharp + " sharp, " + painted.coarse + " with a coarser stand-in, "
                        + painted.blank + " with a bare page, of " + painted.frames)
            Driver.check(painted.frames > 60 && painted.blank === 0 && painted.sharp >= painted.frames * 0.95,
                         "every page was drawn as it scrolled past: " + painted.sharp + " of " + painted.frames + " frames sharp, none bare")
            Driver.check(view.currentPage > 3, "the wheel moved through the document, now on page " + (view.currentPage + 1))
            Driver.shot("bigdoc-scrolled")
        },
        () => 600,
        // Hold Page Down: forty presses, timed the same way.
        () => { keysLeft = 40; pageBefore = view.currentPage; return 20 },
        () => () => {
            Driver.key("PgDown")
            if (keysLeft === 40) {
                Driver.startFrameLog()
                view.resetPaintStats()
            }
            if (--keysLeft > 0)
                return false
            stats = Driver.frameStats()
            painted = view.paintStats()
            return true
        },
        () => () => !view.moving,
        () => {
            Driver.note("Page Down held: " + stats.frames + " frames, average " + stats.average.toFixed(1) + " ms, 95th percentile "
                        + stats.p95.toFixed(1) + " ms, longest " + stats.max.toFixed(1) + " ms")
            Driver.check(stats.p95 < 20, "paging stays smooth (" + stats.p95.toFixed(1) + " ms at the 95th percentile)")
            Driver.check(stats.max < 50, "no frame took longer than 50 ms while paging (" + stats.max.toFixed(1) + " ms)")
            Driver.note("what those frames showed: " + painted.sharp + " sharp, " + painted.coarse + " with a coarser stand-in, "
                        + painted.blank + " with a bare page, of " + painted.frames)
            // Before pages were fetched toward a glide's landing place, six of these frames were bare.
            Driver.check(painted.blank <= 3, "paging at full key repeat outruns no page: " + painted.blank + " bare frames of " + painted.frames)
            Driver.check(view.currentPage - pageBefore >= 20, "forty presses moved " + (view.currentPage - pageBefore) + " pages")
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
            Driver.check(view.currentPage === 2499, "page 2500 is on screen and drawn " + (Date.now() - started) + " ms after pressing Enter")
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
        () => { Driver.check(view.currentPage === 3007, "End goes to the last page") }
    ]
    property var stats: ({})
    property var painted: ({})
    property int pageBefore: 0
    property int wheelLeft: 0
    property int keysLeft: 0
    property real dragFrom: 0
}
