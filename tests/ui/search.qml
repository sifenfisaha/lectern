// SPDX-License-Identifier: GPL-3.0-or-later
// Find in document: plain words, options, and pattern matching.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var finder: null
    property var steps: [
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => { finder = Driver.find("document-page").finder; Driver.clickItem(view); Driver.key("Ctrl+F") },
        () => () => Driver.find("find-field") !== null && Driver.find("find-field").activeFocus,
        () => { Driver.type("keystone3") },
        () => () => finder.count > 0 && !finder.busy,
        () => 500,
        () => {
            Driver.check(finder.count === 1, "“keystone3” occurs once in the book, found " + finder.count)
            Driver.check(finder.current === 0, "the first match is in focus")
            Driver.check(view.currentPage === 9, "the view jumped to the match in chapter 3 on page 10, now on page " + (view.currentPage + 1))
            const r = view.rectOfText(view.currentPage, "keystone3")
            const p = Driver.at(view, r.x, r.y)
            Driver.check(r.width > 0 && Driver.countColor(p.x, p.y, r.width, r.height, "#ff922b", 70) > 30, "the match is marked on the page")
            Driver.check(Driver.find("find-status").text === "1 of 1", "the bar shows “1 of 1”, got “" + Driver.find("find-status").text + "”")
            Driver.shot("search-plain")
        },
        // Case and whole-word options.
        () => { Driver.key("Ctrl+A"); Driver.type("chapter") },
        () => () => finder.count > 0 && !finder.busy,
        () => 300,
        () => {
            scenarioCount = finder.count
            Driver.check(finder.count > 8, "“chapter” matches many times without case, found " + finder.count)
            Driver.clickName("find-case")
        },
        () => () => !finder.busy && finder.caseSensitive,
        () => 300,
        () => {
            Driver.check(finder.count > 0 && finder.count < scenarioCount, "match case leaves fewer: " + finder.count + " of " + scenarioCount)
            Driver.clickName("find-case")
            Driver.key("Ctrl+A"); Driver.type("key")
        },
        () => () => !finder.busy && finder.query === "key",
        () => 400,
        () => {
            Driver.check(finder.count >= 4, "“key” matches inside keystone, found " + finder.count)
            Driver.clickName("find-word")
        },
        () => () => !finder.busy && finder.wholeWord,
        () => 300,
        () => {
            Driver.check(finder.count === 0, "whole words only: “key” alone does not occur, found " + finder.count)
            Driver.check(Driver.find("find-status").text === "No matches", "the bar says so: “" + Driver.find("find-status").text + "”")
            Driver.clickName("find-word")
        },
        // Pattern matching.
        // The option buttons leave the caret in the field, so typing goes on without a click.
        () => { Driver.clickName("find-regex"); Driver.key("Ctrl+A"); Driver.type("keystone\\d") },
        () => () => !finder.busy && finder.regex && finder.count > 0,
        () => 400,
        () => {
            Driver.check(finder.count === 4, "the pattern keystone\\d matches the four chapter markers, found " + finder.count)
            Driver.check(Driver.find("find-field").activeFocus, "the caret stayed in the field after clicking an option")
            first = finder.current
            Driver.key("Return")
        },
        () => 500,
        () => { Driver.key("Return") },
        () => 500,
        () => {
            Driver.check(finder.current === ((first + 2) % 4), "Enter steps through the matches, now at " + (finder.current + 1))
            Driver.key("Shift+Return")
        },
        () => 400,
        () => {
            Driver.check(finder.current === ((first + 1) % 4), "Shift+Enter steps back")
            Driver.clickName("sidebar-toggle")
        },
        () => 300,
        () => { Driver.clickName("sidebar-panel-search") },
        () => 500,
        () => {
            const rows = Driver.findAll("result-row")
            Driver.check(rows.length === 4, "the sidebar lists the four matches, got " + rows.length)
            Driver.shot("search-pattern")
            Driver.clickItem(rows[3])
        },
        () => 600,
        () => {
            Driver.check(finder.current === 3, "clicking a result puts it in focus")
            Driver.check(view.currentPage === 12, "and the view goes to chapter 4 on page 13, now on page " + (view.currentPage + 1))
            Driver.clickItem(Driver.find("find-field")); Driver.key("Ctrl+A"); Driver.type("key(")
        },
        () => () => finder.error !== "",
        () => 300,
        () => {
            Driver.check(finder.count === 0 && finder.error !== "", "an invalid pattern is reported: " + finder.error)
            Driver.shot("search-invalid-pattern")
            Driver.key("Escape")
        },
        () => 400,
        () => {
            Driver.check(Driver.find("find-field") === null, "Esc closes the find bar")
            Driver.check(finder.query === "" && finder.count === 0, "and clears the marks")
        }
    ]
    property int scenarioCount: 0
    property int first: 0
}
