// SPDX-License-Identifier: GPL-3.0-or-later
// Without a speech engine the reader says what to install instead of failing silently.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var reader: null
    property var steps: [
        () => { App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => { reader = Driver.find("document-page").reader },
        () => {
            if (reader.available) {
                Driver.note("this machine has a speech engine (" + reader.engineName + "), so the missing-engine message is not shown")
                Driver.finish()
                return
            }
            Driver.clickName("speak-button")
        },
        () => () => Driver.find("speech-problem") !== null,
        () => 300,
        () => {
            const text = Driver.find("speech-problem").text
            Driver.check(text.includes("speech-dispatcher") || text.includes("flite"), "the message names what to install: " + text)
            Driver.check(reader.state === ReadAloud.Stopped, "nothing pretends to play")
            Driver.shot("speech-missing")
        }
    ]
}
