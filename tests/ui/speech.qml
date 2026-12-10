// SPDX-License-Identifier: GPL-3.0-or-later
// Reading aloud marks the sentence and the word being spoken, and follows along.
// Run with LECTERN_SPEECH_BACKEND=mock: the mock voice makes no sound but keeps time.
// Add LECTERN_SPEECH_WORDS=estimate to time the words as for a voice that does not report them.
import QtQuick
import Lectern

QtObject {
    id: run

    property var view: null
    property var reader: null
    /// Every sentence and every word the reader announced, in order. Reading is quicker than a
    /// step of this scenario, so what was read is recorded here and never sampled.
    property var sentences: []
    property var words: []
    property var listener: Connections {
        target: run.reader
        function onPositionChanged() {
            const now = run.reader.sentence
            if (now !== "" && run.sentences[run.sentences.length - 1] !== now)
                run.sentences.push(now)
        }
        function onWordChanged() {
            if (run.reader.word !== "")
                run.words.push(run.reader.word)
        }
    }
    property int wordsSeen: -1
    property string heldSentence
    property string heldWord
    property int baseSentence: 0
    property int baseWord: 0

    readonly property string sentenceColor: "#a5d8ff"
    readonly property string wordColor: "#ffa94d"

    /// Pixels of `color` inside a rectangle of the view, grown by `margin` on each side.
    function markedIn(rect, color, margin) {
        const p = Driver.at(view, rect.x - margin, rect.y - margin)
        return Driver.countColor(p.x, p.y, rect.width + 2 * margin, rect.height + 2 * margin, color, 28)
    }
    function markedPixels(color) {
        const page = view.pageRectInView(0)
        return markedIn(Qt.rect(page.x, page.y, page.width, Math.min(page.height, view.height)), color, 0)
    }
    /// The box around a sentence on the first page. A sentence that wraps is found two words at a
    /// time, because the page's text has a line break where the sentence has a space.
    function boxOf(sentence) {
        const whole = view.rectOfText(0, sentence)
        if (whole.width > 0)
            return whole
        const words = sentence.split(/\s+/)
        let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity
        for (let i = 0; i + 1 < words.length; ++i) {
            const pair = view.rectOfText(0, words[i] + " " + words[i + 1])
            if (pair.width <= 0)
                continue
            left = Math.min(left, pair.x)
            top = Math.min(top, pair.y)
            right = Math.max(right, pair.x + pair.width)
            bottom = Math.max(bottom, pair.y + pair.height)
        }
        return right > left ? Qt.rect(left, top, right - left, bottom - top) : Qt.rect(0, 0, 0, 0)
    }
    /// Whether a mark covers the place of `word` inside `box`: the sentence's colour, or the
    /// word's colour while that word is the one being spoken.
    function markedAt(word, box) {
        return placesOf(word).some(place => place.x >= box.x - 2 && place.y >= box.y - 2
                                            && place.x + place.width <= box.x + box.width + 2
                                            && place.y + place.height <= box.y + box.height + 2
                                            && markedIn(place, sentenceColor, 0) + markedIn(place, wordColor, 0)
                                               > 0.3 * place.width * place.height)
    }
    /// Every place on the first page where `text` is written.
    function placesOf(text) {
        const places = []
        for (let i = 0; i < 400; ++i) {
            const rect = view.rectOfText(0, text, i)
            if (rect.width <= 0)
                break
            places.push(rect)
        }
        return places
    }

    property var steps: [
        () => { App.theme = "light"; App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        // 100%, or the width of the window when the page is wider than that.
        () => { view.fitWidthWithin(1.0, 1.0); reader = Driver.find("document-page").reader },
        () => () => view.rectOfText(0, "Alpha paragraph").width > 0,
        () => {
            Driver.check(reader.available, "a speech engine is available (" + reader.engineName + ")")
            baseSentence = markedPixels(sentenceColor)
            baseWord = markedPixels(wordColor)
            Driver.note("pixels near the mark colours before reading: " + baseSentence + " and " + baseWord)
            Driver.clickName("speak-button")
        },
        // The title and the first heading are short. The paragraph after them is long enough to
        // pause inside, two words in.
        () => () => {
            if (sentences.length < 3)
                return false
            if (wordsSeen < 0)
                wordsSeen = words.length
            if (words.length < wordsSeen + 2)
                return false
            Driver.clickName("speech-toggle")
            return true
        },
        () => 400,
        () => {
            Driver.check(sentences[0].startsWith("Reading Machines") && sentences[1].startsWith("1 Introduction"),
                         "reading starts at the top of the page and goes on in order: “" + sentences[0] + "”, then “" + sentences[1] + "”")
            Driver.check(new Set(words).size > 1, "the word being spoken changes as the voice goes on: " + words.join(", "))
            Driver.check(reader.state === ReadAloud.Paused, "the pause button pauses")
            Driver.check(Driver.find("speech-bar") !== null, "the speech bar shows")
            heldSentence = reader.sentence
            heldWord = reader.word

            // The word mark: all of it lies on a place where the word being spoken is written.
            const marked = markedPixels(wordColor) - baseWord
            const onWord = Math.max(0, ...placesOf(heldWord).map(place => markedIn(place, wordColor, 3)))
            Driver.check(heldWord !== "" && marked > 20 && onWord >= 0.9 * marked,
                         "the word mark sits on the word being spoken, “" + heldWord + "”: " + onWord + " of its " + marked + " pixels")

            // The sentence mark: all of it lies on the sentence being read, and it reaches from
            // the sentence's first word to its last. The word being spoken wears the word's
            // colour instead.
            const box = boxOf(heldSentence)
            const sentencePixels = markedPixels(sentenceColor) - baseSentence
            const onSentence = box.width > 0 ? markedIn(box, sentenceColor, 3) : 0
            Driver.check(sentencePixels > 300 && onSentence >= 0.95 * sentencePixels,
                         "the sentence mark lies on the sentence being read, “" + heldSentence + "”: "
                         + onSentence + " of its " + sentencePixels + " pixels")
            const inSentence = heldSentence.split(/\s+/)
            const first = inSentence[0]
            const last = inSentence[inSentence.length - 1]
            Driver.check(markedAt(first, box) && markedAt(last, box),
                         "and reaches from its first word, “" + first + "”, to its last, “" + last + "”")
            // The same test on a sentence that was read before must find nothing: it shows the
            // test can tell one place from another.
            const before = boxOf(sentences[0])
            const onTitle = before.width > 0 ? markedIn(before, sentenceColor, 3) : -1
            Driver.check(onTitle >= 0 && onTitle <= 0.02 * sentencePixels,
                         "none of it lies on the title, which was read before: " + onTitle + " pixels")
            Driver.shot("speech-reading")
        },
        () => 900,
        () => {
            Driver.check(reader.sentence === heldSentence && reader.word === heldWord, "nothing advances while paused")
            Driver.clickName("speech-next")
        },
        () => 400,
        () => {
            Driver.check(reader.sentence !== heldSentence, "next sentence skips ahead while paused: “" + reader.sentence + "”")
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
        () => { sentences = []; Driver.clickName("selection-speak") },
        () => () => sentences.some(sentence => sentence.startsWith("Echo paragraph closes")),
        () => {
            Driver.check(reader.state === ReadAloud.Playing && !sentences.some(sentence => sentence.startsWith("Reading Machines")),
                         "reading goes on from the selected word's sentence, not from the top of the page")
            Driver.shot("speech-from-selection")
            Driver.clickName("speech-stop")
            // The selection's own colour is close to the sentence mark's.
            view.clearSelection()
        },
        () => 500,
        () => {
            Driver.check(reader.state === ReadAloud.Stopped, "stop ends the reading")
            Driver.check(markedPixels(sentenceColor) === baseSentence && markedPixels(wordColor) === baseWord, "and removes the marks")
            Driver.check(Driver.find("speech-bar") === null, "the speech bar goes away")
        }
    ]
}
