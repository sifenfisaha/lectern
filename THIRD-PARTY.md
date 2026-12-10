# Third-party work in Lectern

## Bundled in the source tree

These files are compiled into the application.

| Work | Files | Licence |
|---|---|---|
| Inter, the interface typeface, by The Inter Project Authors | `third_party/fonts/inter/` | SIL Open Font License 1.1. The text is in `third_party/fonts/inter/LICENSE.txt` |
| Phosphor Icons, the icon font, by Phosphor Icons | `third_party/fonts/phosphor/` | MIT. The text is in `third_party/fonts/phosphor/LICENSE` |

Both are committed, so a build needs no network. `scripts/fetch-third-party.sh` fetches them
again from pinned sources.

## Libraries Lectern links to

These come from your system. Lectern does not ship them.

| Library | Used for | Licence |
|---|---|---|
| Qt 6 | The window, the interface, SQLite access, speech | LGPL 3.0, with GPL options |
| Poppler | Reading, drawing and writing PDF files | GPL 2.0 or 3.0 |
| Tesseract | Text recognition on scanned pages | Apache 2.0 |
| Lua | The plugin language | MIT |
| NSS | Digital signatures | MPL 2.0 |
| SQLite | The library database, through Qt | Public domain |

Poppler's licence is the reason Lectern is licensed under the GPL.
