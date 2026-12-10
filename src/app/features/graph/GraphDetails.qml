// SPDX-License-Identifier: GPL-3.0-or-later
// The panel beside the graph that tells about the selected document and what it connects to.
import QtQuick
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: panel

    required property GraphController controller
    required property GraphView view
    /// The node shown. Kept while the panel slides away, so it does not empty as it goes.
    property int node: -1
    readonly property bool shown: view.selectedNode >= 0
    readonly property var info: {
        controller.nodeCount // reread when the graph changes
        return node >= 0 ? controller.details(node) : ({})
    }

    signal openRequested(int node)

    color: Theme.surface

    function kindIcon(kind) {
        switch (kind) {
        case "link": return "link-simple"
        case "note": return "note-pencil"
        case "mention": return "quotes"
        }
        return "intersect"
    }
    function kindName(kind) {
        switch (kind) {
        case "link": return qsTr("Link")
        case "note": return qsTr("Note")
        case "mention": return qsTr("Mention")
        }
        return qsTr("Similar")
    }

    onInfoChanged: {
        connections.clear()
        if (!info.title)
            return
        for (const entry of info.outgoing)
            connections.append({ group: "outgoing", other: entry.node, name: entry.title, kind: entry.kind })
        for (const entry of info.incoming)
            connections.append({ group: "incoming", other: entry.node, name: entry.title, kind: entry.kind })
        for (const entry of info.similar)
            connections.append({ group: "similar", other: entry.node, name: entry.title, kind: entry.kind })
    }

    Connections {
        target: panel.view
        function onSelectedNodeChanged() {
            if (panel.view.selectedNode >= 0)
                panel.node = panel.view.selectedNode
        }
    }

    ListModel { id: connections }

    component Fact: Column {
        property alias value: valueText.text
        property alias caption: captionText.text
        spacing: 2
        Text {
            id: valueText
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: Theme.fontMd
            font.weight: Font.Medium
        }
        Text {
            id: captionText
            textFormat: Text.PlainText
            color: Theme.textFaint
            font.pixelSize: Theme.fontXs
        }
    }

    Divider {
        anchors.left: parent.left
        height: parent.height
        z: 2
    }

    // Swallows clicks and wheel turns, so they never reach the graph under the panel.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    ListView {
        id: list
        objectName: "graph-connections"
        WheelSteps {
            view: list
        }
        anchors.fill: parent
        anchors.leftMargin: 1
        model: connections
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: ScrollBar {}

        header: Column {
            width: list.width
            topPadding: 16
            bottomPadding: 8
            spacing: 16

            Item {
                x: 20
                width: parent.width - 40
                height: Math.max(cover.height, heading.height)

                Rectangle {
                    id: cover
                    width: 60
                    height: 78
                    radius: Theme.radiusSm
                    color: Theme.sunken
                    border.width: 1
                    border.color: Theme.border
                    clip: true
                    Image {
                        id: picture
                        objectName: "graph-cover"
                        anchors.fill: parent
                        anchors.margins: 1
                        source: panel.info.path ? App.thumbnail(panel.info.path, 0) : ""
                        sourceSize.width: 160
                        fillMode: Image.PreserveAspectCrop
                        verticalAlignment: Image.AlignTop
                        asynchronous: true
                        opacity: status === Image.Ready ? (Theme.dark ? 0.86 : 1) : 0
                        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
                    }
                    Icon {
                        anchors.centerIn: parent
                        visible: picture.status !== Image.Ready
                        name: "file-text"
                        size: 22
                        color: Theme.textFaint
                    }
                }
                Column {
                    id: heading
                    anchors.left: cover.right
                    anchors.leftMargin: 14
                    anchors.right: close.left
                    anchors.rightMargin: 4
                    spacing: 4
                    Row {
                        spacing: 6
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 8
                            height: 8
                            radius: 4
                            color: {
                                panel.view.clusterColors // follow the theme
                                return panel.view.nodeColor(panel.node)
                            }
                        }
                        SectionLabel {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Document")
                        }
                    }
                    Text {
                        objectName: "graph-details-title"
                        width: parent.width
                        textFormat: Text.PlainText
                        text: panel.info.title ?? ""
                        color: Theme.text
                        font.pixelSize: Theme.fontLg
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        lineHeight: 1.15
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        textFormat: Text.PlainText
                        text: panel.info.author ?? ""
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                        elide: Text.ElideRight
                    }
                }
                IconButton {
                    id: close
                    objectName: "graph-details-close"
                    anchors.right: parent.right
                    anchors.rightMargin: -8
                    y: -6
                    width: 26
                    height: 26
                    iconSize: 14
                    iconName: "x"
                    tip: qsTr("Close")
                    shortcut: "Esc"
                    onClicked: panel.view.selectedNode = -1
                }
            }

            Row {
                x: 20
                spacing: 24
                Fact {
                    value: panel.info.pageCount > 0 ? panel.info.pageCount : "–"
                    caption: panel.info.pageCount === 1 ? qsTr("page") : qsTr("pages")
                }
                Fact {
                    value: panel.info.seconds >= 60 ? App.formatDuration(panel.info.seconds) : qsTr("Not yet")
                    caption: qsTr("read")
                }
                Fact {
                    value: panel.info.lastOpened ? App.formatWhen(panel.info.lastOpened) : "–"
                    caption: qsTr("last opened")
                }
            }

            Row {
                x: 20
                spacing: 8
                Button {
                    objectName: "graph-open"
                    kind: "primary"
                    iconName: "book-open"
                    text: qsTr("Open")
                    tip: qsTr("Open in a tab")
                    shortcut: "Enter"
                    onClicked: panel.openRequested(panel.node)
                }
                Button {
                    objectName: "graph-centre"
                    iconName: "crosshair-simple"
                    text: qsTr("Centre")
                    tip: qsTr("Centre the map on this document")
                    onClicked: panel.view.reveal(panel.node)
                }
            }

            Column {
                x: 20
                width: parent.width - 40
                spacing: 8
                visible: (panel.info.keywords ?? []).length > 0
                SectionLabel { text: qsTr("Distinctive words") }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: panel.info.keywords ?? []
                        Rectangle {
                            required property string modelData
                            width: word.implicitWidth + 14
                            height: 22
                            radius: 11
                            color: Theme.sunken
                            border.width: Theme.highContrast ? 1 : 0
                            border.color: Theme.border
                            Text {
                                id: word
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: parent.modelData
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontXs
                            }
                        }
                    }
                }
            }

            Divider { width: parent.width }

            Text {
                x: 20
                width: parent.width - 40
                visible: connections.count === 0
                textFormat: Text.PlainText
                text: qsTr("No links, mentions or similar documents yet. They appear here as your library grows.")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                lineHeight: 1.3
                wrapMode: Text.Wrap
            }
        }

        section.property: "group"
        section.delegate: Item {
            id: sectionHead
            required property string section
            width: list.width
            height: 34
            SectionLabel {
                x: 20
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 6
                text: {
                    const count = panel.info[sectionHead.section] ? panel.info[sectionHead.section].length : 0
                    const name = sectionHead.section === "outgoing" ? qsTr("Links to")
                               : sectionHead.section === "incoming" ? qsTr("Linked from") : qsTr("Similar to")
                    return name + "  " + count
                }
            }
        }

        delegate: ListRow {
            required property int other
            required property string name
            required property string kind

            objectName: "graph-neighbour"
            x: 10
            width: list.width - 20
            iconName: panel.kindIcon(kind)
            iconColor: {
                panel.view.clusterColors // follow the theme
                return panel.view.nodeColor(other)
            }
            title: name
            trailing: panel.kindName(kind)
            onClicked: {
                panel.view.selectedNode = other
                panel.view.reveal(other)
            }
        }

        footer: Item { width: 1; height: 16 }
    }
}
