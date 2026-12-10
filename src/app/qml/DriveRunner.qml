// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the steps of a scenario file one after another. See tests/ui/README.md.
//
// A step is a function. What it returns says when the next step runs: nothing waits 200 ms,
// a number waits that many milliseconds, and a function is polled until it returns true
// (a failure is recorded after `patience` ms).
import QtQuick
import Lectern

Item {
    id: runner

    property var scenario: null
    property int index: 0
    property var pending: null
    property double deadline: 0
    property int patience: 10000

    function start(scenario) {
        runner.scenario = scenario
        // The scenarios were written against light pages, and a new reader starts in the dark theme.
        App.theme = "light"
        index = 0
        timer.interval = 500
        timer.start()
    }

    function advance() {
        if (pending) {
            let ready = false
            try {
                ready = pending()
            } catch (error) {
                Driver.check(false, "step " + index + " wait threw: " + error)
                ready = true
            }
            if (!ready && Date.now() < deadline) {
                timer.interval = 40
                timer.start()
                return
            }
            if (!ready)
                Driver.check(false, "step " + index + " timed out waiting")
            pending = null
        }
        if (index >= scenario.steps.length) {
            Driver.finish()
            return
        }
        const step = scenario.steps[index++]
        let result
        try {
            result = step()
        } catch (error) {
            Driver.check(false, "step " + index + " threw: " + error)
        }
        if (typeof result === "function") {
            pending = result
            deadline = Date.now() + patience
            timer.interval = 40
        } else {
            timer.interval = typeof result === "number" ? result : 200
        }
        timer.start()
    }

    Timer {
        id: timer
        onTriggered: runner.advance()
    }
}
