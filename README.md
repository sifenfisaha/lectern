# Lectern

[![CI](https://github.com/sifenfisaha/lectern/actions/workflows/ci.yml/badge.svg)](https://github.com/sifenfisaha/lectern/actions/workflows/ci.yml)

Lectern is a desktop PDF reader for long, careful reading. It opens large files quickly,
recolours pages for the dark, keeps your highlights inside the PDF, and turns what you read into
flashcards, mind maps and a graph of your library.

It is a native application written in C++23 on Qt Quick, with Poppler as the PDF engine. It
contains no web view, no Electron and no TypeScript. It is free software under the GNU GPL,
version 3 or later.

The windows are laid out in QML, Qt Quick's interface language. QML bindings and handlers are
JavaScript expressions, which Qt's own engine compiles and runs inside the application: about
14,000 lines of QML beside 32,000 lines of C++. Everything that reads, draws, searches or
changes a document is C++.

![A two-column paper open in Lectern with a highlight, a drawing and a note](docs/screenshots/reading.png)

## What it does

| Feature | Where to find it |
|---|---|
| One page, continuous scroll, or four pages in a grid | The three buttons at the right of the toolbar, or `Ctrl+1`, `Ctrl+2`, `Ctrl+3` |
| Dark, sepia and high-contrast themes | The theme button at the bottom of the left rail |
| Page recolouring that keeps pictures as they are | "Recolour pages to match" in the theme menu |
| Highlights, underlines, strike-through, ink and notes, saved in the PDF | The toolbar tools, or `H`, `U`, `S`, `D`, `N` |
| Text selection that stays inside one column | Drag over text with the Select tool (`V`) |
| Search with whole words, case and regular expressions | `Ctrl+F` |
| Links, with back and forward | Click a link, then `Alt+Left` and `Alt+Right` |
| Text recognition for scanned pages | Automatic when a page has no text |
| Reading aloud, with the spoken word highlighted | The speaker button, or `Ctrl+Shift+R` |
| Focus mode, which hides every menu | `F11`. `Esc` leaves it |
| Side-by-side comparison of two PDFs | "Compare with another PDF…" in the toolbar's More menu |
| Mind map from a document's headings, highlights and notes | "Mind map" in the More menu |
| Flashcards from selected text, with spaced repetition | Select text, then `Ctrl+E`. Study them from the rail |
| Graph that links the PDFs in your library | The graph button in the rail |
| Reading stats: time per page, speed, streaks, history | The stats button in the rail |
| Attached files: preview, open, save | The paperclip tab of the sidebar |
| Digital signatures: check them, and sign with your own | The seal tab of the sidebar |
| Plugins written in Lua | The plugin button in the rail |
| Open tabs, scroll position and zoom come back on the next start | Automatic. Switch it off in Settings |
| Every command by name | `Ctrl+K` |

Lectern fits half a screen as well as a whole one. A toolbar with no room for a button keeps it
in the More menu (⋯) at its right end.

| | |
|---|---|
| ![Dark theme with recoloured pages](docs/screenshots/dark.png) | ![Two versions of a memo compared](docs/screenshots/compare.png) |
| ![Mind map of a book's headings](docs/screenshots/mindmap.png) | ![Graph of a small library](docs/screenshots/graph.png) |
| ![Reading stats for one week](docs/screenshots/stats.png) | ![A flashcard being studied](docs/screenshots/flashcards.png) |

## Install

On Arch Linux, build a package from the latest release:

```sh
git clone https://github.com/sifenfisaha/lectern.git
cd lectern/packaging/arch
makepkg -si
```

Each [release](https://github.com/sifenfisaha/lectern/releases) also carries a build made on
Arch Linux, with checksums. It links to Arch's libraries, so on other distributions build from
source as below.

## Build

You need a C++23 compiler, CMake 3.24 or later, Ninja, Qt 6.9 or later, Poppler with its Qt 6
bindings, Tesseract, Lua 5.5 and NSS.

On Arch Linux:

```sh
sudo pacman -S --needed qt6-base qt6-declarative qt6-shadertools qt6-svg qt6-speech \
    poppler-qt6 tesseract tesseract-data-eng lua nss cmake ninja gcc
```

Then:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

A clean build takes about three minutes on a 16-thread laptop.

## Run

```sh
build/src/app/lectern                 # opens the library
build/src/app/lectern paper.pdf       # opens a file
```

To put Lectern in your application menu, install it into your home folder:

```sh
cmake --install build --prefix ~/.local
```

This installs the binary, the bundled plugins, a desktop entry and the icon. Make sure
`~/.local/bin` is on your `PATH`.

## Reading aloud needs a voice

Lectern speaks through the speech engine of your system. It does not bundle one. Without an
engine, the speaker button explains what to install. On Arch Linux, either of these works:

```sh
sudo pacman -S speech-dispatcher espeak-ng     # many languages
sudo pacman -S flite                           # small, English
```

To see which engine Lectern found:

```sh
build/src/app/lectern --speech-check
```

It prints the engine and its number of voices, or `speech: none`.

## Text recognition languages

Scanned pages are read with Tesseract's English data. Lectern recognises text on the pages you
visit, then works through the rest of the document in the background. The result is cached, so
a document is read only once.

## Keyboard shortcuts

| Keys | Action |
|---|---|
| `Ctrl+O` | Open files |
| `Ctrl+K` or `Ctrl+Shift+P` | Command palette: commands, open tabs and recent files |
| `Ctrl+W` | Close the tab |
| `Ctrl+Tab`, `Ctrl+Shift+Tab` | Next tab, previous tab |
| `Alt+1` to `Alt+9` | Go to a tab by position |
| `Ctrl+,` | Settings |
| `F11` | Focus mode |
| `Ctrl+B` | Show or hide the sidebar |
| `Ctrl+F`, `F3`, `Shift+F3` | Find, next match, previous match |
| `Ctrl+G` | Go to a page |
| `Ctrl+=`, `Ctrl+-`, `Ctrl+0` | Zoom in, zoom out, actual size |
| `Ctrl` and the wheel, or a pinch on the touchpad | Zoom around the pointer |
| `Ctrl+1`, `Ctrl+2`, `Ctrl+3` | One page, continuous scroll, grid |
| `Alt+Left`, `Alt+Right` | Back and forward through the places you jumped from |
| `Space`, `Shift+Space`, `PgDn`, `PgUp` | Scroll by a screen |
| `Home`, `End` | First page, last page |
| `V`, `G` | Select tool, pan tool |
| `H`, `U`, `S` | Highlight, underline, strike through |
| `D`, `N`, `E` | Draw, add a note, erase |
| `Ctrl+H` | Highlight the selection |
| `Ctrl+E` | Make a flashcard from the selection |
| `Ctrl+C` | Copy the selection |
| `Ctrl+Z`, `Ctrl+Shift+Z` | Undo and redo an annotation |
| `Ctrl+S` | Save now. Lectern also saves by itself a moment after each change |
| `Ctrl+Shift+R` | Start or stop reading aloud |
| `F7`, `Shift+F7` | Next and previous change in a comparison |
| `Space`, then `1` to `4` | Show a flashcard's answer, then grade it |

## Plugins

A plugin is a folder that holds one Lua file. It can add commands to the palette, react to
events such as a page turn, read the document's text and annotations, and show a panel. Plugins
run in a sandbox without file, process or network access.

Three plugins ship with Lectern: word count, reading time, and export of highlights to
Markdown. The plugin page in the app creates a starter plugin for you and lists the whole API.
[docs/plugins.md](docs/plugins.md) is the same reference in one page.

## Where your data lives

| What | Where |
|---|---|
| Highlights, drawings and notes | Inside each PDF, as standard annotations |
| Library, reading history, flashcards, settings | `~/.local/share/Lectern/lectern.db` |
| One copy of each PDF as it was before Lectern first changed it | `~/.local/share/Lectern/backups/` |
| Your signing identities | `~/.local/share/Lectern/identities/` |
| Your plugins | `~/.local/share/Lectern/plugins/` |
| Thumbnails and recognised text | `~/.cache/Lectern/`. Safe to delete |

Lectern itself makes no network connections, and its interface refuses any that a document or
a plugin asks for. A web link in a PDF or in a plugin's panel opens in your browser when you
click it. Hover over a link in a PDF to see where it leads first.

Your annotations carry no author name unless you set one in Settings.

## Tests

Module tests cover the engine parts, such as text layout, search, recolouring and the
flashcard scheduler:

```sh
cd build && ctest
```

Interface scenarios drive the real window in a private, invisible compositor. They click, type,
take screenshots and measure frame times. They need `sway`. Your desktop and your own library
are not touched.

```sh
scripts/acceptance.sh build        # every scenario, one result line per feature
LECTERN_SCREEN=950x1125 LECTERN_SCALE=1.25 scripts/acceptance.sh build   # the same in half a laptop screen
```

On a machine without a speech engine, the two speech lines read `SILENT` instead of `PASS`. Their
checks ran on Qt's silent test engine, so the marks and the timing were checked and no sound was.

[tests/ui/README.md](tests/ui/README.md) explains how to run one scenario and how to write one.

## Releasing

1. Set the version in `CMakeLists.txt` and in `packaging/arch/PKGBUILD`.
2. Add a section for it at the top of `CHANGELOG.md`.
3. Tag the commit and push the tag: `git tag v0.1.0 && git push origin v0.1.0`.

The Release workflow checks that the tag matches the version, builds, runs the module tests and
publishes the release with that section as its notes.

## Source layout

```
src/core/           engine modules, each with its own tests and no dependency on the app
    base/           shared data types
    pdf/            Poppler behind one interface: pages, text, annotations, links
    text/           reading order, columns, selection
    recolor/        page recolouring for the themes
    search/         plain and pattern search
    ocr/            text recognition with Tesseract
    speech/         speech engines and read-along timing
    store/          SQLite library, reading sessions, flashcard scheduler
    compare/        text difference between two documents
    graph/          links, mentions and similarity between documents
    mindmap/        outline and notes as a tree
    plugins/        the Lua host and its sandbox
    sign/           signature checks and signing through NSS
src/app/core/       the page view, the render service, tabs and sessions
src/app/qml/        the window, toolbar, sidebar and theme
src/app/features/   one folder per feature page: compare, mind map, flashcards, graph, stats,
                    plugins, attachments and signatures
plugins/            the bundled plugins
tests/ui/           interface scenarios
tests/fixtures/     the PDFs the tests read, and the script that generates them
```

[docs/module-guide.md](docs/module-guide.md) describes how a core module is laid out.

## Known limits

- Lectern is developed and tested on Linux under Wayland. Other systems are untested.
- Reading aloud needs a speech engine from your system. See above.
- Annotations are saved as standard PDF annotation objects. Lectern does not write a
  pre-drawn appearance for each one, so a reader that cannot draw annotations itself may not
  show them.
- Signature checking has been compared with OpenSSL in both directions. Lectern verifies PDFs
  signed by OpenSSL alone, and OpenSSL verifies Lectern's signatures. It has not been compared
  with Adobe Acrobat or any other PDF application, and trust has been tested only with a test
  certificate authority, not with real ones. A certificate is checked against today's date and
  no revocation list is fetched, so a signature made with a certificate that has since expired
  shows as expired.
- Comparison treats a word that is hyphenated across two lines as two words.
- Selection assumes left-to-right text.
- A plugin is stopped half a second into a call, before its next Lua instruction. An instruction
  or a library call that is already running finishes first. The slowest found takes a third of
  a second, so the window can wait up to about 0.85 s. Plugins have no coroutines.
- In a mind map with more than 600 nodes, "Unfold" opens one more level per press.
- A notice at the bottom of the window can cover a control there for a few seconds. In a narrow
  window this is easier to meet.
- The automated scenarios feed touchpad swipes and pinches to the window as synthetic events.
  They do not drive a real touchpad or the system's file dialogs.

## Licence

Lectern is licensed under the GNU General Public License, version 3 or any later version. See
[LICENSE](LICENSE).

It bundles the Inter typeface and the Phosphor icon font. Their licences are in
[THIRD-PARTY.md](THIRD-PARTY.md).
