// SPDX-License-Identifier: GPL-3.0-or-later
// Side-by-side comparison: two versions of one memo, then a file with itself, a locked file, a
// broken file and a scanned file.
import QtQuick
import Lectern

QtObject {
    id: scenario

    property var page: null
    property var left: null
    property var right: null
    property real rightBefore: 0
    property real leftBefore: 0
    property int focusBefore: -1
    property int expectedRemoved: -1
    property int expectedAdded: -1
    property int removedBeforeSwap: -1
    property var samples: []

    function sample() {
        samples.push(right.scrollY)
        return 30
    }

    readonly property var c: page ? page.controller : null

    /// The words of a PDF as pdftotext reads them, split the way the diff splits them.
    function wordsOf(file) {
        return Driver.run("pdftotext", [Driver.fixture(file), "-"]).split(/\s+/).filter(word => word !== "")
    }

    /// The length of the longest common subsequence of two word lists. A shortest edit script
    /// keeps exactly this many words, so it fixes how many any word diff removes and adds.
    function commonWords(a, b) {
        let previous = new Int32Array(b.length + 1)
        let row = new Int32Array(b.length + 1)
        for (let i = 1; i <= a.length; ++i) {
            for (let j = 1; j <= b.length; ++j)
                row[j] = a[i - 1] === b[j - 1] ? previous[j - 1] + 1 : Math.max(previous[j], row[j - 1])
            const swap = previous
            previous = row
            row = swap
        }
        return previous[b.length]
    }

    /// Pixels of a view that show a colour, give or take a few levels.
    function pixelsOf(view, color, tolerance) {
        const at = Driver.at(view, 0, 0)
        return Driver.countColor(at.x, at.y, view.width, view.height, color, tolerance === undefined ? 10 : tolerance)
    }

    function currentRow() {
        for (const row of Driver.findAll("compare-change-row")) {
            if (row.current)
                return row
        }
        return null
    }

    function openCompare(first, second) {
        while (App.tabs.count > 1)
            App.closeTab(App.tabs.count - 1)
        App.openCompare(Driver.fixture(first), Driver.fixture(second))
    }

    function waitForPage() {
        return () => {
            page = Driver.find("compare-page")
            if (!page)
                return false
            left = Driver.find("compare-left-view")
            right = Driver.find("compare-right-view")
            return left !== null && right !== null
        }
    }

    property var steps: [
        // ---- Two versions of one memo ----
        () => {
            const a = wordsOf("v1.pdf")
            const b = wordsOf("v2.pdf")
            const common = commonWords(a, b)
            expectedRemoved = a.length - common
            expectedAdded = b.length - common
            Driver.note("pdftotext: " + a.length + " and " + b.length + " words, " + common + " in common")
            openCompare("v1.pdf", "v2.pdf")
        },
        () => waitForPage(),
        () => { Driver.shot("compare-0-opening") },
        () => () => c.phase === CompareController.Ready,
        () => 900,
        () => {
            Driver.check(c.count > 0, "the memo versions differ, " + c.count + " changes")
            Driver.check(c.removedWords > 0 && c.addedWords > 0, "words were removed and added: " + c.removedWords + " and " + c.addedWords)
            Driver.check(c.removedWords === expectedRemoved && c.addedWords === expectedAdded,
                         "the counts match a word diff of the fixtures: removed " + c.removedWords + " (" + expectedRemoved
                         + "), added " + c.addedWords + " (" + expectedAdded + ")")
            const removedLabel = Driver.find("compare-removed-count")
            const addedLabel = Driver.find("compare-added-count")
            Driver.check(removedLabel !== null && removedLabel.text.indexOf(String(c.removedWords)) >= 0, "the bar shows the removed count: " + (removedLabel ? removedLabel.text : "missing"))
            Driver.check(addedLabel !== null && addedLabel.text.indexOf(String(c.addedWords)) >= 0, "the bar shows the added count: " + (addedLabel ? addedLabel.text : "missing"))
            Driver.check(c.current === 0, "the first change is in focus")
            const position = Driver.find("compare-position")
            Driver.check(position !== null && position.text === "Change 1 of " + c.count, "the bar says where the focus is: " + (position ? position.text : "missing"))
            Driver.check(Driver.findAll("compare-change-row").length > 0, "the list shows the changes")

            const removed = pixelsOf(left, c.removedColor) + pixelsOf(left, c.removedFocusColor)
            const added = pixelsOf(right, c.addedColor) + pixelsOf(right, c.addedFocusColor)
            Driver.check(removed > 200, "removed text is marked on the left, " + removed + " px")
            Driver.check(added > 200, "added text is marked on the right, " + added + " px")
            Driver.check(pixelsOf(left, c.addedColor) + pixelsOf(left, c.addedFocusColor) < 20, "the left side has no added marks")
            Driver.check(pixelsOf(left, c.removedFocusColor) > 50 && pixelsOf(right, c.addedFocusColor) > 50,
                         "the change in focus stands out on both sides")
            Driver.shot("compare-1-light")
        },

        // ---- Next change ----
        () => {
            focusBefore = c.current
            Driver.clickName("compare-next")
        },
        () => 900,
        () => {
            Driver.check(c.current === focusBefore + 1, "next change moves the focus to " + (focusBefore + 2) + ", got " + (c.current + 1))
            const row = currentRow()
            Driver.check(row !== null, "the list highlights the change in focus")
            const kind = row ? row.kind : ""
            const onLeft = pixelsOf(left, c.removedFocusColor)
            const onRight = pixelsOf(right, c.addedFocusColor)
            Driver.check(kind === "added" || onLeft > 30, "the left view shows the focused change (" + kind + "), " + onLeft + " px")
            Driver.check(kind === "removed" || onRight > 30, "the right view shows the focused change (" + kind + "), " + onRight + " px")
            Driver.shot("compare-2-next")
        },
        () => { Driver.key("F7") },
        () => 900,
        () => {
            Driver.check(c.current === (focusBefore + 2) % c.count, "F7 steps to the change after it")
            Driver.key("Shift+F7")
        },
        () => 900,
        () => Driver.check(c.current === focusBefore + 1, "Shift+F7 steps back"),

        // ---- Scrolling together ----
        // The shorter document is made 1.7 panes tall, whatever the size of the window, so both
        // sides scroll and the reading line stays on shared text for the first notch. The first
        // zoom makes the content taller than the pane, where its height is the document's own.
        () => { left.zoom = 1.0 },
        () => 600,
        () => { left.zoom = left.zoom * 1.7 * left.height / left.contentHeight },
        () => 600,
        () => {
            left.scrollToStart()
        },
        () => 400,
        () => {
            Driver.check(right.scrollY < 40, "the right view follows the left one to the top, at " + Math.round(right.scrollY))
            leftBefore = left.scrollY
            rightBefore = right.scrollY
            const at = Driver.center(left)
            Driver.wheel(at.x, at.y, -1)
        },
        () => 700,
        () => {
            Driver.check(left.scrollY > leftBefore + 50, "the wheel scrolls the left view, " + Math.round(leftBefore) + " to " + Math.round(left.scrollY))
            Driver.check(right.scrollY > rightBefore + 50, "the right view scrolls with it, " + Math.round(rightBefore) + " to " + Math.round(right.scrollY))
            Driver.check(Math.abs((right.scrollY - rightBefore) - (left.scrollY - leftBefore)) < 4,
                         "over shared text both move the same distance")
            const at = Driver.center(left)
            Driver.wheel(at.x, at.y, -12)
        },
        () => 900,
        () => {
            // v2 gained a paragraph, which pushed its appendix from page 2 to page 3. Following
            // the text, the right view stays a page ahead and at the same height on the page.
            Driver.check(right.anchorPage === left.anchorPage + 1,
                         "the right view follows the text, not the page number: pages " + (left.anchorPage + 1) + " and " + (right.anchorPage + 1))
            Driver.check(Math.abs(left.anchorOffset - right.anchorOffset) < 0.02,
                         "the shared text sits at the same height: " + left.anchorOffset.toFixed(3) + " and " + right.anchorOffset.toFixed(3))
            Driver.check(left.scrollY >= left.contentHeight - left.height - 1 && right.scrollY >= right.contentHeight - right.height - 1,
                         "both views reach their ends together")
            Driver.shot("compare-3-scrolled")
            leftBefore = left.scrollY
            rightBefore = right.scrollY
            const at = Driver.center(right)
            Driver.wheel(at.x, at.y, 4)
        },
        () => 700,
        () => {
            Driver.check(right.scrollY < rightBefore - 100, "the wheel scrolls the right view up")
            Driver.check(left.scrollY < leftBefore - 100, "and the left view follows it, " + Math.round(leftBefore) + " to " + Math.round(left.scrollY))
            samples = []
            const at = Driver.center(left)
            Driver.wheel(at.x, at.y, -2)
        },
        () => sample(), () => sample(), () => sample(), () => sample(), () => sample(),
        () => sample(), () => sample(), () => sample(), () => sample(), () => sample(),
        () => 400,
        () => sample(),
        () => 300,
        () => {
            sample()
            let steady = true
            for (let i = 1; i < samples.length; ++i)
                steady = steady && samples[i] >= samples[i - 1] - 0.5
            Driver.check(steady, "the follower glides one way with the leader, no jitter: " + samples.map(Math.round).join(" "))
            Driver.check(samples[samples.length - 1] === samples[samples.length - 2], "and rests when the leader stops")
            Driver.clickName("compare-sync")
        },
        () => 300,
        () => {
            Driver.check(!c.scrollTogether, "the toggle turns scrolling together off")
            leftBefore = left.scrollY
            rightBefore = right.scrollY
            const at = Driver.center(left)
            Driver.wheel(at.x, at.y, 3)
        },
        () => 700,
        () => {
            Driver.check(left.scrollY < leftBefore - 50, "the wheel still scrolls the left view")
            Driver.check(Math.abs(right.scrollY - rightBefore) < 1, "the right view stays where it was, " + Math.round(rightBefore) + " and " + Math.round(right.scrollY))
            Driver.clickName("compare-sync")
        },
        () => 300,
        () => Driver.check(c.scrollTogether, "the toggle turns it back on"),

        // ---- A document that fits its pane whole ----
        // Zoomed out until the two pages of v1 fit, the left side has nowhere to scroll.
        // Scrolling over it still means the comparison, so the right side takes the wheel and the keys.
        () => { left.zoom = 1.0 },
        () => 600,
        () => { left.zoom = left.zoom * 0.8 * left.height / left.contentHeight },
        () => 600,
        () => {
            Driver.check(left.contentHeight <= left.height && right.contentHeight > right.height + 60,
                         "zoomed out, the left document fits its pane and the right one does not: "
                         + Math.round(left.contentHeight) + " and " + Math.round(right.contentHeight) + " in " + Math.round(left.height))
            right.scrollToStart()
        },
        () => 300,
        () => {
            rightBefore = right.scrollY
            const at = Driver.center(left)
            Driver.wheel(at.x, at.y, -1)
        },
        () => 700,
        () => {
            Driver.check(right.scrollY > rightBefore + 50 && left.scrollY === 0,
                         "the wheel over the document that fits scrolls the other one, " + Math.round(rightBefore) + " to " + Math.round(right.scrollY))
            left.forceActiveFocus()
            Driver.key("End")
        },
        () => 500,
        () => {
            Driver.check(right.scrollY >= right.contentHeight - right.height - 1,
                         "End, pressed in the document that fits, takes the other one to its end")
            Driver.key("Home")
        },
        () => 500,
        () => {
            Driver.check(right.scrollY < 1, "and Home takes it back to the top")
            const at = Driver.center(left)
            Driver.swipe(at.x, at.y, 0, -90, 120)
        },
        () => () => !Driver.swiping(),
        () => { samples = [right.scrollY] },
        () => 700,
        () => {
            Driver.check(samples[0] > 60, "a touchpad swipe over the document that fits moves the other one, to " + Math.round(samples[0]))
            Driver.check(right.scrollY > samples[0] + 20,
                         "and the flick rolls on there after the fingers lift, to " + Math.round(right.scrollY))
        },

        // ---- Zoom both sides ----
        () => { Driver.clickName("compare-zoom-in") },
        () => 600,
        () => {
            Driver.check(left.zoomMode === ViewModes.Custom && Math.abs(left.zoom - right.zoom) < 0.001,
                         "zoom in changes both sides alike: " + left.zoom.toFixed(2) + " and " + right.zoom.toFixed(2))
            left.zoomMode = ViewModes.FitWidth
        },
        () => 400,
        () => Driver.check(right.zoomMode === ViewModes.FitWidth, "fit width applies to both sides"),

        // ---- Selecting and copying ----
        () => {
            left.scrollToStart()
            App.copyText("")
        },
        () => 400,
        () => {
            const from = Driver.at(left, left.width * 0.2, 120)
            const to = Driver.at(left, left.width * 0.7, 160)
            Driver.drag(from.x, from.y, to.x, to.y)
        },
        () => 300,
        () => {
            Driver.check(left.hasSelection && left.selectedText.length > 5, "text can be selected on the left: \"" + left.selectedText.slice(0, 40) + "\"")
            Driver.key("Ctrl+C")
        },
        () => 200,
        () => {
            Driver.check(App.clipboardText() === left.selectedText, "Ctrl+C copies the selection")
            const from = Driver.at(right, right.width * 0.2, 120)
            const to = Driver.at(right, right.width * 0.7, 160)
            Driver.drag(from.x, from.y, to.x, to.y)
        },
        () => 300,
        () => {
            Driver.check(right.hasSelection && !left.hasSelection, "selecting on the right clears the left selection")
            Driver.key("Escape")
        },
        () => 200,
        () => Driver.check(!right.hasSelection, "Escape clears the selection"),

        // ---- The divider ----
        () => {
            const divider = Driver.find("compare-divider")
            leftBefore = left.width
            const at = Driver.center(divider)
            Driver.drag(at.x, at.y, at.x + 120, at.y)
        },
        () => 400,
        () => {
            Driver.check(left.width > leftBefore + 100, "dragging the divider widens the left side, " + leftBefore + " to " + left.width)
            Driver.shot("compare-4-divider")
            const divider = Driver.find("compare-divider")
            const at = Driver.center(divider)
            Driver.doubleClick(at.x, at.y)
        },
        () => 400,
        () => Driver.check(Math.abs(left.width - right.width) <= 2, "double-clicking the divider evens the sides"),

        // ---- Swapping sides ----
        () => {
            removedBeforeSwap = c.removedWords
            Driver.clickName("compare-swap")
        },
        () => 600,
        () => {
            left = Driver.find("compare-left-view")
            right = Driver.find("compare-right-view")
            Driver.check(left.session.fileName === "v2.pdf" && right.session.fileName === "v1.pdf", "swap puts v2 on the left")
            Driver.check(c.addedWords === removedBeforeSwap, "what was removed now counts as added")
            const removed = pixelsOf(left, c.removedColor) + pixelsOf(left, c.removedFocusColor)
            Driver.check(removed > 100, "the left side shows removed marks after the swap, " + removed + " px")
            Driver.shot("compare-5-swapped")
            Driver.clickName("compare-swap")
        },
        () => 600,
        () => {
            left = Driver.find("compare-left-view")
            right = Driver.find("compare-right-view")
            Driver.check(left.session.fileName === "v1.pdf", "swapping again restores the order")
        },

        // ---- Themes ----
        () => { App.theme = "dark" },
        () => 700,
        () => {
            const removed = pixelsOf(left, page.onPaper(c.removedColor), 14) + pixelsOf(left, page.onPaper(c.removedFocusColor), 14)
            const added = pixelsOf(right, page.onPaper(c.addedColor), 14) + pixelsOf(right, page.onPaper(c.addedFocusColor), 14)
            Driver.check(removed > 200 && added > 200, "marks show on dark paper: " + removed + " and " + added + " px")
            Driver.shot("compare-6-dark")
        },
        () => { App.theme = "contrast" },
        () => 700,
        () => { Driver.shot("compare-7-contrast") },
        () => { App.theme = "sepia" },
        () => 700,
        () => { Driver.shot("compare-8-sepia") },
        () => { App.theme = "light" },
        () => 500,

        // ---- A file compared with itself ----
        () => { openCompare("v1.pdf", "v1.pdf") },
        () => waitForPage(),
        () => () => c.phase === CompareController.Ready,
        () => 500,
        () => {
            Driver.check(c.count === 0 && c.removedWords === 0 && c.addedWords === 0, "a file has no differences with itself")
            Driver.check(Driver.find("compare-identical") !== null, "the bar says there are no differences")
            Driver.check(Driver.find("compare-list-message") !== null, "the list says there is nothing to list")
            Driver.shot("compare-9-identical")
        },
        () => { App.theme = "dark" },
        () => 600,
        () => { Driver.shot("compare-10-identical-dark") },
        () => { App.theme = "light" },

        // ---- A locked file ----
        () => { openCompare("encrypted.pdf", "v1.pdf") },
        () => waitForPage(),
        () => () => c.phase === CompareController.Locked,
        () => 300,
        () => {
            Driver.check(c.problemFile === "encrypted.pdf", "the bar names the locked file")
            Driver.check(Driver.find("compare-left-password") !== null, "the locked side asks for its password")
            Driver.shot("compare-11-locked")
            Driver.clickName("compare-left-password-field")
            Driver.type("nope")
            Driver.key("Return")
        },
        () => 800,
        () => {
            const message = Driver.find("compare-left-password-message")
            Driver.check(c.phase === CompareController.Locked && message !== null && message.text.indexOf("did not open") >= 0,
                         "a wrong password says so: " + (message ? message.text : "missing"))
            Driver.shot("compare-11b-wrong-password")
            Driver.clickName("compare-left-password-field")
            Driver.key("Ctrl+A")
            Driver.type("reader")
            Driver.key("Return")
        },
        () => () => c.phase === CompareController.Ready || c.phase === CompareController.NoText,
        () => 300,
        () => {
            Driver.check(c.phase === CompareController.Ready && c.count > 0, "after unlocking, the two are compared: " + c.count + " changes")
            Driver.shot("compare-12-unlocked")
        },

        // ---- A broken file ----
        () => { openCompare("compare/broken.pdf", "v1.pdf") },
        () => waitForPage(),
        () => () => c.phase === CompareController.Failed,
        () => 300,
        () => {
            Driver.check(c.problemFile === "broken.pdf", "the bar names the file that failed")
            Driver.check(Driver.find("compare-left-failed") !== null, "the broken side says it could not be opened")
            Driver.shot("compare-13-failed")
        },

        // ---- A scanned file ----
        () => { openCompare("scanned.pdf", "v1.pdf") },
        () => waitForPage(),
        () => () => (c.phase === CompareController.Reading && Driver.find("compare-left-chip") !== null)
                    || c.phase === CompareController.Ready || c.phase === CompareController.NoText,
        () => {
            Driver.check(c.phase === CompareController.Reading, "the scanned side shows that it is being read")
            Driver.check(Driver.find("compare-busy") !== null, "the bar shows the reading progress")
            Driver.shot("compare-14-scanning")
        },
        () => () => c.phase === CompareController.Ready || c.phase === CompareController.NoText,
        () => 400,
        () => {
            Driver.note("scanned.pdf ends in phase " + c.phase + " with " + c.count + " changes")
            Driver.shot("compare-15-scanned-done")
        }
    ]
}
