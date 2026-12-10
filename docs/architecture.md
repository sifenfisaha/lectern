# Source layout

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

[docs/module-guide.md](module-guide.md) describes how a core module is laid out.
