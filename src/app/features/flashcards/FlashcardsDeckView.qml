// SPDX-License-Identifier: GPL-3.0-or-later
// The flashcards overview: what is due today, and each deck with its cards.
import QtQuick
import QtQuick.Templates as T
import Lectern

Item {
    id: view

    required property Item page
    readonly property var overview: page.overview
    readonly property bool empty: overview.total === 0
    readonly property bool caughtUp: !empty && overview.due === 0

    Scroller {
        id: scroller
        anchors.fill: parent
        contentHeight: content.height + 40

        Column {
            id: content
            x: Math.round((scroller.width - width) / 2)
            width: view.page.columnWidth
            spacing: 24

            // ---- No cards at all ----
            Card {
                objectName: "flashcards-empty"
                visible: view.empty
                width: parent.width
                height: emptyColumn.implicitHeight + 72
                Column {
                    id: emptyColumn
                    anchors.centerIn: parent
                    spacing: 28
                    EmptyState {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 400
                        iconName: "cards"
                        title: qsTr("No flashcards yet")
                        text: qsTr("Turn what you read into questions. Lectern brings each card back just before you would forget it.")
                        actionText: qsTr("New card")
                        actionIcon: "plus"
                        onAction: view.page.newCard()
                    }
                    // How a card is made, in three steps.
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10
                        Repeater {
                            model: [
                                { icon: "cursor-text", text: qsTr("Select text in a PDF"), key: "" },
                                { icon: "cards", text: qsTr("Press"), key: "Ctrl+E" },
                                { icon: "graduation-cap", text: qsTr("Study it here"), key: "" }
                            ]
                            Row {
                                required property var modelData
                                required property int index
                                spacing: 10
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: step.implicitWidth + 24
                                    height: 34
                                    radius: 17
                                    color: Theme.sunken
                                    border.width: Theme.highContrast ? 1 : 0
                                    border.color: Theme.border
                                    Row {
                                        id: step
                                        anchors.centerIn: parent
                                        spacing: 7
                                        Icon {
                                            anchors.verticalCenter: parent.verticalCenter
                                            name: modelData.icon
                                            size: 15
                                            color: Theme.accent
                                        }
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: Text.PlainText
                                            text: modelData.text
                                            color: Theme.textMuted
                                            font.pixelSize: Theme.fontSm
                                        }
                                        Kbd {
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: modelData.key !== ""
                                            text: modelData.key
                                        }
                                    }
                                }
                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: index < 2
                                    name: "caret-right"
                                    size: 14
                                    color: Theme.textFaint
                                }
                            }
                        }
                    }
                }
            }

            // ---- Today ----
            Card {
                id: today
                objectName: "flashcards-today"
                visible: !view.empty
                width: parent.width
                height: 128

                // Cards are due: how many, and the way in.
                Row {
                    visible: !view.caughtUp
                    x: 28
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 28
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 0
                        Text {
                            objectName: "flashcards-due"
                            textFormat: Text.PlainText
                            text: view.overview.due
                            color: Theme.text
                            font.pixelSize: 44
                            font.weight: Font.DemiBold
                            font.features: { "tnum": 1 }
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: view.overview.due === 1 ? qsTr("card to study") : qsTr("cards to study")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontMd
                        }
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 56
                        color: Theme.border
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Repeater {
                            // Only what there is: a row that would say 0 says nothing.
                            model: [
                                { icon: "sparkle", count: view.overview.fresh,
                                  text: view.overview.fresh === 1 ? qsTr("1 new card") : qsTr("%1 new cards").arg(view.overview.fresh) },
                                { icon: "arrows-clockwise", count: view.overview.due - view.overview.fresh,
                                  text: qsTr("%1 to review").arg(view.overview.due - view.overview.fresh) },
                                { icon: "check", count: view.overview.reviewedToday,
                                  text: qsTr("%1 reviewed today").arg(view.overview.reviewedToday) }
                            ].filter(row => row.count > 0)
                            Row {
                                required property var modelData
                                spacing: 8
                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: modelData.icon
                                    size: 14
                                    color: Theme.textFaint
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    textFormat: Text.PlainText
                                    text: modelData.text
                                    color: Theme.textMuted
                                    font.pixelSize: Theme.fontSm
                                }
                            }
                        }
                    }
                }
                Button {
                    objectName: "flashcards-study-all"
                    visible: !view.caughtUp
                    anchors.right: parent.right
                    anchors.rightMargin: 28
                    anchors.verticalCenter: parent.verticalCenter
                    height: Theme.controlLg
                    leftPadding: 18
                    rightPadding: 18
                    kind: "primary"
                    iconName: "graduation-cap"
                    text: view.overview.decks.length > 1 ? qsTr("Study all decks") : qsTr("Study now")
                    onClicked: view.page.study("")
                }

                // Nothing is due: say so, and when the next card is.
                Row {
                    objectName: "flashcards-caught-up"
                    visible: view.caughtUp
                    x: 28
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 18
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 52
                        height: 52
                        radius: 26
                        color: Qt.alpha(Theme.success, Theme.dark ? 0.18 : 0.12)
                        Icon {
                            anchors.centerIn: parent
                            name: "check"
                            size: 24
                            color: Theme.success
                        }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("All caught up")
                            color: Theme.text
                            font.pixelSize: Theme.fontXl
                            font.weight: Font.DemiBold
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: {
                                const parts = []
                                if (view.overview.nextDue >= 0)
                                    parts.push(qsTr("The next card is due in %1.").arg(Flashcards.formatInterval(view.overview.nextDue)))
                                if (view.overview.reviewedToday > 0)
                                    parts.push(view.overview.reviewedToday === 1 ? qsTr("You reviewed 1 card today.")
                                                                                : qsTr("You reviewed %1 cards today.").arg(view.overview.reviewedToday))
                                return parts.join(" ")
                            }
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontMd
                        }
                    }
                }
            }

            // ---- Decks ----
            Column {
                visible: !view.empty
                width: parent.width
                spacing: 10

                SectionLabel {
                    text: qsTr("Decks")
                }
                Card {
                    width: parent.width
                    height: decks.contentHeight + 8
                    ListView {
                        id: decks
                        objectName: "deck-list"
                        x: 4
                        y: 4
                        width: parent.width - 8
                        height: contentHeight
                        interactive: false
                        model: view.overview.decks

                        delegate: T.ItemDelegate {
                            id: row
                            required property var modelData
                            required property int index

                            objectName: "deck-row"
                            width: decks.width
                            height: 64
                            hoverEnabled: true
                            onClicked: view.page.browse(modelData.name)

                            background: Rectangle {
                                radius: Theme.radius
                                color: row.down ? Theme.pressed : row.hovered ? Theme.hover : "transparent"
                                FocusRing { visible: row.visualFocus }
                                Rectangle {
                                    visible: row.index > 0
                                    x: 16
                                    width: parent.width - 32
                                    height: 1
                                    color: Theme.border
                                }
                            }
                            contentItem: Item {
                                Rectangle {
                                    id: deckBadge
                                    x: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 36
                                    height: 36
                                    radius: Theme.radius
                                    color: Theme.accentSoft
                                    Icon {
                                        anchors.centerIn: parent
                                        name: "cards"
                                        size: 18
                                        color: Theme.accent
                                    }
                                }
                                Column {
                                    anchors.left: deckBadge.right
                                    anchors.leftMargin: 14
                                    anchors.right: deckActions.left
                                    anchors.rightMargin: 16
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 3
                                    Text {
                                        objectName: "deck-name"
                                        width: parent.width
                                        textFormat: Text.PlainText
                                        text: row.modelData.name !== "" ? row.modelData.name : qsTr("Without a deck")
                                        color: Theme.text
                                        font.pixelSize: Theme.fontMd
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        width: parent.width
                                        textFormat: Text.PlainText
                                        text: {
                                            const total = row.modelData.total === 1 ? qsTr("1 card") : qsTr("%1 cards").arg(row.modelData.total)
                                            return row.modelData.fresh > 0 ? qsTr("%1  ·  %2 new").arg(total).arg(row.modelData.fresh) : total
                                        }
                                        color: Theme.textMuted
                                        font.pixelSize: Theme.fontSm
                                        elide: Text.ElideRight
                                    }
                                }
                                Row {
                                    id: deckActions
                                    anchors.right: parent.right
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 10
                                    Rectangle {
                                        objectName: "deck-due"
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: dueText.implicitWidth + 18
                                        height: 22
                                        radius: 11
                                        color: row.modelData.due > 0 ? Theme.accentSoft : "transparent"
                                        Text {
                                            id: dueText
                                            anchors.centerIn: parent
                                            textFormat: Text.PlainText
                                            text: row.modelData.due > 0 ? qsTr("%1 due").arg(row.modelData.due) : qsTr("Up to date")
                                            color: row.modelData.due > 0 ? Theme.accent : Theme.textFaint
                                            font.pixelSize: Theme.fontSm
                                            font.weight: row.modelData.due > 0 ? Font.DemiBold : Font.Normal
                                        }
                                    }
                                    Button {
                                        objectName: "deck-study"
                                        anchors.verticalCenter: parent.verticalCenter
                                        enabled: row.modelData.due > 0
                                        text: qsTr("Study")
                                        onClicked: view.page.study(row.modelData.name)
                                    }
                                    IconButton {
                                        objectName: "deck-more"
                                        anchors.verticalCenter: parent.verticalCenter
                                        iconName: "dots-three"
                                        tip: qsTr("More")
                                        onClicked: deckMenu.open()
                                        Menu {
                                            id: deckMenu
                                            y: parent.height + 2
                                            MenuItem {
                                                iconName: "list-bullets"
                                                text: qsTr("Show cards")
                                                onTriggered: view.page.browse(row.modelData.name)
                                            }
                                            MenuItem {
                                                objectName: "deck-export"
                                                iconName: "export"
                                                text: qsTr("Export for Anki…")
                                                onTriggered: view.page.chooseExport(row.modelData.name)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
