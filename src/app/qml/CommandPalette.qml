// SPDX-License-Identifier: GPL-3.0-or-later
// Ctrl+K: every command, open tab and library document, found by typing a few letters.
import QtQuick
import QtQuick.Templates as T
import Lectern

Popover {
    id: palette

    signal chooseFilesRequested()

    property var entries: []
    property var shown: []

    parent: T.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round(parent.height * 0.14)
    width: Math.min(620, parent.width - 48)
    padding: 0
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    T.Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    /// What a view command acts on. Null on pages that are not documents.
    readonly property var view: App.activeView

    function command(title, icon, shortcut, run, group) {
        return { title: title, icon: icon, shortcut: shortcut, run: run, group: group ?? qsTr("Command"), subtitle: "" }
    }

    function build() {
        const list = []
        const view = palette.view
        list.push(command(qsTr("Open a PDF…"), "folder-open", "Ctrl+O", () => palette.chooseFilesRequested()))
        if (view) {
            list.push(command(qsTr("Find in document"), "magnifying-glass", "Ctrl+F", () => App.documentCommand("find")))
            list.push(command(qsTr("Read aloud"), "speaker-high", "Ctrl+Shift+R", () => App.documentCommand("speak")))
            list.push(command(qsTr("Single page view"), "file", "Ctrl+1", () => view.viewMode = ViewModes.Single))
            list.push(command(qsTr("Continuous view"), "rows", "Ctrl+2", () => view.viewMode = ViewModes.Continuous))
            list.push(command(qsTr("Grid view, four pages"), "grid-four", "Ctrl+3", () => view.viewMode = ViewModes.Grid))
            list.push(command(qsTr("Fit width"), "arrows-out-line-horizontal", "", () => view.zoomMode = ViewModes.FitWidth))
            list.push(command(qsTr("Fit page"), "frame-corners", "", () => view.zoomMode = ViewModes.FitPage))
            list.push(command(qsTr("Actual size"), "magnifying-glass", "Ctrl+0", () => view.zoom = 1.0))
            list.push(command(qsTr("Mind map of this document"), "tree-structure", "", () => App.openMindMap(App.activeSession)))
            list.push(command(qsTr("Compare with another PDF…"), "columns", "", () => App.documentCommand("compare")))
            list.push(command(qsTr("Go to page…"), "hash", "Ctrl+G", () => App.documentCommand("goto")))
        }
        list.push(command(qsTr("Focus mode"), "corners-out", "F11", () => App.focusMode = !App.focusMode))
        list.push(command(qsTr("Library"), "books", "", () => App.openPage("home")))
        list.push(command(qsTr("Reading stats"), "chart-bar", "", () => App.openPage("stats")))
        list.push(command(qsTr("Flashcards"), "cards", "", () => App.openPage("flashcards")))
        list.push(command(qsTr("Graph of your library"), "graph", "", () => App.openPage("graph")))
        list.push(command(qsTr("Plugins"), "puzzle-piece", "", () => App.openPage("plugins")))
        list.push(command(qsTr("Settings"), "gear-six", "Ctrl+,", () => App.openPage("settings")))
        list.push(command(qsTr("Theme: light"), "sun", "", () => App.theme = "light"))
        list.push(command(qsTr("Theme: dark"), "moon", "", () => App.theme = "dark"))
        list.push(command(qsTr("Theme: sepia"), "coffee", "", () => App.theme = "sepia"))
        list.push(command(qsTr("Theme: high contrast"), "circle-half", "", () => App.theme = "contrast"))
        list.push(command(qsTr("Theme: match the system"), "desktop", "", () => App.theme = "system"))
        for (const extra of App.extraCommands) {
            const id = extra.id
            list.push(command(extra.title, extra.icon ?? "puzzle-piece", extra.shortcut ?? "", () => App.runExtraCommand(id), extra.group ?? qsTr("Plugin")))
        }
        for (let i = 0; i < App.tabs.count; ++i) {
            const tab = App.tabs.get(i)
            const index = i
            const entry = command(tab.title, tab.iconName, "", () => App.currentTab = index, qsTr("Open tab"))
            list.push(entry)
        }
        for (const doc of App.library) {
            if (!doc.exists)
                continue
            const path = doc.path
            const entry = command(doc.title, "file-text", "", () => App.openFile(path), qsTr("Library"))
            entry.subtitle = App.fileName(path)
            list.push(entry)
        }
        return list
    }

    /// Scores how well the letters of `query` appear, in order, in `text`. -1 when they do not.
    function score(query, text) {
        if (query === "")
            return 0
        const haystack = text.toLowerCase()
        const direct = haystack.indexOf(query)
        if (direct >= 0)
            return 1000 - direct - (direct > 0 && haystack[direct - 1] !== " " ? 40 : 0)
        let from = 0
        let gaps = 0
        for (const letter of query) {
            const at = haystack.indexOf(letter, from)
            if (at < 0)
                return -1
            gaps += at - from
            from = at + 1
        }
        return 400 - gaps
    }

    function filter() {
        const query = field.text.trim().toLowerCase()
        const scored = []
        for (const entry of entries) {
            const value = Math.max(score(query, entry.title), entry.subtitle ? score(query, entry.subtitle) - 50 : -1)
            if (value >= 0)
                scored.push({ entry: entry, value: value })
        }
        if (query !== "")
            scored.sort((a, b) => b.value - a.value)
        shown = scored.slice(0, 60).map(item => item.entry)
        list.currentIndex = 0
    }

    function run(entry) {
        close()
        entry.run()
    }

    onAboutToShow: {
        entries = build()
        field.text = ""
        filter()
        field.forceActiveFocus()
    }

    contentItem: Column {
        Item {
            width: parent.width
            height: 48
            Icon {
                id: searchIcon
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                name: "magnifying-glass"
                size: 17
                color: Theme.textFaint
            }
            TextField {
                id: field
                objectName: "palette-field"
                anchors.left: searchIcon.right
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 16
                height: parent.height
                bare: true
                font.pixelSize: Theme.fontLg
                placeholderText: qsTr("Type a command, a tab or a document")
                onTextEdited: palette.filter()
                Keys.onDownPressed: list.currentIndex = Math.min(list.currentIndex + 1, list.count - 1)
                Keys.onUpPressed: list.currentIndex = Math.max(list.currentIndex - 1, 0)
                Keys.onReturnPressed: {
                    if (list.currentIndex >= 0 && list.currentIndex < palette.shown.length)
                        palette.run(palette.shown[list.currentIndex])
                }
            }
        }
        Divider { width: parent.width }
        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight + 8, 380)
            topMargin: 4
            bottomMargin: 4
            model: palette.shown
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            T.ScrollBar.vertical: ScrollBar {}

            delegate: T.ItemDelegate {
                id: row
                required property var modelData
                required property int index
                x: 4
                width: list.width - 8
                height: 36
                hoverEnabled: true
                highlighted: list.currentIndex === index
                onClicked: palette.run(modelData)
                onHoveredChanged: {
                    if (hovered)
                        list.currentIndex = index
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: row.highlighted ? (Theme.highContrast ? Theme.pressed : Theme.hover) : "transparent"
                }
                contentItem: Item {
                    Icon {
                        id: rowIcon
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: row.modelData.icon
                        size: 16
                        color: row.highlighted ? Theme.accent : Theme.textMuted
                    }
                    Text {
                        id: rowTitle
                        anchors.left: rowIcon.right
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - 220)
                        textFormat: Text.PlainText
                        text: row.modelData.title
                        color: Theme.text
                        font.pixelSize: Theme.fontMd
                        elide: Text.ElideRight
                    }
                    Text {
                        anchors.left: rowTitle.right
                        anchors.leftMargin: 10
                        anchors.right: rowHint.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: row.modelData.subtitle
                        color: Theme.textFaint
                        font.pixelSize: Theme.fontSm
                        elide: Text.ElideRight
                    }
                    Row {
                        id: rowHint
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: row.modelData.shortcut === ""
                            textFormat: Text.PlainText
                            text: row.modelData.group
                            color: Theme.textFaint
                            font.pixelSize: Theme.fontXs
                        }
                        Kbd {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: row.modelData.shortcut !== ""
                            text: row.modelData.shortcut
                        }
                    }
                }
            }
        }
        Item {
            width: parent.width
            height: 56
            visible: palette.shown.length === 0
            Text {
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: qsTr("Nothing matches “%1”").arg(field.text)
                color: Theme.textMuted
                font.pixelSize: Theme.fontMd
            }
        }
    }
}
