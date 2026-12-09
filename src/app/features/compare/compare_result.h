// SPDX-License-Identifier: GPL-3.0-or-later
// What the compare page shows, built from the text of two documents: one entry per change for
// the list and the marks, and the lines both documents share, which keep the two views on the
// same passage. Pure, so it runs on a worker thread.
#pragma once

#include "base/types.h"

namespace lectern {

/// A place down one document: a page and a distance from its top, in points.
struct ComparePoint {
    PageIndex page = 0;
    double y = 0.0;

    friend auto operator<=>(const ComparePoint &, const ComparePoint &) = default;
};

/// The top of a line of text that both documents share.
struct CompareAnchor {
    ComparePoint left;
    ComparePoint right;
};

/// The words around a change on one side, for the list.
struct CompareSnippet {
    QString lead;    ///< Unchanged words just before the change.
    QString changed; ///< The words this side lost or gained. Empty when this side has none.
    QString tail;    ///< Unchanged words just after the change.
};

/// One change: a removal, an addition, or a removal and the addition that replaces it.
struct CompareEntry {
    QVector<TextRange> removed; ///< On the left.
    QVector<TextRange> added;   ///< On the right.
    /// Where to look on each side: the first changed range, or the word before the gap where the
    /// other side's text would be.
    TextRange leftSpot;
    TextRange rightSpot;
    ComparePoint leftAt; ///< The top of the line that holds leftSpot.
    ComparePoint rightAt;
    CompareSnippet before; ///< The left side.
    CompareSnippet after;  ///< The right side.
};

struct CompareResult {
    int removedWords = 0;
    int addedWords = 0;
    QVector<CompareEntry> entries;  ///< In reading order.
    QVector<CompareAnchor> anchors; ///< Strictly increasing on both sides.
};

/// Diffs the words of two documents and lays the result out for the compare page.
CompareResult buildCompareResult(const QVector<PageTextPtr> &left, const QVector<PageTextPtr> &right);

/// The same comparison read the other way round: removals become additions.
CompareResult mirrored(CompareResult result);

} // namespace lectern
