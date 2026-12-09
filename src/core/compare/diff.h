// Word-level comparison of two documents. Pure functions.
#pragma once

#include "base/types.h"

namespace lectern::compare {

/// What changed, expressed as ranges to mark on each side.
struct DocumentDiff {
    QVector<TextRange> removed; ///< Ranges of the left document that are not in the right one.
    QVector<TextRange> added;   ///< Ranges of the right document that are not in the left one.
    int unchangedWords = 0;
    int removedWords = 0;
    int addedWords = 0;

    bool identical() const { return removed.isEmpty() && added.isEmpty(); }
};

/// Compares the words of two documents in reading order, ignoring differences in whitespace,
/// line breaks and page breaks. Adjacent changed words on the same line of the same page merge
/// into one range. Pages may be null (unread) and count as empty.
///
/// The comparison is a shortest-edit-script diff over the whole word sequence, so text that
/// moved to another page because of an insertion is not reported as changed.
DocumentDiff diffDocuments(const QVector<PageTextPtr> &left, const QVector<PageTextPtr> &right);

/// A place in the comparison where the two sides differ, for next/previous navigation.
struct Change {
    PageIndex leftPage = -1;  ///< -1 when the change only adds text on the right.
    PageIndex rightPage = -1; ///< -1 when the change only removes text from the left.
    int leftBegin = 0;        ///< Start of the change on the left page, or of the text after it.
    int rightBegin = 0;
};

/// The changes of a diff in document order. A removal and the addition that replaces it are
/// one change.
QVector<Change> changes(const DocumentDiff &diff);

} // namespace lectern::compare
