// SPDX-License-Identifier: GPL-3.0-or-later
// Two fingers on a touchpad: the page follows them, a flick keeps rolling, new finger movement
// stops it, and a pinch zooms around the fingers. Frames are timed while the view moves, and
// counted by what they showed.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property point centre
    property double before: 0
    property double lifted: 0
    property double zoomBefore: 0
    property double under: 0
    property int flicksLeft: 0
    property int pageBefore: 0

    function report(what) {
        const stats = Driver.frameStats()
        const painted = view.paintStats()
        Driver.note(what + ": " + stats.frames + " frames, 95th percentile " + stats.p95.toFixed(1) + " ms, longest "
                    + stats.max.toFixed(1) + " ms; " + painted.sharp + " sharp, " + painted.coarse + " coarse, "
                    + painted.blank + " bare of " + painted.frames)
        return { stats: stats, painted: painted }
    }
    // Where the fingers are on the page under them, as a share of the page's height.
    function shareUnderFingers() {
        const rect = view.pageRectInView(view.currentPage)
        return (centre.y - view.mapToItem(null, 0, 0).y - rect.y) / rect.height
    }

    property var steps: [
        () => { App.openFile(Driver.fixture("big.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => 900,

        // ---- A slow drag: the page moves as far as the fingers, and rests when they lift ----
        () => {
            centre = Driver.center(view)
            before = view.scrollY
            Driver.swipe(centre.x, centre.y, 0, -300, 1500)
        },
        () => () => !Driver.swiping(),
        () => 150,
        () => {
            Driver.check(Math.abs(view.scrollY - before - 300) <= 2,
                         "the page follows the fingers one to one: moved " + (view.scrollY - before).toFixed(1) + " px for 300")
            Driver.check(!view.moving, "a slow drag does not coast")
        },

        // ---- A flick: the view keeps rolling and comes to rest by itself ----
        () => {
            before = view.scrollY
            Driver.startFrameLog()
            view.resetPaintStats()
            Driver.swipe(centre.x, centre.y, 0, -900, 150)
        },
        () => () => {
            if (Driver.swiping())
                return false
            lifted = view.scrollY
            Driver.check(view.moving, "the view keeps rolling after a flick")
            return true
        },
        () => () => !view.moving,
        () => {
            const run = report("one flick and its coast")
            // `lifted` is read up to 40 ms after the fingers lift, so it holds the start of the coast too.
            Driver.check(lifted - before > 850, "just after the fingers lifted the page had moved " + (lifted - before).toFixed(0) + " px for 900")
            Driver.check(view.scrollY - lifted > 400, "the coast carried it " + (view.scrollY - lifted).toFixed(0) + " px further")
            Driver.check(run.stats.frames > 30 && run.stats.p95 < 20 && run.stats.max < 50,
                         "the flick and coast kept the frame rate: longest frame " + run.stats.max.toFixed(1) + " ms")
            Driver.check(run.painted.blank === 0, "no bare page during one flick")
        },

        // ---- Fingers moving again stop the coast ----
        () => { Driver.swipe(centre.x, centre.y, 0, -900, 150) },
        () => () => !Driver.swiping(),
        () => 120,
        () => {
            Driver.check(view.moving, "the view is coasting")
            Driver.swipe(centre.x, centre.y, 0, -3, 400)
        },
        () => () => !Driver.swiping(),
        () => { before = view.scrollY; return 250 },
        () => {
            Driver.check(!view.moving && Math.abs(view.scrollY - before) < 1, "a slow touch stops the coast where it is")
        },

        // ---- Five flicks in a row, as someone crossing a long document does ----
        () => {
            flicksLeft = 5
            pageBefore = view.currentPage
            Driver.startFrameLog()
            view.resetPaintStats()
        },
        () => () => {
            if (Driver.swiping())
                return false
            if (flicksLeft === 0)
                return true
            --flicksLeft
            Driver.swipe(centre.x, centre.y, 0, -1400, 160)
            return false
        },
        () => () => !view.moving,
        () => {
            const run = report("five flicks in a row")
            Driver.check(view.currentPage - pageBefore >= 4, "five flicks crossed " + (view.currentPage - pageBefore) + " pages")
            Driver.check(run.stats.p95 < 20 && run.stats.max < 50,
                         "flicking kept the frame rate: longest frame " + run.stats.max.toFixed(1) + " ms")
            Driver.check(run.painted.blank <= 3, "flicking outruns no page: " + run.painted.blank + " bare frames of " + run.painted.frames)
            Driver.shot("touchpad-after-flicks")
        },

        // ---- A pinch zooms around the fingers ----
        () => {
            zoomBefore = view.zoom
            under = shareUnderFingers()
            Driver.pinch(centre.x, centre.y, 1.5)
        },
        () => () => !view.moving,
        () => 400,
        () => {
            Driver.check(Math.abs(view.zoom / zoomBefore - 1.5) < 0.03, "a pinch to one and a half times zooms that far: "
                         + zoomBefore.toFixed(2) + " to " + view.zoom.toFixed(2))
            const now = shareUnderFingers()
            Driver.check(Math.abs(now - under) < 0.01, "the spot under the fingers stays under them: " + under.toFixed(3) + " then " + now.toFixed(3))
            Driver.shot("touchpad-pinched")
            Driver.pinch(centre.x, centre.y, 1 / 1.5)
        },
        () => () => !view.moving,
        () => 400,
        () => { Driver.check(Math.abs(view.zoom / zoomBefore - 1.0) < 0.03, "pinching back returns to " + view.zoom.toFixed(2)) }
    ]
}
