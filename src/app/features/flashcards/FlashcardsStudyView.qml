// SPDX-License-Identifier: GPL-3.0-or-later
// A study session: one card at a time. Space or a click turns it; 1 to 4 grade it.
import QtQuick
import QtQuick.Templates as T
import Lectern

Item {
    id: view

    required property Item page
    readonly property FlashcardReview review: page.review
    readonly property var card: review.card
    readonly property bool asking: review.phase === FlashcardReview.Question
    readonly property bool answering: review.phase === FlashcardReview.Answer
    readonly property bool finished: review.phase === FlashcardReview.Finished
    readonly property bool live: page.active && visible
    readonly property string blankMark: Flashcards.blankMark
    readonly property bool cloze: (card.front ?? "").includes(blankMark)
    /// Changes with every card shown, a card graded Again and shown again included.
    readonly property string shownKey: review.done + ":" + (card.id ?? "")

    readonly property var grades: [
        { rating: 1, label: qsTr("Again"), tint: Theme.danger },
        { rating: 2, label: qsTr("Hard"), tint: Theme.warning },
        { rating: 3, label: qsTr("Good"), tint: Theme.success },
        { rating: 4, label: qsTr("Easy"), tint: Theme.accent }
    ]

    function end() {
        review.stop()
        page.mode = "decks"
    }

    function escaped(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/\n/g, "<br>")
    }

    /// The front with its blank drawn in the accent colour.
    function frontText() {
        const text = escaped(card.front ?? "")
        return cloze ? text.replace(blankMark, "<font color=\"" + Theme.accent + "\">" + blankMark + "</font>") : text
    }

    /// The answer. A fill-in-the-blank card shows its sentence whole, the hidden words marked.
    function backText() {
        if (!cloze)
            return escaped(card.back ?? "")
        const [before, ...after] = (card.front ?? "").split(blankMark)
        return escaped(before) + "<b><font color=\"" + Theme.accent + "\">" + escaped(card.back ?? "") + "</font></b>" + escaped(after.join(blankMark))
    }

    /// The source quote, when it says more than the answer already does.
    readonly property bool showQuote: {
        const quote = card.quote ?? ""
        if (quote === "" || quote === card.back)
            return false
        return !cloze || (card.front ?? "").replace(blankMark, card.back ?? "") !== quote
    }

    onShownKeyChanged: {
        if (asking)
            enter.restart()
    }
    onAnsweringChanged: {
        if (answering)
            turn.restart()
    }

    Shortcut {
        sequences: ["Space", "Return", "Enter"]
        enabled: view.live && view.asking
        onActivated: view.review.reveal()
    }
    // After the turn, Space takes the usual grade.
    Shortcut {
        sequence: "Space"
        enabled: view.live && view.answering
        onActivated: view.review.grade(3)
    }
    Shortcut { sequence: "1"; enabled: view.live && view.answering; onActivated: view.review.grade(1) }
    Shortcut { sequence: "2"; enabled: view.live && view.answering; onActivated: view.review.grade(2) }
    Shortcut { sequence: "3"; enabled: view.live && view.answering; onActivated: view.review.grade(3) }
    Shortcut { sequence: "4"; enabled: view.live && view.answering; onActivated: view.review.grade(4) }
    Shortcut {
        sequence: "E"
        enabled: view.live && (view.asking || view.answering)
        onActivated: Flashcards.edit(view.card.id)
    }
    Shortcut {
        sequence: "Escape"
        enabled: view.live
        onActivated: view.end()
    }

    component KeyHint: Text {
        textFormat: Text.PlainText
        color: Theme.textFaint
        font.pixelSize: Theme.fontXs
        font.weight: Font.Medium
    }

    // ---- Where the session stands ----
    Item {
        id: bar
        width: parent.width
        height: 72

        IconButton {
            id: back
            objectName: "study-end"
            x: 24
            anchors.verticalCenter: parent.verticalCenter
            iconName: "arrow-left"
            tip: view.finished ? qsTr("Back to decks") : qsTr("End the session")
            shortcut: "Esc"
            onClicked: view.end()
        }
        Column {
            anchors.left: back.right
            anchors.leftMargin: 12
            anchors.right: progress.left
            anchors.rightMargin: 24
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: view.review.deck !== "" ? view.review.deck : qsTr("All decks")
                color: Theme.text
                font.pixelSize: Theme.fontLg
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                textFormat: Text.PlainText
                text: qsTr("Study session")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
            }
        }
        Row {
            id: progress
            objectName: "study-progress"
            anchors.right: parent.right
            anchors.rightMargin: 28
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            visible: !view.finished
            Text {
                objectName: "study-left"
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: view.review.remaining === 1 ? qsTr("1 card left") : qsTr("%1 cards left").arg(view.review.remaining)
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                font.features: { "tnum": 1 }
            }
            ProgressBar {
                anchors.verticalCenter: parent.verticalCenter
                width: 160
                color: Theme.highContrast ? Theme.textFaint : Theme.borderStrong
                value: view.review.done / Math.max(1, view.review.done + view.review.remaining)
            }
        }
    }

    // ---- The card ----
    // It scrolls, so the grades stay in reach under a long card.
    Scroller {
        id: stage
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        contentHeight: column.y + column.height + 16
        visible: !view.finished

        Column {
            id: column
            x: Math.round((stage.width - width) / 2)
            y: Math.round(Math.max(8, (stage.height - height) * 0.4))
            width: Math.min(680, stage.width - 64)
            spacing: 24

            Card {
                id: face
                objectName: "study-card"
                width: parent.width
                height: Math.max(300, inner.implicitHeight + 72)
                transform: Translate { id: shift }

                TapHandler {
                    enabled: view.asking
                    onTapped: view.review.reveal()
                }
                HoverHandler {
                    cursorShape: view.asking ? Qt.PointingHandCursor : Qt.ArrowCursor
                }

                IconButton {
                    objectName: "study-edit"
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    iconName: "pencil-simple"
                    tip: qsTr("Edit this card")
                    shortcut: "E"
                    onClicked: Flashcards.edit(view.card.id)
                }

                Column {
                    id: inner
                    x: 40
                    y: 36
                    width: parent.width - 80
                    spacing: 18

                    Row {
                        spacing: 8
                        SectionLabel {
                            anchors.verticalCenter: parent.verticalCenter
                            text: view.card.deck ?? ""
                        }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: view.card.isNew ?? false
                            width: newText.implicitWidth + 12
                            height: 18
                            radius: 9
                            color: Theme.accentSoft
                            Text {
                                id: newText
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: qsTr("New")
                                color: Theme.accent
                                font.pixelSize: Theme.fontXs
                                font.weight: Font.DemiBold
                            }
                        }
                    }

                    Text {
                        objectName: "study-front"
                        width: parent.width
                        text: view.frontText()
                        textFormat: Text.StyledText
                        color: Theme.text
                        font.pixelSize: (view.card.front ?? "").length > 140 ? Theme.fontXl : Theme.font2xl
                        font.weight: Font.Medium
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                    }

                    Column {
                        id: answer
                        objectName: "study-answer"
                        width: parent.width
                        visible: view.answering
                        spacing: 18
                        transform: Translate { id: answerShift }

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Theme.border
                        }
                        Text {
                            objectName: "study-back"
                            width: parent.width
                            text: view.backText()
                            textFormat: Text.StyledText
                            color: Theme.text
                            font.pixelSize: (view.card.back ?? "").length > 140 || view.cloze ? Theme.fontLg : Theme.fontXl
                            lineHeight: 1.35
                            wrapMode: Text.Wrap
                        }
                        Text {
                            visible: view.showQuote
                            width: parent.width
                            leftPadding: 14
                            textFormat: Text.PlainText
                            text: view.card.quote ?? ""
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontMd
                            font.italic: true
                            lineHeight: 1.3
                            wrapMode: Text.Wrap
                            maximumLineCount: 6
                            elide: Text.ElideRight
                            Rectangle {
                                width: 3
                                height: parent.height
                                radius: 1.5
                                color: Theme.accent
                                opacity: 0.6
                            }
                        }
                        Button {
                            objectName: "study-source"
                            visible: (view.card.docPath ?? "") !== ""
                            x: -8
                            kind: "ghost"
                            iconName: "arrow-square-out"
                            text: (view.card.page ?? -1) >= 0 ? qsTr("%1, page %2").arg(view.card.docTitle).arg(view.card.page + 1) : (view.card.docTitle ?? "")
                            tip: qsTr("Open this page")
                            onClicked: App.openFile(view.card.docPath, view.card.page)
                        }
                    }
                }
            }

            // ---- Turn, then grade ----
            Item {
                width: parent.width
                height: 64

                T.AbstractButton {
                    id: reveal
                    objectName: "study-reveal"
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: view.asking
                    width: 280
                    height: 52
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    onClicked: view.review.reveal()
                    background: Rectangle {
                        radius: Theme.radiusLg
                        color: reveal.down || reveal.hovered ? Theme.primaryHover : Theme.primary
                        FocusRing { visible: reveal.visualFocus }
                    }
                    contentItem: Item {
                        Text {
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: qsTr("Show answer")
                            color: Theme.primaryText
                            font.pixelSize: Theme.fontMd
                            font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.right: parent.right
                            anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: qsTr("Space")
                            color: Theme.primaryText
                            opacity: 0.7
                            font.pixelSize: Theme.fontXs
                            font.weight: Font.Medium
                        }
                    }
                }

                Row {
                    id: gradeRow
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: view.answering
                    spacing: 10
                    Repeater {
                        model: view.grades
                        T.AbstractButton {
                            id: grade
                            required property var modelData
                            required property int index
                            objectName: "grade-" + ["again", "hard", "good", "easy"][index]
                            width: Math.min(150, (column.width - 30) / 4)
                            height: 60
                            hoverEnabled: true
                            focusPolicy: Qt.TabFocus
                            onClicked: view.review.grade(modelData.rating)
                            background: Rectangle {
                                radius: Theme.radiusLg
                                color: grade.down ? Qt.tint(Theme.surface, Theme.pressed) : grade.hovered ? Qt.tint(Theme.surface, Theme.hover) : Theme.surface
                                border.width: 1
                                border.color: grade.hovered ? Theme.borderStrong : Theme.border
                                FocusRing { visible: grade.visualFocus }
                            }
                            contentItem: Item {
                                KeyHint {
                                    x: parent.width - width - 9
                                    y: 7
                                    text: grade.modelData.rating
                                }
                                Column {
                                    anchors.centerIn: parent
                                    spacing: 3
                                    Row {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        spacing: 7
                                        Rectangle {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: grade.modelData.tint
                                        }
                                        Text {
                                            textFormat: Text.PlainText
                                            text: grade.modelData.label
                                            color: Theme.text
                                            font.pixelSize: Theme.fontMd
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                    Text {
                                        objectName: "grade-interval"
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        textFormat: Text.PlainText
                                        text: view.review.intervals[grade.index] ?? ""
                                        color: Theme.textMuted
                                        font.pixelSize: Theme.fontSm
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        ParallelAnimation {
            id: enter
            NumberAnimation { target: face; property: "opacity"; from: 0; to: 1; duration: Theme.normal }
            NumberAnimation { target: shift; property: "y"; from: 10; to: 0; duration: Theme.normal; easing.type: Easing.OutCubic }
        }
        ParallelAnimation {
            id: turn
            NumberAnimation { target: answer; property: "opacity"; from: 0; to: 1; duration: Theme.normal }
            NumberAnimation { target: answerShift; property: "y"; from: 6; to: 0; duration: Theme.normal; easing.type: Easing.OutCubic }
        }
    }

    // ---- The end of the session ----
    Column {
        objectName: "study-finished"
        x: Math.round((parent.width - width) / 2)
        y: Math.round(Math.max(bar.height, (parent.height - height) * 0.4))
        width: Math.min(440, parent.width - 64)
        visible: view.finished
        spacing: 12

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 64
            height: 64
            radius: 32
            color: Qt.alpha(Theme.success, Theme.dark ? 0.18 : 0.12)
            Icon {
                anchors.centerIn: parent
                name: "check"
                size: 30
                color: Theme.success
            }
        }
        Item { width: 1; height: 4 }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: qsTr("All caught up")
            color: Theme.text
            font.pixelSize: Theme.font2xl
            font.weight: Font.DemiBold
        }
        Text {
            objectName: "study-summary"
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: {
                const studied = view.review.studied
                if (studied === 0)
                    return qsTr("There was nothing to study in this deck.")
                const cards = studied === 1 ? qsTr("1 card") : qsTr("%1 cards").arg(studied)
                return view.review.seconds >= 60 ? qsTr("You studied %1 in %2.").arg(cards).arg(App.formatDuration(view.review.seconds))
                                                 : qsTr("You studied %1.").arg(cards)
            }
            color: Theme.textMuted
            font.pixelSize: Theme.fontMd
            wrapMode: Text.Wrap
        }
        Item { width: 1; height: 8 }
        Row {
            objectName: "study-tally"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: view.review.done > 0
            spacing: 8
            Repeater {
                model: view.grades
                Rectangle {
                    required property var modelData
                    required property int index
                    width: 86
                    height: 56
                    radius: Theme.radiusLg
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.border
                    Column {
                        anchors.centerIn: parent
                        spacing: 2
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            textFormat: Text.PlainText
                            text: view.review.tally[index] ?? 0
                            color: Theme.text
                            font.pixelSize: Theme.fontLg
                            font.weight: Font.DemiBold
                        }
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 5
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 6
                                height: 6
                                radius: 3
                                color: modelData.tint
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: modelData.label
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontXs
                            }
                        }
                    }
                }
            }
        }
        Text {
            width: parent.width
            topPadding: 6
            horizontalAlignment: Text.AlignHCenter
            visible: text !== ""
            textFormat: Text.PlainText
            text: {
                const due = view.page.overview.due
                if (due > 0)
                    return due === 1 ? qsTr("1 card is due in your other decks.") : qsTr("%1 cards are due in your other decks.").arg(due)
                const next = view.page.overview.nextDue
                return next >= 0 ? qsTr("The next card is due in %1.").arg(Flashcards.formatInterval(next)) : ""
            }
            color: Theme.textFaint
            font.pixelSize: Theme.fontSm
            wrapMode: Text.Wrap
        }
        Item { width: 1; height: 8 }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            Button {
                objectName: "study-rest"
                visible: view.page.overview.due > 0
                text: qsTr("Study the rest")
                onClicked: view.page.study("")
            }
            Button {
                objectName: "study-done"
                kind: "primary"
                text: qsTr("Back to decks")
                onClicked: view.end()
            }
        }
    }
}
