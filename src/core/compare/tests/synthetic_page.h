// SPDX-License-Identifier: GPL-3.0-or-later
// Builds PageText values by hand for tests, keeping the invariants stated in base/types.h.
#pragma once

#include "base/types.h"

#include <memory>

namespace lectern::testing {

inline constexpr double kCharWidth = 5.0;
inline constexpr double kLineHeight = 12.0;
inline constexpr double kMargin = 36.0;

/// One page holding `lines` in order. Whitespace inside a line collapses to one ' ', every
/// line ends with '\n', and every character, separators included, gets one box.
inline PageText makePage(PageIndex page, const QStringList &lines)
{
    PageText t;
    t.page = page;
    t.pageSize = QSizeF(420, 595);
    QRectF all;
    for (int l = 0; l < lines.size(); ++l) {
        const QString line = lines[l].simplified();
        const double top = kMargin + l * kLineHeight;
        TextLine textLine;
        textLine.begin = int(t.text.size());
        for (int c = 0; c < line.size(); ++c) {
            const double left = kMargin + c * kCharWidth;
            t.text += line[c];
            t.boxes += line[c] == QLatin1Char(' ') ? QRectF(left + kCharWidth / 2 - 0.5, top, 1, kLineHeight)
                                                   : QRectF(left, top, kCharWidth, kLineHeight);
        }
        t.text += QLatin1Char('\n');
        t.boxes += QRectF(kMargin + line.size() * kCharWidth, top, 1, kLineHeight);
        textLine.end = int(t.text.size());
        textLine.box = QRectF(kMargin, top, std::max<qsizetype>(line.size(), 1) * kCharWidth, kLineHeight);
        all = all.united(textLine.box);
        t.lines += textLine;
    }
    if (!t.lines.isEmpty())
        t.blocks += TextBlock{0, int(t.lines.size()), all};
    return t;
}

/// A document holding `words` in reading order, `wordsPerLine` to a line and `linesPerPage`
/// to a page.
inline QVector<PageTextPtr> makeDocument(const QStringList &words, int wordsPerLine, int linesPerPage)
{
    QVector<PageTextPtr> pages;
    QStringList lines;
    const auto flushPage = [&] {
        pages += std::make_shared<const PageText>(makePage(PageIndex(pages.size()), lines));
        lines.clear();
    };
    for (qsizetype i = 0; i < words.size(); i += wordsPerLine) {
        lines += words.mid(i, wordsPerLine).join(QLatin1Char(' '));
        if (lines.size() == linesPerPage)
            flushPage();
    }
    if (!lines.isEmpty())
        flushPage();
    return pages;
}

} // namespace lectern::testing
