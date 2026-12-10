// SPDX-License-Identifier: GPL-3.0-or-later
// The Plugins tab: every plugin with its switch, the chosen one's commands, files and output,
// and a short guide to writing one.
import QtQuick
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: page

    /// The plugin shown on the right. Empty or gone shows the first one.
    property string chosenId
    property bool guideChosen: false
    // The list shows a focus ring only when the keyboard put focus there, as controls do.
    property bool keyboardFocus: false
    property bool clicking: false
    readonly property bool showingGuide: guideChosen || PluginManager.count === 0
    // get() and indexOf() are calls, so the binding reads revision to follow every change.
    readonly property var chosen: PluginManager.revision >= 0
        ? PluginManager.get(Math.max(0, PluginManager.indexOf(chosenId))) : ({})

    // What plugins may call and hear, as src/core/plugins/host.h declares it. The scenario
    // checks that every call and event named there is listed here.
    readonly property var calls: [
        { call: "lectern.document_path()", what: qsTr("The path of the document in front, or nil when none is open.") },
        { call: "lectern.document_title()", what: qsTr("Its title, or nil.") },
        { call: "lectern.page_count()", what: qsTr("How many pages it has. 0 without a document.") },
        { call: "lectern.current_page()", what: qsTr("The page in view, or nil.") },
        { call: "lectern.page_text(n)", what: qsTr("The text of page n.") },
        { call: "lectern.selection()", what: qsTr("The selected text, or nil.") },
        { call: "lectern.annotations()", what: qsTr("Highlights and notes, each a table of kind, page, text, quote and color.") },
        { call: "lectern.go_to_page(n)", what: qsTr("Shows page n.") },
        { call: "lectern.notify(text)", what: qsTr("Shows a short message at the bottom of the window.") },
        { call: "lectern.set_clipboard(text)", what: qsTr("Copies text.") },
        { call: "lectern.show_panel(title, text)", what: qsTr("Shows text in a panel at the side. Markdown works.") },
        { call: "lectern.save_text(name, text)", what: qsTr("Asks the reader where to save text, suggesting a file name.") },
        { call: "lectern.log(text)", what: qsTr("Adds a line to the plugin's output on this page. print does the same.") },
        { call: "lectern.storage.get(key)", what: qsTr("A string kept for your plugin between runs, or nil.") },
        { call: "lectern.storage.set(key, value)", what: qsTr("Keeps a string. A nil value forgets it.") }
    ]
    readonly property var events: [
        { call: "document_opened", what: qsTr("A document finished loading. The table holds path, title and page_count.") },
        { call: "document_closed", what: qsTr("A document was closed. The table holds path and title.") },
        { call: "page_changed", what: qsTr("The page in view changed. The table holds page.") },
        { call: "selection_changed", what: qsTr("The selection changed. The table holds text and page, both nil once it is cleared.") },
        { call: "annotation_added", what: qsTr("A highlight or note was added. The table holds annotation, shaped like an entry of lectern.annotations().") }
    ]

    /// How a status reads: its icon, colours, the note in the list, and the box on the right.
    function look(status) {
        switch (status) {
        case "off":
            return { icon: "puzzle-piece", color: Theme.textFaint, soft: Theme.sunken, note: "",
                     title: qsTr("This plugin is off"),
                     advice: qsTr("Its commands and the events it listens to do nothing until you turn it on.") }
        case "loadFailed":
            return { icon: "warning-circle", color: Theme.danger, soft: Qt.alpha(Theme.danger, 0.13), note: qsTr("Could not load"),
                     title: qsTr("This plugin could not load"),
                     advice: qsTr("Lectern could not start its plugin.lua. Fix the problem below, save, and reload.") }
        case "failed":
            return { icon: "warning-circle", color: Theme.danger, soft: Qt.alpha(Theme.danger, 0.13), note: qsTr("Stopped after an error"),
                     title: qsTr("This plugin stopped after an error"),
                     advice: qsTr("Lectern stopped it so the error cannot repeat. Its commands are gone until you reload.") }
        case "tooLong":
            return { icon: "hourglass-medium", color: Theme.warning, soft: Qt.alpha(Theme.warning, 0.16), note: qsTr("Stopped: ran too long"),
                     title: qsTr("Stopped because it ran too long"),
                     advice: qsTr("Lectern stops a plugin that keeps the window busy for more than half a second, so reading never freezes. Reload to start it again.") }
        case "tooMuchMemory":
            return { icon: "memory", color: Theme.warning, soft: Qt.alpha(Theme.warning, 0.16), note: qsTr("Stopped: used too much memory"),
                     title: qsTr("Stopped because it used too much memory"),
                     advice: qsTr("A plugin may use up to 64 MiB. Reload to start it again.") }
        }
        return { icon: "puzzle-piece", color: Theme.textMuted, soft: Theme.sunken, note: "", title: "", advice: "" }
    }

    function choose(pluginId) {
        chosenId = pluginId
        guideChosen = false
    }

    function chooseNext(step) {
        const row = Math.max(0, PluginManager.indexOf(chosen.pluginId ?? "")) + step
        if (row >= 0 && row < PluginManager.count)
            choose(PluginManager.get(row).pluginId)
    }

    function createStarter() {
        const id = PluginManager.createStarter()
        if (id !== "")
            choose(id)
    }

    // Lua coloured for reading: keywords in the accent, comments faint, strings muted.
    function highlight(source) {
        const escape = text => text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        const token = /(--.*$)|("(?:[^"\\]|\\.)*")|\b(local|function|return|end|if|then|else|elseif|not|and|or|for|in|do|while|nil|true|false)\b|\b(lectern(?:\.[a-z_]+)+)/gm
        let html = ""
        let from = 0
        for (let match = token.exec(source); match !== null; match = token.exec(source)) {
            html += escape(source.slice(from, match.index))
            const text = escape(match[0])
            if (match[1])
                html += `<span style="color:${Theme.textFaint}">${text}</span>`
            else if (match[2])
                html += `<span style="color:${Theme.textMuted}">${text}</span>`
            else if (match[3])
                html += `<span style="color:${Theme.accent}">${text}</span>`
            else
                html += `<b>${text}</b>`
            from = match.index + match[0].length
        }
        return "<pre>" + html + escape(source.slice(from)) + "</pre>"
    }

    objectName: "plugins-page"
    color: Theme.window

    onChosenIdChanged: details.contentY = 0
    onShowingGuideChanged: details.contentY = 0

    component Paragraph: Text {
        width: parent.width
        color: Theme.textMuted
        font.pixelSize: Theme.fontMd
        lineHeight: 1.3
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    component Mono: TextEdit {
        readOnly: true
        selectByMouse: true
        color: Theme.text
        selectionColor: Theme.accentSoft
        selectedTextColor: Theme.text
        font.family: "monospace"
        font.pixelSize: Theme.fontSm
        wrapMode: TextEdit.WrapAnywhere
        textFormat: TextEdit.PlainText
    }

    /// A list of names and what they do: calls, events.
    component Reference: Column {
        id: reference
        property var entries: []
        width: parent.width
        spacing: 10
        Repeater {
            model: reference.entries
            Item {
                id: entry
                required property var modelData
                readonly property bool wide: reference.width >= 560
                width: reference.width
                height: wide ? Math.max(callText.implicitHeight, whatText.implicitHeight)
                             : callText.implicitHeight + 2 + whatText.implicitHeight
                Text {
                    id: callText
                    width: entry.wide ? 248 : entry.width
                    text: entry.modelData.call
                    color: Theme.text
                    font.family: "monospace"
                    font.pixelSize: Theme.fontSm
                    wrapMode: Text.WrapAnywhere
                    textFormat: Text.PlainText
                }
                Text {
                    id: whatText
                    x: entry.wide ? 256 : 0
                    y: entry.wide ? 0 : callText.implicitHeight + 2
                    width: entry.width - x
                    text: entry.modelData.what
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                    lineHeight: 1.25
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
            }
        }
    }

    /// The box that says why a plugin is off or stopped.
    component StatusBox: Rectangle {
        id: box
        property var info: ({})
        readonly property var looks: page.look(info.status ?? "ok")
        readonly property bool problem: (info.error ?? "") !== ""
        width: parent.width
        height: boxColumn.implicitHeight + 32
        radius: Theme.radius
        color: looks.soft
        border.width: Theme.highContrast ? 1 : 0
        border.color: looks.color
        Icon {
            id: boxIcon
            x: 16
            y: 17
            name: box.looks.icon
            filled: box.problem
            size: 18
            color: box.looks.color
        }
        Column {
            id: boxColumn
            anchors.left: boxIcon.right
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 16
            y: 16
            spacing: 8
            Text {
                objectName: "plugin-status-title"
                width: parent.width
                textFormat: Text.PlainText
                text: box.looks.title
                color: Theme.text
                font.pixelSize: Theme.fontMd
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Paragraph {
                text: box.looks.advice
                font.pixelSize: Theme.fontSm
            }
            Rectangle {
                visible: box.problem
                width: parent.width
                height: errorText.implicitHeight + 20
                radius: Theme.radiusSm
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                Mono {
                    id: errorText
                    objectName: "plugin-error"
                    x: 10
                    y: 10
                    width: parent.width - 20
                    text: box.info.error ?? ""
                }
            }
            Row {
                visible: box.problem
                spacing: 8
                topPadding: 2
                Button {
                    objectName: "plugin-error-reload"
                    kind: "primary"
                    iconName: "arrow-clockwise"
                    text: qsTr("Reload plugins")
                    onClicked: PluginManager.reload()
                }
                Button {
                    iconName: "file-code"
                    text: qsTr("Open plugin.lua")
                    onClicked: App.openExternally(box.info.directory + "/plugin.lua")
                }
                Button {
                    kind: "ghost"
                    iconName: "copy"
                    text: qsTr("Copy error")
                    onClicked: {
                        App.copyText(box.info.error)
                        App.toast(qsTr("Copied the error"))
                    }
                }
            }
        }
    }

    Item {
        id: content
        x: Math.round((parent.width - width) / 2)
        y: 40
        width: Math.min(1180, parent.width - 64)
        height: parent.height - y - 32

        // ---- Header ----
        Item {
            id: header
            width: parent.width
            height: 44
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Plugins")
                    color: Theme.text
                    font.pixelSize: Theme.font2xl
                    font.letterSpacing: -0.4
                    font.weight: Font.DemiBold
                }
                Text {
                    objectName: "plugins-summary"
                    textFormat: Text.PlainText
                    text: {
                        const count = PluginManager.count
                        if (count === 0)
                            return qsTr("Lua scripts that add commands to Lectern")
                        const total = count === 1 ? qsTr("1 plugin") : qsTr("%1 plugins").arg(count)
                        const failed = PluginManager.failedCount
                        return failed === 0 ? total
                            : failed === 1 ? qsTr("%1, 1 needs attention").arg(total)
                            : qsTr("%1, %2 need attention").arg(total).arg(failed)
                    }
                    color: PluginManager.failedCount > 0 ? Theme.danger : Theme.textMuted
                    font.pixelSize: Theme.fontSm
                }
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Button {
                    objectName: "plugins-open-folder"
                    iconName: "folder-open"
                    text: qsTr("Open plugins folder")
                    tip: PluginManager.userFolder
                    onClicked: App.openExternally(PluginManager.userFolder)
                }
                Button {
                    objectName: "plugins-reload"
                    iconName: "arrow-clockwise"
                    text: qsTr("Reload")
                    tip: qsTr("Load every plugin again, with your latest changes")
                    onClicked: PluginManager.reload()
                }
            }
        }

        // ---- The list ----
        Card {
            id: listCard
            anchors.top: header.bottom
            anchors.topMargin: 24
            anchors.bottom: parent.bottom
            width: Math.round(Math.min(360, Math.max(280, content.width * 0.34)))

            ListView {
                id: list
                objectName: "plugins-list"
                WheelSteps {
                    view: list
                }
                anchors.top: parent.top
                anchors.bottom: footer.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 6
                anchors.bottomMargin: 0
                bottomMargin: 6
                spacing: 2
                clip: true
                visible: PluginManager.count > 0
                model: PluginManager
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true
                keyNavigationEnabled: false
                T.ScrollBar.vertical: ScrollBar {}

                onActiveFocusChanged: page.keyboardFocus = activeFocus && !page.clicking
                Keys.onUpPressed: {
                    page.keyboardFocus = true
                    page.chooseNext(-1)
                }
                Keys.onDownPressed: {
                    page.keyboardFocus = true
                    page.chooseNext(1)
                }
                Keys.onSpacePressed: {
                    page.keyboardFocus = true
                    if (!page.showingGuide && page.chosen.pluginId)
                        PluginManager.setEnabled(page.chosen.pluginId, !page.chosen.turnedOn)
                }

                // The reader's own plugins, then the ones that come with Lectern.
                section.property: "bundled"
                section.delegate: Item {
                    required property string section
                    width: list.width
                    height: 32
                    SectionLabel {
                        x: 10
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 6
                        text: parent.section === "true" ? qsTr("Comes with Lectern") : qsTr("Yours")
                    }
                }

                delegate: T.ItemDelegate {
                    id: row
                    required property int index
                    required property string pluginId
                    required property string name
                    required property string version
                    required property string author
                    required property string description
                    required property bool turnedOn
                    required property string status
                    readonly property var looks: page.look(status)
                    readonly property bool chosenRow: !page.showingGuide && page.chosen.pluginId === pluginId

                    objectName: "plugin-row"
                    width: list.width
                    height: 64
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        page.choose(pluginId)
                        page.clicking = true
                        list.forceActiveFocus()
                        page.clicking = false
                        page.keyboardFocus = false
                    }

                    background: Rectangle {
                        radius: Theme.radius
                        color: row.chosenRow ? Theme.selected : row.down ? Theme.pressed : row.hovered ? Theme.hover : "transparent"
                        Behavior on color { ColorAnimation { duration: Theme.fast } }
                        FocusRing { visible: row.chosenRow && list.activeFocus && page.keyboardFocus }
                    }
                    contentItem: Item {
                        Rectangle {
                            id: tile
                            x: 10
                            anchors.verticalCenter: parent.verticalCenter
                            width: 36
                            height: 36
                            radius: Theme.radius
                            color: row.looks.soft
                            Icon {
                                anchors.centerIn: parent
                                name: row.looks.icon
                                filled: row.looks.note !== ""
                                size: 18
                                color: row.looks.color
                            }
                        }
                        Column {
                            anchors.left: tile.right
                            anchors.leftMargin: 12
                            anchors.right: rowSwitch.left
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 3
                            Row {
                                width: parent.width
                                spacing: 6
                                Text {
                                    id: rowName
                                    width: Math.min(implicitWidth, parent.width - 48)
                                    text: row.name
                                    color: row.turnedOn ? Theme.text : Theme.textMuted
                                    font.pixelSize: Theme.fontMd
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                }
                                Text {
                                    id: rowMeta
                                    anchors.baseline: rowName.baseline
                                    width: Math.max(0, Math.min(implicitWidth, parent.width - rowName.width - 6))
                                    text: [row.version, row.author].filter(part => part !== "").join(" · ")
                                    color: Theme.textFaint
                                    font.pixelSize: Theme.fontXs
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                }
                            }
                            Text {
                                width: parent.width
                                text: row.looks.note !== "" ? row.looks.note
                                    : row.description !== "" ? row.description : qsTr("No description")
                                color: row.looks.note !== "" ? row.looks.color : Theme.textMuted
                                font.pixelSize: Theme.fontSm
                                font.weight: row.looks.note !== "" ? Font.Medium : Font.Normal
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                        }
                        Switch {
                            id: rowSwitch
                            objectName: "plugin-switch-" + row.pluginId
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            focusPolicy: Qt.NoFocus
                            checked: row.turnedOn
                            onToggled: PluginManager.setEnabled(row.pluginId, checked)
                        }
                    }
                }
            }

            EmptyState {
                anchors.centerIn: list
                width: parent.width - 48
                visible: PluginManager.count === 0
                iconName: "puzzle-piece"
                title: qsTr("No plugins yet")
                text: qsTr("Plugins are small Lua scripts that add commands to Lectern. The guide beside this list shows how to write one, starting from a working example.")
            }

            Item {
                id: footer
                anchors.bottom: parent.bottom
                width: parent.width
                height: 56
                Divider { width: parent.width }
                ListRow {
                    objectName: "plugins-guide-row"
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: 1
                    width: parent.width - 12
                    height: 42
                    iconName: "code"
                    iconColor: selected ? Theme.selectedText : Theme.textMuted
                    title: qsTr("Write your own")
                    subtitle: ""
                    trailing: "plugin.lua"
                    selected: page.showingGuide
                    onClicked: page.guideChosen = true
                }
            }
        }

        // ---- The chosen plugin, or the guide ----
        Card {
            id: detailsCard
            objectName: "plugin-details"
            anchors.left: listCard.right
            anchors.leftMargin: 16
            anchors.right: parent.right
            anchors.top: listCard.top
            anchors.bottom: parent.bottom

            Scroller {
                id: details
                anchors.fill: parent
                anchors.margins: 1
                contentHeight: (page.showingGuide ? guide.height : pluginPane.height) + 56

                // A plugin.
                Column {
                    id: pluginPane
                    readonly property var info: page.chosen
                    readonly property var looks: page.look(info.status ?? "ok")
                    x: 28
                    y: 28
                    width: details.width - 56
                    spacing: 24
                    visible: !page.showingGuide && info.pluginId !== undefined

                    Item {
                        width: parent.width
                        height: 48
                        Rectangle {
                            id: bigTile
                            width: 48
                            height: 48
                            radius: Theme.radiusLg
                            color: pluginPane.looks.soft
                            Icon {
                                anchors.centerIn: parent
                                name: pluginPane.looks.icon
                                filled: pluginPane.looks.note !== ""
                                size: 24
                                color: pluginPane.looks.color
                            }
                        }
                        Column {
                            anchors.left: bigTile.right
                            anchors.leftMargin: 16
                            anchors.right: detailsSwitch.left
                            anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            Text {
                                objectName: "plugin-name"
                                width: parent.width
                                text: pluginPane.info.name ?? ""
                                color: Theme.text
                                font.pixelSize: Theme.fontXl
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            Text {
                                width: parent.width
                                text: {
                                    const parts = []
                                    if (pluginPane.info.version)
                                        parts.push(qsTr("Version %1").arg(pluginPane.info.version))
                                    if (pluginPane.info.author)
                                        parts.push(qsTr("by %1").arg(pluginPane.info.author))
                                    parts.push(pluginPane.info.bundled ? qsTr("Comes with Lectern") : qsTr("Yours"))
                                    return parts.join("  ·  ")
                                }
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSm
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                        }
                        Row {
                            id: detailsSwitch
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 10
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: pluginPane.info.turnedOn ? qsTr("On") : qsTr("Off")
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSm
                            }
                            Switch {
                                objectName: "plugin-details-switch"
                                anchors.verticalCenter: parent.verticalCenter
                                checked: pluginPane.info.turnedOn ?? false
                                onToggled: PluginManager.setEnabled(pluginPane.info.pluginId, checked)
                            }
                        }
                    }

                    Paragraph {
                        visible: text !== ""
                        text: pluginPane.info.description ?? ""
                        color: Theme.text
                    }

                    StatusBox {
                        visible: pluginPane.info.status !== "ok"
                        info: pluginPane.info
                    }

                    // Commands.
                    Column {
                        width: parent.width
                        spacing: 10
                        visible: pluginPane.info.status === "ok"
                        SectionLabel { text: qsTr("Commands") }
                        Paragraph {
                            visible: (pluginPane.info.commands ?? []).length === 0
                            text: qsTr("This plugin has no commands. It works on its own as you read.")
                        }
                        Rectangle {
                            visible: (pluginPane.info.commands ?? []).length > 0
                            width: parent.width
                            height: commandColumn.implicitHeight
                            radius: Theme.radius
                            color: "transparent"
                            border.width: 1
                            border.color: Theme.border
                            Column {
                                id: commandColumn
                                width: parent.width
                                // Counted rather than listed, so a change elsewhere in the
                                // plugin updates the rows in place instead of rebuilding them.
                                Repeater {
                                    model: (pluginPane.info.commands ?? []).length
                                    Item {
                                        id: commandRow
                                        required property int index
                                        readonly property var modelData: (pluginPane.info.commands ?? [])[index] ?? ({ id: "", title: "", shortcut: "", shortcutNote: "" })
                                        width: commandColumn.width
                                        height: 56
                                        Divider {
                                            visible: commandRow.index > 0
                                            x: 14
                                            width: parent.width - 28
                                        }
                                        Column {
                                            anchors.left: parent.left
                                            anchors.leftMargin: 16
                                            anchors.right: runButton.left
                                            anchors.rightMargin: 12
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: commandRow.modelData.title
                                                color: Theme.text
                                                font.pixelSize: Theme.fontMd
                                                elide: Text.ElideRight
                                                textFormat: Text.PlainText
                                            }
                                            Row {
                                                spacing: 6
                                                height: 20
                                                visible: commandRow.modelData.shortcut !== "" || commandRow.modelData.shortcutNote !== ""
                                                Kbd {
                                                    visible: commandRow.modelData.shortcut !== ""
                                                    text: commandRow.modelData.shortcut
                                                }
                                                Icon {
                                                    visible: commandRow.modelData.shortcutNote !== ""
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    name: "warning"
                                                    size: 13
                                                    color: Theme.warning
                                                }
                                                Text {
                                                    visible: commandRow.modelData.shortcutNote !== ""
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: qsTr("No shortcut: %1").arg(commandRow.modelData.shortcutNote)
                                                    color: Theme.textMuted
                                                    font.pixelSize: Theme.fontSm
                                                    textFormat: Text.PlainText
                                                }
                                            }
                                        }
                                        Button {
                                            id: runButton
                                            objectName: "plugin-run-" + commandRow.modelData.id
                                            anchors.right: parent.right
                                            anchors.rightMargin: 12
                                            anchors.verticalCenter: parent.verticalCenter
                                            iconName: "play"
                                            text: qsTr("Run")
                                            // Later, because a plugin that stops takes this button away.
                                            onClicked: Qt.callLater(PluginManager.run, commandRow.modelData.id)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Where it lives.
                    Column {
                        width: parent.width
                        spacing: 10
                        SectionLabel { text: qsTr("Location") }
                        Mono {
                            objectName: "plugin-directory"
                            width: parent.width
                            text: pluginPane.info.directory ?? ""
                            color: Theme.textMuted
                        }
                        Paragraph {
                            font.pixelSize: Theme.fontSm
                            text: pluginPane.info.bundled
                                ? qsTr("Comes with Lectern. To change it, copy its folder into your plugins folder and reload: your copy is used instead.")
                                : qsTr("In your plugins folder. Edit plugin.lua, save, and reload to see the change.")
                        }
                        Row {
                            spacing: 8
                            Button {
                                objectName: "plugin-open-file"
                                iconName: "file-code"
                                text: qsTr("Open plugin.lua")
                                onClicked: App.openExternally(pluginPane.info.directory + "/plugin.lua")
                            }
                            Button {
                                objectName: "plugin-open-folder"
                                kind: "ghost"
                                iconName: "folder-open"
                                text: qsTr("Show folder")
                                onClicked: App.openExternally(pluginPane.info.directory)
                            }
                        }
                    }

                    // What it said.
                    Column {
                        width: parent.width
                        spacing: 10
                        Item {
                            width: parent.width
                            height: 24
                            SectionLabel {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Output")
                            }
                            IconButton {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                width: 26
                                height: 26
                                iconSize: 15
                                visible: logView.count > 0
                                iconName: "copy"
                                tip: qsTr("Copy the output")
                                onClicked: {
                                    App.copyText((pluginPane.info.log ?? []).map(line => line.time + "  " + line.message).join("\n"))
                                    App.toast(qsTr("Copied the output"))
                                }
                            }
                        }
                        Rectangle {
                            width: parent.width
                            height: logView.count > 0 ? Math.min(logView.contentHeight + 20, 280) : emptyLog.implicitHeight + 28
                            radius: Theme.radius
                            color: Theme.sunken
                            border.width: Theme.highContrast ? 1 : 0
                            border.color: Theme.border
                            Paragraph {
                                id: emptyLog
                                x: 14
                                y: 14
                                width: parent.width - 28
                                visible: logView.count === 0
                                font.pixelSize: Theme.fontSm
                                text: qsTr("Nothing yet. What the plugin writes with lectern.log or print shows here, with its errors.")
                            }
                            ListView {
                                id: logView
                                objectName: "plugin-log"
                                WheelSteps {
                                    view: logView
                                }
                                anchors.fill: parent
                                anchors.margins: 10
                                clip: true
                                model: (pluginPane.info.log ?? []).length
                                boundsBehavior: Flickable.StopAtBounds
                                T.ScrollBar.vertical: ScrollBar {}
                                // The newest line is the one that matters.
                                onCountChanged: Qt.callLater(positionViewAtEnd)
                                delegate: Item {
                                    id: logLine
                                    required property int index
                                    readonly property var modelData: (pluginPane.info.log ?? [])[index] ?? ({ time: "", message: "" })
                                    width: logView.width - 8
                                    height: logMessage.implicitHeight + 4
                                    Text {
                                        id: logTime
                                        x: 4
                                        y: 2
                                        textFormat: Text.PlainText
                                        text: logLine.modelData.time
                                        color: Theme.textFaint
                                        font.family: "monospace"
                                        font.pixelSize: Theme.fontXs
                                    }
                                    Mono {
                                        id: logMessage
                                        anchors.left: logTime.right
                                        anchors.leftMargin: 12
                                        anchors.right: parent.right
                                        y: 1
                                        text: logLine.modelData.message
                                    }
                                }
                            }
                        }
                    }
                }

                // The guide.
                Column {
                    id: guide
                    objectName: "plugins-guide"
                    readonly property var calls: page.calls
                    readonly property var events: page.events
                    x: 28
                    y: 28
                    width: details.width - 56
                    spacing: 18
                    visible: page.showingGuide

                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: qsTr("Write your own plugin")
                        color: Theme.text
                        font.pixelSize: Theme.fontXl
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                    Paragraph {
                        color: Theme.text
                        text: qsTr("A plugin is a folder with a file named plugin.lua: a Lua script that returns a table. Lectern loads every plugin in your plugins folder when it starts and each time you reload.")
                    }
                    Row {
                        spacing: 8
                        Button {
                            objectName: "plugins-create-starter"
                            kind: "primary"
                            iconName: "file-plus"
                            text: qsTr("Create a starter plugin")
                            onClicked: page.createStarter()
                        }
                        Button {
                            iconName: "folder-open"
                            text: qsTr("Open plugins folder")
                            onClicked: App.openExternally(PluginManager.userFolder)
                        }
                    }
                    Paragraph {
                        font.pixelSize: Theme.fontSm
                        text: qsTr("The starter plugin is the one below. Lectern writes it to a new folder in your plugins folder, where you can change it.")
                    }

                    Rectangle {
                        width: parent.width
                        height: code.implicitHeight + 28
                        radius: Theme.radius
                        color: Theme.sunken
                        border.width: 1
                        border.color: Theme.border
                        clip: true
                        TextEdit {
                            id: code
                            x: 16
                            y: 14
                            width: parent.width - 64
                            text: page.highlight(PluginManager.starterSource)
                            textFormat: TextEdit.RichText
                            readOnly: true
                            selectByMouse: true
                            color: Theme.text
                            selectionColor: Theme.accentSoft
                            selectedTextColor: Theme.text
                            font.family: "monospace"
                            font.pixelSize: Theme.fontSm
                        }
                        IconButton {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 6
                            iconName: "copy"
                            tip: qsTr("Copy")
                            onClicked: {
                                App.copyText(PluginManager.starterSource)
                                App.toast(qsTr("Copied"))
                            }
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 12
                        topPadding: 10
                        SectionLabel { text: qsTr("What a plugin can call") }
                        Reference { entries: page.calls }
                    }
                    Column {
                        width: parent.width
                        spacing: 12
                        topPadding: 10
                        SectionLabel { text: qsTr("Events") }
                        Paragraph {
                            font.pixelSize: Theme.fontSm
                            text: qsTr("Put a function under an event's name in the on table. It gets a table with the details. Page numbers start at 1.")
                        }
                        Reference { entries: page.events }
                    }
                    Column {
                        width: parent.width
                        spacing: 12
                        topPadding: 10
                        SectionLabel { text: qsTr("Commands") }
                        Paragraph {
                            font.pixelSize: Theme.fontSm
                            text: qsTr("Each command needs an id and a run function. Its title names it in the command palette (Ctrl+K). A shortcut such as Ctrl+Alt+M runs it from anywhere. It needs Ctrl or Alt, and cannot be one of Lectern's own keys.")
                        }
                    }
                    Column {
                        width: parent.width
                        spacing: 12
                        topPadding: 10
                        SectionLabel { text: qsTr("Safety") }
                        Paragraph {
                            font.pixelSize: Theme.fontSm
                            text: qsTr("Plugins cannot open files, start programs or reach the network, except through lectern. A plugin that keeps the window busy for half a second, or uses more than 64 MiB, is stopped until you reload. One slow string pattern on a long text cannot be cut short, so keep patterns simple.")
                        }
                    }
                }
            }
        }
    }
}
