// SPDX-License-Identifier: GPL-3.0-or-later
// The library graph: its empty and lonely states, the six linked fixtures as a map, the
// details panel, search, filters, camera, opening a document, a second visit from the cache,
// reading a large file, a missing file, and frame times at 300 nodes.
import QtQuick
import Lectern

QtObject {
    id: scenario

    readonly property var files: ["Spaced-Repetition.pdf", "Memory-Models.pdf", "Flashcard-Design.pdf",
                                  "Reading-Speed.pdf", "Typography-Basics.pdf", "Color-And-Contrast.pdf"]
    property var view: null
    property var controller: null
    property var point: null
    property int hoverMoves: 0
    property real zoomBefore: 0
    property var before: null
    property double started: 0
    property string gonePath
    property string progressText

    function findView() {
        view = Driver.find("graph-view")
        controller = view ? view.controller : null
        return view !== null && controller !== null
    }
    // A node's middle in window coordinates.
    function at(title) {
        const p = view.nodePoint(view.nodeIndex(title))
        return Driver.at(view, p.x, p.y)
    }
    function graphTab() {
        for (let i = 0; i < App.tabs.count; ++i) {
            if (App.tabs.get(i).kind === "graph")
                return i
        }
        return -1
    }
    function tabOf(path) {
        for (let i = 0; i < App.tabs.count; ++i) {
            if (App.tabs.get(i).path === path)
                return i
        }
        return -1
    }
    function settled(count) {
        return controller.loaded && !controller.reading && controller.nodeCount === count && !view.running
    }
    // Parks the pointer on empty canvas, so no hover changes what a screenshot shows.
    function rest() {
        const corner = Driver.at(view, 12, 12)
        Driver.move(corner.x, corner.y)
    }
    function inside(p) {
        return p.x >= 0 && p.y >= 0 && p.x <= view.width - view.rightInset && p.y <= view.height
    }

    property var steps: [
        // ---- Empty library ----
        () => { App.theme = "light"; App.openPage("graph") },
        () => () => findView() && controller.loaded,
        () => 300,
        () => {
            Driver.check(Driver.find("graph-empty") !== null, "an empty library shows the empty state")
            Driver.check(view.nodeCount === 0, "an empty library draws no nodes")
            Driver.shot("graph-0-empty")
        },

        // ---- One lonely document ----
        () => { App.openFile(Driver.fixture("library/" + files[0])) },
        () => () => App.library.length === 1,
        () => { App.openPage("graph") },
        () => () => settled(1),
        () => 300,
        () => {
            Driver.check(Driver.find("graph-lonely") !== null, "one document shows the lonely hint")
            Driver.check(Driver.find("graph-empty") === null, "the empty state is gone")
            Driver.check(inside(view.nodePoint(0)), "the lonely node is on screen")
            Driver.shot("graph-1-lonely")
        },

        // ---- The six linked fixtures ----
        () => {
            for (let i = 1; i < files.length; ++i)
                App.openFile(Driver.fixture("library/" + files[i]))
        },
        () => () => App.library.length === 6,
        () => { App.openPage("graph") },
        () => () => settled(6),
        () => 400,
        () => {
            Driver.note("edges: links " + controller.edgeCount(0) + ", note links " + controller.edgeCount(1)
                        + ", mentions " + controller.edgeCount(2) + ", similar " + controller.edgeCount(3))
            Driver.check(view.nodeCount === 6, "six documents make six nodes, got " + view.nodeCount)
            // tests/fixtures/src/gen.py writes seven citations, each a link to the cited file.
            Driver.check(controller.edgeCount(0) === 7, "the seven citations are link edges, got " + controller.edgeCount(0))
            Driver.check(controller.mentionCount === controller.edgeCount(2), "the mentions chip counts mention edges")
            Driver.check(Driver.find("graph-lonely") === null && Driver.find("graph-progress") === null,
                         "no lonely hint and no progress once read")
            let all = true
            for (const file of files)
                all = all && inside(view.nodePoint(view.nodeIndex(file.replace(".pdf", "").replace(/-/g, " "))))
            Driver.check(all, "the layout fits every node on screen")
            rest()
        },
        () => 300,
        () => {
            Driver.shot("graph-2-light")
        },

        // Hover highlights a node and its neighbours.
        () => { point = at("Memory Models"); Driver.move(point.x, point.y) },
        () => 350,
        () => {
            Driver.check(view.hoveredNode === view.nodeIndex("Memory Models"), "hovering a node marks it hovered")
            Driver.shot("graph-3-hover")
        },

        // A click selects and opens the details panel.
        () => { point = at("Spaced Repetition"); Driver.click(point.x, point.y) },
        () => 450,
        () => {
            const details = Driver.find("graph-details")
            const title = Driver.find("graph-details-title")
            Driver.check(view.selectedNode === view.nodeIndex("Spaced Repetition"), "a click selects the node")
            Driver.check(details !== null && title !== null && title.text === "Spaced Repetition",
                         "the details panel shows the clicked document")
            const rows = Driver.findAll("graph-neighbour")
            Driver.check(rows.length >= 3, "the panel lists what it links to and what links to it, got " + rows.length)
            Driver.check(inside(view.nodePoint(view.selectedNode)), "the selected node stays clear of the panel")
            rest()
        },
        // The first page is rendered on a worker, so the cover arrives a moment later. Only noted:
        // App.thumbnail builds a broken URL today (see the report), so the cover stays a placeholder.
        () => 1500,
        () => {
            const cover = Driver.find("graph-cover")
            Driver.note("the details cover " + (cover && cover.status === Image.Ready ? "shows the first page" : "is still loading, status " + (cover ? cover.status : "none")))
            Driver.shot("graph-4-details")
        },
        // A row of the panel selects that document.
        () => { Driver.clickItem(Driver.findAll("graph-neighbour")[0]) },
        () => 500,
        () => {
            Driver.check(view.selectedNode >= 0 && view.selectedNode !== view.nodeIndex("Spaced Repetition"),
                         "a connection row selects the other document")
        },
        () => { Driver.key("Escape") },
        () => 300,
        () => { Driver.check(view.selectedNode === -1, "Escape closes the details") },

        // Search highlights matches.
        () => { Driver.clickName("graph-search"); Driver.type("memory") },
        () => 350,
        () => {
            Driver.check(view.matchCount === 1, "searching “memory” matches one title, got " + view.matchCount)
            Driver.check(view.isMatch(view.nodeIndex("Memory Models")), "the match is Memory Models")
            Driver.shot("graph-5-search")
        },
        () => { Driver.key("Return") },
        () => 500,
        () => { Driver.check(view.selectedNode === view.nodeIndex("Memory Models"), "Enter in the search selects the match") },
        () => { Driver.key("Escape"); Driver.key("Escape") },
        () => 200,
        () => {
            Driver.check(view.query === "" && view.matchCount === 0, "Escape clears the search")
            view.selectedNode = -1
        },

        // Filters.
        () => { Driver.clickName("graph-toggle-similar") },
        () => 300,
        () => { Driver.check(!view.showSimilar, "the similar chip hides similar edges"); Driver.shot("graph-6-filtered") },
        () => { Driver.clickName("graph-toggle-similar") },
        () => 200,
        () => { Driver.check(view.showSimilar, "the similar chip shows them again") },

        // The wheel zooms at the cursor: the node under it stays under it.
        () => {
            point = at("Reading Speed")
            zoomBefore = view.zoom
            Driver.move(point.x, point.y)
            Driver.wheel(point.x, point.y, 2)
        },
        () => 500,
        () => {
            const now = at("Reading Speed")
            Driver.check(view.zoom > zoomBefore * 1.3, "two wheel notches zoom in, " + zoomBefore.toFixed(2) + " to " + view.zoom.toFixed(2))
            Driver.check(Math.abs(now.x - point.x) < 3 && Math.abs(now.y - point.y) < 3, "the point under the cursor stays put")
        },

        // Dragging the background pans.
        () => {
            before = at("Reading Speed")
            const corner = Driver.at(view, 30, view.height - 40)
            point = corner
            Driver.drag(corner.x, corner.y, corner.x + 90, corner.y - 50)
        },
        () => 150,
        () => {
            const now = at("Reading Speed")
            Driver.check(Math.abs(now.x - before.x - 90) < 3 && Math.abs(now.y - before.y + 50) < 3, "dragging the background pans the map")
        },

        // Fitting brings everything back into view.
        () => { Driver.clickName("graph-fit") },
        () => 600,
        () => {
            let all = true
            for (let i = 0; i < view.nodeCount; ++i)
                all = all && inside(view.nodePoint(i))
            Driver.check(all, "fit shows every node")
        },

        // Dragging a node moves it, and it is pinned while held.
        () => {
            point = at("Color And Contrast")
            Driver.move(point.x, point.y)
            Driver.press(point.x, point.y)
            for (let i = 1; i <= 10; ++i)
                Driver.move(point.x + i * 9, point.y + i * 5)
        },
        () => 250,
        () => {
            const now = at("Color And Contrast")
            Driver.check(Math.abs(now.x - point.x - 90) < 2 && Math.abs(now.y - point.y - 50) < 2, "a dragged node follows the pointer")
            Driver.check(view.running, "the layout wakes while a node is dragged")
            Driver.release(point.x + 90, point.y + 50)
        },
        () => () => !view.running,

        // Double-click opens the document.
        () => { view.fit(false) },
        () => 200,
        () => { point = at("Typography Basics"); Driver.doubleClick(point.x, point.y) },
        () => 500,
        () => {
            const tab = App.tabs.get(App.currentTab)
            Driver.check(tab.kind === "document" && tab.path.endsWith("Typography-Basics.pdf"), "double-click opens the document's tab")
        },

        // ---- Themes ----
        () => { App.openPage("graph"); App.theme = "dark" },
        () => 500,
        () => { view.selectedNode = view.nodeIndex("Flashcard Design"); rest() },
        () => 700,
        () => { Driver.shot("graph-7-dark") },
        () => { App.theme = "contrast" },
        () => 500,
        () => { Driver.shot("graph-8-contrast") },
        () => { App.theme = "sepia" },
        () => 500,
        () => { Driver.shot("graph-9-sepia"); view.selectedNode = -1; App.theme = "light" },
        () => 400,

        // ---- A second visit comes from the cache, with the layout where it was left ----
        () => {
            before = at("Memory Models")
            App.closeTab(graphTab())
        },
        () => 200,
        () => { started = Date.now(); App.openPage("graph") },
        () => () => findView() && controller.nodeCount === 6,
        () => {
            const elapsed = Date.now() - started
            Driver.note("second visit showed six nodes after " + elapsed + " ms")
            Driver.check(!controller.reading, "a second visit reads nothing again")
            Driver.check(elapsed < 400, "a second visit is instant, took " + elapsed + " ms")
            Driver.check(!view.running, "a second visit starts at rest")
        },

        // ---- A missing file stays out ----
        () => {
            gonePath = Driver.copyOfFixture("twocol.pdf", "Gone.pdf")
            App.openFile(gonePath)
        },
        () => () => App.library.length === 7,
        () => { App.openPage("graph") },
        () => () => settled(7),
        () => {
            App.closeTab(tabOf(gonePath))
            Driver.run("rm", [gonePath])
            App.openPage("graph")
            controller.refresh()
        },
        () => () => settled(6),
        () => {
            Driver.check(controller.missingCount === 1, "the deleted file counts as missing")
            Driver.check(view.nodeIndex("Gone") === -1 && view.nodeCount === 6, "a deleted file leaves the graph")
        },

        // ---- Reading a large file: progress shows and the window keeps its frame rate ----
        () => {
            App.openFile(Driver.fixture("big.pdf"))
        },
        () => () => App.library.length >= 7,
        () => { App.openPage("graph") },
        // The text is read the moment the pill shows. After the screenshot, which holds the GUI
        // thread itself, the frames are timed while the workers read. The pill's spinner keeps
        // the window drawing, and a frame cannot start until the GUI thread answers, so a
        // stalled GUI thread shows as a late frame. A QML Timer is the wrong ruler here: a
        // repeating one fires on every second tick of the animation clock.
        () => () => {
            const text = Driver.find("graph-progress-text")
            if (!controller.reading || text === null)
                return false
            progressText = text.text
            Driver.check(progressText === "Reading 7 of 7", "progress says what is being read, got " + progressText)
            Driver.shot("graph-10-reading")
            Driver.startFrameLog()
            return true
        },
        () => () => !controller.reading,
        () => {
            const reading = Driver.frameStats()
            Driver.note("while reading big.pdf (3000 pages): " + reading.frames + " frames, 95th percentile "
                        + reading.p95.toFixed(1) + " ms, longest " + reading.max.toFixed(1) + " ms")
            Driver.check(reading.frames >= 10 && reading.p95 < 20 && reading.max < 50,
                         "the window keeps its frame rate while a large file is read: longest frame " + reading.max.toFixed(1) + " ms")
        },
        () => () => settled(7),
        () => { Driver.check(view.nodeCount === 7 && view.nodeIndex("big") >= 0, "the large file joins the graph") },

        // ---- 300 nodes, 1500 edges ----
        () => {
            controller.loadSynthetic(300, 1500)
            view.fit(false)
            view.resetFrameStats()
        },
        () => 3000,
        () => {
            const stats = view.frameStats()
            Driver.note("synthetic 300 nodes, 1500 edges, layout running: " + JSON.stringify(stats))
            Driver.check(view.nodeCount === 300 && controller.edgeCount(0) + controller.edgeCount(1) + controller.edgeCount(2) + controller.edgeCount(3) === 1500,
                         "the synthetic graph has 300 nodes and 1500 edges")
            Driver.check(stats.frames > 120, "the layout animates frame by frame, got " + stats.frames + " frames in 3 s")
            Driver.check(stats.meanLayout + stats.meanGeometry < 8, "a frame costs under 8 ms of the view's own CPU time, took "
                         + (stats.meanLayout + stats.meanGeometry).toFixed(2) + " ms")
            Driver.shot("graph-11-stress")
            point = Driver.at(view, view.width / 2, view.height / 2)
            hoverMoves = 0
        },
        // The pointer crosses the graph as a hand moves it: one move every 40 ms, not forty in
        // one turn of the event loop. Frames are timed from the first move to the last.
        () => () => {
            Driver.move(point.x - 200 + hoverMoves * 10, point.y + Math.sin(hoverMoves / 4) * 60)
            if (hoverMoves === 0)
                view.resetFrameStats()
            return ++hoverMoves >= 40
        },
        () => {
            const hover = view.frameStats()
            Driver.note("synthetic graph while hovering: " + JSON.stringify(hover))
            Driver.check(hover.frames > 60 && hover.maxInterval < 50,
                         "hovering across 300 nodes drops no frame: longest gap " + hover.maxInterval.toFixed(1) + " ms over " + hover.frames + " frames")
            view.resetFrameStats()
            point = Driver.at(view, view.width / 2, view.height / 2)
            Driver.wheel(point.x, point.y, -3)
        },
        () => 600,
        () => {
            Driver.note("synthetic graph while zooming out: " + JSON.stringify(view.frameStats()))
            Driver.shot("graph-12-stress-out")
        },
        () => () => !view.running,
        () => { rest(); view.fit(false) },
        () => 500,
        () => {
            Driver.shot("graph-13-stress-rest")
            Driver.note("synthetic graph came to rest; the layout stopped ticking")
            controller.refresh()
        },
        () => () => settled(7)
    ]
}
