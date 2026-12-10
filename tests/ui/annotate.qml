// SPDX-License-Identifier: GPL-3.0-or-later
// Highlights, ink and notes are written into the PDF itself.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property string file
    function mid(rect) { return Driver.at(view, rect.x + rect.width / 2, rect.y + rect.height / 2) }
    property var steps: [
        () => { file = Driver.copyOfFixture("twocol.pdf", "annotated.pdf"); App.openFile(file) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        // 100%, or the width of the window when the page is wider than that.
        () => { view.fitWidthWithin(1.0, 1.0) },
        () => () => view.rectOfText(0, "Alpha paragraph").width > 0,
        () => 300,
        // A highlight through the selection bar.
        () => {
            const a = mid(view.rectOfText(0, "quick")), b = mid(view.rectOfText(0, "lazy dog"))
            Driver.drag(a.x - 16, a.y, b.x + 24, b.y, 12)
        },
        () => () => Driver.find("selection-color-1") !== null,
        () => 250,
        () => { Driver.shot("annotate-selection-bar"); Driver.clickName("selection-color-1") },
        () => 400,
        () => {
            Driver.check(App.activeSession.annotationCount === 1, "the highlight is added, count " + App.activeSession.annotationCount)
            Driver.check(!view.hasSelection, "making a highlight clears the selection")
            const r = view.rectOfText(0, "brown")
            const p = Driver.at(view, r.x, r.y)
            Driver.check(Driver.countColor(p.x, p.y, r.width, r.height, "#8ce99a", 60) > 50, "the highlighted words are tinted green on the page")
        },
        // Ink with the pen tool.
        () => { Driver.clickName("tool-ink") },
        () => {
            Driver.check(view.tool === PdfView.Ink, "the pen button selects the pen")
            const r = view.rectOfText(0, "4 Discussion")
            const p = Driver.at(view, r.x, r.y + r.height + 6)
            Driver.press(p.x, p.y)
            for (let i = 1; i <= 24; ++i)
                Driver.move(p.x + i * 7, p.y + Math.sin(i / 2) * 5)
            Driver.release(p.x + 24 * 7, p.y)
        },
        () => 400,
        () => {
            Driver.check(App.activeSession.annotationCount === 2, "the stroke is added, count " + App.activeSession.annotationCount)
            const r = view.rectOfText(0, "4 Discussion")
            const p = Driver.at(view, r.x, r.y + r.height - 4)
            Driver.check(Driver.countColor(p.x, p.y, 180, 24, "#e03131", 70) > 60, "the stroke is drawn in red under the heading")
        },
        // A note placed on the page, with text.
        () => { Driver.clickName("tool-note") },
        () => {
            const r = view.rectOfText(0, "3 Results")
            const p = Driver.at(view, r.x + r.width + 40, r.y + 4)
            Driver.click(p.x, p.y)
        },
        () => () => Driver.find("annotation-note") !== null,
        () => 200,
        () => { Driver.type("Check these numbers") },
        () => 200,
        () => { Driver.shot("annotate-note-editor"); Driver.key("Escape") },
        () => 500,
        () => {
            Driver.check(App.activeSession.annotationCount === 3, "the note is added, count " + App.activeSession.annotationCount)
            Driver.check(view.tool === PdfView.Select, "placing a note returns to the selection tool")
            Driver.clickName("sidebar-toggle")
        },
        () => 300,
        () => { Driver.clickName("sidebar-panel-annotations") },
        () => 500,
        () => {
            Driver.check(Driver.findAll("annotation-row").length === 3, "the sidebar lists three annotations, got " + Driver.findAll("annotation-row").length)
            Driver.shot("annotate-sidebar")
        },
        // Undo and redo.
        // The note's text was one change and placing the note another.
        () => { Driver.key("Ctrl+Z") },
        () => 300,
        () => { Driver.key("Ctrl+Z") },
        () => 300,
        () => {
            Driver.check(App.activeSession.annotationCount === 2, "undoing twice removes the note, count " + App.activeSession.annotationCount)
            Driver.key("Ctrl+Shift+Z")
        },
        () => 300,
        () => { Driver.key("Ctrl+Shift+Z") },
        () => 300,
        () => { Driver.check(App.activeSession.annotationCount === 3, "redoing twice brings it back, count " + App.activeSession.annotationCount) },
        // The same from the toolbar. One too narrow for the two buttons keeps them in its More menu.
        () => { Driver.clickName(Driver.find("undo") ? "undo" : "more-button") },
        () => 300,
        () => {
            if (Driver.find("more-undo"))
                Driver.clickName("more-undo")
        },
        () => 300,
        () => {
            Driver.check(App.activeSession.canRedo, "Undo in the toolbar takes the last change back")
            Driver.clickName(Driver.find("redo") ? "redo" : "more-button")
        },
        () => 300,
        () => {
            if (Driver.find("more-redo"))
                Driver.clickName("more-redo")
        },
        () => 300,
        () => {
            Driver.check(!App.activeSession.canRedo && App.activeSession.annotationCount === 3, "and Redo in the toolbar brings it back")
        },
        // Saved into the file: wait for the autosave, then read the file from outside the app.
        () => () => !App.activeSession.unsaved,
        () => 300,
        () => {
            const raw = Driver.run("qpdf", ["--qdf", "--object-streams=disable", file, "-"])
            Driver.check(raw.includes("/Subtype /Highlight"), "the file holds a Highlight annotation")
            Driver.check(raw.includes("/Subtype /Ink"), "the file holds an Ink annotation")
            // Poppler writes text strings as UTF-16 in hex: "Check" is 0043 0068 0065 0063 006b.
            Driver.check(raw.includes("/Subtype /Text") && raw.toLowerCase().includes("feff0043006800650063006b"),
                         "the file holds the note and its words")
            // The login name must not travel with the file. Poppler writes names as UTF-16 hex.
            const login = Driver.run("id", ["-un"]).trim()
            let hex = ""
            for (let i = 0; i < login.length; ++i)
                hex += ("000" + login.charCodeAt(i).toString(16)).slice(-4)
            Driver.check(login.length > 0 && !raw.includes(login) && !raw.toLowerCase().includes(hex),
                         "the login name is not written into the file")
            Driver.note("annotation objects: " + (raw.match(/\/Subtype \/(Highlight|Ink|Text|Popup)/g) || []).join(" "))
            const original = Driver.run("qpdf", ["--qdf", "--object-streams=disable", Driver.fixture("twocol.pdf"), "-"])
            Driver.check(!original.includes("/Subtype /Highlight"), "the fixture itself was not touched")
            Driver.shot("annotate-done")
        },
        // Open the file fresh: the annotations come back from the PDF.
        () => { App.closeTab(App.currentTab) },
        () => 500,
        () => { App.openFile(file) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 && App.activeSession && App.activeSession.annotationCount > 0 },
        () => 500,
        () => {
            Driver.check(App.activeSession.annotationCount === 3, "reopening the file shows its three annotations, got " + App.activeSession.annotationCount)
            Driver.clickName("sidebar-panel-annotations")
            // The pointer leaves the button, so its tooltip is gone from the screenshot.
            const middle = Driver.center(view)
            Driver.move(middle.x, middle.y)
        },
        () => 400,
        () => {
            Driver.shot("annotate-reopened")
            const r = view.rectOfText(0, "brown")
            const p = Driver.at(view, r.x, r.y)
            Driver.check(Driver.countColor(p.x, p.y, r.width, r.height, "#8ce99a", 60) > 50, "the highlight is drawn again after reopening")
            // Clicking the highlight opens its popover with the quoted words.
            Driver.click(p.x + r.width / 2, p.y + r.height / 2)
        },
        () => () => Driver.find("annotation-quote") !== null,
        () => {
            const quote = Driver.find("annotation-quote").text
            Driver.check(quote.includes("quick") && quote.includes("lazy dog"), "the popover quotes the highlighted words: " + quote)
            Driver.shot("annotate-popover")
            Driver.clickName("annotation-delete")
        },
        () => 400,
        () => { Driver.check(App.activeSession.annotationCount === 2, "deleting from the popover removes the highlight") }
    ]
}
