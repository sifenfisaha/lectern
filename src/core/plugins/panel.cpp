// SPDX-License-Identifier: GPL-3.0-or-later
#include "panel.h"

#include "base/types.h"

#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>

namespace lectern::plugins {

namespace {

// The rules below follow md4c, which reads the text. Where its rule is not certain, the wider
// reading is taken, so the count of cells can only come out too high. tst_panel checks the count
// against what md4c makes of thousands of texts.

/// A line of these alone ends a table. A line ends at \n, \r or \r\n.
bool isBlank(QChar c)
{
    return c == u' ' || c == u'\t';
}

/// How many columns a table has if `line` is the row of hyphens under its heading row, else 0.
/// The row holds hyphens, colons, pipes and white space. `>` is let through too, because a
/// table can sit in a quote.
int ruleColumns(QStringView line)
{
    int columns = 0;
    bool pipe = false;
    bool inHyphens = false;
    for (const QChar c : line) {
        if (c != u'-' && c != u'|' && c != u':' && c != u'>' && !isBlank(c) && c != u'\v' && c != u'\f')
            return 0;
        pipe = pipe || c == u'|';
        if (c == u'-' && !inHyphens)
            ++columns;
        inHyphens = c == u'-';
    }
    return pipe ? columns : 0;
}

/// How many lists a line opens at its start: `- - - x` opens three, one inside the other, and
/// each is drawn as an item of its own. 8,000 of them on one line held the window for 45 s.
/// Quote marks are passed over. They cost nothing to draw.
int listsOpened(QStringView line)
{
    const auto endsMarker = [line](qsizetype at) { return at == line.size() || isBlank(line[at]); };
    int lists = 0;
    for (qsizetype at = 0; at < line.size();) {
        if (isBlank(line[at]) || line[at] == u'>') {
            ++at;
            continue;
        }
        qsizetype after = at;
        if (line[at] == u'-' || line[at] == u'+' || line[at] == u'*') {
            after = at + 1;
        } else {
            while (after < line.size() && after - at < 9 && line[after] >= u'0' && line[after] <= u'9')
                ++after;
            if (after == at || after == line.size() || (line[after] != u'.' && line[after] != u')'))
                break;
            ++after;
        }
        if (!endsMarker(after))
            break;
        ++lists;
        at = after;
    }
    return lists;
}

/// An upper bound for the table cells in the lines taken so far. A table starts with a heading
/// row and a row of hyphens. Every line after those is a row of it, with or without pipes, up to
/// an empty line at the latest.
class Cells {
public:
    /// Counts one more line. False, and nothing counted, if that passes the limit.
    bool take(QStringView line)
    {
        if (std::all_of(line.begin(), line.end(), isBlank)) {
            m_closed += m_columns * m_rows;
            m_columns = m_rows = m_runLines = 0;
            return true;
        }
        int columns = m_columns;
        int rows = m_rows + (m_columns > 0 ? 1 : 0);
        if (const int ruled = ruleColumns(line); ruled > 0 && m_runLines > 0) {
            if (columns == 0)
                rows = 1; // The heading row above. The row of hyphens itself is not drawn.
            columns = std::max(columns, ruled);
        }
        if (m_closed + qint64(columns) * rows > kPanelCells)
            return false;
        m_columns = columns;
        m_rows = rows;
        ++m_runLines;
        return true;
    }

private:
    int m_closed = 0;   ///< Cells of tables that have ended.
    int m_columns = 0;  ///< Of the widest table since the last empty line. 0 without a table.
    int m_rows = 0;     ///< Lines since that table's heading row, the row of hyphens left out.
    int m_runLines = 0; ///< Lines since the last empty line.
};

} // namespace

PanelExcerpt panelExcerpt(const QString &text)
{
    const qsizetype limit = std::min(text.size(), kPanelChars);
    qsizetype taken = 0; // Always at the start of a line.
    int lines = 0;
    Cells cells;
    while (taken < text.size()) {
        qsizetype end = taken;
        while (end < limit && text[end] != u'\n' && text[end] != u'\r')
            ++end;
        const QStringView line = QStringView(text).mid(taken, end - taken);
        lines += std::max(1, listsOpened(line));
        if (lines > kPanelLines)
            break;
        if (end == limit && limit < text.size()) {
            // The line goes on past what a panel shows. The start of the first line is better
            // than an empty panel.
            if (taken == 0)
                return {clipped(text, kPanelChars), true};
            break;
        }
        if (!cells.take(line))
            break;
        taken = end;
        if (taken < text.size())
            taken += text[taken] == u'\r' && taken + 1 < text.size() && text[taken + 1] == u'\n' ? 2 : 1;
    }
    if (taken == text.size())
        return {text, false};
    return {text.first(taken), true};
}

void readPanelMarkdown(QTextDocument &document, const QString &markdown)
{
    document.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML);

    struct Picture {
        int position;
        int length;
        QString description;
        QTextCharFormat format;
    };
    QList<Picture> pictures;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.charFormat().isImageFormat()) {
                pictures.append({fragment.position(), fragment.length(),
                                 fragment.charFormat().stringProperty(QTextFormat::ImageAltText), block.charFormat()});
            }
        }
    }
    // From the end, so that the positions before an edit stay true.
    QTextCursor cursor(&document);
    for (auto picture = pictures.crbegin(); picture != pictures.crend(); ++picture) {
        cursor.setPosition(picture->position);
        cursor.setPosition(picture->position + picture->length, QTextCursor::KeepAnchor);
        // Pictures alike that stand together are one piece of the document.
        cursor.insertText(picture->description.repeated(picture->length), picture->format);
    }
}

} // namespace lectern::plugins
