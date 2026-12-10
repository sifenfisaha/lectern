// SPDX-License-Identifier: GPL-3.0-or-later
// The library as a map: every PDF is a node, joined to the documents it links to, mentions or
// resembles.
import QtQuick
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: page

    property bool active: false
    readonly property int connectionCount: controller.linkCount + controller.mentionCount + controller.similarCount

    color: Theme.canvas

    function openNode(node) {
        const info = controller.details(node)
        if (info.path)
            App.openFile(info.path)
    }
    function chooseFiles() {
        page.Window.window.chooseFiles()
    }
    function showFirstMatch() {
        for (let i = 0; i < view.nodeCount; ++i) {
            if (view.isMatch(i)) {
                view.selectedNode = i
                view.reveal(i)
                return
            }
        }
    }

    GraphController {
        id: controller
        objectName: "graph-controller"
    }

    // ---- Toolbar ----

    component Separator: Item {
        width: 13
        height: 30
        Rectangle {
            anchors.centerIn: parent
            width: 1
            height: 18
            color: Theme.border
        }
    }

    Rectangle {
        id: toolbar
        width: parent.width
        height: 44
        color: Theme.surface
        z: 2

        Divider {
            anchors.bottom: parent.bottom
            width: parent.width
        }

        Row {
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("Graph")
                color: Theme.text
                font.pixelSize: Theme.fontLg
                font.weight: Font.DemiBold
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: controller.nodeCount > 0 && toolbar.width > 1000
                textFormat: Text.PlainText
                text: {
                    const documents = controller.nodeCount === 1 ? qsTr("1 document") : qsTr("%1 documents").arg(controller.nodeCount)
                    const connections = page.connectionCount === 1 ? qsTr("1 connection") : qsTr("%1 connections").arg(page.connectionCount)
                    return documents + "  ·  " + connections
                }
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
            }
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            visible: controller.nodeCount > 0

            TextField {
                id: search
                objectName: "graph-search"
                anchors.verticalCenter: parent.verticalCenter
                width: toolbar.width > 900 ? 220 : 160
                leftPadding: 30
                rightPadding: text !== "" ? 64 : 10
                placeholderText: qsTr("Find a document")
                onTextChanged: view.query = text
                Keys.onReturnPressed: page.showFirstMatch()
                Keys.onEnterPressed: page.showFirstMatch()
                Keys.onEscapePressed: event => {
                    if (text !== "")
                        text = ""
                    else
                        view.forceActiveFocus()
                }

                Icon {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    name: "magnifying-glass"
                    size: 14
                    color: Theme.textFaint
                }
                Text {
                    objectName: "graph-search-count"
                    anchors.right: clear.left
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    visible: search.text !== ""
                    textFormat: Text.PlainText
                    text: view.matchCount === 0 ? qsTr("None") : view.matchCount
                    color: view.matchCount === 0 ? Theme.danger : Theme.textFaint
                    font.pixelSize: Theme.fontXs
                }
                IconButton {
                    id: clear
                    anchors.right: parent.right
                    anchors.rightMargin: 3
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    height: 24
                    iconSize: 12
                    iconName: "x"
                    visible: search.text !== ""
                    tip: qsTr("Clear")
                    onClicked: search.text = ""
                }
            }

            Separator {}

            GraphEdgeToggle {
                id: linksToggle
                objectName: "graph-toggle-links"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Links")
                pattern: "solid"
                count: controller.linkCount
                tip: checked ? qsTr("Hide links between files, and [[links]] in your notes") : qsTr("Show links")
            }
            GraphEdgeToggle {
                id: mentionsToggle
                objectName: "graph-toggle-mentions"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Mentions")
                pattern: "dotted"
                count: controller.mentionCount
                tip: checked ? qsTr("Hide mentions of another document’s title") : qsTr("Show mentions")
            }
            GraphEdgeToggle {
                id: similarToggle
                objectName: "graph-toggle-similar"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Similar")
                pattern: "dashed"
                directed: false
                count: controller.similarCount
                tip: checked ? qsTr("Hide documents that share their vocabulary") : qsTr("Show similar documents")
            }

            Separator {}

            IconButton {
                objectName: "graph-zoom-out"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "magnifying-glass-minus"
                tip: qsTr("Zoom out")
                shortcut: "Ctrl+-"
                onClicked: view.zoomBy(0.8)
            }
            IconButton {
                objectName: "graph-zoom-in"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "magnifying-glass-plus"
                tip: qsTr("Zoom in")
                shortcut: "Ctrl++"
                onClicked: view.zoomBy(1.25)
            }
            IconButton {
                objectName: "graph-fit"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "frame-corners"
                tip: qsTr("Fit the whole graph")
                shortcut: "Ctrl+0"
                onClicked: view.fit()
            }
        }
    }

    // ---- The map ----

    Item {
        id: stage
        anchors.top: toolbar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true

        GraphView {
            id: view
            objectName: "graph-view"
            anchors.fill: parent
            controller: controller
            active: page.active
            rightInset: details.shown ? details.width : 0
            showLinks: linksToggle.checked
            showMentions: mentionsToggle.checked
            showSimilar: similarToggle.checked
            clusterColors: Theme.dataColors
            neutralColor: Theme.textFaint
            edgeColor: Theme.dark ? Theme.textMuted : Theme.textFaint
            accentColor: Theme.accent
            textColor: Theme.text
            mutedTextColor: Theme.textMuted
            backgroundColor: Theme.canvas
            labelPixelSize: Theme.fontSm
            motion: Theme.normal
            onNodeActivated: node => page.openNode(node)
        }

        // Reading in progress: the graph grows as files are read.
        Rectangle {
            id: progress
            objectName: "graph-progress"
            anchors.horizontalCenter: view.horizontalCenter
            anchors.horizontalCenterOffset: -view.rightInset / 2
            y: controller.reading && controller.loaded ? 16 : -height - 8
            visible: y > -height - 8
            width: progressRow.implicitWidth + 28
            height: 34
            radius: height / 2
            color: Theme.raised
            border.width: 1
            border.color: Theme.border
            Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

            Row {
                id: progressRow
                anchors.centerIn: parent
                spacing: 10
                Spinner {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 15
                }
                Text {
                    objectName: "graph-progress-text"
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: qsTr("Reading %1 of %2").arg(Math.min(controller.readCount + 1, controller.documentCount)).arg(controller.documentCount)
                    color: Theme.text
                    font.pixelSize: Theme.fontSm
                    font.weight: Font.Medium
                    font.features: { "tnum": 1 }
                }
                ProgressBar {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 72
                    value: controller.documentCount > 0 ? controller.readCount / controller.documentCount : 0
                }
            }
        }

        // Nothing to draw yet.
        Card {
            objectName: "graph-empty"
            anchors.centerIn: parent
            width: 440
            height: emptyState.implicitHeight + 64
            visible: controller.loaded && controller.documentCount === 0
            EmptyState {
                id: emptyState
                anchors.centerIn: parent
                iconName: "graph"
                title: controller.missingCount > 0 ? qsTr("Your documents could not be found") : qsTr("Your graph is empty")
                text: controller.missingCount > 0
                      ? qsTr("The files in your library have moved or been deleted. Open them from their new place and they come back here.")
                      : qsTr("Open a few PDFs. Each one becomes a point on this map, joined to the documents it links to, mentions or resembles.")
                actionText: qsTr("Open PDF")
                actionIcon: "folder-open"
                onAction: page.chooseFiles()
            }
        }

        // One document has nothing to connect to.
        Column {
            objectName: "graph-lonely"
            anchors.horizontalCenter: view.horizontalCenter
            anchors.horizontalCenterOffset: -view.rightInset / 2
            anchors.top: view.verticalCenter
            anchors.topMargin: 72
            width: 320
            spacing: 6
            visible: controller.nodeCount === 1 && !controller.reading
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: qsTr("One document so far")
                color: Theme.text
                font.pixelSize: Theme.fontMd
                font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: qsTr("Open another PDF and the links, mentions and shared words between them show up here.")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                lineHeight: 1.3
                wrapMode: Text.Wrap
            }
            Item { width: 1; height: 6 }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                iconName: "folder-open"
                text: qsTr("Open PDF")
                onClicked: page.chooseFiles()
            }
        }

        // Several documents, nothing between them.
        Rectangle {
            objectName: "graph-unconnected"
            anchors.horizontalCenter: view.horizontalCenter
            anchors.horizontalCenterOffset: -view.rightInset / 2
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            width: unconnectedRow.implicitWidth + 28
            height: 34
            radius: height / 2
            color: Theme.raised
            border.width: 1
            border.color: Theme.border
            visible: controller.nodeCount > 1 && page.connectionCount === 0 && !controller.reading
            Row {
                id: unconnectedRow
                anchors.centerIn: parent
                spacing: 8
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "link-break"
                    size: 15
                    color: Theme.textMuted
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: qsTr("These documents do not link to, mention or resemble each other yet")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                }
            }
        }

        // How to move around, for the first visits.
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 14
            visible: controller.nodeCount > 1 && stage.width - details.visibleWidth > 640
            textFormat: Text.PlainText
            text: qsTr("Scroll to zoom  ·  Drag to move  ·  Double-click to open")
            color: Theme.textFaint
            font.pixelSize: Theme.fontXs
        }

        GraphDetails {
            id: details
            objectName: "graph-details"
            readonly property real visibleWidth: Math.max(0, stage.width - x)
            controller: controller
            view: view
            width: Math.min(340, Math.max(280, stage.width * 0.3))
            height: parent.height
            x: shown ? stage.width - width : stage.width
            visible: x < stage.width
            Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
            onOpenRequested: node => page.openNode(node)
        }
    }

    // ---- Shortcuts, live while this tab is in front ----

    component Key: Shortcut {
        enabled: page.active
    }
    Key { sequence: "Ctrl+F"; onActivated: { search.forceActiveFocus(); search.selectAll() } }
    Key { sequences: ["Ctrl+=", "Ctrl++"]; onActivated: view.zoomBy(1.25) }
    Key { sequence: "Ctrl+-"; onActivated: view.zoomBy(0.8) }
    Key { sequence: "Ctrl+0"; onActivated: view.fit() }
    Key {
        sequence: "Escape"
        enabled: page.active && !App.focusMode && view.selectedNode >= 0 && !search.activeFocus
        onActivated: view.selectedNode = -1
    }
}
