// SPDX-License-Identifier: GPL-3.0-or-later
// What a side panel shows of the text a plugin hands it.
#pragma once

#include <QString>

class QTextDocument;

namespace lectern::plugins {

constexpr int kPanelLines = 400; ///< A line that opens several lists at once counts once for each.
constexpr qsizetype kPanelChars = 8192;
constexpr int kPanelCells = 400; ///< Table cells.

/// The start of a text.
struct PanelExcerpt {
    QString text;     ///< Whole lines. Part of the first line when that alone is too long.
    bool cut = false; ///< The text goes on after this.
};

/// Drawing Markdown costs far more than its length: a table of 12,000 cells holds the window
/// for seconds. A panel shows the excerpt and offers the whole text for copying.
///
/// The excerpt has at most kPanelLines lines and kPanelChars characters, and its tables have at
/// most kPanelCells cells. It ends at the end of a line.
PanelExcerpt panelExcerpt(const QString &text);

/// Reads Markdown into `document` so that nothing in it is fetched or read from a file. HTML in
/// the text stays text. A picture is replaced by its description: its address could name any
/// file, and one that never ends was read until memory ran out.
void readPanelMarkdown(QTextDocument &document, const QString &markdown);

} // namespace lectern::plugins
