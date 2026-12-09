// SPDX-License-Identifier: GPL-3.0-or-later
#include "compare/diff.h"

#include <QHash>

#include <algorithm>
#include <climits>
#include <vector>

namespace lectern::compare {
namespace {

// A middle-snake search gives up after this many steps from each end and splits at the furthest
// point it reached (the GNU diff heuristic). Below roughly twice this many edits in one stretch
// the script is the shortest; above it the cost of a stretch stays near n * kMaxCost instead of
// growing with the square of the edits.
constexpr int kMaxCost = 1024;

struct Word {
    PageIndex page;
    int begin;
    int end;
    int line; ///< Counts every line and page break before the word, so equal means same line.
    bool endsSentence;
};

struct Side {
    QVector<Word> words;
    std::vector<int> ids;
    std::vector<unsigned char> changed;
};

bool endsSentence(QStringView word)
{
    static const QString closers = QStringLiteral("\"')]}’”");
    static const QString enders = QStringLiteral(".!?:;");
    while (word.size() > 1 && closers.contains(word.back()))
        word.chop(1);
    return enders.contains(word.back());
}

Side tokenize(const QVector<PageTextPtr> &pages, QHash<QStringView, int> &vocabulary)
{
    Side side;
    int line = 0;
    for (PageIndex page = 0; page < pages.size(); ++page) {
        ++line;
        if (!pages[page])
            continue;
        const QString &text = pages[page]->text;
        const int size = int(text.size());
        for (int i = 0; i < size;) {
            if (text[i].isSpace()) {
                line += text[i] == QLatin1Char('\n');
                ++i;
                continue;
            }
            const int begin = i;
            while (i < size && !text[i].isSpace())
                ++i;
            const QStringView word(text.constData() + begin, i - begin);
            auto it = vocabulary.constFind(word);
            if (it == vocabulary.cend())
                it = vocabulary.insert(word, int(vocabulary.size()));
            side.words.append({page, begin, i, line, endsSentence(word)});
            side.ids.push_back(*it);
        }
    }
    side.changed.assign(side.ids.size(), 0);
    return side;
}

// Myers' linear-space O(ND) diff, after GNU diff's compareseq() and diag().
class Differ {
public:
    Differ(Side &a, Side &b)
        : m_a(a.ids), m_b(b.ids), m_changedA(a.changed), m_changedB(b.changed),
          m_forward(m_a.size() + m_b.size() + 3), m_backward(m_forward.size()), m_offset(int(m_b.size()) + 1)
    {
    }

    void run() { compare(0, int(m_a.size()), 0, int(m_b.size())); }

private:
    struct Point {
        int x;
        int y;
    };

    void compare(int xoff, int xlim, int yoff, int ylim)
    {
        for (;;) {
            while (xoff < xlim && yoff < ylim && m_a[xoff] == m_b[yoff])
                ++xoff, ++yoff;
            while (xoff < xlim && yoff < ylim && m_a[xlim - 1] == m_b[ylim - 1])
                --xlim, --ylim;
            if (xoff == xlim) {
                std::fill(m_changedB.begin() + yoff, m_changedB.begin() + ylim, 1);
                return;
            }
            if (yoff == ylim) {
                std::fill(m_changedA.begin() + xoff, m_changedA.begin() + xlim, 1);
                return;
            }
            // Recurse into the smaller half and loop on the larger, so the stack stays shallow.
            const Point mid = split(xoff, xlim, yoff, ylim);
            if ((mid.x - xoff) + (mid.y - yoff) < (xlim - mid.x) + (ylim - mid.y)) {
                compare(xoff, mid.x, yoff, mid.y);
                xoff = mid.x;
                yoff = mid.y;
            } else {
                compare(mid.x, xlim, mid.y, ylim);
                xlim = mid.x;
                ylim = mid.y;
            }
        }
    }

    Point split(int xoff, int xlim, int yoff, int ylim)
    {
        int *fd = m_forward.data() + m_offset;
        int *bd = m_backward.data() + m_offset;
        const int dmin = xoff - ylim;
        const int dmax = xlim - yoff;
        const int fmid = xoff - yoff;
        const int bmid = xlim - ylim;
        const bool odd = (fmid - bmid) & 1;
        int fmin = fmid, fmax = fmid, bmin = bmid, bmax = bmid;
        fd[fmid] = xoff;
        bd[bmid] = xlim;

        for (int cost = 1;; ++cost) {
            if (fmin > dmin)
                fd[--fmin - 1] = -1;
            else
                ++fmin;
            if (fmax < dmax)
                fd[++fmax + 1] = -1;
            else
                --fmax;
            for (int d = fmax; d >= fmin; d -= 2) {
                const int lo = fd[d - 1], hi = fd[d + 1];
                int x = lo >= hi ? lo + 1 : hi;
                int y = x - d;
                while (x < xlim && y < ylim && m_a[x] == m_b[y])
                    ++x, ++y;
                fd[d] = x;
                if (odd && bmin <= d && d <= bmax && bd[d] <= x)
                    return {x, y};
            }

            if (bmin > dmin)
                bd[--bmin - 1] = INT_MAX;
            else
                ++bmin;
            if (bmax < dmax)
                bd[++bmax + 1] = INT_MAX;
            else
                --bmax;
            for (int d = bmax; d >= bmin; d -= 2) {
                const int lo = bd[d - 1], hi = bd[d + 1];
                int x = lo < hi ? lo : hi - 1;
                int y = x - d;
                while (x > xoff && y > yoff && m_a[x - 1] == m_b[y - 1])
                    --x, --y;
                bd[d] = x;
                if (!odd && fmin <= d && d <= fmax && x <= fd[d])
                    return {x, y};
            }

            if (cost >= kMaxCost)
                return furthest(xoff, xlim, yoff, ylim, fmin, fmax, bmin, bmax);
        }
    }

    Point furthest(int xoff, int xlim, int yoff, int ylim, int fmin, int fmax, int bmin, int bmax) const
    {
        const int *fd = m_forward.data() + m_offset;
        const int *bd = m_backward.data() + m_offset;
        int forwardBest = -1, forwardX = 0;
        for (int d = fmax; d >= fmin; d -= 2) {
            int x = std::min(fd[d], xlim);
            int y = x - d;
            if (ylim < y)
                x = ylim + d, y = ylim;
            if (forwardBest < x + y)
                forwardBest = x + y, forwardX = x;
        }
        int backwardBest = INT_MAX, backwardX = 0;
        for (int d = bmax; d >= bmin; d -= 2) {
            int x = std::max(xoff, bd[d]);
            int y = x - d;
            if (y < yoff)
                x = yoff + d, y = yoff;
            if (x + y < backwardBest)
                backwardBest = x + y, backwardX = x;
        }
        if ((xlim + ylim) - backwardBest < forwardBest - (xoff + yoff))
            return {forwardX, forwardBest - forwardX};
        return {backwardX, backwardBest - backwardX};
    }

    const std::vector<int> &m_a;
    const std::vector<int> &m_b;
    std::vector<unsigned char> &m_changedA;
    std::vector<unsigned char> &m_changedB;
    std::vector<int> m_forward;
    std::vector<int> m_backward;
    int m_offset;
};

// An inserted or deleted run can often slide: "x A new ... four. A y" may be marked as
// "new ... four. A" or "A new ... four.". Both scripts are shortest, so pick the position a reader
// expects, the one whose last word ends a sentence, and otherwise keep the run where it is.
void alignRuns(Side &side)
{
    const int n = int(side.ids.size());
    auto &changed = side.changed;
    const auto &ids = side.ids;
    for (int i = 0; i < n;) {
        if (!changed[i]) {
            ++i;
            continue;
        }
        const int start = i;
        while (i < n && changed[i])
            ++i;
        const int length = i - start;
        std::fill(changed.begin() + start, changed.begin() + i, 0);

        int s = start, e = i;
        while (s > 0 && ids[s - 1] == ids[e - 1] && (s < 2 || !changed[s - 2]))
            --s, --e;
        int chosen = -1;
        for (;;) {
            if (chosen < 0 && side.words[e - 1].endsSentence)
                chosen = s;
            if (e < n && ids[s] == ids[e] && !changed[e] && (e + 1 >= n || !changed[e + 1]))
                ++s, ++e;
            else
                break;
        }
        if (chosen < 0)
            chosen = start;
        std::fill(changed.begin() + chosen, changed.begin() + chosen + length, 1);
        i = std::max(i, chosen + length);
    }
}

// Changed words that touch on one line become one range; `hunks` gives each word's change.
void collectRanges(const Side &side, const std::vector<int> &hunks, QVector<TextRange> &ranges,
                   QVector<int> &rangeChanges)
{
    const Word *last = nullptr;
    for (int i = 0; i < int(side.words.size()); ++i) {
        if (!side.changed[i]) {
            last = nullptr;
            continue;
        }
        const Word &word = side.words[i];
        if (last && last->line == word.line) {
            ranges.back().end = word.end;
        } else {
            ranges.append({word.page, word.begin, word.end});
            rangeChanges.append(hunks[i]);
        }
        last = &word;
    }
}

} // namespace

DocumentDiff diffDocuments(const QVector<PageTextPtr> &left, const QVector<PageTextPtr> &right)
{
    QHash<QStringView, int> vocabulary;
    Side a = tokenize(left, vocabulary);
    Side b = tokenize(right, vocabulary);
    Differ(a, b).run();
    alignRuns(a);
    alignRuns(b);

    // Walk both sides in step: matched words pair up in order, and each stretch between two
    // pairs is one change.
    DocumentDiff diff;
    std::vector<int> hunksA(a.ids.size(), -1), hunksB(b.ids.size(), -1);
    const int na = int(a.ids.size()), nb = int(b.ids.size());
    int change = 0;
    for (int i = 0, j = 0; i < na || j < nb;) {
        if (i < na && j < nb && !a.changed[i] && !b.changed[j]) {
            ++i, ++j, ++diff.unchangedWords;
            continue;
        }
        for (; i < na && a.changed[i]; ++i, ++diff.removedWords)
            hunksA[i] = change;
        for (; j < nb && b.changed[j]; ++j, ++diff.addedWords)
            hunksB[j] = change;
        ++change;
    }
    collectRanges(a, hunksA, diff.removed, diff.removedChange);
    collectRanges(b, hunksB, diff.added, diff.addedChange);
    return diff;
}

QVector<Change> changes(const DocumentDiff &diff)
{
    QVector<Change> result;
    if (diff.removedChange.size() != diff.removed.size() || diff.addedChange.size() != diff.added.size())
        return result;
    qsizetype r = 0, a = 0;
    while (r < diff.removed.size() || a < diff.added.size()) {
        const int id = std::min(r < diff.removed.size() ? diff.removedChange[r] : INT_MAX,
                                a < diff.added.size() ? diff.addedChange[a] : INT_MAX);
        Change change;
        if (r < diff.removed.size() && diff.removedChange[r] == id) {
            change.leftPage = diff.removed[r].page;
            change.leftBegin = diff.removed[r].begin;
            while (r < diff.removed.size() && diff.removedChange[r] == id)
                ++r;
        }
        if (a < diff.added.size() && diff.addedChange[a] == id) {
            change.rightPage = diff.added[a].page;
            change.rightBegin = diff.added[a].begin;
            while (a < diff.added.size() && diff.addedChange[a] == id)
                ++a;
        }
        result.append(change);
    }
    return result;
}

} // namespace lectern::compare
