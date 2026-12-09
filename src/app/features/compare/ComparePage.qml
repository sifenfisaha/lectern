// SPDX-License-Identifier: GPL-3.0-or-later
// Two documents side by side. What the left one has and the right one lacks is marked on the
// left, what the right one gained on the right, and both scroll together by their shared text.
import QtQuick
import Lectern

Item {
    id: page
    objectName: "compare-page"

    /// The left document, usually the older one.
    required property DocumentSession session
    /// The right document, usually the newer one.
    required property DocumentSession second
    /// Set by the main window: true while this tab is in front.
    property bool active: false

    readonly property alias controller: comparison
    readonly property ComparePane leftPane: comparison.swapped ? paneB : paneA
    readonly property ComparePane rightPane: comparison.swapped ? paneA : paneB
    property bool listOpen: App.setting("compareListOpen", true)
    property real split: App.setting("compareSplit", 0.5)

    /// Marks multiply on light paper and lift dark paper, so each kind of paper has its own tints.
    readonly property bool darkPaper: Theme.pageAmount > 0.5 && Theme.pagePaper.hslLightness < Theme.pageInk.hslLightness
    readonly property color removedSwatch: onPaper(comparison.removedColor)
    readonly property color addedSwatch: onPaper(comparison.addedColor)
    /// The file whose scanned pages are being read, for the bar.
    readonly property string scanningFile: {
        for (const pane of [leftPane, rightPane]) {
            const text = pane.textIndex
            if (text !== null && text.scanned && !text.complete)
                return pane.session.fileName
        }
        return ""
    }

    onListOpenChanged: App.setSetting("compareListOpen", listOpen)
    onActiveChanged: {
        if (active)
            leftPane.view.forceActiveFocus()
    }

    /// The colour a tint takes on the page, as the page view blends it.
    function onPaper(tint) {
        const paper = Theme.pagePaper
        if (!darkPaper)
            return Qt.rgba(paper.r * tint.r, paper.g * tint.g, paper.b * tint.b, 1)
        const strength = 0.42
        return Qt.rgba(paper.r + strength * tint.r * (1 - paper.r), paper.g + strength * tint.g * (1 - paper.g),
                       paper.b + strength * tint.b * (1 - paper.b), 1)
    }

    function selectedView() {
        return paneA.view.hasSelection ? paneA.view : paneB.view.hasSelection ? paneB.view : null
    }

    function copySelection() {
        const view = selectedView()
        if (!view)
            return
        App.copyText(view.selectedText)
        App.toast(qsTr("Copied"))
    }

    CompareController {
        id: comparison
        first: page.session
        second: page.second
        firstView: paneA.view
        secondView: paneB.view
        // Light paper: soft tints, with a deeper one for the change in focus. Dark paper: the
        // view lifts the paper towards the tint, so the tints are stronger and the focus lighter.
        removedColor: page.darkPaper ? "#b02525" : "#ffc9c9"
        removedFocusColor: page.darkPaper ? "#ff6b6b" : "#ff8787"
        addedColor: page.darkPaper ? "#2b8a3e" : "#b2f2bb"
        addedFocusColor: page.darkPaper ? "#69db7c" : "#5fd16f"
    }

    CompareBar {
        id: bar
        objectName: "compare-bar"
        page: page
        width: parent.width
        z: 3
    }

    CompareChangeList {
        id: list
        objectName: "compare-list"
        controller: comparison
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom
        width: page.listOpen ? Math.min(300, Math.round(page.width * 0.3)) : 0
        visible: width > 0
        z: 2
        Behavior on width { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }

    Item {
        id: panes
        anchors.left: list.right
        anchors.right: parent.right
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom

        /// The width of the left side. The divider line takes one pixel after it.
        readonly property int leftWidth: Math.round((width - 1) * page.split)

        ComparePane {
            id: paneA
            session: page.session
            controller: comparison
            leftSide: !comparison.swapped
            markColor: leftSide ? page.removedSwatch : page.addedSwatch
            x: leftSide ? 0 : panes.leftWidth + 1
            width: leftSide ? panes.leftWidth : panes.width - panes.leftWidth - 1
            height: parent.height
            onContextMenuRequested: (view, position) => contextMenu.popupFor(view, position)
        }
        ComparePane {
            id: paneB
            session: page.second
            controller: comparison
            leftSide: comparison.swapped
            markColor: leftSide ? page.removedSwatch : page.addedSwatch
            x: leftSide ? 0 : panes.leftWidth + 1
            width: leftSide ? panes.leftWidth : panes.width - panes.leftWidth - 1
            height: parent.height
            onContextMenuRequested: (view, position) => contextMenu.popupFor(view, position)
        }

        // The line between the sides. Drag it to give one side more room; double-click to even them.
        Item {
            id: divider
            objectName: "compare-divider"
            x: panes.leftWidth - 2
            width: 9
            height: parent.height
            z: 2
            readonly property bool engaged: dividerHover.hovered || dividerDrag.active

            Rectangle {
                x: 2
                width: 1
                height: parent.height
                color: divider.engaged ? Theme.borderStrong : Theme.border
            }
            Rectangle {
                x: 1
                anchors.verticalCenter: parent.verticalCenter
                width: 3
                height: 40
                radius: 1.5
                color: dividerDrag.active ? Theme.accent : Theme.borderStrong
                opacity: divider.engaged ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            }
            HoverHandler {
                id: dividerHover
                cursorShape: Qt.SplitHCursor
            }
            DragHandler {
                id: dividerDrag
                property real startSplit: 0.5
                target: null
                yAxis.enabled: false
                cursorShape: Qt.SplitHCursor
                onActiveChanged: {
                    if (active)
                        startSplit = page.split
                    else
                        App.setSetting("compareSplit", page.split)
                }
                onTranslationChanged: {
                    if (active)
                        page.split = Math.max(0.2, Math.min(0.8, startSplit + translation.x / Math.max(1, panes.width - 1)))
                }
            }
            TapHandler {
                onDoubleTapped: {
                    page.split = 0.5
                    App.setSetting("compareSplit", 0.5)
                }
            }
        }

        Menu {
            id: contextMenu
            objectName: "compare-context-menu"
            property PdfView view: null

            function popupFor(view, position) {
                contextMenu.view = view
                const at = view.mapToItem(panes, position.x, position.y)
                x = Math.min(at.x, panes.width - width - 8)
                y = Math.min(at.y, panes.height - height - 8)
                open()
            }

            MenuItem { iconName: "copy"; text: qsTr("Copy"); shortcut: "Ctrl+C"; enabled: contextMenu.view !== null && contextMenu.view.hasSelection; onTriggered: page.copySelection() }
            MenuSeparator {}
            MenuItem { iconName: "caret-up"; text: qsTr("Previous change"); shortcut: "Shift+F7"; enabled: comparison.count > 0; onTriggered: comparison.previous() }
            MenuItem { iconName: "caret-down"; text: qsTr("Next change"); shortcut: "F7"; enabled: comparison.count > 0; onTriggered: comparison.next() }
        }
    }

    // One selection at a time, so Copy is never ambiguous.
    Connections {
        target: paneA.view
        function onSelectionChanged() {
            if (paneA.view.hasSelection)
                paneB.view.clearSelection()
        }
    }
    Connections {
        target: paneB.view
        function onSelectionChanged() {
            if (paneB.view.hasSelection)
                paneA.view.clearSelection()
        }
    }

    // ---- Shortcuts, live while this tab is in front ----

    component Key: Shortcut {
        enabled: page.active
    }
    Key { sequences: ["F7", "Alt+Down"]; onActivated: comparison.next() }
    Key { sequences: ["Shift+F7", "Alt+Up"]; onActivated: comparison.previous() }
    Key { sequence: "Ctrl+B"; onActivated: page.listOpen = !page.listOpen }
    Key { sequences: ["Ctrl+=", "Ctrl++"]; onActivated: page.leftPane.view.zoomIn() }
    Key { sequence: "Ctrl+-"; onActivated: page.leftPane.view.zoomOut() }
    Key { sequence: "Ctrl+0"; onActivated: page.leftPane.view.zoom = 1.0 }
    Key { sequence: "Ctrl+C"; onActivated: page.copySelection() }
    Key {
        sequence: "Escape"
        enabled: page.active && !App.focusMode && page.selectedView() !== null
        onActivated: page.selectedView().clearSelection()
    }
}
