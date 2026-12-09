// SPDX-License-Identifier: GPL-3.0-or-later
// The mind map's other states: a document with nothing to map, and a 3008-page book with no
// outline of its own, whose headings are read from its text first and then make a huge map.
// Records how long the huge map takes to unfold and how smoothly it moves.
import QtQuick
import Lectern

QtObject {
    id: run

    property var view: null
    property var session: null
    property var mapPage: null
    property double started: 0
    property int presses: 0
    property int slowestPress: 0
    property var frames: []
    property bool sawProgress: false
    property real headings: 0

    property FrameAnimation meter: FrameAnimation {
        running: false
        onTriggered: run.frames.push(frameTime * 1000)
    }

    function settled() { return mapPage !== null && mapPage.map.progress === 1 }
    function nodes() { return Driver.findAll("mindmap-node") }
    function measureFrames() { frames = []; meter.running = true }
    function frameReport(what) {
        meter.running = false
        const sorted = frames.slice().sort((a, b) => a - b)
        const mean = sorted.reduce((s, v) => s + v, 0) / Math.max(1, sorted.length)
        const worst = sorted.length > 0 ? sorted[sorted.length - 1] : 0
        Driver.note(what + ": " + sorted.length + " frames, mean " + mean.toFixed(1) + " ms, worst " + worst.toFixed(1) + " ms")
        return { mean: mean, worst: worst, count: sorted.length }
    }
    /// Steps that wait for `ready` up to `seconds`, longer than one step may wait.
    function waitLong(ready, seconds) {
        const steps = [() => { started = Date.now() }]
        for (let i = 0; i < Math.ceil(seconds / 9); ++i)
            steps.push(() => () => ready() || Date.now() - started > (i + 1) * 9000)
        steps.push(() => { Driver.check(ready(), "waited at most " + seconds + " s") })
        return steps
    }

    property var steps: [
        // ---- Nothing to map ----
        () => { App.openFile(Driver.fixture("mindmap/plain.pdf")) },
        () => () => { view = Driver.find("pdf-view"); session = App.activeSession; return view !== null && view.pageCount > 0 && session !== null },
        () => { App.openMindMap(session) },
        () => () => { mapPage = Driver.find("mindmap-page"); return mapPage !== null && mapPage.map.state === MindMapModel.Empty },
        () => 400,
        () => {
            const empty = Driver.find("mindmap-empty")
            Driver.check(empty !== null, "a document with no headings and no marks shows what belongs on its map")
            Driver.check(Driver.find("mindmap-world") === null && Driver.find("mindmap-controls") === null, "and no empty map")
            Driver.shot("mindmap-states-1-empty")
        },
        () => { App.theme = "dark" },
        () => 600,
        () => { Driver.shot("mindmap-states-2-empty-dark") },
        () => { App.theme = "light" },

        // ---- Reading a long book for its headings ----
        () => { App.openFile(Driver.fixture("big.pdf")) },
        () => () => { view = Driver.find("pdf-view"); session = App.activeSession; return view !== null && view.pageCount > 3000 && session !== null },
        () => { App.openMindMap(session) },
        () => () => {
            mapPage = Driver.find("mindmap-page")
            return mapPage !== null && mapPage.session === session && mapPage.map.state === MindMapModel.Reading
                   && mapPage.session.text.indexedPages > 20
        },
        () => {
            const text = mapPage.session.text
            Driver.check(Driver.find("mindmap-reading") !== null, "a book without an outline says the map waits on reading it, page "
                         + text.indexedPages + " of " + text.pageCount)
            Driver.shot("mindmap-states-3-reading")
            measureFrames()
        },
        () => 1000,
        () => {
            const report = frameReport("while the text is read")
            Driver.check(report.count > 20, "the window keeps drawing while the book is read")
        },
        ...waitLong(() => mapPage.map.state === MindMapModel.Ready && settled(), 240),
        () => 600,
        () => {
            headings = mapPage.map.headingCount
            Driver.note("headings found in big.pdf: " + headings + ", nodes on the opening map: " + mapPage.map.nodeCount)
            Driver.check(headings > 300, "the guessed outline is huge: " + headings + " headings")
            Driver.check(Driver.find("mindmap-guessed") !== null, "the bar says the headings were found in the text")
            Driver.shot("mindmap-states-4-huge")
            measureFrames()
            mapPage.fit(true)
        },
        () => 600,
        () => { frameReport("fitting the huge map") },

        // ---- The huge map opens one level per press, so no press stalls the window ----
        () => {
            Driver.check(mapPage.map.unfoldsByLevel, "a map of thousands of nodes unfolds level by level")
            started = Date.now()
            measureFrames()
        },
        () => () => {
            if (!settled())
                return false
            if (!mapPage.map.canUnfold)
                return true
            const t0 = Date.now()
            mapPage.map.unfoldAll()
            ++presses
            slowestPress = Math.max(slowestPress, Date.now() - t0)
            return false
        },
        () => {
            Driver.note("unfolding the huge map took " + presses + " presses, the slowest held the window for " + slowestPress
                        + " ms; " + mapPage.map.nodeCount + " nodes in the end")
            Driver.check(presses >= 2 && slowestPress < 1200, "no single press held the window for more than 1.2 s (" + slowestPress + " ms)")
            Driver.note("until the unfold settled: " + (Date.now() - started) + " ms")
            frameReport("unfolding the huge map")
            Driver.check(nodes().length === mapPage.map.nodeCount, "every unfolded node is drawn: " + nodes().length)
            measureFrames()
            const z = mapPage.zoom
            mapPage.moveCamera(mapPage.panX - 900, mapPage.panY - 1400, z, true)
        },
        () => 500,
        () => {
            const report = frameReport("panning the whole huge map")
            measureFrames()
            mapPage.map.foldAll()
        },
        () => () => settled(),
        () => {
            frameReport("folding every branch")
            Driver.check(nodes().length === mapPage.map.nodeCount && mapPage.map.nodeCount <= headings + 1,
                         "folded branches leave the map: " + nodes().length + " nodes drawn")
            mapPage.fit(false)
        },
        () => 400,
        () => { Driver.shot("mindmap-states-5-huge-folded") }
    ]
}
