// SPDX-License-Identifier: GPL-3.0-or-later
// A 300-heading book (tests/fixtures/mindmap/outline300.pdf): the map opens folded to its
// chapters, then every branch unfolds, and the whole map pans and zooms for a second each.
// Notes the time of every frame meanwhile; a frame over 16.7 ms is a dropped frame at 60 Hz.
import QtQuick
import Lectern

QtObject {
    id: run

    property var view: null
    property var session: null
    property var mapPage: null
    property var frames: []
    property string mode
    property double started: 0

    // Moves the map a little every frame, as a hand on a trackpad would.
    property FrameAnimation meter: FrameAnimation {
        running: false
        onTriggered: {
            run.frames.push(frameTime * 1000)
            if (run.mode === "pan")
                run.mapPage.panX -= 6
            else if (run.mode === "zoom")
                run.mapPage.zoomAt(run.mapPage.zoom * 0.99, run.mapPage.width / 2, run.mapPage.height / 2, false)
        }
    }

    function settled() { return mapPage !== null && mapPage.map.progress === 1 }
    function nodes() { return Driver.findAll("mindmap-node") }
    function measure(what) { mode = what; frames = []; meter.running = true }
    function report(what) {
        meter.running = false
        mode = ""
        const sorted = frames.slice(1).sort((a, b) => a - b) // the first frame time is from before the start
        const mean = sorted.reduce((s, v) => s + v, 0) / Math.max(1, sorted.length)
        const worst = sorted.length > 0 ? sorted[sorted.length - 1] : 0
        const late = sorted.filter(v => v > 20).length
        Driver.note(what + ": " + sorted.length + " frames, mean " + mean.toFixed(1) + " ms, worst " + worst.toFixed(1)
                    + " ms, " + late + " over 20 ms")
        return { mean: mean, worst: worst, late: late, count: sorted.length }
    }

    property var steps: [
        () => { App.openFile(Driver.fixture("mindmap/outline300.pdf")) },
        () => () => { view = Driver.find("pdf-view"); session = App.activeSession; return view !== null && view.pageCount > 0 && session !== null },
        () => { started = Date.now(); App.openMindMap(session) },
        () => () => { mapPage = Driver.find("mindmap-page"); return mapPage !== null && mapPage.map.state === MindMapModel.Ready && settled() },
        () => {
            Driver.note("the map was ready " + (Date.now() - started) + " ms after it was asked for")
            Driver.check(mapPage.map.headingCount === 300, "the book has 300 headings on its map: " + mapPage.map.headingCount)
            Driver.check(nodes().length === 21, "it opens folded to its 20 chapters, so it reads at a glance: " + nodes().length + " nodes")
            Driver.shot("mindmap-large-1-opening")
        },
        () => {
            measure("")
            const t0 = Date.now()
            mapPage.map.unfoldAll()
            Driver.note("unfolding all 300 headings: " + (Date.now() - t0) + " ms before the first frame")
        },
        () => () => settled(),
        () => {
            const r = report("the unfold animation")
            Driver.check(nodes().length === 301, "every heading is on the map: " + nodes().length + " nodes")
            mapPage.fit(false)
        },
        () => 300,
        () => { Driver.shot("mindmap-large-2-unfolded"); measure("pan") },
        () => 1000,
        () => {
            const r = report("panning the 300-heading map")
            Driver.check(r.count > 30 && r.mean < 20, "panning the whole map keeps about 60 frames a second: mean " + r.mean.toFixed(1) + " ms")
            measure("zoom")
        },
        () => 1000,
        () => {
            const r = report("zooming the 300-heading map")
            Driver.check(r.count > 30 && r.mean < 20, "zooming the whole map keeps about 60 frames a second: mean " + r.mean.toFixed(1) + " ms")
            mapPage.fit(false)
        },
        () => 300,
        () => {
            measure("")
            const chapter = nodes().find(n => n.kind === "heading" && n.depth === 1)
            mapPage.map.toggle(chapter.index)
        },
        () => () => settled(),
        () => {
            const r = report("folding one chapter")
            Driver.check(r.mean < 20, "folding a chapter animates at about 60 frames a second: mean " + r.mean.toFixed(1) + " ms")
            measure("")
            mapPage.map.foldAll()
        },
        () => () => settled(),
        () => {
            report("folding every branch")
            Driver.check(nodes().length === 21, "folding every branch leaves the chapters: " + nodes().length + " nodes")
        }
    ]
}
