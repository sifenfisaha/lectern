// SPDX-License-Identifier: GPL-3.0-or-later
#include "text/page_text.h"

#include <QTextBoundaryFinder>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>

namespace lectern::text {

using namespace Qt::StringLiterals;

namespace {

// Layout thresholds, in multiples of a word box height (about 1.1 em in most fonts).
constexpr double kColumnGap = 0.75;  // LaTeX's default 10pt column gap at 10pt type is 0.9 heights.
constexpr double kRowGap = 3.0;      // A single row splits only at a gap wider than any justified space.
constexpr double kColumnWidth = 4.0; // Narrower "columns" are list labels or line numbers: they stay in their rows.
constexpr double kBlockGap = 0.6;    // Line spacing stays below this, paragraph spacing above.
constexpr double kSameSize = 0.15;   // A larger change in height is a change of font size.
constexpr double kTightGap = 0.25;   // Words the engine did not space apart and that nearly touch stay joined.
constexpr double kHeading = 1.15;    // How much taller than the body text a heading is.
constexpr double kSameLevel = 0.95;  // Heading sizes within 5% of each other are one outline level.

constexpr double kInf = std::numeric_limits<double>::infinity();

/// A RawWord after validation: finite boxes, positive height, one box per character, no whitespace.
struct Word {
    QString text;
    QVector<QRectF> chars;
    QRectF box;
    bool spaceAfter = false;
};

struct Line {
    QVector<int> words; ///< Left to right.
    QRectF box;
    double size = 0;    ///< Median word height.
};

using Ids = QVector<int>;

bool isFinite(const QRectF &r)
{
    return std::isfinite(r.x()) && std::isfinite(r.y()) && std::isfinite(r.width()) && std::isfinite(r.height());
}

QRectF unite(const QRectF &a, const QRectF &b)
{
    return QRectF(QPointF(std::min(a.left(), b.left()), std::min(a.top(), b.top())),
                  QPointF(std::max(a.right(), b.right()), std::max(a.bottom(), b.bottom())));
}

QRectF unite(const QVector<QRectF> &rects, int begin, int end)
{
    QRectF out = rects[begin];
    for (int i = begin + 1; i < end; ++i)
        out = unite(out, rects[i]);
    return out;
}

double median(QVector<double> values)
{
    if (values.isEmpty())
        return 0;
    const auto mid = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), mid, values.end());
    return *mid;
}

double medianHeight(const QVector<Word> &words, const Ids &ids)
{
    QVector<double> heights;
    heights.reserve(ids.size());
    for (int id : ids)
        heights.push_back(words[id].box.height());
    return median(std::move(heights));
}

QVector<Word> clean(const QVector<RawWord> &raw)
{
    QVector<Word> out;
    out.reserve(raw.size());
    for (const RawWord &w : raw) {
        const int n = int(w.text.size());
        if (n == 0)
            continue;
        const bool charsUsable =
            w.charBoxes.size() == n && std::all_of(w.charBoxes.begin(), w.charBoxes.end(), isFinite);
        QVector<QRectF> chars;
        chars.reserve(n);
        if (charsUsable) {
            for (const QRectF &r : w.charBoxes)
                chars.push_back(r.normalized());
        }
        QRectF box = w.box.normalized();
        if (!isFinite(box) || box.height() <= 0) {
            if (!charsUsable)
                continue;
            box = unite(chars, 0, n);
            if (box.height() <= 0)
                continue;
        }
        if (!charsUsable) {
            const double step = box.width() / n;
            for (int i = 0; i < n; ++i)
                chars.push_back(QRectF(box.left() + i * step, box.top(), step, box.height()));
        }

        // Whitespace inside a word would break the one-space-between-words invariant, so it splits.
        int start = -1;
        for (int i = 0; i <= n; ++i) {
            const bool space = i == n || w.text[i].isSpace();
            if (!space && start < 0) {
                start = i;
            } else if (space && start >= 0) {
                Word piece;
                piece.text = w.text.mid(start, i - start);
                piece.chars = chars.mid(start, i - start);
                const QRectF span = unite(chars, start, i);
                piece.box = unite(QRectF(QPointF(span.left(), box.top()), QPointF(span.right(), box.bottom())), span);
                if (start == 0 && i == n)
                    piece.box = unite(piece.box, box);
                piece.spaceAfter = i < n || w.spaceAfter;
                out.push_back(std::move(piece));
                start = -1;
            }
        }
    }
    return out;
}

// An interval of one axis covered by words, with the height of the tallest word at each end.
struct Run {
    double lo = 0;
    double hi = 0;
    double loHeight = 0;
    double hiHeight = 0;
};

// Sorted, disjoint runs covered by the given runs. Touching runs merge.
QVector<Run> merge(QVector<Run> runs)
{
    std::sort(runs.begin(), runs.end(), [](const Run &a, const Run &b) { return a.lo < b.lo; });
    QVector<Run> out;
    out.reserve(runs.size());
    for (const Run &s : runs) {
        if (out.isEmpty() || s.lo > out.back().hi) {
            out.push_back(s);
            continue;
        }
        Run &r = out.back();
        if (s.lo == r.lo)
            r.loHeight = std::max(r.loHeight, s.loHeight);
        if (s.hi > r.hi) {
            r.hi = s.hi;
            r.hiHeight = s.hiHeight;
        } else if (s.hi == r.hi) {
            r.hiHeight = std::max(r.hiHeight, s.hiHeight);
        }
    }
    return out;
}

// What finding the gutters of a set of words needs: the x runs its words cover, and how many
// rows it holds, counted up to three. Two profiles of sets that do not share a row combine
// without going back to the words, which keeps band merging linear.
struct Profile {
    QVector<Run> runs;
    int rows = 0;
};

Profile profile(const QVector<Word> &words, const Ids &ids, double height)
{
    Profile p;
    QVector<Run> spans;
    QVector<double> centres;
    spans.reserve(ids.size());
    centres.reserve(ids.size());
    for (int id : ids) {
        const QRectF &b = words[id].box;
        spans.push_back({b.left(), b.right(), b.height(), b.height()});
        centres.push_back(b.center().y());
    }
    p.runs = merge(std::move(spans));
    // A new row starts wherever the sorted word centres step down by more than half a height.
    std::sort(centres.begin(), centres.end());
    p.rows = centres.isEmpty() ? 0 : 1;
    for (int i = 1; i < centres.size() && p.rows < 3; ++i) {
        if (centres[i] - centres[i - 1] > 0.5 * height)
            ++p.rows;
    }
    return p;
}

Profile unite(const Profile &a, const Profile &b)
{
    return {merge(a.runs + b.runs), std::min(3, a.rows + b.rows)};
}

struct Gutters {
    QVector<double> cuts; ///< x positions where the set splits into columns, left to right.
    bool possible = false; ///< A narrow gap that more rows could confirm as a gutter.
};

// Where a set of words splits into columns: empty vertical strips that run its full height.
// A strip is measured against the words beside it, so a big title's word spaces never pass for a
// gutter next to small body text. A strip narrower than kRowGap needs three rows of evidence,
// because two justified rows can line up wide spaces by chance. Parts narrower than a column are
// list labels or line numbers and stay attached to their rows. `height` is the median word height.
Gutters gutters(const Profile &p, double height)
{
    struct Gap {
        double lo;
        double hi;
        double beside; ///< Height of the tallest word that touches the gap.
    };
    QVector<Gap> gaps;
    for (int i = 1; i < p.runs.size(); ++i) {
        const Gap g{p.runs[i - 1].hi, p.runs[i].lo, std::max(p.runs[i - 1].hiHeight, p.runs[i].loHeight)};
        if (g.hi - g.lo >= kColumnGap * g.beside)
            gaps.push_back(g);
    }

    for (;;) {
        int narrow = -1;
        for (int k = 0; k <= gaps.size() && narrow < 0 && !gaps.isEmpty(); ++k) {
            const double from = k == 0 ? p.runs.front().lo : gaps[k - 1].hi;
            const double to = k == gaps.size() ? p.runs.back().hi : gaps[k].lo;
            if (to - from < kColumnWidth * height)
                narrow = k;
        }
        if (narrow < 0)
            break;
        // Drop the narrower of the gaps around the narrow part, joining it to that neighbour.
        int drop = narrow == gaps.size() ? narrow - 1 : narrow;
        if (narrow > 0 && narrow < gaps.size()
            && gaps[narrow - 1].hi - gaps[narrow - 1].lo < gaps[narrow].hi - gaps[narrow].lo)
            drop = narrow - 1;
        gaps.removeAt(drop);
    }

    Gutters out;
    for (const Gap &g : gaps) {
        if (p.rows >= 3 || g.hi - g.lo >= kRowGap * g.beside)
            out.cuts.push_back((g.lo + g.hi) / 2);
    }
    out.possible = out.cuts.size() < gaps.size();
    return out;
}

QVector<Ids> splitAt(const QVector<Word> &words, const Ids &ids, const QVector<double> &cuts)
{
    QVector<Ids> parts(cuts.size() + 1);
    for (int id : ids) {
        const double x = words[id].box.center().x();
        parts[std::upper_bound(cuts.begin(), cuts.end(), x) - cuts.begin()].push_back(id);
    }
    return parts;
}

// Splits at every horizontal strip that no word crosses, top to bottom.
QVector<Ids> bands(const QVector<Word> &words, const Ids &ids)
{
    QVector<Run> ys;
    ys.reserve(ids.size());
    for (int id : ids)
        ys.push_back({words[id].box.top(), words[id].box.bottom()});
    const QVector<Run> runs = merge(std::move(ys));
    QVector<Ids> out(runs.size());
    for (int id : ids) {
        const double top = words[id].box.top();
        const auto next = std::upper_bound(runs.begin(), runs.end(), top,
                                           [](double y, const Run &r) { return y < r.lo; });
        out[int(next - runs.begin()) - 1].push_back(id);
    }
    return out;
}

// Orders words by recursively cutting the page along empty strips; each leaf holds the rows of
// one column segment. Columns are cut before rows, so reading finishes one column before the
// next. A horizontal strip that happens to cross every column at once must not end the columns
// there, so consecutive bands are read as one group for as long as they share a gutter: only a
// strip next to something that spans the gutter, such as a full-width title, separates them.
void cut(const QVector<Word> &words, const Ids &ids, QVector<Ids> &leaves)
{
    if (ids.size() < 2) {
        leaves.push_back(ids);
        return;
    }
    const double height = medianHeight(words, ids);
    if (const Gutters g = gutters(profile(words, ids, height), height); !g.cuts.isEmpty()) {
        for (const Ids &part : splitAt(words, ids, g.cuts))
            cut(words, part, leaves);
        return;
    }
    const QVector<Ids> strips = bands(words, ids);
    if (strips.size() < 2) {
        leaves.push_back(ids);
        return;
    }
    QVector<Profile> profiles;
    profiles.reserve(strips.size());
    for (const Ids &strip : strips)
        profiles.push_back(profile(words, strip, height));
    for (int i = 0; i < strips.size();) {
        Profile merged = profiles[i];
        QVector<double> groupCuts;
        int last = i;
        for (int k = i + 1; k < strips.size(); ++k) {
            merged = unite(merged, profiles[k]);
            Gutters g = gutters(merged, height);
            if (g.cuts.isEmpty() && !g.possible)
                break;
            if (!g.cuts.isEmpty()) {
                groupCuts = std::move(g.cuts);
                last = k;
            }
        }
        if (groupCuts.isEmpty()) {
            cut(words, strips[i], leaves);
        } else {
            Ids group;
            for (int k = i; k <= last; ++k)
                group += strips[k];
            for (const Ids &part : splitAt(words, group, groupCuts))
                cut(words, part, leaves);
        }
        i = last + 1;
    }
}

// Rows of one leaf, top to bottom. A word joins the current row when it overlaps the row
// vertically by half the smaller height, which keeps superscripts on their line.
void appendLines(const QVector<Word> &words, Ids ids, QVector<Line> &lines)
{
    std::sort(ids.begin(), ids.end(),
              [&](int a, int b) { return words[a].box.center().y() < words[b].box.center().y(); });
    QVector<Ids> rows;
    double top = 0;
    double bottom = 0;
    for (int id : ids) {
        const QRectF &b = words[id].box;
        const double overlap = std::min(bottom, b.bottom()) - std::max(top, b.top());
        if (!rows.isEmpty() && overlap >= 0.5 * std::min(bottom - top, b.height())) {
            rows.back().push_back(id);
            top = std::min(top, b.top());
            bottom = std::max(bottom, b.bottom());
        } else {
            rows.push_back({id});
            top = b.top();
            bottom = b.bottom();
        }
    }
    for (Ids &row : rows) {
        std::sort(row.begin(), row.end(), [&](int a, int b) { return words[a].box.left() < words[b].box.left(); });
        Line line;
        line.box = words[row.front()].box;
        for (int id : row) {
            line.box = unite(line.box, words[id].box);
            line.box = unite(line.box, unite(words[id].chars, 0, int(words[id].chars.size())));
        }
        line.size = medianHeight(words, row);
        line.words = std::move(row);
        lines.push_back(std::move(line));
    }
}

// Whether `next`, the line after `line` in reading order, continues the same block.
bool continuesBlock(const Line &line, const Line &next)
{
    const double size = std::max(line.size, next.size);
    return std::abs(line.size - next.size) <= kSameSize * size
        && next.box.center().y() > line.box.center().y() + 0.5 * size
        && next.box.top() - line.box.bottom() <= kBlockGap * size
        && next.box.left() < line.box.right() && line.box.left() < next.box.right();
}

int lineOf(const PageText &text, int index)
{
    const auto next = std::upper_bound(text.lines.begin(), text.lines.end(), index,
                                       [](int i, const TextLine &line) { return i < line.begin; });
    return int(next - text.lines.begin()) - 1;
}

int blockBegin(const PageText &text, const TextBlock &block)
{
    return text.lines[block.beginLine].begin;
}

// End of the block's text, before its final '\n'.
int blockEnd(const PageText &text, const TextBlock &block)
{
    return text.lines[block.endLine - 1].end - 1;
}

double distance(const QRectF &r, const QPointF &p)
{
    const double dx = std::max({r.left() - p.x(), 0.0, p.x() - r.right()});
    const double dy = std::max({r.top() - p.y(), 0.0, p.y() - r.bottom()});
    return std::hypot(dx, dy);
}

// The caret position on `line` nearest to `x`: the closest character edge.
int boundaryAt(const PageText &text, const TextLine &line, double x)
{
    int best = line.begin;
    double bestDistance = kInf;
    for (int i = line.begin; i < line.end - 1; ++i) {
        const QRectF &r = text.boxes[i];
        if (const double d = std::abs(x - r.left()); d < bestDistance) {
            bestDistance = d;
            best = i;
        }
        if (const double d = std::abs(x - r.right()); d < bestDistance) {
            bestDistance = d;
            best = i + 1;
        }
    }
    return best;
}

// The character next to the caret nearest to `point`, on the side the point lies.
int characterNear(const PageText &text, const QPointF &point)
{
    const int caret = caretAt(text, point);
    const TextLine &line = text.lines[lineOf(text, caret)];
    if (caret == line.end - 1)
        return caret - 1;
    if (caret == line.begin)
        return caret;
    return point.x() < text.boxes[caret].left() ? caret - 1 : caret;
}

bool isHyphen(QChar c)
{
    return c == u'-' || c == QChar(0x00AD) || c == QChar(0x2010);
}

bool isClosing(QChar c)
{
    return c == u'"' || c == u'\'' || c == u')' || c == u']' || c == QChar(0x2019) || c == QChar(0x201D)
        || c == QChar(0x00BB);
}

bool isOpening(QChar c)
{
    return c == u'"' || c == u'\'' || c == u'(' || c == u'[' || c == QChar(0x2018) || c == QChar(0x201C)
        || c == QChar(0x00AB);
}

// Whether the '.' at `dot` closes an abbreviation or an initial rather than a sentence.
bool endsAbbreviation(const QString &s, int from, int dot)
{
    static const QStringList abbreviations = {
        u"al"_s,  u"approx"_s, u"ca"_s,  u"cf"_s,  u"ch"_s,  u"dr"_s,   u"e.g"_s, u"eq"_s,  u"eqs"_s, u"fig"_s,
        u"figs"_s, u"i.e"_s,   u"jr"_s,  u"mr"_s,  u"mrs"_s, u"ms"_s,   u"pp"_s,  u"prof"_s, u"ref"_s, u"refs"_s,
        u"sec"_s, u"sr"_s,     u"st"_s,  u"tab"_s, u"viz"_s, u"vol"_s,  u"vs"_s,
    };
    int begin = dot;
    while (begin > from && !s[begin - 1].isSpace())
        --begin;
    while (begin < dot && isOpening(s[begin]))
        ++begin;
    const QString token = s.mid(begin, dot - begin);
    if (token.size() == 1 && token[0].isUpper())
        return true;
    return abbreviations.contains(token.toLower());
}

// If a sentence ends with the character at `i`, the index just past it (and any closing quote or
// bracket); otherwise -1. `from` and `limit` bound the block.
int sentenceEnd(const QString &s, int i, int from, int limit)
{
    const QChar c = s[i];
    if (c != u'.' && c != u'!' && c != u'?')
        return -1;
    int end = i + 1;
    while (end < limit && isClosing(s[end]))
        ++end;
    int next = end;
    if (next >= limit || !s[next].isSpace())
        return -1;
    while (next < limit && s[next].isSpace())
        ++next;
    while (next < limit && isOpening(s[next]))
        ++next;
    if (next >= limit || !(s[next].isUpper() || s[next].isDigit()))
        return -1;
    if (c == u'.' && endsAbbreviation(s, from, i))
        return -1;
    return end;
}

// Median glyph height of [begin, end), separators excluded. A slim page has no character boxes,
// so the height of the line that holds `begin` stands in.
double glyphSize(const PageText &text, int begin, int end)
{
    if (!text.hasGeometry()) {
        const int line = lineOf(text, begin);
        return line >= 0 && line < text.lines.size() ? text.lines[line].box.height() : 0.0;
    }
    QVector<double> heights;
    heights.reserve(end - begin);
    for (int i = begin; i < end; ++i) {
        if (!text.text[i].isSpace())
            heights.push_back(text.boxes[i].height());
    }
    return median(std::move(heights));
}

} // namespace

PageText buildPageText(PageIndex page, const QSizeF &pageSize, const QVector<RawWord> &raw, bool fromOcr)
{
    PageText out;
    out.page = page;
    out.pageSize = pageSize;
    out.fromOcr = fromOcr;

    const QVector<Word> words = clean(raw);
    if (words.isEmpty())
        return out;

    Ids all(words.size());
    std::iota(all.begin(), all.end(), 0);
    QVector<Ids> leaves;
    cut(words, all, leaves);
    QVector<Line> lines;
    for (const Ids &leaf : leaves)
        appendLines(words, leaf, lines);

    qsizetype length = 0;
    for (const Word &w : words)
        length += w.text.size() + 1;
    out.text.reserve(length);
    out.boxes.reserve(length);
    out.lines.reserve(lines.size());

    for (int i = 0; i < lines.size(); ++i) {
        const Line &line = lines[i];
        if (i == 0 || !continuesBlock(lines[i - 1], line)) {
            if (!out.blocks.isEmpty())
                out.blocks.back().endLine = i;
            out.blocks.push_back({i, i, line.box});
        } else {
            out.blocks.back().box = unite(out.blocks.back().box, line.box);
        }

        const int begin = int(out.text.size());
        for (int k = 0; k < line.words.size(); ++k) {
            const Word &word = words[line.words[k]];
            if (k > 0) {
                const Word &previous = words[line.words[k - 1]];
                const double gap = word.box.left() - previous.box.right();
                if (previous.spaceAfter || gap > kTightGap * line.size) {
                    out.text += u' ';
                    out.boxes.push_back(QRectF(previous.box.right(), line.box.top(), std::max(gap, 0.0),
                                               line.box.height()));
                }
            }
            out.text += word.text;
            out.boxes += word.chars;
        }
        out.text += u'\n';
        out.boxes.push_back(QRectF(line.box.right(), line.box.top(), 0, line.box.height()));
        out.lines.push_back({begin, int(out.text.size()), line.box, int(out.blocks.size()) - 1});
    }
    out.blocks.back().endLine = int(lines.size());
    return out;
}

int caretAt(const PageText &text, const QPointF &point)
{
    if (text.lines.isEmpty())
        return 0;
    int block = 0;
    double best = kInf;
    for (int i = 0; i < text.blocks.size(); ++i) {
        if (const double d = distance(text.blocks[i].box, point); d < best) {
            best = d;
            block = i;
        }
    }
    // Within the block only height matters, so a point beside a short last line stays on it.
    const TextBlock &b = text.blocks[block];
    int line = b.beginLine;
    std::pair<double, double> nearest{kInf, kInf};
    for (int i = b.beginLine; i < b.endLine; ++i) {
        const QRectF &r = text.lines[i].box;
        const std::pair<double, double> d{std::max({r.top() - point.y(), 0.0, point.y() - r.bottom()}),
                                          std::abs(r.center().y() - point.y())};
        if (d < nearest) {
            nearest = d;
            line = i;
        }
    }
    return boundaryAt(text, text.lines[line], point.x());
}

int characterAt(const PageText &text, const QPointF &point)
{
    for (const TextLine &line : text.lines) {
        if (!line.box.contains(point))
            continue;
        for (int i = line.begin; i < line.end; ++i) {
            if (text.boxes[i].contains(point))
                return i;
        }
    }
    return -1;
}

TextRange unitAt(const PageText &text, int index, Granularity unit)
{
    const int size = int(text.text.size());
    if (index < 0 || index >= size) {
        const int at = std::clamp(index, 0, size);
        return {text.page, at, at};
    }
    const TextLine &line = text.lines[lineOf(text, index)];
    switch (unit) {
    case Granularity::Character:
        return {text.page, index, index + 1};
    case Granularity::Line:
        return {text.page, line.begin, line.end - 1};
    case Granularity::Block: {
        const TextBlock &block = text.blocks[line.block];
        return {text.page, blockBegin(text, block), blockEnd(text, block)};
    }
    case Granularity::Word:
        break;
    }
    if (text.text[index].isSpace())
        return {text.page, index, index};
    QTextBoundaryFinder finder(QTextBoundaryFinder::Word, text.text.constData() + line.begin, line.end - 1 - line.begin);
    finder.setPosition(index - line.begin);
    const qsizetype begin = finder.isAtBoundary() ? finder.position() : finder.toPreviousBoundary();
    finder.setPosition(index - line.begin);
    const qsizetype end = finder.toNextBoundary();
    return {text.page, line.begin + int(begin), line.begin + int(end)};
}

TextRange selectionBetween(const PageText &text, const QPointF &anchor, const QPointF &focus, Granularity unit)
{
    if (text.lines.isEmpty())
        return {text.page, 0, 0};
    if (unit == Granularity::Character) {
        const int a = caretAt(text, anchor);
        const int f = caretAt(text, focus);
        return {text.page, std::min(a, f), std::max(a, f)};
    }
    const int a = characterNear(text, anchor);
    const int f = characterNear(text, focus);
    const int lo = std::min(a, f);
    const int hi = std::max(a, f);
    const TextRange first = unitAt(text, lo, unit);
    const TextRange last = unitAt(text, hi, unit);
    return {text.page, first.isEmpty() ? lo : first.begin, last.isEmpty() ? hi : last.end};
}

QVector<QRectF> rectsFor(const PageText &text, int begin, int end)
{
    const int size = int(text.text.size());
    begin = std::clamp(begin, 0, size);
    end = std::clamp(end, 0, size);
    QVector<QRectF> rects;
    if (begin >= end)
        return rects;
    for (int i = lineOf(text, begin); i < text.lines.size() && text.lines[i].begin < end; ++i) {
        const TextLine &line = text.lines[i];
        const int from = std::max(begin, line.begin);
        const int to = std::min(end, line.end - 1);
        if (from >= to)
            continue;
        double left = kInf;
        double right = -kInf;
        for (int c = from; c < to; ++c) {
            left = std::min(left, text.boxes[c].left());
            right = std::max(right, text.boxes[c].right());
        }
        rects.push_back(QRectF(left, line.box.top(), right - left, line.box.height()));
    }
    return rects;
}

MappedText readableText(const PageText &text, int begin, int end)
{
    const int size = int(text.text.size());
    begin = std::clamp(begin, 0, size);
    end = std::clamp(end, 0, size);
    MappedText out;
    // A copy does not end in a line break.
    if (end > begin && text.text[end - 1] == u'\n')
        --end;
    if (begin >= end)
        return out;
    out.text.reserve(end - begin + 8);
    out.source.reserve(end - begin + 8);
    const auto append = [&](QChar c, int source) {
        out.text += c;
        out.source.push_back(source);
    };

    int line = lineOf(text, begin);
    for (int i = begin; i < end; ++i) {
        const QChar c = text.text[i];
        if (c != u'\n') {
            append(c, i);
            continue;
        }
        // The '\n' ends `line`; the trim above guarantees that the next line starts inside the range.
        const bool sameBlock = text.lines[line].block == text.lines[line + 1].block;
        const int lineBegin = text.lines[line].begin;
        ++line;
        if (!sameBlock) {
            append(u'\n', i);
            append(u'\n', i);
            continue;
        }
        const QChar next = text.text[i + 1];
        if (i - 1 >= begin && i - 2 >= lineBegin && isHyphen(text.text[i - 1]) && text.text[i - 2].isLetter()
            && next.isLetter()) {
            // "hyphen-" + "ated" joins without the hyphen; "Jean-" + "Paul" keeps it.
            if (next.isLower()) {
                out.text.chop(1);
                out.source.removeLast();
            }
            continue;
        }
        append(u' ', i);
    }
    return out;
}

QVector<TextRange> sentences(const PageText &text)
{
    QVector<TextRange> out;
    const QString &s = text.text;
    const auto push = [&](int begin, int end) {
        while (begin < end && s[begin].isSpace())
            ++begin;
        while (end > begin && s[end - 1].isSpace())
            --end;
        if (begin < end)
            out.push_back({text.page, begin, end});
    };
    for (const TextBlock &block : text.blocks) {
        const int from = blockBegin(text, block);
        const int limit = blockEnd(text, block);
        int start = from;
        for (int i = from; i < limit; ++i) {
            if (const int end = sentenceEnd(s, i, from, limit); end >= 0) {
                push(start, end);
                start = end;
                i = end - 1;
            }
        }
        push(start, limit);
    }
    return out;
}

int wordCount(const PageText &text)
{
    // A word is a run of non-space characters with at least one letter or digit in it.
    int count = 0;
    bool counted = false;
    for (const QChar c : text.text) {
        if (c.isSpace()) {
            counted = false;
        } else if (!counted && c.isLetterOrNumber()) {
            ++count;
            counted = true;
        }
    }
    return count;
}

QVector<OutlineNode> detectOutline(const QVector<PageTextPtr> &pages)
{
    // Body text is the glyph height that covers the most characters.
    std::map<int, qsizetype> histogram; // quarter points -> characters
    for (const PageTextPtr &page : pages) {
        if (!page)
            continue;
        for (const TextLine &line : page->lines)
            histogram[qRound(glyphSize(*page, line.begin, line.end) * 4)] += line.end - line.begin;
    }
    if (histogram.empty())
        return {};
    const double body =
        std::max_element(histogram.begin(), histogram.end(), [](const auto &a, const auto &b) {
            return a.second < b.second;
        })->first / 4.0;

    struct Heading {
        OutlineNode node;
        double size;
    };
    QVector<Heading> headings;
    for (int p = 0; p < pages.size(); ++p) {
        if (!pages[p])
            continue;
        const PageText &page = *pages[p];
        for (const TextBlock &block : page.blocks) {
            const int begin = blockBegin(page, block);
            const int end = blockEnd(page, block);
            const double size = glyphSize(page, begin, end);
            const QStringView title = QStringView(page.text).mid(begin, end - begin);
            if (size < kHeading * body || block.endLine - block.beginLine > 3 || title.size() > 150
                || std::none_of(title.begin(), title.end(), [](QChar c) { return c.isLetter(); }))
                continue;
            OutlineNode node;
            node.title = readableText(page, begin, end).text;
            node.page = page.page >= 0 ? page.page : p;
            node.top = block.box.top();
            headings.push_back({std::move(node), size});
        }
    }

    QVector<double> levels; // the largest size of each level, largest level first
    {
        QVector<double> sizes;
        for (const Heading &h : headings)
            sizes.push_back(h.size);
        std::sort(sizes.begin(), sizes.end(), std::greater<>());
        for (double s : sizes) {
            if (levels.isEmpty() || s < kSameLevel * levels.back())
                levels.push_back(s);
        }
    }

    QVector<OutlineNode> roots;
    QVector<int> openLevels; // levels of the open nodes, outermost first
    QVector<int> path;       // index of each open node among its siblings
    for (Heading &h : headings) {
        int level = 0;
        while (level + 1 < levels.size() && h.size < kSameLevel * levels[level])
            ++level;
        while (!openLevels.isEmpty() && openLevels.back() >= level) {
            openLevels.pop_back();
            path.pop_back();
        }
        QVector<OutlineNode> *siblings = &roots;
        for (int i : path)
            siblings = &(*siblings)[i].children;
        siblings->push_back(std::move(h.node));
        path.push_back(int(siblings->size()) - 1);
        openLevels.push_back(level);
    }
    return roots;
}

} // namespace lectern::text
