// SPDX-License-Identifier: GPL-3.0-or-later
// The graph's other two edge kinds, from real PDFs: a paper that names another without linking
// to it (a mention) and papers that share their vocabulary (similar).
import QtQuick
import Lectern

QtObject {
    property var controller: null
    readonly property var files: ["library/Spaced-Repetition.pdf", "library/Memory-Models.pdf",
        "library/Flashcard-Design.pdf", "library/Reading-Speed.pdf", "library/Typography-Basics.pdf",
        "library/Color-And-Contrast.pdf", "library-extra/Forgetting-Curves.pdf", "library-extra/Decay-Models.pdf"]
    property var steps: [
        () => { for (const file of files) App.openFile(Driver.fixture(file)) },
        () => () => App.library.length === 8,
        () => { App.openPage("graph") },
        () => () => {
            const view = Driver.find("graph-view")
            controller = view ? view.controller : null
            return controller && controller.loaded && !controller.reading && controller.nodeCount === 8
        },
        () => 1500,
        () => {
            Driver.check(controller.nodeCount === 8, "eight documents make eight nodes")
            Driver.check(controller.linkCount === 7, "the seven links between the six papers are found, got " + controller.linkCount)
            Driver.check(controller.mentionCount >= 1, "naming a paper's title without linking to it makes a mention edge, got " + controller.mentionCount)
            Driver.check(controller.similarCount >= 2, "papers with the same vocabulary are joined as similar, got " + controller.similarCount)
            Driver.shot("graph-edges-light")
            App.theme = "dark"
        },
        () => 600,
        () => { Driver.shot("graph-edges-dark"); App.theme = "light" }
    ]
}
