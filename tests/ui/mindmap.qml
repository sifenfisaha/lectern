// SPDX-License-Identifier: GPL-3.0-or-later
// The mind map of book.pdf: a node for every heading, folding, jumping to a chapter, a new
// highlight landing under its heading, the keyboard, panning and zooming, the Markdown copy and
// the saved image. Expected values come from the PDF itself, read with qpdf and pdfinfo.
import QtQuick
import Lectern

QtObject {
    id: run

    property string file
    property var view: null
    property var session: null
    property var mapPage: null
    property var viewport: null
    /// The book's headings as its own outline lists them, in reading order.
    property var outline: []
    property var node: null
    property var mark: null
    property var expected: null
    property var neighbour: null
    property var before
    property real zoomBefore
    property string firstWords
    property string image

    function nodes() { return Driver.findAll("mindmap-node") }
    function headingNodes() { return nodes().filter(n => n.kind === "heading") }
    function titled(title) { return headingNodes().find(n => n.title === title) ?? null }
    function entry(title) { return outline.find(h => h.title === title) }
    function settled() { return mapPage !== null && mapPage.map.progress === 1 }
    function selectedNode() { return nodes().find(n => n.index === mapPage.map.selectedRow) ?? null }
    function currentKind() { return App.tabs.get(App.currentTab).kind }
    function inward(n) { return n.leftSide ? "Right" : "Left" }
    function outward(n) { return n.leftSide ? "Left" : "Right" }
    function near(a, b) { return Math.abs(a.x - b.x) < 1.5 && Math.abs(a.y - b.y) < 1.5 }
    function inside(n, area) {
        const a = Driver.at(n, 0, 0)
        const b = Driver.at(n, n.width, n.height)
        const c = Driver.at(area, 0, 0)
        const d = Driver.at(area, area.width, area.height)
        return a.x >= c.x && a.y >= c.y && b.x <= d.x && b.y <= d.y
    }

    function readOutline(path) {
        const json = JSON.parse(Driver.run("qpdf", ["--json", "--json-key=outlines", path]))
        const height = parseFloat(/Page size:\s+[\d.]+ x ([\d.]+)/.exec(Driver.run("pdfinfo", [path]))[1])
        const flat = []
        const walk = entries => {
            const titles = []
            for (const e of entries) {
                const item = { title: e.title, page: e.destpageposfrom1 - 1, top: height - e.dest[3], under: [] }
                flat.push(item)
                item.under = walk(e.kids)
                titles.push(e.title, ...item.under)
            }
            return titles
        }
        walk(json.outlines)
        return flat
    }

    /// The last heading that starts at or before a place: where a mark made there belongs.
    function headingAt(page, top) {
        let found = null
        for (const h of outline.slice().sort((a, b) => a.page - b.page || a.top - b.top)) {
            if (h.page < page || (h.page === page && h.top <= top))
                found = h
        }
        return found
    }

    property var steps: [
        () => {
            file = Driver.copyOfFixture("book.pdf")
            outline = readOutline(file)
            Driver.check(outline.length > 0, "qpdf reads the book's own outline: " + outline.length + " headings")
            App.openFile(file)
        },
        () => () => { view = Driver.find("pdf-view"); session = App.activeSession; return view !== null && view.pageCount > 0 && session !== null },
        () => { App.openMindMap(session) },
        () => () => {
            mapPage = Driver.find("mindmap-page")
            return mapPage !== null && mapPage.map.state === MindMapModel.Ready && settled()
        },
        () => 500,

        // ---- What the map shows ----
        () => {
            viewport = Driver.find("mindmap-viewport")
            Driver.check(currentKind() === "mindmap", "the map opens in a tab of its own")
            const headings = headingNodes()
            Driver.check(headings.length === outline.length,
                         "one node per heading of the book: expected " + outline.length + ", got " + headings.length)
            Driver.check(outline.every(h => titled(h.title) !== null), "every heading is on the map by its title")
            const roots = nodes().filter(n => n.kind === "root")
            Driver.check(roots.length === 1 && roots[0].title === session.title, "the document's title is the one node in the middle")
            const branches = headings.filter(n => n.depth === 1)
            Driver.check(branches.some(n => n.leftSide) && branches.some(n => !n.leftSide), "top-level branches go to both sides")
            const colours = new Set(branches.map(n => n.branchColor.toString()))
            Driver.check(colours.size === branches.length, "each top-level branch has its own colour: " + colours.size + " for " + branches.length)
            // A map that would have to shrink below 60% to fit opens readable around its title instead.
            // This book's map fits a wide window, so there the whole map must show whatever the
            // app works out.
            const width = viewport.Window.width
            const outside = nodes().filter(n => !inside(n, viewport)).length
            if (width >= 1300 || mapPage.fitZoom() >= 0.6) {
                Driver.check(outside === 0, "the whole map is in view when it opens, " + outside + " nodes outside in a window " + width + " wide")
            } else {
                const middle = Driver.center(roots[0]), centre = Driver.center(viewport)
                Driver.check(Math.abs(mapPage.zoom - 0.6) < 0.001 && Math.abs(middle.x - centre.x) < 2 && Math.abs(middle.y - centre.y) < 2,
                             "a map too wide for the window opens at 60% with its title in the middle")
                Driver.check(outside > 0, "and at 60% it does not fit a window " + width + " wide: " + outside + " nodes reach past the edge")
            }
            Driver.shot("mindmap-1-light")
        },

        // ---- Folding a branch ----
        () => {
            node = titled("2 Memory")
            before = Driver.center(node)
            Driver.move(before.x, before.y)
        },
        () => 300,
        () => {
            Driver.check(node.foldButton.opacity > 0.9, "pointing at a branch shows its fold button")
            Driver.clickItem(node.foldButton)
        },
        () => () => settled() && node.folded,
        () => {
            const hidden = entry("2 Memory").under
            Driver.check(hidden.length > 0 && hidden.every(title => titled(title) === null),
                         "folding “2 Memory” takes its " + hidden.length + " sub-headings off the map")
            Driver.check(headingNodes().length === outline.length - hidden.length, "and nothing else: " + headingNodes().length + " headings remain")
            Driver.check(node.hiddenCount === hidden.length, "the folded branch shows how many it holds: " + node.hiddenCount)
            Driver.check(near(Driver.center(node), before), "the folded branch stays where it was")
            Driver.shot("mindmap-2-folded")
        },

        // ---- The keyboard ----
        () => { Driver.key("Space") },
        () => () => settled() && !node.folded,
        () => {
            Driver.check(headingNodes().length === outline.length, "Space unfolds the selected branch again")
            Driver.key(outward(node))
        },
        () => {
            const at = selectedNode()
            Driver.check(at !== null && entry("2 Memory").under.includes(at.title),
                         "the arrow pointing away from the middle moves to a sub-heading, got " + (at ? at.title : "nothing"))
            Driver.key(inward(at))
        },
        () => {
            Driver.check(selectedNode() === node, "the arrow pointing back moves to “2 Memory” again")
            const y = Driver.center(node).y
            const side = headingNodes().filter(n => n.depth === 1 && n.leftSide === node.leftSide && n !== node)
            const below = side.filter(n => Driver.center(n).y > y).sort((a, b) => Driver.center(a).y - Driver.center(b).y)
            const above = side.filter(n => Driver.center(n).y < y).sort((a, b) => Driver.center(b).y - Driver.center(a).y)
            neighbour = below.length > 0 ? below[0] : above[0]
            Driver.key(below.length > 0 ? "Down" : "Up")
        },
        () => {
            const at = selectedNode()
            Driver.check(at !== null && at === neighbour,
                         "Up and Down move to the nearest branch on the same side, “" + neighbour.title + "”, got " + (at ? at.title : "nothing"))
        },

        // ---- Clicking a chapter opens its page ----
        () => {
            node = titled("3 Structure")
            Driver.clickItem(node)
        },
        () => () => currentKind() === "document" && view.currentPage === entry("3 Structure").page,
        () => 300,
        () => {
            Driver.check(currentKind() === "document", "clicking a chapter switches to the document's tab")
            Driver.check(view.currentPage === entry("3 Structure").page,
                         "and shows the chapter's page, " + (entry("3 Structure").page + 1) + ", got " + (view.currentPage + 1))
            Driver.shot("mindmap-3-jumped")
        },

        // ---- A new highlight lands under its heading ----
        () => {
            const below = entry("3.1 Outlines")
            expected = headingAt(below.page, below.top + 120)
            view.goTo(below.page, below.top + 120)
        },
        () => 500,
        () => {
            const a = Driver.at(view, view.width * 0.38, 34)
            const b = Driver.at(view, view.width * 0.62, 62)
            Driver.drag(a.x, a.y, b.x, b.y)
        },
        () => 400,
        () => {
            Driver.check(view.hasSelection && view.selectionPage === expected.page,
                         "dragging over the page below “3.1 Outlines” selects its text: “" + view.selectedText + "”")
            firstWords = view.selectedText.split(/\s+/).filter(w => w !== "").slice(0, 3).join(" ")
            Driver.clickName("selection-color-0")
        },
        () => () => session.annotationCount === 1,
        () => { App.openMindMap(session) },
        () => () => currentKind() === "mindmap" && settled() && nodes().some(n => n.kind === "highlight" && n.fullText !== ""),
        () => 300,
        () => {
            mark = nodes().find(n => n.kind === "highlight")
            Driver.check(Qt.colorEqual(mark.markColor, Theme.highlightColors[0]), "the highlight's node carries its colour")
            Driver.check(firstWords !== "" && mark.fullText.includes(firstWords), "the node holds the highlighted words: “" + mark.fullText + "”")
            mapPage.map.select(mark.index)
            Driver.key(inward(mark))
        },
        () => {
            const at = selectedNode()
            Driver.check(at !== null && at.title === expected.title,
                         "the highlight hangs under “" + expected.title + "”, got " + (at ? at.title : "nothing"))
            Driver.shot("mindmap-4-highlight")
            // In a narrow window the highlight can hang outside the view. Bring it in first.
            mapPage.reveal(mark.index)
        },
        () => 500,
        () => {
            const c = Driver.center(mark)
            Driver.move(c.x, c.y)
        },
        () => 900,
        () => {
            const card = Driver.find("mindmap-card")
            Driver.check(card !== null && card.opacity > 0.9 && card.node === mark, "resting on the highlight shows its card with the whole passage")
            Driver.shot("mindmap-5-card")
        },

        // ---- Zooming and panning ----
        () => {
            node = titled("4 Listening")
            before = Driver.center(node)
            zoomBefore = mapPage.zoom
            Driver.wheel(before.x, before.y, 1)
        },
        () => 150,
        () => {
            Driver.check(Math.abs(mapPage.zoom - zoomBefore * 1.2) < 0.01, "a wheel notch zooms in, from " + zoomBefore.toFixed(2) + " to " + mapPage.zoom.toFixed(2))
            Driver.check(near(Driver.center(node), before), "and keeps the node under the pointer where it was")
            before = Driver.center(node)
            const from = Driver.at(viewport, 30, viewport.height - 70)
            Driver.drag(from.x, from.y, from.x + 120, from.y - 60)
        },
        () => 150,
        () => {
            const now = Driver.center(node)
            Driver.check(near(now, Qt.point(before.x + 120, before.y - 60)),
                         "dragging the map moves it with the pointer, by " + (now.x - before.x).toFixed(1) + ", " + (now.y - before.y).toFixed(1))
            Driver.clickName("mindmap-recentre")
        },
        () => 450,
        () => {
            const root = nodes().find(n => n.kind === "root")
            Driver.check(Math.abs(mapPage.zoom - 1) < 0.001 && near(Driver.center(root), Driver.center(viewport)),
                         "Recentre puts the title back in the middle at full size")
            Driver.key("F")
        },
        () => 450,
        () => {
            Driver.check(nodes().every(n => inside(n, viewport)), "F fits the whole map in view again")
        },

        // ---- Taking the map out ----
        () => { Driver.clickName("mindmap-export") },
        () => 300,
        () => { Driver.clickName("mindmap-copy-markdown") },
        () => 300,
        () => {
            const md = App.clipboardText()
            const lines = md.split("\n")
            const indent = line => line.search(/\S/)
            Driver.check(lines[0] === "- " + session.title, "the Markdown outline starts with the document's title: “" + lines[0] + "”")
            Driver.check(outline.every(h => md.includes("- " + h.title + " (p. " + (h.page + 1) + ")")), "every heading is in it with its page")
            const at = lines.findIndex(line => line.trim() === "- " + expected.title + " (p. " + (expected.page + 1) + ")")
            Driver.check(at >= 0 && indent(lines[at + 1]) === indent(lines[at]) + 2 && lines[at + 1].includes(firstWords),
                         "the highlight is one level under “" + expected.title + "” in it")
            image = Driver.outputPath("mindmap-export.png")
            mapPage.saveImage(image)
        },
        () => () => Driver.fileExists(image),
        () => 200,
        () => {
            const size = /(\d+) x (\d+)/.exec(Driver.run("file", [image]))
            Driver.check(size !== null && parseInt(size[1]) >= mapPage.map.bounds.width && parseInt(size[2]) >= mapPage.map.bounds.height,
                         "the map is saved as an image of the whole map: " + (size ? size[0] : "no PNG"))
            // A blank image has one colour. Branch colours, text and its smoothing make hundreds.
            const colours = parseInt(Driver.run("magick", [image, "-format", "%k", "info:"]))
            Driver.check(colours > 100, "the image shows the map, not an empty background: " + colours + " colours")
        },

        // ---- Themes ----
        () => { App.theme = "dark" },
        () => 600,
        () => { Driver.shot("mindmap-6-dark") },
        () => { node = titled("1 The Reading Loop"); const c = Driver.center(node); Driver.move(c.x, c.y) },
        () => 900,
        () => { Driver.shot("mindmap-7-dark-card") },
        () => { Driver.move(5, 500); App.theme = "sepia" },
        () => 600,
        () => { Driver.shot("mindmap-8-sepia") },
        () => { App.theme = "contrast" },
        () => 600,
        () => { Driver.shot("mindmap-9-contrast") },
        () => { App.theme = "light" }
    ]
}
