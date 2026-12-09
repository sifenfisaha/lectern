// SPDX-License-Identifier: GPL-3.0-or-later
#include "compare_result.h"

#include "compare/diff.h"

#include <algorithm>
#include <vector>

namespace lectern {

namespace {

constexpr int kContextWords = 6;
constexpr int kContextChars = 40;
constexpr int kChangedChars = 160;
const QString kEllipsis = QStringLiteral("…");

struct Word {
    PageIndex page;
    int begin;
    int end;
};

/// One document as a run of words, with the ones the diff marked.
struct Side {
    const QVector<PageTextPtr> &pages;
    QVector<Word> words;
    std::vector<bool> changed;

    qsizetype size() const { return words.size(); }

    QStringView textOf(qsizetype word) const
    {
        const Word &w = words[word];
        return QStringView(pages[w.page]->text).mid(w.begin, w.end - w.begin);
    }

    TextRange rangeOf(qsizetype word) const
    {
        const Word &w = words[word];
        return {w.page, w.begin, w.end};
    }

    /// The top of the line that holds a word.
    ComparePoint pointOf(qsizetype word) const
    {
        const Word &w = words[word];
        const QVector<TextLine> &lines = pages[w.page]->lines;
        auto line = std::upper_bound(lines.cbegin(), lines.cend(), w.begin,
                                     [](int begin, const TextLine &l) { return begin < l.begin; });
        if (line == lines.cbegin())
            return {w.page, 0.0};
        return {w.page, std::prev(line)->box.top()};
    }

    /// The words [from, to) as one line of text, cut after `limit` characters.
    QString join(qsizetype from, qsizetype to, int limit) const
    {
        QString out;
        for (qsizetype k = from; k < to; ++k) {
            if (out.size() >= limit) {
                out += kEllipsis;
                break;
            }
            if (!out.isEmpty())
                out += QLatin1Char(' ');
            out += textOf(k);
        }
        return out;
    }

    /// A few unchanged-looking words before `at`, with an ellipsis when more come before them.
    QString lead(qsizetype at) const
    {
        qsizetype from = at;
        qsizetype chars = 0;
        while (from > 0 && at - from < kContextWords && chars < kContextChars)
            chars += textOf(--from).size() + 1;
        const QString text = join(from, at, kContextChars * 2);
        return from > 0 && !text.isEmpty() ? kEllipsis + text : text;
    }

    /// A few words from `at` on, with an ellipsis when more follow.
    QString tail(qsizetype at) const
    {
        qsizetype to = at;
        qsizetype chars = 0;
        while (to < size() && to - at < kContextWords && chars < kContextChars)
            chars += textOf(to++).size() + 1;
        const QString text = join(at, to, kContextChars * 2);
        return to < size() && !text.isEmpty() ? text + kEllipsis : text;
    }

    /// The nearest real word to an index, or -1 for a side without words.
    qsizetype clampWord(qsizetype word) const { return size() == 0 ? -1 : std::clamp<qsizetype>(word, 0, size() - 1); }
};

// The same split as compare::diffDocuments: runs of non-space characters, page by page.
QVector<Word> wordsOf(const QVector<PageTextPtr> &pages)
{
    QVector<Word> words;
    for (PageIndex page = 0; page < pages.size(); ++page) {
        if (!pages[page])
            continue;
        const QString &text = pages[page]->text;
        const int size = int(text.size());
        for (int i = 0; i < size;) {
            if (text[i].isSpace()) {
                ++i;
                continue;
            }
            const int begin = i;
            while (i < size && !text[i].isSpace())
                ++i;
            words.append({page, begin, i});
        }
    }
    return words;
}

// Flags the words inside the ranges. Words and ranges are both in reading order.
std::vector<bool> changedWords(const QVector<Word> &words, const QVector<TextRange> &ranges)
{
    std::vector<bool> changed(words.size(), false);
    qsizetype r = 0;
    for (qsizetype i = 0; i < words.size(); ++i) {
        const Word &w = words[i];
        while (r < ranges.size()
               && (ranges[r].page < w.page || (ranges[r].page == w.page && ranges[r].end <= w.begin)))
            ++r;
        changed[i] = r < ranges.size() && ranges[r].page == w.page && ranges[r].begin <= w.begin
                     && w.end <= ranges[r].end;
    }
    return changed;
}

// Anchors must climb on both sides, so a line that repeats or goes back up (the second column of
// a page) is skipped. The lines around it still pin the passage.
void addAnchor(QVector<CompareAnchor> &anchors, const ComparePoint &left, const ComparePoint &right)
{
    if (!anchors.isEmpty() && (left <= anchors.last().left || right <= anchors.last().right))
        return;
    anchors.append({left, right});
}

void describe(CompareEntry &entry, const Side &side, qsizetype from, qsizetype to, bool isLeft)
{
    const QVector<TextRange> &ranges = isLeft ? entry.removed : entry.added;
    // An insertion on the other side has no words here: look at the word before the gap.
    const qsizetype word = side.clampWord(to > from ? from : from - 1);
    TextRange spot = !ranges.isEmpty() ? ranges.first() : word >= 0 ? side.rangeOf(word) : TextRange{0, 0, 0};
    ComparePoint at = word >= 0 ? side.pointOf(word) : ComparePoint{};
    CompareSnippet snippet{side.lead(from), side.join(from, to, kChangedChars), side.tail(to)};
    (isLeft ? entry.leftSpot : entry.rightSpot) = spot;
    (isLeft ? entry.leftAt : entry.rightAt) = at;
    (isLeft ? entry.before : entry.after) = std::move(snippet);
}

} // namespace

CompareResult buildCompareResult(const QVector<PageTextPtr> &left, const QVector<PageTextPtr> &right)
{
    const compare::DocumentDiff diff = compare::diffDocuments(left, right);
    CompareResult result;
    result.removedWords = diff.removedWords;
    result.addedWords = diff.addedWords;

    int changes = 0;
    for (int id : diff.removedChange)
        changes = std::max(changes, id + 1);
    for (int id : diff.addedChange)
        changes = std::max(changes, id + 1);
    result.entries.resize(changes);
    for (qsizetype i = 0; i < diff.removed.size() && i < diff.removedChange.size(); ++i)
        result.entries[diff.removedChange[i]].removed.append(diff.removed[i]);
    for (qsizetype i = 0; i < diff.added.size() && i < diff.addedChange.size(); ++i)
        result.entries[diff.addedChange[i]].added.append(diff.added[i]);

    Side a{left, wordsOf(left), {}};
    Side b{right, wordsOf(right), {}};
    a.changed = changedWords(a.words, diff.removed);
    b.changed = changedWords(b.words, diff.added);

    // Walk both sides in step, as the diff does: unchanged words pair up in order, and each
    // stretch between two pairs is one change.
    const qsizetype na = a.size(), nb = b.size();
    qsizetype i = 0, j = 0;
    int change = 0;
    int pairs = 0;
    while (i < na || j < nb) {
        if (i < na && j < nb && !a.changed[i] && !b.changed[j]) {
            addAnchor(result.anchors, a.pointOf(i), b.pointOf(j));
            ++i, ++j, ++pairs;
            continue;
        }
        const qsizetype i0 = i, j0 = j;
        while (i < na && a.changed[i])
            ++i;
        while (j < nb && b.changed[j])
            ++j;
        if (i == i0 && j == j0)
            break; // One side ran out of unchanged words: the walk lost step with the diff.
        if (change < result.entries.size()) {
            describe(result.entries[change], a, i0, i, true);
            describe(result.entries[change], b, j0, j, false);
        }
        ++change;
    }
    // Out of step, the pairs would tie unrelated lines together. Relative scrolling is safer.
    if (change != result.entries.size() || pairs != diff.unchangedWords)
        result.anchors.clear();
    return result;
}

CompareResult mirrored(CompareResult result)
{
    std::swap(result.removedWords, result.addedWords);
    for (CompareEntry &entry : result.entries) {
        std::swap(entry.removed, entry.added);
        std::swap(entry.leftSpot, entry.rightSpot);
        std::swap(entry.leftAt, entry.rightAt);
        std::swap(entry.before, entry.after);
    }
    for (CompareAnchor &anchor : result.anchors)
        std::swap(anchor.left, anchor.right);
    return result;
}

} // namespace lectern
