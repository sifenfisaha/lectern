# Write a plugin

A plugin adds commands to Lectern and reacts to what happens in the reader. It is one Lua file
in its own folder. This page shows a working plugin, then lists everything a plugin can call.

## Make one

Open the plugin page from the rail and press "Create a starter plugin". Lectern writes a folder
with a `plugin.lua` into `~/.local/share/Lectern/plugins/` and loads it. Edit the file, then
press Reload on the plugin page.

You can also make the folder by hand. The folder name is the plugin's id:

```
~/.local/share/Lectern/plugins/
    page-words/
        plugin.lua
```

```lua
-- page-words/plugin.lua
local function words(text)
  local count = 0
  for _ in text:gmatch("%S+") do
    count = count + 1
  end
  return count
end

return {
  name = "Page words",
  version = "1.0",
  description = "Counts the words on the current page.",
  author = "You",
  commands = {
    {
      id = "count",
      title = "Count words on this page",
      shortcut = "Ctrl+Alt+W",
      run = function()
        local page = lectern.current_page()
        if not page then
          lectern.notify("Open a document first.")
          return
        end
        lectern.notify(words(lectern.page_text(page)) .. " words on page " .. page)
      end,
    },
  },
  on = {
    page_changed = function(event)
      lectern.log("Now on page " .. event.page)
    end,
  },
}
```

The command appears in the command palette (`Ctrl+K`) and on the plugin page.

## The plugin table

`plugin.lua` returns one table.

| Field | Meaning |
|---|---|
| `name` | Shown on the plugin page. The folder name is used when it is missing |
| `version`, `description`, `author` | Shown on the plugin page |
| `commands` | A list of commands. Each has `id`, `title`, `run`, and optionally `shortcut` |
| `on` | Event handlers, by event name |

A shortcut that Lectern already uses is not given to a plugin. The plugin page then shows "No
shortcut" and the reason beside the command.

## What a plugin can call

Pages are numbered from 1.

| Call | Returns or does |
|---|---|
| `lectern.document_path()` | The file's path, or `nil` when no document is open |
| `lectern.document_title()` | The document's title, or `nil` |
| `lectern.page_count()` | The number of pages |
| `lectern.current_page()` | The page being read, or `nil` |
| `lectern.page_text(n)` | The text of page `n` |
| `lectern.selection()` | The selected text, or `nil` |
| `lectern.annotations()` | A list of `{ kind, page, text, quote, color }` |
| `lectern.go_to_page(n)` | Shows page `n` |
| `lectern.notify(text)` | Shows a short message |
| `lectern.set_clipboard(text)` | Copies text |
| `lectern.show_panel(title, text)` | Shows text in a side panel. The text may use Markdown |
| `lectern.save_text(name, text)` | Lets the reader save text to a file they choose |
| `lectern.log(text)` | Writes to the plugin's log on the plugin page. `print` does the same |
| `lectern.storage.get(key)` | A string saved earlier, or `nil` |
| `lectern.storage.set(key, value)` | Saves a string for this plugin. It survives restarts. A `nil` value removes the key |

In an annotation, `kind` is one of `highlight`, `underline`, `strikeout`, `squiggly`, `ink` or
`note`. `quote` is the text under the mark. `text` is what the reader wrote in a note. `color`
is a string such as `#ffd43b`.

A plugin may store 1 MiB of keys and values, counted in UTF-8 bytes, in at most 10,000 keys. A
`lectern.storage.set` that would pass either limit changes nothing and raises the error
`storage is full: a plugin may store 1 MiB of keys and values, in at most 10000 keys`. Removing
a key always works.

## Events

| Event | The handler receives |
|---|---|
| `document_opened` | `{ path, title, page_count }` |
| `document_closed` | `{ path, title }` |
| `page_changed` | `{ page }` |
| `selection_changed` | `{ text, page }`, or an empty table when the selection is cleared |
| `annotation_added` | `{ annotation = { kind, page, text, quote, color } }` |

`selection_changed` arrives once the selection rests, not on every mouse move.

## The sandbox

A plugin runs with the Lua base, `table`, `string`, `math` and `utf8` libraries, and with
`os.time`, `os.date` and `os.clock`. It has no `io`, no `coroutine`, no `require`, no `load`,
no `dofile`, and no way to start a process or open a network connection. Everything else goes
through the `lectern` table.

A picture address in a panel that points to the network is not fetched. A link in a panel opens
in the reader's browser when they click it.

Each call into a plugin may run for half a second and use 64 MiB of memory. A plugin that goes
over a limit or raises an error is stopped. The plugin page shows the reason and the line. Fix
the file and press Reload.

On Linux a timer ends the call at the limit: the plugin stops before its next Lua instruction.
An instruction or a library call that is already running finishes first. The slowest found
take a third of a second. The string pattern functions and `table.sort`, `table.move`,
`table.insert`, `table.remove` and `table.concat` check the time as they work, so they stop
at the limit too. `os.date` takes formats of up to 1024 bytes.

On other systems there is no timer. The time is checked every 1,000 instructions and at each
function call, so a loop of slow instructions can run past the limit.

## The bundled plugins

`plugins/` in the source tree holds three plugins to read and copy from:

- `word-count` has one command and reads the page and the selection.
- `reading-time` listens to `page_changed` and keeps a setting in storage.
- `export-highlights` reads annotations, then saves Markdown or copies it.
