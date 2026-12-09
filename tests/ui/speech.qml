// SPDX-License-Identifier: GPL-3.0-or-later
// Reading aloud marks the sentence and the word being spoken, and follows along.
// Run with LECTERN_SPEECH_BACKEND=mock: the mock voice makes no sound but keeps time.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var reader: null
    property string firstWord
    property string firstSentence
    property int sentencePixels: 0
    property int baseSentence: 0
    property int baseWord: 0
    function markedPixels(color) {
        const page = view.pageRectInView(0)
        const p = Driver.at(view, page.x, page.y)
        return Driver.countColor(p.x, p.y, page.width, Math.min(page.height, view.height), color, 28)
    }
    property var steps: [
        () => { App.theme = "light"; App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => { view.zoom = 1.0; reader = Driver.find("document-page").reader },
        () => () => view.rectOfText(0, "Alpha paragraph").width > 0,
        () => {
            Driver.check(reader.available, "a speech engine is available (" + reader.engineName + ")")
            baseSentence = markedPixels("#a5d8ff")
            baseWord = markedPixels("#ffa94d")
            Driver.note("pixels near the mark colours before reading: " + baseSentence + " and " + baseWord)
            Driver.clickName("speak-button")
        },
        () => () => reader.state === ReadAloud.Playing && reader.sentence !== "",
        () => 350,
        () => {
            firstSentence = reader.sentence
            Driver.check(firstSentence.startsWith("Reading Machines"), "reading starts at the top of the page: “" + firstSentence + "”")
            sentencePixels = markedPixels("#a5d8ff") - baseSentence
            Driver.check(sentencePixels > 300, "the sentence being read is marked, " + sentencePixels + " pixels")
            Driver.check(Driver.find("speech-bar") !== null, "the speech bar shows")
        },
        () => () => reader.word !== "",
        () => {
            firstWord = reader.word
            const wordPixels = markedPixels("#ffa94d") - baseWord
            Driver.check(wordPixels > 20, "the word being spoken is marked in its own colour, " + wordPixels + " pixels")
            Driver.shot("speech-reading")
        },
        () => () => reader.word !== "" && reader.word !== firstWord,
        () => { Driver.check(true, "the word mark moves: “" + firstWord + "” then “" + reader.word + "”") },
        () => () => reader.sentence !== firstSentence,
        () => 200,
        () => {
            Driver.check(reader.sentence !== "" && !reader.sentence.startsWith("Reading Machines"),
                         "reading moves on through the page: “" + reader.sentence + "”")
            Driver.clickName("speech-toggle")
        },
        () => 400,
        () => {
            Driver.check(reader.state === ReadAloud.Paused, "the pause button pauses")
            firstWord = reader.word
            firstSentence = reader.sentence
        },
        () => 900,
        () => {
            Driver.check(reader.sentence === firstSentence, "nothing advances while paused")
            Driver.clickName("speech-next")
        },
        () => 400,
        () => {
            Driver.check(reader.sentence !== firstSentence, "next sentence skips ahead while paused: “" + reader.sentence + "”")
            Driver.clickName("speech-toggle")
        },
        () => () => reader.state === ReadAloud.Playing,
        // Start from a selection instead.
        () => {
            const r = view.rectOfText(0, "Echo")
            const p = Driver.at(view, r.x + r.width / 2, r.y + r.height / 2)
            Driver.doubleClick(p.x, p.y)
        },
        () => () => Driver.find("selection-speak") !== null,
        () => 200,
        () => { Driver.clickName("selection-speak") },
        () => () => reader.state === ReadAloud.Playing && reader.sentence.startsWith("Echo"),
        () => 300,
        () => {
            Driver.check(reader.sentence.startsWith("Echo paragraph closes"), "reading starts at the selected word's sentence")
            Driver.shot("speech-from-selection")
            Driver.clickName("speech-stop")
            // The selection's own colour is close to the sentence mark's.
            view.clearSelection()
        },
        () => 500,
        () => {
            Driver.check(reader.state === ReadAloud.Stopped, "stop ends the reading")
            Driver.check(markedPixels("#a5d8ff") === baseSentence && markedPixels("#ffa94d") === baseWord, "and removes the marks")
            Driver.check(Driver.find("speech-bar") === null, "the speech bar goes away")
        }
    ]
}
