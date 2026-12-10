// SPDX-License-Identifier: GPL-3.0-or-later
// One open document: its toolbar, its sidebar, and the pages.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import Lectern

Item {
    id: page
    objectName: "document-page"

    required property DocumentSession session
    /// Set by the main window: true while this tab is in front.
    property bool active: false
    readonly property alias view: view
    readonly property alias finder: finder
    readonly property alias reader: reader
    readonly property alias tracker: tracker
    readonly property bool ready: session !== null && session.status === DocumentSession.Ready

    property bool sidebarOpen: App.setting("sidebarOpen", false)
    property alias sidebarPanel: sidebar.panel
    readonly property bool findOpen: findBar.open
    readonly property bool speaking: reader.state !== ReadAloud.Stopped
    readonly property bool inkActive: view.tool === PdfView.Ink
    property color markColor: App.setting("markColor", Theme.highlightColors[0])
    property color penColor: App.setting("penColor", Theme.inkColors[0])
    property real penWidth: App.setting("penWidth", 2.0)
    property bool restored: false
    readonly property bool chromeHidden: App.focusMode
    readonly property bool windowActive: Window.active

    onSidebarOpenChanged: App.setSetting("sidebarOpen", sidebarOpen)
    onMarkColorChanged: App.setSetting("markColor", markColor.toString())
    onPenColorChanged: App.setSetting("penColor", penColor.toString())
    onPenWidthChanged: App.setSetting("penWidth", penWidth)
    onActiveChanged: {
        if (active) {
            App.activeView = view
            view.forceActiveFocus()
        } else if (App.activeView === view) {
            App.activeView = null
        }
    }
    Component.onCompleted: {
        restore()
        showRequestedPanel()
    }
    function showRequestedPanel() {
        const panel = App.takePanelRequest(session)
        if (panel !== "") {
            sidebarOpen = true
            sidebarPanel = panel
        }
    }
    Component.onDestruction: {
        remember()
        if (App.activeView === view)
            App.activeView = null
    }

    // ---- Where the reader left off ----

    function restore() {
        if (restored || !ready || App.docId(session) === 0)
            return
        restored = true
        const state = App.viewState(session)
        if (state.viewMode !== undefined)
            view.viewMode = state.viewMode
        if (state.zoomMode !== undefined)
            view.zoomMode = state.zoomMode
        if (state.zoomMode === ViewModes.Custom && state.zoom > 0)
            view.zoom = state.zoom
        if (state.page !== undefined)
            view.restoreView(state.page, state.offset ?? 0)
        // A first look at a document on a wide window: fit the width, but not so large that a
        // line of text is tiring to follow.
        if (state.zoomMode === undefined)
            view.fitWidthWithin(1.25, 1.4)
    }

    function remember() {
        if (!restored)
            return
        App.saveViewState(session, {
            // The anchor restores the scroll position. The current page is what the reader
            // was looking at, for the library.
            page: view.anchorPage, offset: view.anchorOffset, current: view.currentPage,
            zoom: view.zoom, zoomMode: view.zoomMode, viewMode: view.viewMode
        })
    }

    Timer {
        id: rememberTimer
        interval: 500
        onTriggered: page.remember()
    }

    // ---- Actions the toolbar, the popups and the shortcuts share ----

    function toggleFind() {
        if (findBar.open)
            findBar.hide()
        else
            findBar.show(view.hasSelection && view.selectedText.length < 80 ? view.selectedText : "")
    }

    function findSelection() {
        const text = view.selectedText
        sidebarOpen = true
        sidebar.panel = "search"
        findBar.show(text)
    }

    function toggleSpeech() {
        if (reader.state === ReadAloud.Stopped && reader.problem !== "")
            reader.stop()
        else
            reader.toggle()
    }

    function speakFromSelection() {
        reader.stop()
        reader.play()
    }

    function copySelection() {
        if (!view.hasSelection)
            return
        App.copyText(view.selectedText)
        App.toast(qsTr("Copied"))
    }

    function makeFlashcard() {
        App.requestFlashcard(session, view.hasSelection ? view.selectionPage : view.currentPage,
                             view.hasSelection ? view.selectedText : "")
    }

    function editAnnotation(id, rect, editing) {
        annotationPopover.show(id, rect, editing)
    }

    function chooseComparison() {
        compareDialog.open()
    }

    function showDetails() {
        detailsDialog.open()
    }

    function goToPagePrompt() {
        toolbar.focusPageField()
    }

    Connections {
        target: App
        function onDocumentOpened(opened) {
            if (opened === page.session)
                page.restore()
        }
        function onShowRequested(shown, pageNumber, top) {
            if (shown === page.session)
                view.goTo(pageNumber, top)
        }
        function onPanelRequested(shown, panel) {
            if (shown === page.session)
                page.showRequestedPanel()
        }
        function onDocumentCommandRequested(name) {
            if (!page.active)
                return
            if (name === "find")
                findBar.show("")
            else if (name === "speak")
                page.toggleSpeech()
            else if (name === "goto")
                page.goToPagePrompt()
            else if (name === "compare")
                page.chooseComparison()
        }
    }

    SearchController {
        id: finder
        session: page.session
        view: view
    }
    ReadAloud {
        id: reader
        session: page.session
        view: view
        sentenceColor: Theme.dark ? "#4c6ef5" : "#a5d8ff"
        wordColor: Theme.dark ? "#f08c00" : "#ffa94d"
    }
    ReadingTracker {
        id: tracker
        session: page.session
        view: view
        active: page.active && page.ready && page.windowActive
        listening: reader.state === ReadAloud.Playing
    }
    OutlineModel {
        id: outline
        session: page.session
        wanted: page.sidebarOpen && page.sidebarPanel === "outline"
    }
    AnnotationModel {
        id: annotations
        session: page.session
    }

    // ---- Layout ----

    DocumentToolbar {
        id: toolbar
        objectName: "document-toolbar"
        page: page
        width: parent.width
        y: page.chromeHidden ? -height : 0
        z: 3
        Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }

    Sidebar {
        id: sidebar
        objectName: "sidebar"
        page: page
        outline: outline
        annotations: annotations
        finder: finder
        anchors.top: toolbar.bottom
        anchors.bottom: parent.bottom
        width: page.sidebarOpen && !page.chromeHidden ? Math.min(300, page.width * 0.45) : 0
        visible: width > 0
        z: 2
        Behavior on width { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }

    Rectangle {
        id: stage
        anchors.left: sidebar.right
        anchors.right: parent.right
        anchors.top: toolbar.bottom
        anchors.bottom: parent.bottom
        color: Theme.canvas
        clip: true

        PageView {
            id: view
            objectName: "pdf-view"
            anchors.fill: parent
            focus: true
            session: page.session
            toolColor: tool === PdfView.Ink ? page.penColor : tool === PdfView.Strikeout ? "#e03131" : page.markColor
            inkWidth: page.penWidth

            onSelectionFinished: selectionBar.shown = hasSelection
            onSelectionChanged: {
                if (!hasSelection)
                    selectionBar.shown = false
            }
            onAnnotationActivated: (id, rect) => annotationPopover.show(id, rect, false)
            onNoteCreated: (id, rect) => {
                // A note is placed once. Staying in the tool would drop another on the next click.
                tool = PdfView.Select
                annotationPopover.show(id, rect, true)
            }
            onUrlActivated: url => App.openUrl(url)
            onFileLinkActivated: (file, pageNumber) => App.openFile(file, pageNumber)
            onLinkHovered: target => linkChip.target = target
            onContextMenuRequested: position => {
                contextMenu.x = Math.min(position.x, stage.width - contextMenu.width - 8)
                contextMenu.y = Math.min(position.y, stage.height - contextMenu.height - 8)
                contextMenu.open()
            }
            onScrollChanged: rememberTimer.restart()
            onZoomChanged: {
                rememberTimer.restart()
                badge.flash()
            }
            onViewModeChanged: rememberTimer.restart()
            onZoomModeChanged: rememberTimer.restart()
            onCurrentPageChanged: badge.flash()
        }

        ViewScrollBars {
            anchors.fill: parent
            view: view
        }

        SelectionBar {
            id: selectionBar
            objectName: "selection-bar"
            page: page
        }

        FindBar {
            id: findBar
            objectName: "find-bar"
            anchors.right: parent.right
            anchors.rightMargin: 24
            finder: finder
            onDismissed: view.forceActiveFocus()
        }

        SpeechBar {
            id: speechBar
            objectName: "speech-bar"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 22
            reader: reader
        }

        // The page number and zoom, shown for a moment when either changes.
        Rectangle {
            id: badge
            objectName: "page-badge"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: speechBar.shown ? 84 : 22
            width: badgeText.implicitWidth + 24
            height: 28
            radius: 14
            color: Theme.tip
            opacity: 0
            visible: opacity > 0 && page.ready

            function flash() {
                if (!page.restored)
                    return
                badgeFade.restart()
            }

            Text {
                id: badgeText
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: qsTr("Page %1 of %2  ·  %3%").arg(view.currentPage + 1).arg(view.pageCount).arg(Math.round(view.zoom * 100))
                color: Theme.tipText
                font.pixelSize: Theme.fontSm
                font.weight: Font.Medium
            }
            SequentialAnimation {
                id: badgeFade
                NumberAnimation { target: badge; property: "opacity"; to: 0.94; duration: Theme.fast }
                PauseAnimation { duration: 1100 }
                NumberAnimation { target: badge; property: "opacity"; to: 0; duration: 350 }
            }
        }

        // Where a link leads, while the pointer is over it.
        Rectangle {
            id: linkChip
            objectName: "link-chip"
            property string target
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            width: Math.min(linkText.implicitWidth + 20, parent.width - 24)
            height: 26
            radius: Theme.radius
            color: Theme.tip
            opacity: target !== "" ? 0.95 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            Text {
                id: linkText
                anchors.verticalCenter: parent.verticalCenter
                x: 10
                width: parent.width - 20
                textFormat: Text.PlainText
                text: linkChip.target
                color: Theme.tipText
                font.pixelSize: Theme.fontSm
                elide: Text.ElideMiddle
            }
        }

        // Scanned pages are read in the background. Say so while it happens.
        Rectangle {
            id: scanChip
            objectName: "scan-chip"
            readonly property TextIndex text: page.ready ? page.session.text : null
            readonly property bool shown: text !== null && text.scanned && !text.complete
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            width: scanRow.implicitWidth + 24
            height: 30
            radius: 15
            color: Theme.raised
            border.width: 1
            border.color: Theme.borderStrong
            opacity: shown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
            Row {
                id: scanRow
                anchors.centerIn: parent
                spacing: 8
                Spinner { anchors.verticalCenter: parent.verticalCenter; size: 14 }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: scanChip.text ? qsTr("Reading scanned text, page %1 of %2").arg(scanChip.text.indexedPages).arg(scanChip.text.pageCount) : ""
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                }
            }
        }

        // ---- States before the pages are there ----

        Column {
            anchors.centerIn: parent
            visible: page.session !== null && page.session.status === DocumentSession.Loading
            spacing: 12
            Spinner { anchors.horizontalCenter: parent.horizontalCenter; size: 24 }
            Text {
                textFormat: Text.PlainText
                text: page.session ? qsTr("Opening %1").arg(page.session.fileName) : ""
                color: Theme.textMuted
                font.pixelSize: Theme.fontMd
            }
        }

        EmptyState {
            anchors.centerIn: parent
            visible: page.session !== null && page.session.status === DocumentSession.Failed
            iconName: "file-x"
            title: qsTr("This file could not be opened")
            text: page.session ? page.session.errorText : ""
            actionText: qsTr("Close tab")
            onAction: App.closeTab(App.currentTab)
        }

        Card {
            objectName: "password-card"
            anchors.centerIn: parent
            visible: page.session !== null && page.session.status === DocumentSession.NeedsPassword
            width: 360
            height: passwordColumn.implicitHeight + 40
            onVisibleChanged: {
                if (visible)
                    passwordField.forceActiveFocus()
            }
            Column {
                id: passwordColumn
                anchors.centerIn: parent
                width: parent.width - 40
                spacing: 12
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "lock-key"
                    size: 30
                    color: Theme.accent
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: qsTr("This document is locked")
                    color: Theme.text
                    font.pixelSize: Theme.fontLg
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: page.session && page.session.errorText !== "" ? page.session.errorText : qsTr("Enter its password to read it.")
                    color: page.session && page.session.errorText !== "" ? Theme.danger : Theme.textMuted
                    font.pixelSize: Theme.fontSm
                    wrapMode: Text.Wrap
                }
                TextField {
                    id: passwordField
                    objectName: "password-field"
                    width: parent.width
                    echoMode: TextInput.Password
                    placeholderText: qsTr("Password")
                    onAccepted: page.session.unlock(text)
                }
                Button {
                    objectName: "password-unlock"
                    width: parent.width
                    kind: "primary"
                    text: qsTr("Unlock")
                    onClicked: page.session.unlock(passwordField.text)
                }
            }
        }

        // Leaving focus mode with the mouse: a button that shows at the top edge.
        Item {
            anchors.top: parent.top
            anchors.right: parent.right
            width: 80
            height: 60
            visible: page.chromeHidden
            HoverHandler { id: cornerHover }
            IconButton {
                objectName: "focus-exit"
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 12
                iconName: "corners-in"
                tip: qsTr("Leave focus mode")
                shortcut: "Esc"
                opacity: cornerHover.hovered ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Theme.normal } }
                onClicked: App.focusMode = false
                background: Rectangle {
                    radius: Theme.radius
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.borderStrong
                }
            }
        }

        AnnotationPopover {
            id: annotationPopover
            objectName: "annotation-popover"
            page: page
        }

        Menu {
            id: contextMenu
            objectName: "context-menu"
            MenuItem { iconName: "copy"; text: qsTr("Copy"); shortcut: "Ctrl+C"; enabled: view.hasSelection; onTriggered: page.copySelection() }
            MenuItem { iconName: "highlighter"; text: qsTr("Highlight"); shortcut: "Ctrl+H"; enabled: view.hasSelection; onTriggered: view.markSelection(page.markColor, PdfView.Highlight) }
            MenuItem { iconName: "text-underline"; text: qsTr("Underline"); enabled: view.hasSelection; onTriggered: view.markSelection(page.markColor, PdfView.Underline) }
            MenuItem { iconName: "cards"; text: qsTr("Make a flashcard"); shortcut: "Ctrl+E"; onTriggered: page.makeFlashcard() }
            MenuItem { iconName: "speaker-high"; text: qsTr("Read aloud from here"); onTriggered: page.speakFromSelection() }
            MenuItem { iconName: "magnifying-glass"; text: qsTr("Find this"); enabled: view.hasSelection; onTriggered: page.findSelection() }
            MenuSeparator {}
            MenuItem { iconName: "arrow-left"; text: qsTr("Back"); shortcut: "Alt+Left"; enabled: view.canGoBack; onTriggered: view.goBack() }
            MenuItem { iconName: "arrow-right"; text: qsTr("Forward"); shortcut: "Alt+Right"; enabled: view.canGoForward; onTriggered: view.goForward() }
            MenuSeparator {}
            MenuItem { iconName: "corners-out"; text: App.focusMode ? qsTr("Leave focus mode") : qsTr("Focus mode"); shortcut: "F11"; onTriggered: App.focusMode = !App.focusMode }
        }
    }

    FileDialog {
        id: compareDialog
        title: qsTr("Compare with")
        nameFilters: [qsTr("PDF files (*.pdf)")]
        onAccepted: App.openCompare(page.session.path, selectedFile)
    }

    Dialog {
        id: detailsDialog
        objectName: "details-dialog"
        title: page.session ? page.session.title : ""
        bodyWidth: 440

        component Detail: Item {
            property string label
            property string value
            width: parent.width
            height: Math.max(20, valueText.implicitHeight)
            visible: value !== ""
            Text {
                width: 110
                textFormat: Text.PlainText
                text: parent.label
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
            }
            Text {
                id: valueText
                x: 120
                width: parent.width - 120
                textFormat: Text.PlainText
                text: parent.value
                color: Theme.text
                font.pixelSize: Theme.fontSm
                wrapMode: Text.WrapAnywhere
            }
        }
        Detail { label: qsTr("File"); value: page.session ? page.session.path : "" }
        Detail { label: qsTr("Pages"); value: page.session ? String(page.session.pageCount) : "" }
        Detail { label: qsTr("Words"); value: page.ready && page.session.text ? Number(page.session.text.totalWords).toLocaleString(Qt.locale(), "f", 0) + (page.session.text.complete ? "" : "+") : "" }
        Detail { label: qsTr("Annotations"); value: page.session ? String(page.session.annotationCount) : "" }
        Detail { label: qsTr("Read this sitting"); value: App.formatDuration(tracker.seconds) }
        actions: [
            Button { objectName: "details-close"; text: qsTr("Close"); onClicked: detailsDialog.close() }
        ]
    }

    // ---- Shortcuts, live while this tab is in front ----

    component Key: Shortcut {
        enabled: page.active
    }
    Key { sequence: "Ctrl+F"; onActivated: findBar.show(view.hasSelection && view.selectedText.length < 80 ? view.selectedText : "") }
    Key { sequence: "F3"; onActivated: finder.next() }
    Key { sequence: "Shift+F3"; onActivated: finder.previous() }
    Key { sequence: "Ctrl+G"; onActivated: page.goToPagePrompt() }
    Key { sequences: ["Ctrl+=", "Ctrl++"]; onActivated: view.zoomIn() }
    Key { sequence: "Ctrl+-"; onActivated: view.zoomOut() }
    Key { sequence: "Ctrl+0"; onActivated: view.zoom = 1.0 }
    Key { sequence: "Ctrl+1"; onActivated: view.viewMode = ViewModes.Single }
    Key { sequence: "Ctrl+2"; onActivated: view.viewMode = ViewModes.Continuous }
    Key { sequence: "Ctrl+3"; onActivated: view.viewMode = ViewModes.Grid }
    Key { sequence: "Alt+Left"; onActivated: view.goBack() }
    Key { sequence: "Alt+Right"; onActivated: view.goForward() }
    Key { sequence: "Ctrl+B"; onActivated: page.sidebarOpen = !page.sidebarOpen }
    Key { sequence: "Ctrl+Z"; onActivated: page.session.undo() }
    Key { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; onActivated: page.session.redo() }
    Key { sequence: "Ctrl+C"; onActivated: page.copySelection() }
    Key { sequence: "Ctrl+H"; enabled: page.active && view.hasSelection; onActivated: view.markSelection(page.markColor, PdfView.Highlight) }
    Key { sequence: "Ctrl+E"; onActivated: page.makeFlashcard() }
    Key { sequence: "Ctrl+Shift+R"; onActivated: page.toggleSpeech() }
    Key { sequence: "Ctrl+S"; onActivated: { page.session.save(); App.toast(qsTr("Saved")) } }
    Key { sequence: "V"; onActivated: view.tool = PdfView.Select }
    Key { sequence: "G"; onActivated: view.tool = PdfView.Pan }
    Key { sequence: "H"; onActivated: view.tool = PdfView.Highlight }
    Key { sequence: "U"; onActivated: view.tool = PdfView.Underline }
    Key { sequence: "S"; onActivated: view.tool = PdfView.Strikeout }
    Key { sequence: "D"; onActivated: view.tool = PdfView.Ink }
    Key { sequence: "N"; onActivated: view.tool = PdfView.Note }
    Key { sequence: "E"; onActivated: view.tool = PdfView.Eraser }
    Key {
        sequence: "Escape"
        enabled: page.active && !App.focusMode && (findBar.open || view.tool !== PdfView.Select || view.hasSelection)
        onActivated: {
            if (findBar.open)
                findBar.hide()
            else if (view.hasSelection)
                view.clearSelection()
            else
                view.tool = PdfView.Select
        }
    }
}
