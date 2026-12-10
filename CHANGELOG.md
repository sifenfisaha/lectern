# Changelog

Each release has a section here. The release page shows that section as its notes.

## 0.1.1

- Each release now carries an AppImage: one file that runs on other distributions without
  building anything. It brings its own libraries and uses the graphics drivers of your system.

## 0.1.0

The first release.

- Reads PDFs one page at a time, in a continuous scroll, or four pages in a grid.
- Dark, sepia and high-contrast themes recolour pages and leave pictures as they are.
- Highlights, underlines, strike-through, ink and notes are saved inside the PDF.
- Text selection stays inside one column. Search takes whole words, case and regular
  expressions.
- Scanned pages are read with Tesseract.
- Reads aloud with the spoken word highlighted, through the speech engine of your system.
- Compares two PDFs side by side.
- Makes a mind map from a document's headings, highlights and notes.
- Makes flashcards from selected text and schedules them with spaced repetition.
- Draws a graph that links the PDFs in your library.
- Keeps reading stats: time per page, speed, streaks and history.
- Shows attached files, checks digital signatures and signs with your own identity.
- Runs plugins written in Lua in a sandbox without file, process or network access.
- Restores open tabs, scroll position and zoom on the next start.

Known limits:

- Developed and tested on Linux under Wayland. Other systems are untested.
- Reading aloud needs a speech engine from your system. Lectern does not bundle one.
- The release build is made on Arch Linux and links to its libraries. On other distributions,
  build from source.
