# Tests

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

[tests/ui/README.md](../tests/ui/README.md) explains how to run one scenario and how to write one.
