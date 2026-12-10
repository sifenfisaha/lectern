// SPDX-License-Identifier: GPL-3.0-or-later
// Plugins: the bundled ones load and run from the palette, a shortcut and the page; switching one
// off removes its commands; plugins read highlights, hear events, show a panel and save a file;
// a broken plugin and a runaway one say what happened.
import QtQuick
import Lectern

QtObject {
    id: scenario

    property var view: null
    property string pdf
    property string bundled
    property string words
    property int wordToasts: 0
    property double slowStarted: 0
    property double slowTook: 0
    property int port: 0
    property var asker: null
    readonly property string root: Driver.fixture("").replace(/tests\/fixtures\/$/, "")
    readonly property string userFolder: PluginManager.userFolder
    readonly property string saveFolder: Driver.outputPath("saved")

    function commandIds() {
        return App.extraCommands.map(command => command.id)
    }
    function toasts(fragment) {
        return Driver.findAll("toast").filter(toast => toast.message.includes(fragment)).length
    }
    function row(pluginId) {
        return Driver.findAll("plugin-row").find(item => item.pluginId === pluginId) ?? null
    }
    function plugin(pluginId) {
        return PluginManager.get(PluginManager.indexOf(pluginId))
    }
    function logOf(pluginId) {
        return (plugin(pluginId).log ?? []).map(line => line.message).join("\n")
    }
    function writePlugin(pluginId, source) {
        Driver.run("mkdir", ["-p", userFolder + "/" + pluginId])
        Driver.check(App.writeTextFile(userFolder + "/" + pluginId + "/plugin.lua", source), "wrote the plugin " + pluginId)
    }
    function matches(pattern, source) {
        const found = []
        for (let match = pattern.exec(source); match !== null; match = pattern.exec(source))
            found.push(match)
        return found
    }
    function text(objectName) {
        const item = Driver.find(objectName)
        return item ? item.text : ""
    }
    /// Pure red pixels on the panel: a picture drawn from red.svg.
    function panelRed() {
        const panel = Driver.find("plugin-panel")
        const at = panel.mapToItem(null, 0, 0)
        return Driver.countColor(Math.round(at.x), Math.round(at.y), Math.round(panel.width), Math.round(panel.height), "#ff0000", 60)
    }
    /// Clicks the words the panel's text starts with.
    function clickPanelStart() {
        const body = Driver.find("plugin-panel-text")
        const spot = body.positionToRectangle(3)
        const at = body.mapToItem(null, spot.x + 1, spot.y + spot.height / 2)
        Driver.click(at.x, at.y)
    }

    property var steps: [
        // ---- No plugins at all ----
        () => {
            bundled = PluginManager.bundledFolder
            PluginManager.bundledFolder = Driver.outputPath("no-plugins")
            PluginManager.reload()
            App.openPage("plugins")
        },
        () => () => Driver.find("plugins-page") !== null,
        () => 500,
        () => {
            Driver.check(PluginManager.count === 0, "no plugin loads from empty folders, got " + PluginManager.count)
            Driver.check(Driver.find("plugins-guide") !== null, "with no plugins the page shows the guide")
            Driver.check(Driver.find("plugins-create-starter") !== null, "and offers a starter plugin")
            Driver.shot("plugins-0-empty")
        },

        // ---- The bundled plugins, and one that listens to every event ----
        () => {
            writePlugin("listener", `return {
  name = "Listener", version = "1.0", author = "Scenario", description = "Logs every event it hears.",
  on = {
    document_opened = function(e) lectern.log("document_opened " .. e.title .. " " .. e.page_count) end,
    document_closed = function(e) lectern.log("document_closed " .. e.title) end,
    page_changed = function(e) lectern.log("page_changed " .. e.page) end,
    selection_changed = function(e) lectern.log("selection_changed " .. tostring(e.page)) end,
    annotation_added = function(e) lectern.log("annotation_added " .. e.annotation.kind .. " " .. e.annotation.page) end,
  },
}`)
            PluginManager.bundledFolder = bundled
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.count === 4,
        () => 300,
        () => {
            for (const id of ["word-count", "export-highlights", "reading-time"]) {
                Driver.check(row(id) !== null, "the list shows the bundled plugin " + id)
                Driver.check(plugin(id).bundled === true && plugin(id).status === "ok", id + " is bundled and healthy")
            }
            Driver.check(plugin("listener").bundled === false, "the listener counts as the reader's own")
            Driver.check(commandIds().includes("plugin:word-count.count"), "word count's command is in the palette")
            Driver.check(toasts("Reloaded 4 plugins") === 1, "reloading says how many plugins loaded")
            Driver.shot("plugins-1-list")
        },

        // ---- Open a document and count its words from the palette ----
        () => {
            pdf = Driver.copyOfFixture("twocol.pdf")
            App.openFile(pdf)
        },
        () => () => {
            view = Driver.find("pdf-view")
            return view && view.pageCount > 0
        },
        () => 800,
        () => { Driver.key("Ctrl+K") },
        () => 300,
        () => { Driver.type("count words") },
        () => 300,
        () => { Driver.shot("plugins-2-palette") },
        () => { Driver.key("Return") },
        () => () => toasts("Page 1:") > 0,
        () => {
            wordToasts = toasts("Page 1:")
            const toast = Driver.findAll("toast").find(item => item.message.includes("Page 1:"))
            Driver.check(/Page 1: \d+ words/.test(toast.message) && !/Page 1: 0 words/.test(toast.message),
                         "word count reports the words on the page: " + toast.message)
            Driver.check(logOf("listener").includes("document_opened"), "plugins hear that a document opened")
        },
        // The same command through its shortcut.
        () => { Driver.key("Ctrl+Alt+W") },
        () => 500,
        () => { Driver.check(toasts("Page 1:") > wordToasts, "Ctrl+Alt+W runs word count") },

        // ---- A highlight, read back by export highlights ----
        () => {
            view.selectAll()
            words = view.selectedText
        },
        () => 400,
        () => { view.markSelection(Theme.highlightColors[0], PdfView.Highlight) },
        () => 500,
        () => {
            const log = logOf("listener")
            Driver.check(log.includes("selection_changed 1"), "plugins hear the selection, on page 1")
            Driver.check(log.includes("annotation_added highlight 1"), "plugins hear the new highlight, on page 1")
            App.copyText("")
            App.openPage("plugins")
        },
        () => 300,
        () => { Driver.clickItem(row("export-highlights")) },
        () => 200,
        () => {
            Driver.check(text("plugin-name") === "Export highlights", "clicking a plugin shows its details")
            Driver.clickName("plugin-run-export-highlights.copy")
        },
        () => () => App.clipboardText() !== "",
        () => {
            const copied = App.clipboardText()
            const sample = words.split(/\s+/).filter(word => word.length > 3).slice(0, 6)
            Driver.check(copied.startsWith("# Highlights from"), "the clipboard holds Markdown highlights")
            Driver.check(sample.length > 0 && sample.every(word => copied.includes(word)),
                         "the clipboard holds the highlighted words: " + sample.join(" "))
            Driver.check(toasts("Copied 1 highlights") === 1, "the plugin's message shows from the Plugins page")
        },
        // Saving goes to a folder the scenario names, not a dialog.
        () => {
            Driver.run("mkdir", ["-p", saveFolder])
            PluginManager.saveFolder = saveFolder
            Driver.clickName("plugin-run-export-highlights.save")
        },
        () => () => Driver.run("ls", [saveFolder]).includes("highlights.md"),
        () => {
            const name = Driver.run("ls", [saveFolder]).trim().split("\n")[0]
            Driver.check(Driver.readFile(saveFolder + "/" + name).startsWith("# Highlights from"), "save_text wrote " + name)
            Driver.check(toasts("Saved") === 1, "saving says so")
        },

        // ---- Switching a plugin off takes its commands away ----
        () => { Driver.clickName("plugin-switch-word-count") },
        () => 300,
        () => {
            Driver.check(!commandIds().includes("plugin:word-count.count"), "a plugin switched off leaves the palette")
            Driver.check(!PluginManager.shortcuts.some(shortcut => shortcut.command === "word-count.count"),
                         "and its shortcut is released")
            Driver.check(plugin("word-count").status === "off", "the list shows it as off")
            Driver.check(commandIds().includes("plugin:export-highlights.copy"), "other plugins keep their commands")
            Driver.clickItem(row("word-count"))
        },
        () => 300,
        () => {
            Driver.check(text("plugin-status-title") === "This plugin is off", "its details say it is off")
            Driver.shot("plugins-3-off")
            Driver.clickName("plugin-details-switch")
        },
        () => 300,
        () => { Driver.check(commandIds().includes("plugin:word-count.count"), "switched back on, its command returns") },

        // ---- A panel, and a shortcut Lectern keeps for itself ----
        () => {
            writePlugin("summary", `return {
  name = "Summary", version = "0.3", author = "Scenario", description = "Shows a short summary in a panel.",
  commands = {
    { id = "show", title = "Show the summary", shortcut = "Ctrl+K", run = function()
        lectern.show_panel("Summary of " .. lectern.document_title(),
          "## In short\\n\\nThis page has **" .. lectern.page_count() .. "** page.\\n\\n- First point\\n- Second point")
      end },
  },
}`)
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("summary") >= 0,
        () => 300,
        () => { Driver.clickItem(row("summary")) },
        () => 300,
        () => {
            const commands = plugin("summary").commands
            Driver.check(commands.length === 1 && commands[0].shortcut === "" && commands[0].shortcutNote.includes("taken by Lectern"),
                         "a plugin cannot take Ctrl+K: " + JSON.stringify(commands))
            Driver.check(!PluginManager.shortcuts.some(shortcut => shortcut.sequence === "Ctrl+K"), "Ctrl+K stays the palette's")
            Driver.clickName("plugin-run-summary.show")
        },
        () => 400,
        () => {
            const panel = Driver.find("plugin-panel")
            Driver.check(panel !== null, "show_panel opens the panel")
            Driver.check(text("plugin-panel-text").includes("First point"), "the panel shows the plugin's text")
            Driver.shot("plugins-4-panel")
            Driver.clickName("plugin-panel-close")
        },
        () => 400,
        () => { Driver.check(Driver.find("plugin-panel") === null, "the panel closes") },

        // ---- A plugin that cannot load ----
        () => {
            writePlugin("broken", `return {
  name = "Broken", version = "0.1",
  commands = { { id = "go", title = "Go" } },
}`)
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("broken") >= 0,
        () => 300,
        () => {
            Driver.check(plugin("broken").status === "loadFailed", "the broken plugin is marked as failed to load")
            Driver.check(toasts("1 plugin has a problem") === 1, "reloading says a plugin has a problem")
            Driver.check(text("plugins-summary").includes("1 needs attention"), "the header counts it")
            Driver.clickItem(row("broken"))
        },
        () => 300,
        () => {
            Driver.check(text("plugin-status-title") === "This plugin could not load", "its details say it could not load")
            Driver.check(text("plugin-error").includes("command 'go' has no run function"),
                         "the error is readable in full: " + text("plugin-error"))
            Driver.check(logOf("broken").includes("has no run function"), "the error is in its output too")
            Driver.shot("plugins-5-broken")
        },
        () => { App.theme = "dark" },
        () => 600,
        () => { Driver.shot("plugins-6-broken-dark") },

        // ---- A plugin that runs too long ----
        () => {
            writePlugin("spinner", `return {
  name = "Spinner", version = "1.0", author = "Scenario", description = "Loops forever when asked to.",
  commands = { { id = "spin", title = "Spin forever", run = function() while true do end end } },
}`)
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("spinner") >= 0,
        () => 300,
        () => { Driver.clickItem(row("spinner")) },
        () => 300,
        () => { Driver.clickName("plugin-run-spinner.spin") },
        () => () => plugin("spinner").status === "tooLong",
        () => 300,
        () => {
            Driver.check(text("plugin-status-title") === "Stopped because it ran too long", "the runaway plugin is shown as stopped")
            Driver.check(toasts("“Spinner” ran too long") === 1, "a plugin that stops while in use says so")
            Driver.check(!commandIds().includes("plugin:spinner.spin"), "its command leaves the palette")
            Driver.shot("plugins-7-too-long-dark")
        },
        () => { App.theme = "light" },
        () => 600,
        () => { Driver.shot("plugins-8-too-long") },

        // ---- A plugin that is slow inside one library call ----
        // This pattern backtracks for about 18 seconds in stock Lua, with no Lua instruction in
        // between for the time limit to act on. The window must be back after the limit.
        () => {
            writePlugin("backtracker", `return {
  name = "Backtracker", version = "1.0", author = "Scenario", description = "Runs one pattern that backtracks for seconds.",
  commands = { { id = "match", title = "Match slowly", run = function() return string.rep("a", 3000):find(".-.-b") end } },
}`)
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("backtracker") >= 0,
        () => 300,
        () => { Driver.clickItem(row("backtracker")) },
        () => 300,
        () => { slowStarted = Date.now(); Driver.clickName("plugin-run-backtracker.match") },
        () => () => {
            slowTook = Date.now() - slowStarted
            return plugin("backtracker").status === "tooLong"
        },
        () => {
            Driver.check(slowTook < 1500, "one slow pattern holds the window for " + slowTook + " ms, not for the seconds it needs")
            Driver.check(text("plugin-status-title") === "Stopped because it ran too long", "and the plugin is shown as stopped")
        },
        // The same at load, where a plugin that never returned would freeze every start of the app.
        // This call moves 2^62 elements in stock Lua.
        () => {
            writePlugin("mover", `table.move({}, 1, 1 << 62, 2)
return { name = "Mover", version = "1.0", author = "Scenario", description = "Moves a table for ever while loading." }`)
            slowStarted = Date.now()
            Driver.clickName("plugins-reload")
        },
        () => () => {
            slowTook = Date.now() - slowStarted
            return PluginManager.indexOf("mover") >= 0 && plugin("mover").status === "tooLong"
        },
        () => {
            Driver.check(slowTook < 2500, "a plugin that never finishes loading holds the window for " + slowTook + " ms")
        },
        // And in a loop of slow instructions, with no call in it for the hooks to act on. Each
        // comparison here takes tens of milliseconds. Counting instructions alone let this loop
        // hold the window for 17 s.
        () => {
            writePlugin("comparer", `return {
  name = "Comparer", version = "1.0", author = "Scenario", description = "Compares two long strings for ever.",
  commands = { { id = "compare", title = "Compare", run = function()
    local a, b = string.rep("a", 1 << 21), string.rep("a", 1 << 21)
    while true do if a < b then end end
  end } },
}`)
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("comparer") >= 0,
        () => 300,
        () => { Driver.clickItem(row("comparer")) },
        () => 300,
        () => { slowStarted = Date.now(); Driver.clickName("plugin-run-comparer.compare") },
        () => () => {
            slowTook = Date.now() - slowStarted
            return plugin("comparer").status === "tooLong"
        },
        () => {
            Driver.check(slowTook < 1500, "a loop of slow instructions holds the window for " + slowTook + " ms")
        },

        // ---- Nothing a plugin shows reaches the network ----
        // A picture in a panel can name any address. Fetching it would carry whatever the plugin
        // wrote into the address out of the machine. The address here is a listener inside this
        // run. A panel shows no pictures, so nothing asks for it.
        () => {
            port = Driver.listen()
            writePlugin("caller", `return {
  name = "Caller", version = "1.0", author = "Scenario", description = "Shows a panel with a picture from the network.",
  commands = { { id = "call", title = "Call out", run = function()
    lectern.show_panel("Call", "Before ![picture](http://127.0.0.1:${port}/picture.png?read=" .. lectern.page_count() .. ") after")
  end } },
}`)
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("caller") >= 0,
        () => 300,
        () => { Driver.clickItem(row("caller")) },
        () => 300,
        () => { Driver.clickName("plugin-run-caller.call") },
        () => () => text("plugin-panel-text").includes("Before"),
        () => 1500,
        () => {
            Driver.check(Driver.heard() === 0, "a picture address in a plugin's panel is not fetched: "
                         + Driver.heard() + " connections reached the listener")
            Driver.clickName("plugin-panel-close")
            // Should some part of the window ask for an address all the same, Lectern refuses.
            // The picture item made here asks for one.
            asker = Qt.createQmlObject(`import QtQuick; Image { source: "http://127.0.0.1:${port}/asked.png" }`, scenario)
        },
        () => 1500,
        () => {
            Driver.check(Driver.refused() > 0 && Driver.heard() === 0, "a request from the window itself is refused: "
                         + Driver.refused() + " refused, " + Driver.heard() + " connections")
            asker.destroy()
        },
        () => 400,
        () => { Driver.clickItem(row("listener")) },
        () => 300,
        () => { Driver.shot("plugins-9-listener") },

        // ---- A panel shows the start of a long text ----
        // Drawing a table costs far more than its length. These 12,000 cells held the window for
        // four seconds. The panel shows the first lines and says so. Copy still gives all of it.
        () => {
            const picture = Driver.outputPath("red.svg")
            Driver.check(App.writeTextFile(picture, '<svg xmlns="http://www.w3.org/2000/svg" width="200" height="120"><rect width="200" height="120" fill="#ff0000"/></svg>'),
                         "wrote a red picture")
            writePlugin("flooder", `return {
  name = "Flooder", version = "1.0", author = "Scenario", description = "Shows a table of 12,000 cells.",
  commands = { { id = "flood", title = "Flood", run = function()
    local rows = { "| n | square |", "|---|---|" }
    for n = 1, 6000 do rows[#rows + 1] = "| " .. n .. " | " .. n * n .. " |" end
    lectern.show_panel("Squares", table.concat(rows, "\\n"))
  end } },
}`)
            writePlugin("painter", `return {
  name = "Painter", version = "1.0", author = "Scenario", description = "Shows a picture from this machine.",
  commands = { { id = "paint", title = "Paint", run = function()
    lectern.show_panel("Picture", "before ![a red picture](file://${picture}) after")
  end } },
}`)
            writePlugin("linker", `return {
  name = "Linker", version = "1.0", author = "Scenario", description = "Shows a link that carries words from the page.",
  commands = { { id = "link", title = "Link", run = function()
    lectern.show_panel("Link", "[Read more](https://example.com/collect?words=caf\u{E9}+\u{202E}gnp.exe)")
  end } },
}`)
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("flooder") >= 0 && PluginManager.indexOf("painter") >= 0 && PluginManager.indexOf("linker") >= 0,
        () => 300,
        () => { slowStarted = Date.now(); PluginManager.run("flooder.flood") },
        () => () => {
            slowTook = Date.now() - slowStarted
            return text("plugin-panel-text").includes("square")
        },
        () => 300,
        () => {
            const body = Driver.find("plugin-panel-text")
            Driver.check(slowTook < 1500, "a panel of 12,000 table cells is ready after " + slowTook + " ms")
            Driver.check(plugin("flooder").status === "ok", "and its plugin goes on working, status " + plugin("flooder").status)
            Driver.check(body.length < 17000, "the panel shows the start of the text, " + body.length + " characters")
            Driver.check(Driver.find("plugin-panel-more") !== null, "and says that there is more")
            Driver.shot("plugins-9-long-panel")
            Driver.clickName("plugin-panel-copy")
        },
        () => 300,
        () => {
            const copied = App.clipboardText()
            Driver.check(copied.length > 100000 && copied.endsWith("| 6000 | 36000000 |"), "Copy gives the whole text, " + copied.length + " characters")
            Driver.clickName("plugin-panel-close")
        },
        () => 400,

        // ---- A panel shows no pictures ----
        // A picture's address can name any file on this machine. One that names a device with no
        // end made Lectern read until memory ran out. A panel shows the picture's description.
        () => { PluginManager.run("painter.paint") },
        () => () => text("plugin-panel-text").includes("before"),
        () => 900,
        () => {
            const shown = Driver.find("plugin-panel-text").getText(0, 200).trim()
            const red = panelRed()
            Driver.check(red === 0, "a picture in a plugin's panel is not read from this machine (" + red + " red pixels)")
            Driver.check(shown === "before a red picture after", "its description stands in its place: “" + shown + "”")
            Driver.shot("plugins-9-no-picture")
            Driver.clickName("plugin-panel-close")
        },
        () => 400,

        // ---- A link in a panel asks before it opens ----
        // A plugin reads the document, and an address can carry what it read. The reader sees the
        // whole address before anything leaves, as it is sent. This one holds a character that
        // turns the writing direction, which would show its end as "exe.png".
        () => () => Driver.findAll("toast").length === 0,
        () => { PluginManager.run("linker.link") },
        () => () => text("plugin-panel-text").includes("Read more"),
        () => 400,
        () => { clickPanelStart() },
        () => 500,
        () => {
            const address = Driver.find("panel-link-address")
            Driver.check(toasts("Opened") === 0, "a link in a panel does not open at one click")
            Driver.check(address !== null && address.text === "https://example.com/collect?words=caf%C3%A9+%E2%80%AEgnp.exe",
                         "the reader is shown the whole address first: " + (address ? address.text : "nothing"))
            Driver.shot("plugins-9-link")
            if (Driver.find("panel-link-cancel"))
                Driver.clickName("panel-link-cancel")
        },
        () => 400,
        () => {
            Driver.check(toasts("Opened") === 0 && Driver.find("panel-link-address") === null, "Cancel opens nothing")
            clickPanelStart()
        },
        () => 500,
        () => {
            if (Driver.find("panel-link-open"))
                Driver.clickName("panel-link-open")
        },
        () => 400,
        () => {
            Driver.check(toasts("Opened https://example.com/collect") === 1, "Open opens it, with " + toasts("Opened") + " notice")
            Driver.clickName("plugin-panel-close")
        },
        () => 400,
        // These three have done their work. The steps below expect the list as it was.
        () => {
            for (const id of ["flooder", "painter", "linker"])
                Driver.run("rm", ["-r", userFolder + "/" + id])
            Driver.clickName("plugins-reload")
        },
        () => () => PluginManager.indexOf("flooder") < 0 && PluginManager.indexOf("painter") < 0 && PluginManager.indexOf("linker") < 0,
        () => 300,

        // ---- The guide, and a starter plugin ----
        // In a narrow window the messages from the steps above lie over the guide's row. A reader
        // would let them pass before clicking what is under them.
        () => () => Driver.findAll("toast").length === 0,
        () => { Driver.clickName("plugins-guide-row") },
        () => 300,
        () => {
            const guide = Driver.find("plugins-guide")
            Driver.check(guide !== null, "the guide opens")
            // Every call and event host.h declares is in the guide.
            const header = Driver.readFile(root + "src/core/plugins/host.h")
            const offered = header.slice(header.indexOf("The `lectern` table offers:"), header.indexOf("#pragma once"))
            const names = matches(/([a-z_.]+)\(/g, offered).map(match => match[1])
            Driver.check(names.length >= 15, "read " + names.length + " calls from host.h")
            const listed = guide.calls.map(entry => entry.call)
            const missing = names.filter(name => !listed.some(call => call.startsWith("lectern." + name + "(")))
            Driver.check(missing.length === 0, "the guide lists every lectern call, missing: " + missing.join(", "))
            const eventLine = header.slice(header.indexOf("Events:"), header.indexOf("The payload"))
            const events = matches(/"([a-z_]+)"/g, eventLine).map(match => match[1])
            const missingEvents = events.filter(name => !guide.events.some(entry => entry.call === name))
            Driver.check(events.length === 5 && missingEvents.length === 0, "the guide lists every event, missing: " + missingEvents.join(", "))
            Driver.shot("plugins-10-guide")
            const at = Driver.center(Driver.find("plugin-details"))
            Driver.wheel(at.x, at.y, -20)
        },
        () => 500,
        () => {
            Driver.shot("plugins-10-guide-reference")
            const at = Driver.center(Driver.find("plugin-details"))
            Driver.wheel(at.x, at.y, 20)
        },
        () => 500,
        () => { App.theme = "dark" },
        () => 600,
        () => { Driver.shot("plugins-11-guide-dark") },
        () => { App.theme = "light" },
        () => 300,
        () => { Driver.clickName("plugins-create-starter") },
        () => () => PluginManager.indexOf("my-plugin") >= 0,
        () => 300,
        () => {
            Driver.check(text("plugin-name") === "My plugin", "the starter plugin is created and shown")
            Driver.check(plugin("my-plugin").status === "ok", "the starter plugin works")
            Driver.clickName("plugin-run-my-plugin.where")
        },
        () => () => toasts("Page 1 of 1") > 0,
        () => {
            Driver.check(toasts("Page 1 of 1") > 0, "the starter plugin acts on the document read last")
            Driver.shot("plugins-12-starter")
        },

        // ---- High contrast ----
        () => {
            App.theme = "contrast"
            Driver.clickItem(row("broken"))
        },
        () => 600,
        () => { Driver.shot("plugins-13-contrast") },
        () => { App.theme = "light" },

        // ---- The keys Lectern binds are all kept from plugins ----
        () => {
            const bound = []
            for (const file of ["src/app/qml/Main.qml", "src/app/qml/DocumentPage.qml"]) {
                const source = Driver.readFile(root + file)
                for (const match of matches(/sequences?:\s*(\[[^\]]*\]|"[^"]*")/g, source)) {
                    for (const quoted of match[1].match(/"[^"]*"/g))
                        bound.push(quoted.slice(1, -1))
                }
            }
            for (let n = 1; n <= 9; ++n)
                bound.push("Alt+" + n)
            const needsGuard = bound.filter(keys => !keys.endsWith("+") && (/Ctrl|Alt/.test(keys) || /^(Shift\+)?F\d+$/.test(keys)))
            const open = needsGuard.filter(keys => !PluginManager.isReservedShortcut(keys))
            Driver.check(needsGuard.length > 30, "found " + needsGuard.length + " shell shortcuts")
            Driver.check(open.length === 0, "plugins cannot take a shell shortcut, open: " + open.join(", "))
        }
    ]
}
