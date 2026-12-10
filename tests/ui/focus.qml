// SPDX-License-Identifier: GPL-3.0-or-later
// Focus mode hides every bar and menu and leaves the page.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property real widthBefore: 0
    property var steps: [
        () => { App.openFile(Driver.fixture("book.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => 400,
        () => {
            widthBefore = view.width
            Driver.check(Driver.find("rail").x === 0 && Driver.find("tab-strip").y === 0 && Driver.find("document-toolbar").y === 0,
                         "the rail, tabs and toolbar are showing")
            Driver.clickItem(view)
            Driver.key("F11")
        },
        () => 700,
        () => {
            Driver.check(App.focusMode, "F11 turns focus mode on")
            const rail = Driver.find("rail"), strip = Driver.find("tab-strip"), bar = Driver.find("document-toolbar")
            Driver.check(rail.x <= -rail.width, "the rail is off screen")
            Driver.check(strip.y <= -strip.height, "the tab strip is off screen")
            Driver.check(bar.y <= -bar.height, "the toolbar is off screen")
            // The window's own size, whatever screen the scenario runs on.
            let whole = view
            while (whole.parent)
                whole = whole.parent
            Driver.check(view.width > widthBefore + 40 && Math.abs(view.width - whole.width) < 2 && Math.abs(view.height - whole.height) < 2,
                         "the page area fills the window: " + view.width + " x " + view.height + " of " + whole.width + " x " + whole.height)
            Driver.shot("focus-on")
            Driver.key("PgDown")
        },
        () => 500,
        () => {
            Driver.check(view.scrollY > 100, "reading keys still work in focus mode")
            Driver.key("Escape")
        },
        () => 700,
        () => {
            Driver.check(!App.focusMode, "Esc leaves focus mode")
            Driver.check(Driver.find("rail").x === 0 && Driver.find("tab-strip").y === 0 && Driver.find("document-toolbar").y === 0,
                         "the rail, tabs and toolbar are back")
            Driver.clickName("focus-button")
        },
        () => 700,
        () => {
            Driver.check(App.focusMode, "the focus button turns it on too")
            const p = Driver.at(view, view.width - 30, 30)
            Driver.move(p.x, p.y)
        },
        () => 500,
        () => { Driver.shot("focus-exit-button"); Driver.clickName("focus-exit") },
        () => 600,
        () => { Driver.check(!App.focusMode, "the corner button leaves focus mode with the mouse") }
    ]
}
