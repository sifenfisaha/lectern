// SPDX-License-Identifier: GPL-3.0-or-later
// Turns the loose words of a page into ordered text, and answers geometric questions about it.
// Pure functions: no engine, no I/O.
#pragma once

#include "base/types.h"

namespace lectern::text {

/// Orders `words` into reading order and builds the per-character index described on PageText.
///
/// Columns are read one after another, each top to bottom, even when a figure splits a column
/// in two. The engine's word order is only a hint: geometry decides. Words are grouped into
/// lines, lines into blocks, and blocks are ordered by recursively cutting the page along its
/// widest empty gutters.
PageText buildPageText(PageIndex page, const QSizeF &pageSize, const QVector<RawWord> &words,
                       bool fromOcr = false);

/// The caret position (0..text.size()) nearest to `point`. A point between columns or in a
/// margin snaps to the nearest block, then to the nearest line of that block, then to the
/// nearest character boundary on that line. Returns 0 for an empty page.
int caretAt(const PageText &text, const QPointF &point);

/// Index of the character whose box contains `point`, or -1 when the point is on no character.
int characterAt(const PageText &text, const QPointF &point);

enum class Granularity { Character, Word, Line, Block };

/// The range of the word, line or block that contains character `index`. A Word range has no
/// surrounding spaces; Line and Block ranges exclude the final '\n'.
TextRange unitAt(const PageText &text, int index, Granularity unit);

/// The range a drag from `anchor` to `focus` selects, in either direction. Because the text is
/// in reading order, a drag inside one column never picks up the neighbouring column. With a
/// unit other than Character, both ends grow to whole units.
TextRange selectionBetween(const PageText &text, const QPointF &anchor, const QPointF &focus,
                           Granularity unit = Granularity::Character);

/// One rect per line covered by `[begin, end)`, each spanning the selected characters of that
/// line at the full line height. Suited to drawing a selection and to storing highlight rects.
QVector<QRectF> rectsFor(const PageText &text, int begin, int end);

// The functions below read only the text, lines and blocks, so they accept a slim page
// (PageText::hasGeometry() false). Those above need character boxes.

/// Readable text with a map back to the page.
struct MappedText {
    QString text;
    QVector<int> source; ///< source[i] is the index in PageText::text that text[i] came from.
};

/// The text of `[begin, end)` as a person would copy or hear it. Line breaks inside a block
/// become spaces, a word hyphenated across a line break is joined, and blocks are separated by
/// "\n\n". Characters the function inserts map to the nearest source index.
MappedText readableText(const PageText &text, int begin, int end);

/// Sentence ranges covering the page's text in order. A sentence ends at '.', '!' or '?'
/// followed by whitespace and an uppercase letter or digit, and at every block end. Common
/// abbreviations ("e.g.", "Dr.", "Fig.") and decimal numbers do not end a sentence.
QVector<TextRange> sentences(const PageText &text);

/// Number of words on the page.
int wordCount(const PageText &text);

/// Guesses an outline for a document that has none. A heading is a short line clearly taller
/// than the body text; taller headings sit higher in the tree. `pages` may contain nulls for
/// pages that were not read.
QVector<OutlineNode> detectOutline(const QVector<PageTextPtr> &pages);

} // namespace lectern::text
