// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdf/document.h"
#include "text/page_text.h"

#include <QElapsedTimer>
#include <QTest>

#include <algorithm>
#include <random>

using namespace lectern;
using namespace lectern::text;
using namespace Qt::StringLiterals;

namespace {

QString fixture(const char *name)
{
    return QStringLiteral(LECTERN_FIXTURES_DIR "/") + QLatin1String(name);
}

std::unique_ptr<pdf::View> openView(const char *name)
{
    auto view = pdf::View::open(fixture(name));
    if (!view)
        qFatal("cannot open fixture %s: %s", name, qPrintable(view.error().message));
    return std::move(*view);
}

struct Page {
    QVector<RawWord> words;
    PageText text;
};

Page load(const char *name, PageIndex page = 0)
{
    const auto view = openView(name);
    Page p;
    p.words = view->words(page);
    p.text = buildPageText(page, view->pageSize(page), p.words);
    return p;
}

// The blocks of tests/fixtures/src/twocol.html in the order a person reads them: the title, the
// left column top to bottom across the picture, then the right column.
const QStringList kTwoColumnBlocks = {
    u"Reading Machines: A Two Column Sample"_s,
    u"1 Introduction"_s,
    u"Alpha paragraph begins the left column. The quick brown fox jumps over the lazy dog while the careful "
    "reader follows each line from left to right. Selection must stay inside this column and never leak "
    "into the neighbouring one."_s,
    u"Second paragraph of the left column mentions the specification and continues with enough words to "
    "wrap across several lines so that the layout analysis has material to work with."_s,
    u"2 Method"_s,
    u"Bravo paragraph describes the method. We measure the time spent on every page, the speed in words "
    "per minute, and the history of sessions. See the results section for numbers."_s,
    u"Charlie paragraph follows the picture. Dark mode must leave the picture alone and recolor only the "
    "paper and the ink around it."_s,
    u"3 Results"_s,
    u"Delta paragraph reports results. Highlights, ink strokes and notes are saved inside the file, so "
    "any other reader can show them again later."_s,
    u"Echo paragraph closes the first page with a long sentence that keeps going and going until the "
    "column is finally full of text, which makes the right column start with fresh content."_s,
    u"4 Discussion"_s,
    u"Foxtrot paragraph opens the discussion. The reader keeps a list of flashcards made from selected "
    "text and schedules each card with spaced repetition."_s,
    u"Golf paragraph adds more filler text. Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed "
    "do eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, quis "
    "nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat."_s,
    u"Hotel paragraph continues. Duis aute irure dolor in reprehenderit in voluptate velit esse cillum "
    "dolore eu fugiat nulla pariatur. Excepteur sint occaecat cupidatat non proident, sunt in culpa qui "
    "officia deserunt mollit anim id est laborum."_s,
    u"5 Conclusion"_s,
    u"India paragraph concludes. A good reader stays out of the way and lets the text speak."_s,
};

// The first engine word with this text whose box satisfies `where`.
RawWord findWord(const QVector<RawWord> &words, const QString &text,
                 const std::function<bool(const QRectF &)> &where = {})
{
    for (const RawWord &word : words) {
        if (word.text == text && (!where || where(word.box)))
            return word;
    }
    qFatal("no word %s", qPrintable(text));
}

QString slice(const PageText &text, const TextRange &range)
{
    return text.text.mid(range.begin, range.length());
}

QString blockText(const PageText &text, int block)
{
    const TextBlock &b = text.blocks[block];
    return readableText(text, text.lines[b.beginLine].begin, text.lines[b.endLine - 1].end).text;
}

// The first violated PageText invariant, or an empty string.
QString invariantViolation(const PageText &t)
{
    if (t.text.size() != t.boxes.size())
        return u"text has %1 characters but %2 boxes"_s.arg(t.text.size()).arg(t.boxes.size());
    if (t.text.isEmpty())
        return t.lines.isEmpty() && t.blocks.isEmpty() ? QString() : u"empty text with lines"_s;
    if (t.lines.isEmpty() || t.lines.front().begin != 0 || t.lines.back().end != t.text.size())
        return u"lines do not start at 0 and end at the text's end"_s;
    for (int i = 0; i < t.lines.size(); ++i) {
        const TextLine &line = t.lines[i];
        if (i > 0 && line.begin != t.lines[i - 1].end)
            return u"line %1 does not start where line %2 ends"_s.arg(i).arg(i - 1);
        if (line.end - line.begin < 2)
            return u"line %1 holds no character"_s.arg(i);
        const QString body = t.text.mid(line.begin, line.end - line.begin - 1);
        if (t.text[line.end - 1] != u'\n' || body.contains(u'\n'))
            return u"line %1 does not end with its only newline"_s.arg(i);
        if (body.startsWith(u' ') || body.endsWith(u' ') || body.contains(u"  "_s))
            return u"line %1 has stray spaces: '%2'"_s.arg(i).arg(body);
        if (line.block < 0 || line.block >= t.blocks.size())
            return u"line %1 names block %2"_s.arg(i).arg(line.block);
    }
    if (t.blocks.front().beginLine != 0 || t.blocks.back().endLine != t.lines.size())
        return u"blocks do not cover all lines"_s;
    for (int b = 0; b < t.blocks.size(); ++b) {
        const TextBlock &block = t.blocks[b];
        if (b > 0 && block.beginLine != t.blocks[b - 1].endLine)
            return u"block %1 does not start where block %2 ends"_s.arg(b).arg(b - 1);
        if (block.endLine <= block.beginLine)
            return u"block %1 is empty"_s.arg(b);
        for (int i = block.beginLine; i < block.endLine; ++i) {
            if (t.lines[i].block != b)
                return u"line %1 is in block %2 but names block %3"_s.arg(i).arg(b).arg(t.lines[i].block);
        }
    }
    return {};
}

RawWord makeWord(const QString &text, double x, double y, double charWidth = 6.0, double height = 12.0)
{
    RawWord word;
    word.text = text;
    word.box = QRectF(x, y, charWidth * text.size(), height);
    for (int i = 0; i < text.size(); ++i)
        word.charBoxes.append(QRectF(x + i * charWidth, y, charWidth, height));
    word.spaceAfter = true;
    return word;
}

bool near(double a, double b)
{
    return std::abs(a - b) < 0.01;
}

} // namespace

class PageTextTest : public QObject {
    Q_OBJECT

private slots:
    void readsTwoColumnsInOrderAcrossAFigure()
    {
        const PageText text = load("twocol.pdf").text;
        const QStringList order = {u"Reading Machines"_s, u"Alpha paragraph"_s,   u"Second paragraph"_s,
                                   u"Bravo paragraph"_s,  u"Charlie paragraph"_s, u"Delta paragraph"_s,
                                   u"Echo paragraph"_s,   u"Foxtrot paragraph"_s, u"Golf paragraph"_s,
                                   u"Hotel paragraph"_s,  u"India paragraph"_s};
        qsizetype previous = -1;
        for (const QString &marker : order) {
            const qsizetype at = text.text.indexOf(marker);
            QVERIFY2(at > previous, qPrintable(marker));
            previous = at;
        }
    }

    void groupsEachParagraphIntoOneBlock()
    {
        const PageText text = load("twocol.pdf").text;
        QStringList blocks;
        for (int b = 0; b < text.blocks.size(); ++b)
            blocks << blockText(text, b);
        QCOMPARE(blocks, kTwoColumnBlocks);
    }

    void ignoresTheEngineWordOrder()
    {
        const Page page = load("twocol.pdf");
        QVector<RawWord> shuffled = page.words;
        std::shuffle(shuffled.begin(), shuffled.end(), std::mt19937(42));
        QCOMPARE(buildPageText(0, page.text.pageSize, shuffled).text, page.text.text);
        std::reverse(shuffled.begin(), shuffled.end());
        QCOMPARE(buildPageText(0, page.text.pageSize, shuffled).text, page.text.text);
    }

    void readsThreeColumns()
    {
        const PageText text = load("text/dense.pdf").text;
        qsizetype previous = -1;
        for (int n = 1; n <= 40; ++n) {
            const qsizetype at = text.text.indexOf(u"Para%1 "_s.arg(n, 2, 10, QChar(u'0')));
            QVERIFY2(at > previous, qPrintable(QString::number(n)));
            previous = at;
        }
    }

    void keepsABigTitleWhole()
    {
        // The title's 12pt spaces would part 12pt body text into columns, but next to 40pt
        // letters they are ordinary word spaces.
        const QVector<RawWord> words = {
            makeWord(u"Large"_s, 0, 10, 20, 40),     makeWord(u"Title"_s, 112, 10, 20, 40),
            makeWord(u"Words"_s, 224, 10, 20, 40),   makeWord(u"short"_s, 0, 60),
            makeWord(u"body"_s, 36, 60),             makeWord(u"line"_s, 66, 60),
            makeWord(u"more"_s, 0, 76),              makeWord(u"text"_s, 30, 76),
            makeWord(u"here"_s, 60, 76),
        };
        QCOMPARE(buildPageText(0, {}, words).text, u"Large Title Words\nshort body line\nmore text here\n"_s);
    }

    void keepsListLabelsWithTheirRows()
    {
        // Hanging labels leave an empty strip down the page, but a column of labels is too narrow
        // to read on its own.
        const QVector<RawWord> words = {
            makeWord(u"[1]"_s, 0, 0),       makeWord(u"First"_s, 30, 0),  makeWord(u"reference"_s, 66, 0),
            makeWord(u"continues"_s, 30, 16), makeWord(u"here"_s, 90, 16),
            makeWord(u"[2]"_s, 0, 32),      makeWord(u"Second"_s, 30, 32), makeWord(u"reference"_s, 72, 32),
            makeWord(u"continues"_s, 30, 48), makeWord(u"again"_s, 90, 48),
        };
        QCOMPARE(buildPageText(0, {}, words).text,
                 u"[1] First reference\ncontinues here\n[2] Second reference\ncontinues again\n"_s);
    }

    void readsFarApartLinesAsColumns()
    {
        // Two rows are too few to tell a gutter from aligned spaces, unless the gap is far wider
        // than any space.
        const QVector<RawWord> words = {
            makeWord(u"Alice"_s, 0, 0), makeWord(u"Smith"_s, 36, 0), makeWord(u"Bob"_s, 200, 0),
            makeWord(u"Jones"_s, 224, 0), makeWord(u"MIT"_s, 0, 16), makeWord(u"Stanford"_s, 200, 16),
        };
        QCOMPARE(buildPageText(0, {}, words).text, u"Alice Smith\nMIT\nBob Jones\nStanford\n"_s);
    }

    void keepsPageAttributes()
    {
        const PageText text = buildPageText(7, QSizeF(200, 300), {makeWord(u"word"_s, 10, 10)}, true);
        QCOMPARE(text.page, 7);
        QCOMPARE(text.pageSize, QSizeF(200, 300));
        QVERIFY(text.fromOcr);
        QVERIFY(!buildPageText(7, QSizeF(200, 300), {}).fromOcr);
    }

    void dragFromAlphaToCharlieStaysInTheLeftColumn()
    {
        const Page page = load("twocol.pdf");
        const PageText &text = page.text;
        const QPointF anchor = findWord(page.words, u"begins"_s).box.center();
        const QPointF focus = findWord(page.words, u"Charlie"_s).box.center();

        const TextRange forward = selectionBetween(text, anchor, focus);
        QCOMPARE(forward.page, 0);
        const QString selected = slice(text, forward);
        QVERIFY(selected.contains(u"Bravo"_s));
        QVERIFY(selected.contains(u"Second paragraph"_s));
        for (const QString &other : {u"Delta"_s, u"Echo"_s, u"Results"_s})
            QVERIFY2(!selected.contains(other), qPrintable(other));
        QCOMPARE(selectionBetween(text, focus, anchor), forward);

        const TextRange words = selectionBetween(text, anchor, focus, Granularity::Word);
        QVERIFY(slice(text, words).startsWith(u"begins the left column."_s));
        QVERIFY(slice(text, words).endsWith(u"\nCharlie"_s));

        const TextRange lines = selectionBetween(text, anchor, focus, Granularity::Line);
        QVERIFY(slice(text, lines).startsWith(u"Alpha paragraph begins"_s));
        QVERIFY(slice(text, lines).endsWith(u"Charlie paragraph follows the picture. Dark mode"_s));

        const TextRange blocks = selectionBetween(text, anchor, focus, Granularity::Block);
        QVERIFY(slice(text, blocks).startsWith(u"Alpha paragraph"_s));
        QVERIFY(slice(text, blocks).endsWith(u"paper and the ink around it."_s));
    }

    void caretSnapsToTheNearerColumn()
    {
        const Page page = load("twocol.pdf");
        const PageText &text = page.text;
        // "brown" starts the second line of the left column; "other" starts a right-column line
        // at the same height, and "the" ends the left line.
        const RawWord brown = findWord(page.words, u"brown"_s);
        const RawWord other = findWord(page.words, u"other"_s);
        const RawWord the = findWord(page.words, u"the"_s, [&](const QRectF &b) {
            return near(b.top(), brown.box.top()) && b.left() > 250;
        });
        const double y = brown.box.center().y();
        QVERIFY(y > other.box.top() && y < other.box.bottom());
        const double gutterLeft = the.box.right();
        const double gutterRight = other.box.left();
        QVERIFY(gutterRight - gutterLeft > 10);

        const QString leftLine = u"brown fox jumps over the lazy dog while the\n"_s;
        const qsizetype leftLineAt = text.text.indexOf(leftLine);
        QVERIFY(leftLineAt >= 0);
        const qsizetype rightLineAt = text.text.indexOf(u"other reader can show them again later.\n"_s);
        QVERIFY(rightLineAt >= 0);

        QCOMPARE(caretAt(text, QPointF(gutterLeft + 0.25 * (gutterRight - gutterLeft), y)),
                 leftLineAt + leftLine.size() - 1);
        QCOMPARE(caretAt(text, QPointF(gutterLeft + 0.75 * (gutterRight - gutterLeft), y)), rightLineAt);
        QCOMPARE(caretAt(text, QPointF(10, y)), leftLineAt);
        // Beside the short last line of a paragraph the caret goes to that line's end.
        const qsizetype lastLineEnd = text.text.indexOf(u"neighbouring one.\n"_s) + 17;
        const RawWord leak = findWord(page.words, u"leak"_s);
        QCOMPARE(caretAt(text, QPointF(gutterLeft - 5, leak.box.center().y())), lastLineEnd);
    }

    void caretLandsOnTheNearestCharacterBoundary()
    {
        const Page page = load("twocol.pdf");
        const RawWord quick = findWord(page.words, u"quick"_s);
        const qsizetype quickAt = page.text.text.indexOf(u"quick\n"_s);
        const QRectF u = quick.charBoxes[1];
        QCOMPARE(caretAt(page.text, QPointF(u.left() + 0.2 * u.width(), u.center().y())), quickAt + 1);
        QCOMPARE(caretAt(page.text, QPointF(u.left() + 0.8 * u.width(), u.center().y())), quickAt + 2);
        QCOMPARE(caretAt(page.text, QPointF(1000, 1000)), page.text.text.size() - 1);
    }

    void characterAtFindsTheCharacterUnderThePoint()
    {
        const Page page = load("twocol.pdf");
        const RawWord quick = findWord(page.words, u"quick"_s);
        const qsizetype quickAt = page.text.text.indexOf(u"quick\n"_s);
        for (int i = 0; i < quick.text.size(); ++i)
            QCOMPARE(characterAt(page.text, quick.charBoxes[i].center()), quickAt + i);
        // The gap between two words belongs to the space that fills it.
        const RawWord the = findWord(page.words, u"The"_s, [&](const QRectF &b) { return near(b.top(), quick.box.top()); });
        const QPointF gap((the.box.right() + quick.box.left()) / 2, quick.box.center().y());
        QCOMPARE(characterAt(page.text, gap), quickAt - 1);
        QCOMPARE(characterAt(page.text, QPointF(5, 5)), -1);
        QCOMPARE(characterAt(page.text, QPointF(297, quick.box.center().y())), -1);
    }

    void unitAtReturnsExactUnits()
    {
        const PageText text = load("twocol.pdf").text;
        const qsizetype column = text.text.indexOf(u"column. The quick"_s);
        QCOMPARE(slice(text, unitAt(text, int(column) + 3, Granularity::Word)), u"column"_s);
        QCOMPARE(slice(text, unitAt(text, int(column) + 3, Granularity::Character)), u"u"_s);
        QCOMPARE(slice(text, unitAt(text, int(column) + 3, Granularity::Line)),
                 u"Alpha paragraph begins the left column. The quick"_s);
        const QString block = slice(text, unitAt(text, int(column) + 3, Granularity::Block));
        QVERIFY(!block.endsWith(u'\n'));
        QCOMPARE(QString(block).replace(u'\n', u' '), kTwoColumnBlocks[2]);

        const qsizetype machines = text.text.indexOf(u"Machines:"_s);
        QCOMPARE(slice(text, unitAt(text, int(machines), Granularity::Word)), u"Machines"_s);
        QCOMPARE(unitAt(text, int(machines) - 1, Granularity::Word).length(), 0); // the space before it
        QCOMPARE(slice(text, unitAt(text, int(text.text.indexOf(u'\n')), Granularity::Line)),
                 kTwoColumnBlocks[0]);

        const PageText book = load("book.pdf", 2).text;
        const qsizetype keystone = book.text.indexOf(u"keystone1."_s);
        QCOMPARE(slice(book, unitAt(book, int(keystone) + 2, Granularity::Word)), u"keystone1"_s);

        for (int bad : {-1, int(text.text.size()), int(text.text.size()) + 5}) {
            const TextRange range = unitAt(text, bad, Granularity::Word);
            QVERIFY(range.isEmpty());
            QVERIFY(range.begin >= 0 && range.begin <= text.text.size());
        }
    }

    void rectsForCoversEachLineOnce()
    {
        const Page page = load("twocol.pdf");
        const PageText &text = page.text;
        const RawWord begins = findWord(page.words, u"begins"_s);
        const RawWord quick = findWord(page.words, u"quick"_s);
        const RawWord brown = findWord(page.words, u"brown"_s);
        const RawWord fox = findWord(page.words, u"fox"_s);

        const int begin = int(text.text.indexOf(u"begins"_s));
        const int end = int(text.text.indexOf(u"brown fox"_s)) + 9;
        const QVector<QRectF> rects = rectsFor(text, begin, end);
        QCOMPARE(rects.size(), 2);
        QVERIFY(near(rects[0].left(), begins.box.left()));
        QVERIFY(near(rects[0].right(), quick.box.right()));
        QVERIFY(near(rects[0].top(), begins.box.top()));
        QVERIFY(near(rects[0].bottom(), begins.box.bottom()));
        QVERIFY(near(rects[1].left(), brown.box.left()));
        QVERIFY(near(rects[1].right(), fox.box.right()));
        QVERIFY(near(rects[1].top(), brown.box.top()));
        QVERIFY(near(rects[1].bottom(), brown.box.bottom()));

        const TextBlock &alpha = text.blocks[2];
        QCOMPARE(rectsFor(text, text.lines[alpha.beginLine].begin, text.lines[alpha.endLine - 1].end).size(),
                 alpha.endLine - alpha.beginLine);
        // A range that holds only a line's '\n' draws nothing on that line.
        QCOMPARE(rectsFor(text, end, int(text.text.indexOf(u'\n', end)) + 1).size(), 1);
        QCOMPARE(rectsFor(text, int(text.text.indexOf(u'\n', end)), int(text.text.indexOf(u'\n', end)) + 1).size(), 0);

        QVERIFY(rectsFor(text, end, begin).isEmpty());
        QVERIFY(rectsFor(text, 5, 5).isEmpty());
        QCOMPARE(rectsFor(text, -10, 3).size(), 1);
        QCOMPARE(rectsFor(text, int(text.text.size()) - 3, int(text.text.size()) + 10).size(), 1);
    }

    void readableTextJoinsLinesAndHyphens()
    {
        const PageText prose = load("text/prose.pdf").text;
        const int begin = int(prose.text.indexOf(u"The last word"_s));
        const int end = int(prose.text.size());
        const MappedText mapped = readableText(prose, begin, end);
        QCOMPARE(mapped.text,
                 u"The last word of this line is hyphenated by hand, and the reader named Jean-Paul agrees."_s);
        QCOMPARE(mapped.source.size(), mapped.text.size());
        for (int i = 0; i < mapped.text.size(); ++i) {
            QVERIFY(mapped.source[i] >= begin && mapped.source[i] < end);
            if (!mapped.text[i].isSpace())
                QCOMPARE(prose.text[mapped.source[i]], mapped.text[i]);
        }

        const PageText text = load("twocol.pdf").text;
        const int alpha = int(text.text.indexOf(u"Alpha"_s));
        const int second = int(text.text.indexOf(u"Second"_s));
        const MappedText two = readableText(text, alpha, second + 6);
        QCOMPARE(two.text, kTwoColumnBlocks[2] + u"\n\nSecond"_s);
        for (int i = 0; i < two.text.size(); ++i)
            QVERIFY(two.source[i] >= alpha && two.source[i] < second + 6);

        QVERIFY(readableText(text, 10, 10).text.isEmpty());
        QVERIFY(readableText(text, 20, 10).text.isEmpty());
        QCOMPARE(readableText(text, -5, 7).text, u"Reading"_s);
        QCOMPARE(readableText(text, int(text.text.size()) - 7, int(text.text.size()) + 50).text, u"speak."_s);
    }

    void sentencesSplitAtSentenceEndsOnly()
    {
        const PageText prose = load("text/prose.pdf").text;
        const QVector<TextRange> ranges = sentences(prose);
        QStringList got;
        for (const TextRange &r : ranges)
            got << readableText(prose, r.begin, r.end).text;
        const QStringList expected = {
            u"Notes Without Punctuation"_s,
            u"Dr. Rivera read 3.5 pages per minute in the morning session."_s,
            u"See Fig. 4 for the curve, e.g. Chapter 2 explains it!"_s,
            u"Did the pace hold?"_s,
            u"It did, with a mean of 12.75 lines."_s,
            u"The last word of this line is hyphenated by hand, and the reader named Jean-Paul agrees."_s,
        };
        QCOMPARE(got, expected);

        // In order, disjoint, and every visible character in exactly one sentence.
        for (const PageText &text : {prose, load("twocol.pdf").text}) {
            const QVector<TextRange> all = sentences(text);
            QVector<int> owner(text.text.size(), 0);
            for (int s = 0; s < all.size(); ++s) {
                QCOMPARE(all[s].page, text.page);
                QVERIFY(!all[s].isEmpty());
                QVERIFY(s == 0 || all[s].begin >= all[s - 1].end);
                for (int i = all[s].begin; i < all[s].end; ++i)
                    ++owner[i];
            }
            for (int i = 0; i < text.text.size(); ++i) {
                if (!text.text[i].isSpace())
                    QCOMPARE(owner[i], 1);
            }
        }
    }

    void countsWords()
    {
        int expected = 0;
        for (const QString &block : kTwoColumnBlocks)
            expected += int(block.split(u' ', Qt::SkipEmptyParts).size());
        QCOMPARE(wordCount(load("twocol.pdf").text), expected);
        // Punctuation on its own is not a word.
        QCOMPARE(wordCount(buildPageText(0, {}, {makeWord(u"one"_s, 0, 0), makeWord(u"—"_s, 30, 0),
                                                 makeWord(u"2"_s, 50, 0)})),
                 2);
    }

    void detectsTheBookOutline()
    {
        const auto view = openView("book.pdf");
        QVector<PageTextPtr> pages;
        for (int p = 0; p < view->pageCount(); ++p)
            pages << std::make_shared<PageText>(buildPageText(p, view->pageSize(p), view->words(p)));

        // Chromium wrote an outline from the HTML heading tags: every h1 at the top, h2 sections
        // under their chapter, h3 under the section. Ours must find the same chapters and
        // sections on the same pages; the 11.5pt h3 is too close to body size to demand.
        auto document = pdf::Document::open(fixture("book.pdf"));
        QVERIFY(document.has_value());
        QVector<OutlineNode> chapters = (*document)->outline();
        chapters.removeIf([](const OutlineNode &n) { return !n.title.front().isDigit(); });
        QCOMPARE(chapters.size(), 4);

        // The 28pt title is taller than the 20pt chapter headings, so it sits above them.
        const QVector<OutlineNode> outline = detectOutline(pages);
        QCOMPARE(outline.size(), 1);
        QCOMPARE(outline[0].title, u"The Lectern Handbook"_s);
        QCOMPARE(outline[0].page, 0);
        const QVector<OutlineNode> &top = outline[0].children;
        QCOMPARE(top.size(), 5);
        QCOMPARE(top[0].title, u"Contents"_s);
        QCOMPARE(top[0].page, 1);
        for (int c = 0; c < chapters.size(); ++c) {
            const OutlineNode &got = top[c + 1];
            QCOMPARE(got.title, chapters[c].title);
            QCOMPARE(got.page, chapters[c].page);
            QCOMPARE(got.children.size(), chapters[c].children.size());
            for (int s = 0; s < chapters[c].children.size(); ++s) {
                QCOMPARE(got.children[s].title, chapters[c].children[s].title);
                QCOMPARE(got.children[s].page, chapters[c].children[s].page);
                QVERIFY(got.children[s].children.isEmpty());
            }
        }
        // A chapter heading sits at the top of its page, just below the 16mm margin.
        QVERIFY(top[2].top > 40 && top[2].top < 50);

        // Pages that were not read are skipped; what was read keeps its page numbers.
        QVector<PageTextPtr> partial(pages.size());
        partial[6] = pages[6];
        partial[7] = pages[7];
        const QVector<OutlineNode> part = detectOutline(partial);
        QCOMPARE(part.size(), 1);
        QCOMPARE(part[0].title, u"2 Memory"_s);
        QCOMPARE(part[0].page, 6);
        QCOMPARE(part[0].children.size(), 2);
        QCOMPARE(part[0].children[1].page, 7);

        // Slim pages, without character boxes, give the same outline, sentences and words.
        QVector<PageTextPtr> slim;
        for (const PageTextPtr &page : pages) {
            auto copy = std::make_shared<PageText>(*page);
            copy->boxes.clear();
            QVERIFY(!copy->hasGeometry() || copy->text.isEmpty());
            QCOMPARE(sentences(*copy), sentences(*page));
            QCOMPARE(wordCount(*copy), wordCount(*page));
            QCOMPARE(readableText(*copy, 0, int(copy->text.size())).text,
                     readableText(*page, 0, int(page->text.size())).text);
            slim.append(copy);
        }
        const QVector<OutlineNode> fromSlim = detectOutline(slim);
        QCOMPARE(fromSlim.size(), 1);
        QCOMPARE(fromSlim[0].children.size(), top.size());
        for (int c = 0; c < top.size(); ++c) {
            QCOMPARE(fromSlim[0].children[c].title, top[c].title);
            QCOMPARE(fromSlim[0].children[c].page, top[c].page);
            QCOMPARE(fromSlim[0].children[c].children.size(), top[c].children.size());
        }

        QVERIFY(detectOutline({}).isEmpty());
        QVERIFY(detectOutline(QVector<PageTextPtr>(3)).isEmpty());
        QVERIFY(detectOutline({pages[5]}).isEmpty()); // the end of chapter 1: body text only
    }

    void holdsInvariantsOnEveryFixturePage()
    {
        for (const char *name : {"twocol.pdf", "book.pdf", "text/prose.pdf", "text/dense.pdf"}) {
            const auto view = openView(name);
            for (int p = 0; p < view->pageCount(); ++p) {
                const QVector<RawWord> words = view->words(p);
                const PageText text = buildPageText(p, view->pageSize(p), words);
                QVERIFY2(invariantViolation(text).isEmpty(),
                         qPrintable(u"%1 page %2: %3"_s.arg(QLatin1String(name)).arg(p).arg(invariantViolation(text))));
                qsizetype characters = 0;
                for (const RawWord &w : words)
                    characters += w.text.size();
                QCOMPARE(text.text.size() - text.text.count(u' ') - text.text.count(u'\n'), characters);
            }
        }
    }

    void buildsADensePageQuickly()
    {
        const Page page = load("text/dense.pdf");
        QVERIFY2(page.words.size() > 900 && page.words.size() < 1200, qPrintable(QString::number(page.words.size())));
        const int runs = 51;
        QVector<qint64> nanoseconds;
        qsizetype checksum = 0;
        for (int i = 0; i < runs; ++i) {
            QElapsedTimer timer;
            timer.start();
            const PageText text = buildPageText(0, page.text.pageSize, page.words);
            nanoseconds << timer.nsecsElapsed();
            checksum += text.text.size();
        }
        QCOMPARE(checksum, runs * page.text.text.size());
        std::sort(nanoseconds.begin(), nanoseconds.end());
        const double median = nanoseconds[runs / 2] / 1e6;
        qInfo("buildPageText on %lld words: median %.3f ms, min %.3f ms, max %.3f ms over %d runs",
              qlonglong(page.words.size()), median, nanoseconds.front() / 1e6, nanoseconds.back() / 1e6, runs);
#ifdef NDEBUG
        QVERIFY2(median < 5.0, qPrintable(QString::number(median)));
#endif
    }

    void handlesAnEmptyPage()
    {
        const PageText text = buildPageText(3, QSizeF(100, 100), {});
        QVERIFY(text.isEmpty());
        QCOMPARE(text.page, 3);
        QVERIFY(invariantViolation(text).isEmpty());
        QCOMPARE(caretAt(text, QPointF(10, 10)), 0);
        QCOMPARE(characterAt(text, QPointF(10, 10)), -1);
        QVERIFY(unitAt(text, 0, Granularity::Word).isEmpty());
        QVERIFY(unitAt(text, 0, Granularity::Block).isEmpty());
        QVERIFY(selectionBetween(text, QPointF(0, 0), QPointF(50, 50)).isEmpty());
        QVERIFY(selectionBetween(text, QPointF(0, 0), QPointF(50, 50), Granularity::Line).isEmpty());
        QVERIFY(rectsFor(text, 0, 10).isEmpty());
        QVERIFY(readableText(text, 0, 10).text.isEmpty());
        QVERIFY(sentences(text).isEmpty());
        QCOMPARE(wordCount(text), 0);
        QVERIFY(detectOutline({std::make_shared<PageText>(text)}).isEmpty());
    }

    void handlesASingleWord()
    {
        const RawWord word = makeWord(u"Lectern"_s, 100, 200);
        const PageText text = buildPageText(0, QSizeF(400, 600), {word});
        QCOMPARE(text.text, u"Lectern\n"_s);
        QVERIFY(invariantViolation(text).isEmpty());
        QCOMPARE(text.lines.size(), 1);
        QCOMPARE(text.blocks.size(), 1);
        QCOMPARE(text.boxes[3], word.charBoxes[3]);
        QCOMPARE(caretAt(text, QPointF(0, 0)), 0);
        QCOMPARE(caretAt(text, QPointF(500, 500)), 7);
        QCOMPARE(characterAt(text, word.charBoxes[2].center()), 2);
        QCOMPARE(unitAt(text, 4, Granularity::Word), (TextRange{0, 0, 7}));
        QCOMPARE(unitAt(text, 7, Granularity::Line), (TextRange{0, 0, 7}));
        QCOMPARE(selectionBetween(text, QPointF(0, 0), QPointF(500, 500)), (TextRange{0, 0, 7}));
        QCOMPARE(selectionBetween(text, word.charBoxes[2].center(), word.charBoxes[2].center(), Granularity::Word),
                 (TextRange{0, 0, 7}));
        QCOMPARE(rectsFor(text, 0, 8), QVector<QRectF>{word.box});
        QCOMPARE(readableText(text, 0, 8).text, u"Lectern"_s);
        QCOMPARE(sentences(text), QVector<TextRange>{(TextRange{0, 0, 7})});
        QCOMPARE(wordCount(text), 1);
    }

    void repairsOrDropsMalformedWords()
    {
        RawWord noBoxes = makeWord(u"alpha"_s, 10, 10);
        noBoxes.charBoxes.clear();
        RawWord badBox = makeWord(u"beta"_s, 50, 10);
        badBox.box = QRectF(qQNaN(), 0, 1, 1);
        RawWord split = makeWord(u"gamma delta"_s, 90, 10);
        RawWord blank = makeWord(u"  "_s, 200, 10);
        RawWord hopeless = makeWord(u"zeta"_s, 300, 10);
        hopeless.box = QRectF(300, 10, 10, 0);
        hopeless.charBoxes.clear();
        RawWord empty;

        const PageText text =
            buildPageText(0, QSizeF(400, 100), {noBoxes, badBox, split, blank, hopeless, empty});
        QCOMPARE(text.text, u"alpha beta gamma delta\n"_s);
        QVERIFY(invariantViolation(text).isEmpty());
        // Without character boxes the word box is shared out evenly.
        QCOMPARE(text.boxes[1], QRectF(16, 10, 6, 12));
        QCOMPARE(text.boxes[text.text.indexOf(u"delta"_s)], split.charBoxes[6]);
    }

    void joinsWordsTheEngineDidNotSpaceApart()
    {
        RawWord bold = makeWord(u"keystone"_s, 10, 10);
        bold.spaceAfter = false;
        const RawWord dot = makeWord(u"."_s, 58, 10);
        RawWord far = makeWord(u"next"_s, 100, 10);
        QCOMPARE(buildPageText(0, {}, {bold, dot, far}).text, u"keystone. next\n"_s);
        RawWord gapped = makeWord(u"apart"_s, 10, 10);
        gapped.spaceAfter = false;
        QCOMPARE(buildPageText(0, {}, {gapped, makeWord(u"word"_s, 60, 10)}).text, u"apart word\n"_s);
    }
};

QTEST_GUILESS_MAIN(PageTextTest)
#include "tst_page_text.moc"
