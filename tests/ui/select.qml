// SPDX-License-Identifier: GPL-3.0-or-later
// Selecting text with the pointer in a two-column page follows the columns.
import QtQuick
import Lectern

QtObject {
    property var view: null
    function mid(rect) { return Driver.at(view, rect.x + rect.width / 2, rect.y + rect.height / 2) }
    function before(rect) { return Driver.at(view, rect.x - 2, rect.y + rect.height / 2) }
    function after(rect) { return Driver.at(view, rect.x + rect.width + 2, rect.y + rect.height / 2) }
    property var steps: [
        () => { App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => { view.zoom = 1.0 },
        () => () => view.rectOfText(0, "Alpha paragraph").width > 0,
        () => 300,
        // Inside the left column: from "Alpha" down to "neighbouring".
        () => {
            const a = before(view.rectOfText(0, "Alpha")), b = after(view.rectOfText(0, "neighbouring"))
            Driver.drag(a.x, a.y, b.x, b.y, 16)
        },
        () => 400,
        () => {
            const text = view.selectedText
            Driver.check(text.startsWith("Alpha paragraph begins the left column."), "the selection starts at Alpha: " + text.slice(0, 40))
            Driver.check(text.includes("leak into the neighbouring"), "the selection reaches the last line of the paragraph")
            Driver.check(!text.includes("Delta") && !text.includes("Results") && !text.includes("Highlights"),
                         "nothing of the right column is selected")
            Driver.check(text.includes("lazy dog while the careful reader"), "lines are joined in reading order")
            Driver.check(Driver.find("selection-bar") !== null, "the selection bar appears")
            Driver.shot("select-column")
        },
        // From the left column into the right: everything between, in reading order.
        () => {
            Driver.key("Escape")
            const a = before(view.rectOfText(0, "Second paragraph")), b = after(view.rectOfText(0, "Delta paragraph"))
            Driver.drag(a.x, a.y, b.x, b.y, 16)
        },
        () => 400,
        () => {
            const text = view.selectedText
            const second = text.indexOf("Second paragraph"), method = text.indexOf("2 Method"), delta = text.indexOf("Delta paragraph")
            Driver.check(second === 0, "the cross-column selection starts where the drag began: " + text.slice(0, 30))
            Driver.check(method > second && delta > method, "the rest of the left column comes before the right column")
            Driver.check(!text.includes("Alpha paragraph"), "text above the starting point is left out")
            Driver.check(!text.includes("Echo paragraph"), "text below the end point is left out")
            Driver.shot("select-across-columns")
        },
        // A double click takes a word, a third click the line.
        () => {
            Driver.key("Escape")
            const p = mid(view.rectOfText(0, "careful"))
            Driver.doubleClick(p.x, p.y)
        },
        () => 300,
        () => {
            Driver.check(view.selectedText === "careful", "a double click selects the word, got “" + view.selectedText + "”")
            Driver.key("Ctrl+C")
        },
        () => 300,
        () => {
            Driver.check(App.clipboardText() === "careful", "Ctrl+C copies the selection, clipboard holds “" + App.clipboardText() + "”")
        }
    ]
}
