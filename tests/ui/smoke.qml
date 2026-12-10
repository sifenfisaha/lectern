// SPDX-License-Identifier: GPL-3.0-or-later
// Opens a document and looks at the main window.
import QtQuick
import Lectern

QtObject {
    property var view: null
    // Read before the runner switches to the light theme the scenarios are written against.
    property string firstTheme
    Component.onCompleted: firstTheme = App.theme
    property var steps: [
        () => {
            Driver.check(firstTheme === "dark", "a new reader starts in the dark theme, got " + firstTheme)
            Driver.shot("smoke-0-library")
        },
        () => { App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => 700,
        () => {
            Driver.check(view.pageCount === 1, "twocol.pdf shows its one page, got " + view.pageCount)
            Driver.check(App.tabs.count === 2, "the library and the document are both tabs")
            Driver.shot("smoke-1-document")
        },
        () => { Driver.clickName("sidebar-toggle") },
        () => 400,
        () => { Driver.shot("smoke-2-sidebar") },
        () => { App.theme = "dark" },
        () => 500,
        () => { Driver.shot("smoke-3-dark") },
        () => { App.theme = "light" }
    ]
}
