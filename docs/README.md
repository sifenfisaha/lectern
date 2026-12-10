# Lectern documentation

| | |
|---|---|
| [Build, install and run](building.md) | Requirements, building from source, speech and text recognition |
| [Keyboard shortcuts](shortcuts.md) | Every key Lectern answers to |
| [Plugins](plugins.md) | Writing a plugin, and the whole Lua API |
| [Your data and privacy](data-and-privacy.md) | Where Lectern keeps what, and what it never sends |
| [Known limits](known-limits.md) | What is untested or does not work yet |
| [Source layout](architecture.md) | How the code is organised |
| [Build a core module](module-guide.md) | The contract each engine module follows |
| [Tests](testing.md) | Module tests and the scenarios that drive the real window |
| [Releasing](releasing.md) | How a version is tagged and published |
| [Changelog](../CHANGELOG.md) | What changed in each release |

## What Lectern does

**Read**

- One page at a time, a continuous scroll, or four pages in a grid.
- Dark, sepia and high-contrast themes that recolour the page and leave pictures as they are.
- Text selection that stays inside one column of a multi-column page.
- Search with whole words, case and regular expressions.
- Text recognition for scanned pages, and reading aloud with the spoken word highlighted.
- Focus mode, which hides everything except the page.
- Open tabs, scroll position and zoom come back on the next start.

**Annotate**

- Highlights, underlines, strike-through, ink and notes, saved in the PDF as standard annotations.
- Attached files: preview, open and save.
- Digital signatures: check them, and sign with your own identity.

**Study**

- Flashcards made from selected text and scheduled with spaced repetition.
- A mind map of a document's headings, highlights and notes.
- A graph that links the PDFs in your library by their links, mentions and similarity.
- Reading stats: time per page, speed, streaks and history.
- Side-by-side comparison of two versions of a document.

**Extend**

- Plugins written in Lua. They run in a sandbox without file, process or network access.

| | |
|---|---|
| ![Dark theme with recoloured pages](screenshots/dark.png) | ![Two versions of a memo compared](screenshots/compare.png) |
| ![Mind map of a book's headings](screenshots/mindmap.png) | ![Graph of a small library](screenshots/graph.png) |
| ![Reading stats for one week](screenshots/stats.png) | ![A flashcard being studied](screenshots/flashcards.png) |
