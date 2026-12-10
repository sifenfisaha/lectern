# Interface scenarios

A scenario drives the real app: it clicks, types, takes screenshots and records checks. The
input goes through Qt's window system interface, so shortcuts, hover and focus behave as they do
for a person.

## Run one

```sh
scripts/headless-run.sh build/src/app/lectern --drive tests/ui/smoke.qml --out /tmp/lectern-out
```

`headless-run.sh` starts a private, invisible Wayland compositor (sway) with a 1600x1000 screen
and gives the app empty data, cache and config folders. Your desktop and your library are not
touched. The exit status is the number of failed checks. Screenshots land in the `--out` folder.

Set `LECTERN_HOME=<folder>` to keep the app's data between two runs, for example to test that
tabs come back after a restart. Set `LECTERN_DRIVE_END=kill` to end a run the way a crash
would, with no chance to save on the way out: `acceptance.sh` runs `session-1` once closed and
once killed, and `session-2` after each.

Set `LECTERN_SPEECH_BACKEND=mock` to read aloud without sound. Add `LECTERN_SPEECH_WORDS=estimate`
to have Lectern time the words itself, as it does for a voice that does not report them:
`acceptance.sh` runs `speech` both ways.

Set `LECTERN_SCREEN=1920x1200` and `LECTERN_SCALE=1.25` to run on another screen size or with
fractional scaling. A scenario must not assume the default screen: compare against the window's
own size.

## Run them all

```sh
scripts/acceptance.sh build
```

This runs every scenario and prints one result line per feature, followed by the measurements
the scenarios took. The exit status is the number of features that did not pass.

Run it at more than one window size before a release. A tiling window manager gives the app
half a screen as often as a whole one, and a scenario that passes at 1600 px can fail at 760.

```sh
scripts/acceptance.sh build                                          # 1600x1000
LECTERN_SCREEN=1920x1200 LECTERN_SCALE=1.25 scripts/acceptance.sh build   # a laptop at 125%
LECTERN_SCREEN=950x1125 LECTERN_SCALE=1.25 scripts/acceptance.sh build    # half of that screen
```

In a narrow window the toolbar moves some buttons into its More menu, a page set to 100% can be
wider than the view, and long pages put their lower parts below the fold. A scenario takes the
path the window offers: it asks for a button and falls back to the menu, it fits the page with
`view.fitWidthWithin(1.0, 1.0)`, and it scrolls to a control before clicking it.

## Write one

A scenario is a QML file whose root object has a `steps` list. Each step is a function. What it
returns decides when the next step runs:

| Returns    | The next step runs                                                    |
|------------|-----------------------------------------------------------------------|
| nothing    | after 200 ms                                                          |
| a number   | after that many milliseconds                                          |
| a function | once that function returns true (a failure is recorded after 10 s)    |

```qml
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var steps: [
        () => { App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        () => { Driver.clickName("sidebar-toggle") },
        () => 400,
        () => {
            Driver.check(Driver.find("outline-list") !== null, "the sidebar shows the outline")
            Driver.shot("sidebar")
        }
    ]
}
```

`Driver` is declared in `src/app/core/driver.h`. The calls used most:

- `find(objectName)`, `findAll(objectName)`, `findType(typeName)` return visible items.
- `click(x, y)`, `clickItem(item)`, `clickName(objectName)`, `doubleClick`, `drag`, `wheel`,
  `key("Ctrl+F")`, `type("text")` send input. Coordinates are window coordinates;
  `center(item)` and `at(item, x, y)` convert from an item.
- `shot(name)` saves the window. `pixel`, `lightness` and `countColor` read it.
- `check(condition, what)` records a result. `fixture(name)` is a path under `tests/fixtures`,
  and `copyOfFixture(name)` gives a writable copy for scenarios that change the file.
- `listen()` opens a port on this machine and returns its number. `heard()` counts the
  connections made to it, and `refused()` the network requests Lectern turned down. Together
  they show that an address handed to the app was not fetched.

Give every control a scenario touches an `objectName`. A scenario must open files with
`App.openFile` rather than through a file dialog, which belongs to the desktop and would block.

## Measure frames

`Driver.startFrameLog()` and `Driver.frameStats()` time the intervals between the window's
frames: `{ frames, average, p95, max }` in milliseconds. Three rules keep the numbers honest:

- Start the log with the first input and read it with the last one. A window at rest draws
  nothing, and the gap until its next frame is not a late frame.
- Send input at the pace of a hand, one event per step. Forty pointer moves in one turn of the
  event loop measure a pile-up that no reader causes.
- Do not time with a QML `Timer`. A repeating one fires on every second tick of the animation
  clock, so it reports 33 ms on a window that draws every 16 ms.

Frame times do not show whether anything was drawn. For the page view, `view.resetPaintStats()`
and `view.paintStats()` count the frames by what they showed: `sharp`, `coarse` (a page stood
in by a lower-resolution image) and `blank` (a page with bare paper).
