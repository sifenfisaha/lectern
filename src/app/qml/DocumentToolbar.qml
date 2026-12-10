// SPDX-License-Identifier: GPL-3.0-or-later
// The bar above a document: navigation, annotation tools, zoom, layout, and the less common
// actions behind a menu.
import QtQuick
import Lectern

Rectangle {
    id: toolbar

    /// The DocumentPage this bar belongs to.
    required property Item page
    readonly property PdfView view: page.view
    readonly property bool roomy: width > 1180
    readonly property bool cramped: width < 920

    implicitHeight: 44
    color: Theme.surface

    function focusPageField() {
        pageField.forceActiveFocus()
    }

    /// A row of the More menu that is there only while the toolbar lacks room for its button.
    component Overflow: MenuItem {
        property bool shown: true
        visible: shown
        height: shown ? implicitHeight : 0
    }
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
    component ToolButton: IconButton {
        property int tool
        checked: toolbar.view.tool === tool
        onClicked: toolbar.view.tool = checked ? PdfView.Select : tool
    }

    Divider {
        anchors.bottom: parent.bottom
        width: parent.width
    }

    Row {
        id: left
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        IconButton {
            objectName: "sidebar-toggle"
            iconName: "sidebar-simple"
            checked: toolbar.page.sidebarOpen
            tip: qsTr("Sidebar")
            shortcut: "Ctrl+B"
            onClicked: toolbar.page.sidebarOpen = !toolbar.page.sidebarOpen
        }
        Separator {}
        IconButton {
            objectName: "nav-back"
            iconName: "arrow-left"
            enabled: toolbar.view.canGoBack
            tip: qsTr("Back")
            shortcut: "Alt+Left"
            onClicked: toolbar.view.goBack()
        }
        IconButton {
            objectName: "nav-forward"
            iconName: "arrow-right"
            enabled: toolbar.view.canGoForward
            tip: qsTr("Forward")
            shortcut: "Alt+Right"
            onClicked: toolbar.view.goForward()
        }
        Item { width: 6; height: 1 }
        TextField {
            id: pageField
            objectName: "page-field"
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(44, 20 + String(toolbar.view.pageCount).length * 9)
            height: 28
            horizontalAlignment: TextInput.AlignHCenter
            validator: IntValidator { bottom: 1; top: Math.max(1, toolbar.view.pageCount) }
            inputMethodHints: Qt.ImhDigitsOnly
            text: toolbar.view.currentPage + 1
            onAccepted: {
                toolbar.view.goToPage(parseInt(text) - 1)
                toolbar.view.forceActiveFocus()
            }
            onActiveFocusChanged: {
                if (activeFocus)
                    selectAll()
                else
                    text = Qt.binding(() => toolbar.view.currentPage + 1)
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 6
            textFormat: Text.PlainText
            text: qsTr("of %1").arg(toolbar.view.pageCount)
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
        }
    }

    Row {
        id: tools
        anchors.verticalCenter: parent.verticalCenter
        x: Math.max(left.x + left.width + 12, Math.min(Math.round((parent.width - width) / 2), right.x - width - 12))
        spacing: 2

        ToolButton { objectName: "tool-select"; tool: PdfView.Select; iconName: "cursor-text"; tip: qsTr("Select text"); shortcut: "V"; onClicked: toolbar.view.tool = PdfView.Select }
        ToolButton { objectName: "tool-pan"; visible: toolbar.roomy; tool: PdfView.Pan; iconName: "hand"; tip: qsTr("Pan"); shortcut: "G" }
        Separator {}
        ToolButton { objectName: "tool-highlight"; tool: PdfView.Highlight; iconName: "highlighter"; tip: qsTr("Highlight"); shortcut: "H" }
        ToolButton { objectName: "tool-underline"; tool: PdfView.Underline; iconName: "text-underline"; tip: qsTr("Underline"); shortcut: "U" }
        ToolButton { objectName: "tool-strikeout"; visible: !toolbar.cramped; tool: PdfView.Strikeout; iconName: "text-strikethrough"; tip: qsTr("Strike through"); shortcut: "S" }
        ToolButton { objectName: "tool-ink"; tool: PdfView.Ink; iconName: "pen-nib"; tip: qsTr("Draw"); shortcut: "D" }
        ToolButton { objectName: "tool-note"; tool: PdfView.Note; iconName: "note-pencil"; tip: qsTr("Add a note"); shortcut: "N" }
        ToolButton { objectName: "tool-eraser"; tool: PdfView.Eraser; iconName: "eraser"; tip: qsTr("Erase annotations"); shortcut: "E" }
        Item { width: 4; height: 1 }
        ColorDot {
            id: colorButton
            objectName: "tool-color"
            anchors.verticalCenter: parent.verticalCenter
            color: toolbar.page.inkActive ? toolbar.page.penColor : toolbar.page.markColor
            tip: toolbar.page.inkActive ? qsTr("Pen colour and width") : qsTr("Highlight colour")
            onClicked: colorPopover.open()

            Popover {
                id: colorPopover
                x: Math.round((parent.width - width) / 2)
                y: parent.height + 8
                padding: 10
                contentItem: Column {
                    spacing: 10
                    Row {
                        spacing: 4
                        Repeater {
                            model: toolbar.page.inkActive ? Theme.inkColors : Theme.highlightColors
                            ColorDot {
                                required property string modelData
                                objectName: "color-" + modelData
                                color: modelData
                                checked: Qt.colorEqual(colorButton.color, modelData)
                                onClicked: {
                                    if (toolbar.page.inkActive)
                                        toolbar.page.penColor = modelData
                                    else
                                        toolbar.page.markColor = modelData
                                }
                            }
                        }
                    }
                    Row {
                        visible: toolbar.page.inkActive
                        spacing: 10
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: qsTr("Width")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSm
                        }
                        Slider {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 110
                            from: 0.5
                            to: 8
                            value: toolbar.page.penWidth
                            onMoved: toolbar.page.penWidth = value
                        }
                    }
                }
            }
        }
        Separator { visible: toolbar.roomy }
        IconButton {
            objectName: "undo"
            visible: toolbar.roomy
            iconName: "arrow-u-up-left"
            enabled: toolbar.page.session && toolbar.page.session.canUndo
            tip: qsTr("Undo")
            shortcut: "Ctrl+Z"
            onClicked: toolbar.page.session.undo()
        }
        IconButton {
            objectName: "redo"
            visible: toolbar.roomy
            iconName: "arrow-u-up-right"
            enabled: toolbar.page.session && toolbar.page.session.canRedo
            tip: qsTr("Redo")
            shortcut: "Ctrl+Shift+Z"
            onClicked: toolbar.page.session.redo()
        }
    }

    Row {
        id: right
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        IconButton {
            objectName: "zoom-out"
            iconName: "minus"
            tip: qsTr("Zoom out")
            shortcut: "Ctrl+−"
            onClicked: toolbar.view.zoomOut()
        }
        Button {
            id: zoomButton
            objectName: "zoom-label"
            kind: "ghost"
            width: 62
            leftPadding: 4
            rightPadding: 4
            text: Math.round(toolbar.view.zoom * 100) + "%"
            tip: qsTr("Zoom")
            onClicked: zoomMenu.open()

            Menu {
                id: zoomMenu
                y: parent.height + 4
                MenuItem { objectName: "zoom-fit-width"; text: qsTr("Fit width"); mark: toolbar.view.zoomMode === ViewModes.FitWidth; onTriggered: toolbar.view.zoomMode = ViewModes.FitWidth }
                MenuItem { objectName: "zoom-fit-page"; text: qsTr("Fit page"); mark: toolbar.view.zoomMode === ViewModes.FitPage; onTriggered: toolbar.view.zoomMode = ViewModes.FitPage }
                MenuSeparator {}
                Repeater {
                    model: [50, 75, 100, 125, 150, 200, 300, 400]
                    MenuItem {
                        required property int modelData
                        text: modelData + "%"
                        shortcut: modelData === 100 ? "Ctrl+0" : ""
                        onTriggered: toolbar.view.zoom = modelData / 100
                    }
                }
            }
        }
        IconButton {
            objectName: "zoom-in"
            iconName: "plus"
            tip: qsTr("Zoom in")
            shortcut: "Ctrl++"
            onClicked: toolbar.view.zoomIn()
        }
        Separator {}
        Segmented {
            objectName: "viewmode"
            visible: !toolbar.cramped
            anchors.verticalCenter: parent.verticalCenter
            value: toolbar.view.viewMode
            options: [
                { value: ViewModes.Single, icon: "file", tip: qsTr("One page at a time"), shortcut: "Ctrl+1" },
                { value: ViewModes.Continuous, icon: "rows", tip: qsTr("Continuous scroll"), shortcut: "Ctrl+2" },
                { value: ViewModes.Grid, icon: "grid-four", tip: qsTr("Four pages in a grid"), shortcut: "Ctrl+3" }
            ]
            onActivated: value => toolbar.view.viewMode = value
        }
        Separator { visible: !toolbar.cramped }
        IconButton {
            objectName: "find-button"
            iconName: "magnifying-glass"
            checked: toolbar.page.findOpen
            fillWhenChecked: false
            tip: qsTr("Find in document")
            shortcut: "Ctrl+F"
            onClicked: toolbar.page.toggleFind()
        }
        IconButton {
            objectName: "speak-button"
            iconName: "speaker-high"
            checked: toolbar.page.speaking
            tip: qsTr("Read aloud")
            shortcut: "Ctrl+Shift+R"
            onClicked: toolbar.page.toggleSpeech()
        }
        IconButton {
            objectName: "more-button"
            iconName: "dots-three"
            tip: qsTr("More")
            onClicked: moreMenu.open()

            Menu {
                id: moreMenu
                x: parent.width - width
                y: parent.height + 4
                MenuItem { objectName: "more-mindmap"; iconName: "tree-structure"; text: qsTr("Mind map"); onTriggered: App.openMindMap(toolbar.page.session) }
                MenuItem { objectName: "more-compare"; iconName: "columns"; text: qsTr("Compare with another PDF…"); onTriggered: toolbar.page.chooseComparison() }
                MenuItem { objectName: "more-flashcard"; iconName: "cards"; text: qsTr("New flashcard"); shortcut: "Ctrl+E"; onTriggered: toolbar.page.makeFlashcard() }
                MenuSeparator {}
                // What a narrow toolbar has no room for is offered here, so nothing is keyboard only.
                Overflow { objectName: "more-view-single"; shown: toolbar.cramped; mark: toolbar.view.viewMode === ViewModes.Single; text: qsTr("One page at a time"); shortcut: "Ctrl+1"; onTriggered: toolbar.view.viewMode = ViewModes.Single }
                Overflow { objectName: "more-view-continuous"; shown: toolbar.cramped; mark: toolbar.view.viewMode === ViewModes.Continuous; text: qsTr("Continuous scroll"); shortcut: "Ctrl+2"; onTriggered: toolbar.view.viewMode = ViewModes.Continuous }
                Overflow { objectName: "more-view-grid"; shown: toolbar.cramped; mark: toolbar.view.viewMode === ViewModes.Grid; text: qsTr("Four pages in a grid"); shortcut: "Ctrl+3"; onTriggered: toolbar.view.viewMode = ViewModes.Grid }
                MenuItem { iconName: "corners-out"; text: qsTr("Focus mode"); shortcut: "F11"; onTriggered: App.focusMode = true }
                MenuSeparator { visible: !toolbar.roomy; height: visible ? implicitHeight : 0 }
                Overflow { objectName: "more-tool-pan"; shown: !toolbar.roomy; iconName: "hand"; text: qsTr("Pan"); shortcut: "G"; onTriggered: toolbar.view.tool = PdfView.Pan }
                Overflow { objectName: "more-tool-strikeout"; shown: toolbar.cramped; iconName: "text-strikethrough"; text: qsTr("Strike through"); shortcut: "S"; onTriggered: toolbar.view.tool = PdfView.Strikeout }
                Overflow { objectName: "more-undo"; shown: !toolbar.roomy; iconName: "arrow-u-up-left"; text: qsTr("Undo"); shortcut: "Ctrl+Z"; enabled: toolbar.page.session && toolbar.page.session.canUndo; onTriggered: toolbar.page.session.undo() }
                Overflow { objectName: "more-redo"; shown: !toolbar.roomy; iconName: "arrow-u-up-right"; text: qsTr("Redo"); shortcut: "Ctrl+Shift+Z"; enabled: toolbar.page.session && toolbar.page.session.canRedo; onTriggered: toolbar.page.session.redo() }
                MenuSeparator {}
                MenuItem { iconName: "copy"; text: qsTr("Copy file path"); onTriggered: { App.copyText(toolbar.page.session.path); App.toast(qsTr("Path copied")) } }
                MenuItem { objectName: "more-details"; iconName: "info"; text: qsTr("Document details"); onTriggered: toolbar.page.showDetails() }
            }
        }
    }
}
