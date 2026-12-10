// SPDX-License-Identifier: GPL-3.0-or-later
// The panel beside a document: its outline, its annotations, search results, attached files
// and signatures.
import QtQuick
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: sidebar

    required property Item page
    readonly property PdfView view: page.view
    readonly property DocumentSession session: page.session
    required property OutlineModel outline
    required property AnnotationModel annotations
    required property SearchController finder
    /// "outline", "pages", "annotations", "search", "attachments" or "signatures".
    property string panel: "outline"

    color: Theme.surface
    clip: true

    function escapeHtml(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    Divider {
        anchors.right: parent.right
        height: parent.height
        z: 2
    }

    Item {
        id: header
        width: parent.width
        height: 44
        Segmented {
            objectName: "sidebar-panel"
            anchors.centerIn: parent
            value: sidebar.panel
            options: [
                { value: "outline", icon: "list-bullets", tip: qsTr("Outline") },
                { value: "pages", icon: "squares-four", tip: qsTr("Pages") },
                { value: "annotations", icon: "highlighter", tip: qsTr("Highlights and notes") },
                { value: "search", icon: "magnifying-glass", tip: qsTr("Search results") },
                { value: "attachments", icon: "paperclip", tip: qsTr("Attached files") },
                { value: "signatures", icon: "seal-check", tip: qsTr("Signatures") }
            ]
            onActivated: value => sidebar.panel = value
        }
        Divider {
            anchors.bottom: parent.bottom
            width: parent.width
        }
    }

    component PanelMessage: Column {
        property string iconName
        property string title
        property string text
        anchors.centerIn: parent
        width: parent.width - 48
        spacing: 8
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: parent.iconName
            size: 28
            color: Theme.textFaint
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: parent.title
            color: Theme.text
            font.pixelSize: Theme.fontMd
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: parent.text
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            lineHeight: 1.3
            wrapMode: Text.Wrap
        }
    }

    Item {
        id: body
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width

        // ---- Outline ----
        Item {
            anchors.fill: parent
            visible: sidebar.panel === "outline"

            ListView {
                id: outlineList
                objectName: "outline-list"
                anchors.fill: parent
                anchors.margins: 6
                model: sidebar.outline
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                T.ScrollBar.vertical: ScrollBar {}
                readonly property int currentRow: {
                    sidebar.outline.count
                    return sidebar.outline.rowFor(sidebar.view.currentPage)
                }
                header: Item {
                    width: outlineList.width
                    height: sidebar.outline.guessed && sidebar.outline.count > 0 ? 30 : 0
                    visible: height > 0
                    Text {
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("Built from the headings in the text")
                        color: Theme.textFaint
                        font.pixelSize: Theme.fontXs
                    }
                }
                delegate: T.ItemDelegate {
                    id: entry
                    required property int index
                    required property string title
                    required property int page
                    required property real offset
                    required property int depth
                    required property bool hasChildren
                    required property bool expanded
                    readonly property bool current: index === outlineList.currentRow

                    objectName: "outline-row"
                    width: outlineList.width
                    height: 30
                    hoverEnabled: true
                    onClicked: {
                        if (page >= 0)
                            sidebar.view.goTo(page, offset)
                    }
                    background: Rectangle {
                        radius: Theme.radius
                        color: entry.current ? Theme.selected : entry.hovered ? Theme.hover : "transparent"
                    }
                    contentItem: Item {
                        IconButton {
                            id: fold
                            x: 2 + entry.depth * 14
                            anchors.verticalCenter: parent.verticalCenter
                            width: 20
                            height: 20
                            iconSize: 11
                            iconName: "caret-right"
                            visible: entry.hasChildren
                            rotation: entry.expanded ? 90 : 0
                            Behavior on rotation { NumberAnimation { duration: Theme.fast } }
                            onClicked: sidebar.outline.toggle(entry.index)
                        }
                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 26 + entry.depth * 14
                            anchors.right: pageNumber.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: entry.title
                            color: entry.current ? Theme.selectedText : Theme.text
                            font.pixelSize: Theme.fontMd
                            font.weight: entry.depth === 0 ? Font.Medium : Font.Normal
                            elide: Text.ElideRight
                        }
                        Text {
                            id: pageNumber
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: entry.page >= 0 ? entry.page + 1 : ""
                            color: Theme.textFaint
                            font.pixelSize: Theme.fontSm
                        }
                    }
                }
            }
            PanelMessage {
                visible: sidebar.outline.count === 0 && !sidebar.outline.pending
                iconName: "list-bullets"
                title: qsTr("No outline")
                text: qsTr("This document has no table of contents, and no headings were found in its text.")
            }
            Column {
                anchors.centerIn: parent
                visible: sidebar.outline.pending
                spacing: 10
                Spinner { anchors.horizontalCenter: parent.horizontalCenter }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Looking for headings…")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                }
            }
        }

        // ---- Pages ----
        Loader {
            anchors.fill: parent
            active: sidebar.panel === "pages" && sidebar.session !== null && sidebar.width > 100
            sourceComponent: GridView {
                id: grid
                objectName: "page-grid"
                readonly property int columns: 2
                anchors.margins: 10
                model: sidebar.view.pageCount
                cellWidth: Math.floor(width / columns)
                cellHeight: Math.round(cellWidth * 1.38) + 22
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                cacheBuffer: 400
                T.ScrollBar.vertical: ScrollBar {}
                Component.onCompleted: positionViewAtIndex(sidebar.view.currentPage, GridView.Center)

                delegate: Item {
                    id: cell
                    required property int index
                    readonly property bool current: index === sidebar.view.currentPage
                    width: grid.cellWidth
                    height: grid.cellHeight

                    Rectangle {
                        id: frame
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 4
                        width: parent.width - 14
                        height: parent.height - 30
                        radius: 3
                        color: Theme.pagePaper
                        border.width: cell.current ? 2 : 1
                        border.color: cell.current ? Theme.accent : Theme.border
                        Image {
                            objectName: "page-thumbnail"
                            anchors.fill: parent
                            anchors.margins: parent.border.width
                            source: App.thumbnail(sidebar.session.path, cell.index)
                            sourceSize.width: 220
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            opacity: status === Image.Ready ? (Theme.dark && App.recolorPages ? 0.82 : 1) : 0
                            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
                        }
                        TapHandler {
                            onTapped: sidebar.view.goToPage(cell.index)
                        }
                        HoverHandler {
                            cursorShape: Qt.PointingHandCursor
                        }
                    }
                    Text {
                        anchors.top: frame.bottom
                        anchors.topMargin: 5
                        anchors.horizontalCenter: parent.horizontalCenter
                        textFormat: Text.PlainText
                        text: cell.index + 1
                        color: cell.current ? Theme.accent : Theme.textMuted
                        font.pixelSize: Theme.fontXs
                        font.weight: cell.current ? Font.DemiBold : Font.Normal
                    }
                }
            }
        }

        // ---- Annotations ----
        Item {
            anchors.fill: parent
            visible: sidebar.panel === "annotations"

            ListView {
                id: annotationList
                objectName: "annotation-list"
                WheelSteps {
                    view: annotationList
                }
                anchors.fill: parent
                anchors.margins: 6
                model: sidebar.annotations
                spacing: 2
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                T.ScrollBar.vertical: ScrollBar {}

                delegate: T.ItemDelegate {
                    id: item
                    required property string annotationId
                    required property string kind
                    required property int page
                    required property color color
                    required property string note
                    required property string quote
                    required property real offset

                    objectName: "annotation-row"
                    width: annotationList.width
                    height: content.implicitHeight + 16
                    hoverEnabled: true
                    onClicked: sidebar.view.goTo(page, Math.max(0, offset - 60))
                    background: Rectangle {
                        radius: Theme.radius
                        color: item.hovered ? Theme.hover : "transparent"
                    }
                    contentItem: Item {
                        Rectangle {
                            x: 6
                            y: 8
                            width: 3
                            height: parent.height - 16
                            radius: 1.5
                            color: item.color
                        }
                        Column {
                            id: content
                            x: 18
                            y: 8
                            width: parent.width - 26
                            spacing: 4
                            Item {
                                width: parent.width
                                height: 16
                                Icon {
                                    id: kindIcon
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: item.kind === "note" ? "note-pencil" : item.kind === "ink" ? "pen-nib"
                                        : item.kind === "underline" ? "text-underline" : item.kind === "strikeout" ? "text-strikethrough" : "highlighter"
                                    size: 13
                                    color: Theme.textFaint
                                }
                                Text {
                                    anchors.left: kindIcon.right
                                    anchors.leftMargin: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    textFormat: Text.PlainText
                                    text: qsTr("Page %1").arg(item.page + 1)
                                    color: Theme.textFaint
                                    font.pixelSize: Theme.fontXs
                                    font.weight: Font.Medium
                                }
                            }
                            Text {
                                visible: text !== ""
                                width: parent.width
                                textFormat: Text.PlainText
                                text: item.quote !== "" ? item.quote : item.kind === "ink" ? qsTr("Drawing") : ""
                                color: Theme.text
                                font.pixelSize: Theme.fontSm
                                lineHeight: 1.25
                                wrapMode: Text.Wrap
                                maximumLineCount: 3
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: item.note !== ""
                                width: parent.width
                                textFormat: Text.PlainText
                                text: item.note
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSm
                                font.italic: item.quote !== ""
                                lineHeight: 1.25
                                wrapMode: Text.Wrap
                                maximumLineCount: 4
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
            PanelMessage {
                visible: sidebar.annotations.count === 0
                iconName: "highlighter"
                title: qsTr("Nothing marked yet")
                text: qsTr("Select text to highlight it, or pick the pen or the note tool. Marks are saved inside the PDF.")
            }
        }

        // ---- Search results ----
        Item {
            anchors.fill: parent
            visible: sidebar.panel === "search"

            ListView {
                id: resultList
                objectName: "result-list"
                anchors.fill: parent
                anchors.margins: 6
                model: sidebar.finder
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                currentIndex: sidebar.finder.current
                highlightMoveDuration: 0
                T.ScrollBar.vertical: ScrollBar {}
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

                delegate: T.ItemDelegate {
                    id: result
                    required property int index
                    required property int page
                    required property string before
                    required property string match
                    required property string after
                    readonly property bool current: index === sidebar.finder.current

                    objectName: "result-row"
                    width: resultList.width
                    height: snippet.implicitHeight + 28
                    hoverEnabled: true
                    onClicked: sidebar.finder.activate(index)
                    background: Rectangle {
                        radius: Theme.radius
                        color: result.current ? Theme.selected : result.hovered ? Theme.hover : "transparent"
                    }
                    contentItem: Item {
                        Text {
                            x: 8
                            y: 6
                            textFormat: Text.PlainText
                            text: qsTr("Page %1").arg(result.page + 1)
                            color: result.current ? Theme.selectedText : Theme.textFaint
                            font.pixelSize: Theme.fontXs
                            font.weight: Font.Medium
                        }
                        Text {
                            id: snippet
                            x: 8
                            y: 22
                            width: parent.width - 16
                            textFormat: Text.StyledText
                            text: sidebar.escapeHtml(result.before) + "<b>" + sidebar.escapeHtml(result.match) + "</b>" + sidebar.escapeHtml(result.after)
                            color: Theme.text
                            font.pixelSize: Theme.fontSm
                            lineHeight: 1.25
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                    }
                }
            }
            PanelMessage {
                visible: sidebar.finder.count === 0
                iconName: "magnifying-glass"
                title: sidebar.finder.query === "" ? qsTr("Find in this document") : sidebar.finder.busy ? qsTr("Searching…") : qsTr("No matches")
                text: sidebar.finder.query === ""
                    ? qsTr("Press Ctrl+F and type. Turn on .* to search with a pattern, such as colou?r or \\d{4}.")
                    : sidebar.finder.error !== "" ? sidebar.finder.error : ""
            }
        }

        // ---- Attachments and signatures come from their feature folders ----
        Loader {
            id: attachmentsPanel
            anchors.fill: parent
            visible: sidebar.panel === "attachments"
            active: visible || item !== null
            Component.onCompleted: {
                const url = App.featureUrl("features/docpanels/AttachmentsPanel.qml")
                if (url.toString() !== "")
                    setSource(url, { session: Qt.binding(() => sidebar.session) })
            }
            PanelMessage {
                visible: attachmentsPanel.status !== Loader.Ready && sidebar.panel === "attachments"
                iconName: "paperclip"
                title: qsTr("Not available")
                text: qsTr("This build leaves out attached files.")
            }
        }
        Loader {
            id: signaturesPanel
            anchors.fill: parent
            visible: sidebar.panel === "signatures"
            active: visible || item !== null
            Component.onCompleted: {
                const url = App.featureUrl("features/docpanels/SignaturesPanel.qml")
                if (url.toString() !== "")
                    setSource(url, { session: Qt.binding(() => sidebar.session), view: Qt.binding(() => sidebar.view) })
            }
            PanelMessage {
                visible: signaturesPanel.status !== Loader.Ready && sidebar.panel === "signatures"
                iconName: "seal-check"
                title: qsTr("Not available")
                text: qsTr("This build leaves out digital signatures.")
            }
        }
    }
}
