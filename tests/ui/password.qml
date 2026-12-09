// SPDX-License-Identifier: GPL-3.0-or-later
// A locked PDF asks for its password and opens with the right one.
import QtQuick
import Lectern

QtObject {
    property var steps: [
        () => { App.openFile(Driver.fixture("encrypted.pdf")) },
        () => () => Driver.find("password-field") !== null,
        () => 300,
        () => { Driver.shot("password-prompt"); Driver.type("wrong"); Driver.key("Return") },
        () => 900,
        () => {
            Driver.check(Driver.find("password-field") !== null, "a wrong password keeps the prompt")
            Driver.shot("password-wrong")
            Driver.key("Ctrl+A"); Driver.type("reader"); Driver.key("Return")
        },
        () => () => { const v = Driver.find("pdf-view"); return v && v.pageCount > 0 },
        () => 500,
        () => {
            Driver.check(Driver.find("password-field") === null, "the right password opens the document")
            Driver.shot("password-open")
        }
    ]
}
