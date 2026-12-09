# Interface scenarios

A scenario drives the real app: it clicks, types, takes screenshots and records checks. The
input goes through Qt's window system interface, so shortcuts, hover and focus behave as they do
for a person.

## Run one

```sh
scripts/headless-run.sh build-app/src/app/lectern --drive tests/ui/smoke.qml --out /tmp/lectern-out
```

`headless-run.sh` starts a private, invisible Wayland compositor (sway) with a 1600x1000 screen
and gives the app empty data, cache and config folders. Your desktop and your library are not
touched. The exit status is the number of failed checks. Screenshots land in the `--out` folder.

Set `LECTERN_HOME=<folder>` to keep the app's data between two runs, for example to test that
tabs come back after a restart. Set `LECTERN_SPEECH_BACKEND=mock` to read aloud without sound.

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

Give every control a scenario touches an `objectName`. A scenario must open files with
`App.openFile` rather than through a file dialog, which belongs to the desktop and would block.
