// SPDX-License-Identifier: GPL-3.0-or-later
// The mind map of a document: its title in the middle, its headings branching to both sides,
// and the reader's highlights and notes hanging under the headings they belong to. A click on a
// node opens that place in the document.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Effects
import Lectern

Item {
    id: root

    required property DocumentSession session
    /// Set by the main window: true while this tab is in front.
    property bool active: false
    readonly property alias map: mapModel

    // The camera: where map coordinates (0, 0) sit in the viewport, and the scale.
    property real panX: 0
    property real panY: 0
    property real zoom: 1
    readonly property real maxZoom: 2.5
    readonly property real minZoom: Math.min(0.25, fitZoom())
    /// The first view is placed once the map has a size and the viewport has room.
    property bool placed: false
    /// The selection ring shows while the reader moves with the keyboard.
    property bool keyboardMode: false
    property Item hoveredNode: null
    property Item cardNode: null

    objectName: "mindmap-page"

    function summary() {
        const parts = []
        const add = (n, one, many) => { if (n > 0) parts.push(n === 1 ? one : many.arg(n)) }
        add(mapModel.headingCount, qsTr("1 heading"), qsTr("%1 headings"))
        add(mapModel.highlightCount, qsTr("1 highlight"), qsTr("%1 highlights"))
        add(mapModel.noteCount, qsTr("1 note"), qsTr("%1 notes"))
        return parts.join("  ·  ")
    }

    // ---- The camera ----

    function fitZoom() {
        const b = mapModel.bounds
        if (b.width <= 0 || b.height <= 0 || viewport.width <= 0)
            return 1
        return Math.min(1, (viewport.width - 96) / b.width, (viewport.height - 120) / b.height)
    }

    function moveCamera(x, y, z, animated) {
        cameraMotion.stop()
        if (!animated) {
            panX = x
            panY = y
            zoom = z
            return
        }
        cameraX.to = x
        cameraY.to = y
        cameraZoom.to = z
        cameraMotion.start()
    }

    function centreOn(wx, wy, z, animated) {
        moveCamera(viewport.width / 2 - wx * z, viewport.height / 2 - wy * z, z, animated)
    }

    /// Zooms to `z`, keeping the map point under viewport point (px, py) where it is.
    function zoomAt(z, px, py, animated) {
        z = Math.max(minZoom, Math.min(maxZoom, z))
        const base = cameraMotion.running ? cameraZoom.to : zoom
        const bx = cameraMotion.running ? cameraX.to : panX
        const by = cameraMotion.running ? cameraY.to : panY
        moveCamera(px - (px - bx) / base * z, py - (py - by) / base * z, z, animated)
    }

    function zoomBy(factor) {
        const z = cameraMotion.running ? cameraZoom.to : zoom
        zoomAt(z * factor, viewport.width / 2, viewport.height / 2, true)
    }

    function fit(animated) {
        const b = mapModel.bounds
        centreOn(b.x + b.width / 2, b.y + b.height / 2, fitZoom(), animated)
    }

    /// Back to the document's title in the middle, at full size.
    function recentre() {
        const r = mapModel.targetRect(0)
        centreOn(r.x + r.width / 2, r.y + r.height / 2, 1, true)
    }

    function placeFirstView() {
        if (placed || mapModel.state !== MindMapModel.Ready || viewport.width <= 0 || viewport.height <= 0)
            return
        placed = true
        const z = fitZoom()
        if (z >= 0.6) {
            fit(false)
        } else {
            // A map too big to read whole opens at a readable size around its title.
            const r = mapModel.targetRect(0)
            centreOn(r.x + r.width / 2, r.y + r.height / 2, 0.6, false)
        }
    }

    /// Moves the camera as little as it takes to show a row whole.
    function reveal(row) {
        if (row < 0)
            return
        const r = mapModel.targetRect(row)
        const z = cameraMotion.running ? cameraZoom.to : zoom
        const x = cameraMotion.running ? cameraX.to : panX
        const y = cameraMotion.running ? cameraY.to : panY
        const margin = 56
        const left = x + r.x * z
        const right = x + (r.x + r.width) * z
        const top = y + r.y * z
        const bottom = y + (r.y + r.height) * z
        let dx = 0
        let dy = 0
        if (left < margin)
            dx = margin - left
        else if (right > viewport.width - margin)
            dx = Math.max(margin - left, viewport.width - margin - right)
        if (top < margin)
            dy = margin - top
        else if (bottom > viewport.height - margin)
            dy = viewport.height - margin - bottom
        if (dx !== 0 || dy !== 0)
            moveCamera(x + dx, y + dy, z, true)
    }

    // ---- Actions ----

    function openRow(row) {
        if (row < 0)
            return
        mapModel.select(row)
        mapModel.open(row)
    }

    function copyMarkdown() {
        const text = mapModel.markdown()
        if (text === "")
            return
        App.copyText(text)
        App.toast(qsTr("Copied the map as a Markdown outline"))
    }

    /// Saves the map as a PNG: every unfolded branch, at twice the screen's detail where it fits.
    function saveImage(pathOrUrl) {
        const path = App.localPath(pathOrUrl)
        if (path === "" || mapModel.state !== MindMapModel.Ready)
            return
        exporter.path = path.toLowerCase().endsWith(".png") ? path : path + ".png"
        exporter.active = true
    }

    function nodeHovered(node, hovered) {
        if (hovered)
            hoveredNode = node
        else if (hoveredNode === node)
            hoveredNode = null
    }

    onActiveChanged: {
        if (active)
            viewport.forceActiveFocus()
        else
            cardNode = null
    }
    onHoveredNodeChanged: {
        cardNode = null
        if (hoveredNode)
            cardTimer.restart()
        else
            cardTimer.stop()
    }

    MindMapModel {
        id: mapModel
        session: root.session
        duration: Theme.normal
        onStateChanged: root.placeFirstView()
        onArranged: root.placeFirstView()
    }

    Timer {
        id: cardTimer
        interval: 500
        onTriggered: root.cardNode = root.hoveredNode
    }

    ParallelAnimation {
        id: cameraMotion
        NumberAnimation { id: cameraX; target: root; property: "panX"; duration: Theme.normal; easing.type: Easing.OutCubic }
        NumberAnimation { id: cameraY; target: root; property: "panY"; duration: Theme.normal; easing.type: Easing.OutCubic }
        NumberAnimation { id: cameraZoom; target: root; property: "zoom"; duration: Theme.normal; easing.type: Easing.OutCubic }
    }

    // ---- The image export ----
    // A copy of the map, rendered at its own scale, sits under the viewport while it is grabbed.

    Loader {
        id: exporter
        property string path
        active: false
        sourceComponent: Rectangle {
            readonly property rect area: {
                const b = mapModel.bounds
                return Qt.rect(b.x - 40, b.y - 40, b.width + 80, b.height + 80)
            }
            readonly property real detail: Math.min(2, 8000 / Math.max(area.width, area.height))
            width: area.width
            height: area.height
            color: Theme.window
            ShaderEffectSource {
                anchors.fill: parent
                sourceItem: world
                sourceRect: parent.area
                textureSize: Qt.size(Math.round(parent.width * parent.detail), Math.round(parent.height * parent.detail))
                samples: 4
            }
        }
        onLoaded: grabTimer.start()
    }
    Timer {
        id: grabTimer
        // Long enough for the fold buttons the image leaves out to fade.
        interval: Theme.normal
        onTriggered: {
            const frame = exporter.item
            frame.grabToImage(result => {
                const saved = result.saveToFile(exporter.path)
                if (saved)
                    App.toast(qsTr("Saved the map as %1").arg(App.fileName(exporter.path)))
                else
                    App.toast(qsTr("The image could not be saved to %1").arg(exporter.path), "error")
                exporter.active = false
            }, Qt.size(Math.round(frame.width * frame.detail), Math.round(frame.height * frame.detail)))
        }
    }

    FileDialog {
        id: imageDialog
        title: qsTr("Save the mind map as an image")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: [qsTr("PNG images (*.png)")]
        onAccepted: root.saveImage(selectedFile)
    }

    // ---- The bar ----

    Rectangle {
        id: bar
        objectName: "mindmap-bar"
        width: parent.width
        height: 44
        z: 2
        color: Theme.surface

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

        Divider {
            anchors.bottom: parent.bottom
            width: parent.width
        }

        Row {
            id: about
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "tree-structure"
                size: 17
                color: Theme.accent
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, Math.max(80, bar.width - actions.width - 300))
                textFormat: Text.PlainText
                text: root.session ? root.session.title : ""
                color: Theme.text
                font.pixelSize: Theme.fontMd
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: mapModel.state === MindMapModel.Ready
                textFormat: Text.PlainText
                text: root.summary()
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
            }
            Rectangle {
                id: guessChip
                objectName: "mindmap-guessed"
                anchors.verticalCenter: parent.verticalCenter
                visible: mapModel.guessed && mapModel.headingCount > 0 && mapModel.state === MindMapModel.Ready
                width: guessRow.implicitWidth + 16
                height: 22
                radius: 11
                color: Theme.sunken
                Row {
                    id: guessRow
                    anchors.centerIn: parent
                    spacing: 5
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "info"; size: 12; color: Theme.textMuted }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("Headings found in the text")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontXs
                    }
                }
                HoverHandler { id: guessHover }
                Loader {
                    active: guessHover.hovered
                    sourceComponent: Tip {
                        parent: guessChip
                        visible: true
                        text: qsTr("This PDF has no table of contents, so Lectern took its headings from the size of its text.")
                    }
                }
            }
        }

        Row {
            id: actions
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            enabled: mapModel.state === MindMapModel.Ready

            IconButton {
                objectName: "mindmap-fold-all"
                iconName: "arrows-in-line-vertical"
                enabled: mapModel.canFold
                tip: qsTr("Fold every branch")
                onClicked: mapModel.foldAll()
            }
            IconButton {
                objectName: "mindmap-unfold-all"
                iconName: "arrows-out-line-vertical"
                enabled: mapModel.canUnfold
                tip: mapModel.unfoldsByLevel ? qsTr("Unfold one more level") : qsTr("Unfold every branch")
                onClicked: mapModel.unfoldAll()
            }
            Separator {}
            Button {
                objectName: "mindmap-export"
                anchors.verticalCenter: parent.verticalCenter
                kind: "ghost"
                iconName: "export"
                text: qsTr("Export")
                onClicked: exportMenu.open()
                Menu {
                    id: exportMenu
                    x: parent.width - width
                    y: parent.height + 4
                    MenuItem { objectName: "mindmap-copy-markdown"; iconName: "copy"; text: qsTr("Copy as Markdown outline"); shortcut: "Ctrl+C"; onTriggered: root.copyMarkdown() }
                    MenuItem { objectName: "mindmap-save-image"; iconName: "image"; text: qsTr("Save as image…"); shortcut: "Ctrl+S"; onTriggered: imageDialog.open() }
                }
            }
        }
    }

    // ---- The map ----

    Rectangle {
        id: viewport
        objectName: "mindmap-viewport"
        anchors.top: bar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        color: Theme.window
        clip: true
        focus: true

        property real lastWidth: width
        property real lastHeight: height
        // A resized window keeps the same part of the map in the middle.
        onWidthChanged: {
            if (root.placed)
                root.panX += (width - lastWidth) / 2
            lastWidth = width
            root.placeFirstView()
        }
        onHeightChanged: {
            if (root.placed)
                root.panY += (height - lastHeight) / 2
            lastHeight = height
            root.placeFirstView()
        }

        Keys.onPressed: event => {
            if (mapModel.state !== MindMapModel.Ready)
                return
            const directions = {
                [Qt.Key_Left]: MindMapModel.Left, [Qt.Key_Right]: MindMapModel.Right,
                [Qt.Key_Up]: MindMapModel.Up, [Qt.Key_Down]: MindMapModel.Down
            }
            if (event.key in directions && event.modifiers === Qt.NoModifier) {
                root.keyboardMode = true
                root.cardNode = null
                mapModel.navigate(directions[event.key])
                root.reveal(mapModel.selectedRow)
                event.accepted = true
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && mapModel.selectedRow >= 0) {
                root.openRow(mapModel.selectedRow)
                event.accepted = true
            } else if (event.key === Qt.Key_Space && mapModel.selectedRow >= 0) {
                root.keyboardMode = true
                mapModel.toggle(mapModel.selectedRow)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape && root.keyboardMode) {
                root.keyboardMode = false
                event.accepted = true
            }
        }

        HoverHandler {
            cursorShape: panner.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        }
        DragHandler {
            id: panner
            target: null
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton
            property real startX
            property real startY
            onActiveChanged: {
                if (active) {
                    cameraMotion.stop()
                    root.keyboardMode = false
                    startX = root.panX
                    startY = root.panY
                    root.cardNode = null
                    viewport.forceActiveFocus()
                }
            }
            onActiveTranslationChanged: {
                if (active) {
                    root.panX = startX + activeTranslation.x
                    root.panY = startY + activeTranslation.y
                }
            }
        }
        WheelHandler {
            id: wheel
            target: null
            onWheel: event => {
                root.cardNode = null
                const delta = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                if (event.modifiers & Qt.ShiftModifier) {
                    root.moveCamera(root.panX + delta / 2, root.panY, root.zoom, false)
                    return
                }
                root.zoomAt(root.zoom * Math.pow(1.2, delta / 120), wheel.point.position.x, wheel.point.position.y, false)
            }
        }
        PinchHandler {
            target: null
            property real startZoom: 1
            onActiveChanged: {
                if (active)
                    startZoom = root.zoom
            }
            onActiveScaleChanged: root.zoomAt(startZoom * activeScale, centroid.position.x, centroid.position.y, false)
        }
        TapHandler {
            // A click on the empty map puts the keyboard back on it.
            onTapped: viewport.forceActiveFocus()
        }

        Item {
            id: world
            objectName: "mindmap-world"
            x: root.panX
            y: root.panY
            // The nodes lie outside it, but the image export renders it and skips an empty item.
            width: 1
            height: 1
            scale: root.zoom
            transformOrigin: Item.TopLeft
            visible: mapModel.state === MindMapModel.Ready

            MindMapEdges {
                model: mapModel
                zoom: root.zoom
                colors: Theme.dataColors
            }
            Repeater {
                model: mapModel
                delegate: MindMapNode {
                    id: delegateNode
                    map: mapModel
                    selected: index === mapModel.selectedRow
                    showSelection: root.keyboardMode && viewport.activeFocus
                    still: exporter.active
                    onHoveredChanged: root.nodeHovered(delegateNode, hovered)
                    onActivated: {
                        root.keyboardMode = false
                        root.openRow(index)
                    }
                }
            }
        }

        MindMapCard {
            id: card
            objectName: "mindmap-card"
            node: root.cardNode
            visible: opacity > 0
            opacity: root.cardNode !== null && !panner.active ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            // The camera and the node are read so the card follows them.
            x: {
                if (!root.cardNode || root.panX + root.zoom + root.cardNode.x === undefined)
                    return 0
                const at = root.cardNode.mapToItem(viewport, 0, 0)
                const centre = at.x + root.cardNode.width * root.zoom / 2
                return Math.round(Math.max(8, Math.min(viewport.width - width - 8, centre - width / 2)))
            }
            y: {
                if (!root.cardNode || root.panY + root.zoom + root.cardNode.y === undefined)
                    return 0
                const at = root.cardNode.mapToItem(viewport, 0, 0)
                const below = at.y + root.cardNode.height * root.zoom + 10
                return Math.round(below + height < viewport.height - 8 ? below : Math.max(8, at.y - height - 10))
            }
        }

        // ---- The view controls ----

        Item {
            id: controls
            objectName: "mindmap-controls"
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 16
            width: controlRow.implicitWidth + 8
            height: 38
            visible: mapModel.state === MindMapModel.Ready

            RectangularShadow {
                anchors.fill: controlPanel
                radius: controlPanel.radius
                blur: 18
                offset: Qt.vector2d(0, 4)
                color: Theme.shadow
                opacity: 0.6
                visible: !Theme.highContrast
            }
            Rectangle {
                id: controlPanel
                anchors.fill: parent
                radius: Theme.radiusLg
                color: Theme.raised
                border.width: 1
                border.color: Theme.highContrast ? Theme.border : Theme.borderStrong
            }
            Row {
                id: controlRow
                anchors.centerIn: parent
                spacing: 2
                IconButton {
                    objectName: "mindmap-zoom-out"
                    iconName: "minus"
                    tip: qsTr("Zoom out")
                    shortcut: "Ctrl+−"
                    onClicked: root.zoomBy(1 / 1.25)
                }
                Button {
                    objectName: "mindmap-zoom-label"
                    kind: "ghost"
                    width: 56
                    leftPadding: 4
                    rightPadding: 4
                    text: Math.round(root.zoom * 100) + "%"
                    tip: qsTr("Actual size")
                    shortcut: "Ctrl+0"
                    onClicked: root.zoomAt(1, viewport.width / 2, viewport.height / 2, true)
                }
                IconButton {
                    objectName: "mindmap-zoom-in"
                    iconName: "plus"
                    tip: qsTr("Zoom in")
                    shortcut: "Ctrl++"
                    onClicked: root.zoomBy(1.25)
                }
                Item {
                    width: 9
                    height: 30
                    Rectangle { anchors.centerIn: parent; width: 1; height: 18; color: Theme.border }
                }
                IconButton {
                    objectName: "mindmap-fit"
                    iconName: "corners-out"
                    tip: qsTr("Fit the whole map")
                    shortcut: "F"
                    onClicked: root.fit(true)
                }
                IconButton {
                    objectName: "mindmap-recentre"
                    iconName: "crosshair-simple"
                    tip: qsTr("Recentre")
                    shortcut: "Home"
                    onClicked: root.recentre()
                }
            }
        }

        // How to move with the keyboard, quietly, in the corner.
        Row {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: 20
            spacing: 6
            visible: mapModel.state === MindMapModel.Ready && viewport.width > 720
            opacity: 0.85
            component Hint: Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.textFaint
                font.pixelSize: Theme.fontXs
                rightPadding: 8
            }
            Kbd { anchors.verticalCenter: parent.verticalCenter; text: "← ↑ ↓ →" }
            Hint { text: qsTr("Move") }
            Kbd { anchors.verticalCenter: parent.verticalCenter; text: "Enter" }
            Hint { text: qsTr("Open") }
            Kbd { anchors.verticalCenter: parent.verticalCenter; text: "Space" }
            Hint { text: qsTr("Fold") }
        }

        // ---- States before there is a map ----

        Column {
            objectName: "mindmap-opening"
            anchors.centerIn: parent
            visible: mapModel.state === MindMapModel.Opening
            spacing: 12
            Spinner { anchors.horizontalCenter: parent.horizontalCenter; size: 24 }
            Text {
                textFormat: Text.PlainText
                text: root.session ? qsTr("Opening %1").arg(root.session.fileName) : ""
                color: Theme.textMuted
                font.pixelSize: Theme.fontMd
            }
        }

        Column {
            id: reading
            objectName: "mindmap-reading"
            readonly property TextIndex text: root.session && root.session.status === DocumentSession.Ready ? root.session.text : null
            anchors.centerIn: parent
            width: 360
            visible: mapModel.state === MindMapModel.Reading
            spacing: 12
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 56
                height: 56
                radius: 28
                color: Theme.accentSoft
                Icon { anchors.centerIn: parent; name: "tree-structure"; size: 26; color: Theme.accent }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: reading.text && !reading.text.complete
                      ? qsTr("Looking for headings, page %1 of %2").arg(reading.text.indexedPages).arg(reading.text.pageCount)
                      : qsTr("Looking for headings")
                color: Theme.text
                font.pixelSize: Theme.fontLg
                font.weight: Font.DemiBold
            }
            ProgressBar {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 240
                value: reading.text && reading.text.pageCount > 0 ? reading.text.indexedPages / reading.text.pageCount : 0
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: qsTr("This PDF has no table of contents, so Lectern reads its text to find the headings.")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                lineHeight: 1.3
                wrapMode: Text.Wrap
            }
        }

        EmptyState {
            objectName: "mindmap-empty"
            anchors.centerIn: parent
            visible: mapModel.state === MindMapModel.Empty
            iconName: "tree-structure"
            title: qsTr("Nothing to map yet")
            text: qsTr("This document has no headings, and nothing in it is highlighted. Highlight passages or add notes as you read, and they gather here around its title.")
            actionText: qsTr("Go to the document")
            actionIcon: "file-text"
            onAction: App.showInDocument(root.session, 0, 0)
        }

        EmptyState {
            objectName: "mindmap-locked"
            anchors.centerIn: parent
            visible: mapModel.state === MindMapModel.Locked
            iconName: "lock-key"
            title: qsTr("This document is locked")
            text: qsTr("Unlock it in its own tab, and its mind map appears here.")
            actionText: qsTr("Go to the document")
            actionIcon: "file-text"
            onAction: App.showInDocument(root.session, 0, 0)
        }

        EmptyState {
            objectName: "mindmap-failed"
            anchors.centerIn: parent
            visible: mapModel.state === MindMapModel.Failed
            iconName: "file-x"
            title: qsTr("This file could not be opened")
            text: root.session ? root.session.errorText : ""
            actionText: qsTr("Close tab")
            onAction: App.closeTab(App.currentTab)
        }
    }

    // ---- Shortcuts, live while this tab is in front ----

    component Key: Shortcut {
        enabled: root.active && mapModel.state === MindMapModel.Ready
    }
    Key { sequences: ["Ctrl+=", "Ctrl++"]; onActivated: root.zoomBy(1.25) }
    Key { sequence: "Ctrl+-"; onActivated: root.zoomBy(1 / 1.25) }
    Key { sequence: "Ctrl+0"; onActivated: root.zoomAt(1, viewport.width / 2, viewport.height / 2, true) }
    Key { sequence: "F"; onActivated: root.fit(true) }
    Key { sequence: "Home"; onActivated: root.recentre() }
    Key { sequence: "Ctrl+C"; onActivated: root.copyMarkdown() }
    Key { sequence: "Ctrl+S"; onActivated: imageDialog.open() }
}
