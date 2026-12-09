// SPDX-License-Identifier: GPL-3.0-or-later
#include "compare/diff.h"
#include "synthetic_page.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QtTest>

#include <vector>

using namespace lectern;
using namespace lectern::compare;
using lectern::testing::makeDocument;
using lectern::testing::makePage;

namespace {

// The memo sentences of tests/fixtures/src/gen.py, and the edits gen.py makes for v2.
const QStringList kMemoV1 = {
    QStringLiteral("The committee met on Monday to review the reading room plan."),
    QStringLiteral("Seating will stay at forty desks along the north wall."),
    QStringLiteral("Opening hours remain nine to five on weekdays."),
    QStringLiteral("The budget for new lamps is two thousand dollars."),
    QStringLiteral("Members agreed to keep the quiet rule in force."),
    QStringLiteral("A follow up meeting is planned for next month."),
};

QStringList memoV2()
{
    QStringList v2 = kMemoV1;
    v2[1] = QStringLiteral("Seating will grow to sixty desks along the north wall.");
    v2[3] = QStringLiteral("The budget for new lamps is three thousand dollars.");
    v2.insert(5, QStringLiteral("A new rule allows quiet group study after four."));
    return v2;
}

QStringList wordsOf(const QStringList &sentences)
{
    return sentences.join(QLatin1Char(' ')).split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

QVector<PageTextPtr> onePage(const QStringList &lines)
{
    return {std::make_shared<const PageText>(makePage(0, lines))};
}

/// One side of a diff read back through its ranges.
struct Marked {
    QStringList kept;      ///< Words no range touches, in reading order.
    QStringList marked;    ///< Words inside ranges, in reading order.
    QStringList rangeTexts;
};

/// Splits a document into kept and marked words and fails the test when a range is malformed:
/// out of order, overlapping, empty, crossing a line, or cutting a word.
Marked readSide(const QVector<PageTextPtr> &doc, const QVector<TextRange> &ranges)
{
    Marked out;
    std::vector<std::vector<bool>> covered(doc.size());
    for (qsizetype p = 0; p < doc.size(); ++p)
        covered[p].assign(doc[p] ? doc[p]->text.size() : 0, false);

    const TextRange *previous = nullptr;
    for (const TextRange &r : ranges) {
        if (r.page < 0 || r.page >= doc.size() || !doc[r.page])
            qFatal("range on page %d, which has no text", r.page);
        const QString &text = doc[r.page]->text;
        if (r.isEmpty() || r.begin < 0 || r.end > text.size())
            qFatal("range [%d, %d) out of bounds on page %d", r.begin, r.end, r.page);
        if (previous && (previous->page > r.page || (previous->page == r.page && previous->end > r.begin)))
            qFatal("ranges out of order or overlapping");
        const QString part = text.mid(r.begin, r.length());
        if (part.contains(QLatin1Char('\n')) || part.front().isSpace() || part.back().isSpace())
            qFatal("range \"%s\" crosses a line or has padding", qPrintable(part));
        if ((r.begin > 0 && !text[r.begin - 1].isSpace()) || (r.end < text.size() && !text[r.end].isSpace()))
            qFatal("range \"%s\" cuts a word", qPrintable(part));
        out.rangeTexts += part;
        for (int i = r.begin; i < r.end; ++i)
            covered[r.page][i] = true;
        previous = &r;
    }

    for (qsizetype p = 0; p < doc.size(); ++p) {
        if (!doc[p])
            continue;
        const QString &text = doc[p]->text;
        for (int i = 0; i < text.size();) {
            if (text[i].isSpace()) {
                ++i;
                continue;
            }
            const int begin = i;
            while (i < text.size() && !text[i].isSpace())
                ++i;
            (covered[p][begin] ? out.marked : out.kept) += text.mid(begin, i - begin);
        }
    }
    return out;
}

/// Checks that the diff is a valid edit script between the two documents: what each side keeps
/// reads the same, and the counts agree with the ranges.
void verifyScript(const QVector<PageTextPtr> &left, const QVector<PageTextPtr> &right, const DocumentDiff &diff,
                  Marked *leftOut = nullptr, Marked *rightOut = nullptr)
{
    const Marked l = readSide(left, diff.removed);
    const Marked r = readSide(right, diff.added);
    QCOMPARE(l.kept, r.kept);
    QCOMPARE(diff.unchangedWords, int(l.kept.size()));
    QCOMPARE(diff.removedWords, int(l.marked.size()));
    QCOMPARE(diff.addedWords, int(r.marked.size()));
    if (leftOut)
        *leftOut = l;
    if (rightOut)
        *rightOut = r;
}

int lcsLength(const QStringList &a, const QStringList &b)
{
    std::vector<int> row(b.size() + 1, 0);
    for (qsizetype i = 1; i <= a.size(); ++i) {
        int diagonal = 0;
        for (qsizetype j = 1; j <= b.size(); ++j) {
            const int above = row[j];
            row[j] = a[i - 1] == b[j - 1] ? diagonal + 1 : std::max(row[j], row[j - 1]);
            diagonal = above;
        }
    }
    return row[b.size()];
}

QStringList randomWords(QRandomGenerator &rng, const QStringList &vocabulary, int count)
{
    QStringList words;
    words.reserve(count);
    for (int i = 0; i < count; ++i)
        words += vocabulary[rng.bounded(int(vocabulary.size()))];
    return words;
}

const QStringList kVocabulary = QStringLiteral(
    "reader page margin note memory recall interval attention column glyph ink paper sentence chapter "
    "figure index theory practice pattern signal habit session focus speed measure review answer question "
    "card link graph outline heading source method")
                                    .split(QLatin1Char(' '));

} // namespace

class TestDiff : public QObject {
    Q_OBJECT

private slots:
    void identicalDocumentsWrappedDifferently()
    {
        const QStringList words = wordsOf(kMemoV1);
        const QVector<PageTextPtr> left = makeDocument(words, 7, 4);
        const QVector<PageTextPtr> right = makeDocument(words, 11, 2);
        QVERIFY(left.size() != right.size());

        const DocumentDiff diff = diffDocuments(left, right);
        QVERIFY(diff.identical());
        QVERIFY(diff.removed.isEmpty() && diff.added.isEmpty());
        QCOMPARE(diff.unchangedWords, int(words.size()));
        QCOMPARE(diff.removedWords, 0);
        QCOMPARE(diff.addedWords, 0);
        QVERIFY(changes(diff).isEmpty());
    }

    void memoEditsMarkOnlyTheChangedWords_data()
    {
        QTest::addColumn<int>("leftWidth");
        QTest::addColumn<int>("rightWidth");
        QTest::newRow("sentence per line") << 0 << 0;
        QTest::newRow("wrapped differently") << 6 << 9;
        QTest::newRow("narrow") << 2 << 3;
    }

    void memoEditsMarkOnlyTheChangedWords()
    {
        QFETCH(int, leftWidth);
        QFETCH(int, rightWidth);
        const QVector<PageTextPtr> v1 = leftWidth ? makeDocument(wordsOf(kMemoV1), leftWidth, 3) : onePage(kMemoV1);
        const QVector<PageTextPtr> v2 = rightWidth ? makeDocument(wordsOf(memoV2()), rightWidth, 2) : onePage(memoV2());

        const DocumentDiff diff = diffDocuments(v1, v2);
        Marked l, r;
        verifyScript(v1, v2, diff, &l, &r);
        QVERIFY(!diff.identical());
        QCOMPARE(l.marked.join(QLatin1Char(' ')), QStringLiteral("stay at forty two"));
        QCOMPARE(r.marked.join(QLatin1Char(' ')),
                 QStringLiteral("grow to sixty three A new rule allows quiet group study after four."));
        QCOMPARE(diff.removedWords, 4);
        QCOMPARE(diff.addedWords, 3 + 1 + 9);
        QCOMPARE(diff.unchangedWords, int(wordsOf(kMemoV1).size()) - 4);
        if (!leftWidth) {
            QCOMPARE(l.rangeTexts, (QStringList{QStringLiteral("stay at forty"), QStringLiteral("two")}));
            QCOMPARE(r.rangeTexts, (QStringList{QStringLiteral("grow to sixty"), QStringLiteral("three"),
                                                QStringLiteral("A new rule allows quiet group study after four.")}));
        }
        QCOMPARE(changes(diff).size(), 3);
    }

    void insertedParagraphPushesTextToTheNextPage()
    {
        QRandomGenerator rng(5);
        QStringList body = QStringList{QStringLiteral("The")} + randomWords(rng, kVocabulary, 600);
        body.last() += QLatin1Char('.');
        const QStringList paragraph = QStringLiteral(
            "The committee added this preface to explain why the review plan changed and what the reading "
            "room will look like next year.")
                                          .split(QLatin1Char(' '));
        const QVector<PageTextPtr> left = makeDocument(body, 10, 5);
        const QVector<PageTextPtr> right = makeDocument(paragraph + body, 10, 5);

        const DocumentDiff diff = diffDocuments(left, right);
        Marked l, r;
        verifyScript(left, right, diff, &l, &r);
        QVERIFY(diff.removed.isEmpty());
        QCOMPARE(r.marked, paragraph);
        QCOMPARE(diff.unchangedWords, int(body.size()));
        // Every added range sits where the paragraph is: the first page.
        for (const TextRange &range : diff.added)
            QCOMPARE(range.page, 0);
        const QVector<Change> list = changes(diff);
        QCOMPARE(list.size(), 1);
        QCOMPARE(list[0].leftPage, -1);
        QCOMPARE(list[0].rightPage, 0);
        QCOMPARE(list[0].rightBegin, 0);
    }

    void emptyAndNullPages()
    {
        const auto page = [](PageIndex index, const QString &line) {
            return std::make_shared<const PageText>(makePage(index, {line}));
        };
        const QVector<PageTextPtr> none;
        const QVector<PageTextPtr> nulls{nullptr, nullptr};
        const QVector<PageTextPtr> blank{std::make_shared<const PageText>()};

        for (const auto &[a, b] : {std::pair{none, none}, std::pair{none, nulls}, std::pair{nulls, blank}}) {
            const DocumentDiff diff = diffDocuments(a, b);
            QVERIFY(diff.identical());
            QCOMPARE(diff.unchangedWords + diff.removedWords + diff.addedWords, 0);
            QVERIFY(changes(diff).isEmpty());
        }

        // Null pages count as empty wherever they sit.
        const DocumentDiff same =
            diffDocuments({nullptr, page(1, QStringLiteral("one two three"))}, {page(0, QStringLiteral("one two")),
                                                                                nullptr, page(2, QStringLiteral("three"))});
        QVERIFY(same.identical());
        QCOMPARE(same.unchangedWords, 3);

        // Everything added, on the page index where it sits.
        const QVector<PageTextPtr> doc{nullptr, page(1, QStringLiteral("one two three"))};
        const DocumentDiff added = diffDocuments(none, doc);
        verifyScript(none, doc, added);
        QCOMPARE(added.added, (QVector<TextRange>{{1, 0, 13}}));
        QCOMPARE(added.addedWords, 3);
        const QVector<Change> addedChanges = changes(added);
        QCOMPARE(addedChanges.size(), 1);
        QCOMPARE(addedChanges[0].leftPage, -1);
        QCOMPARE(addedChanges[0].rightPage, 1);

        const DocumentDiff removed = diffDocuments(doc, nulls);
        verifyScript(doc, nulls, removed);
        QCOMPARE(removed.removed, (QVector<TextRange>{{1, 0, 13}}));
        QCOMPARE(removed.removedWords, 3);
        const QVector<Change> removedChanges = changes(removed);
        QCOMPARE(removedChanges.size(), 1);
        QCOMPARE(removedChanges[0].leftPage, 1);
        QCOMPARE(removedChanges[0].rightPage, -1);
    }

    void changesPairReplacementsInDocumentOrder()
    {
        const QVector<PageTextPtr> v1 = onePage(kMemoV1);
        const QVector<PageTextPtr> v2 = onePage(memoV2());
        const QString &left = v1[0]->text;
        const QString &right = v2[0]->text;

        const QVector<Change> forward = changes(diffDocuments(v1, v2));
        QCOMPARE(forward.size(), 3);
        QCOMPARE(forward[0].leftPage, 0);
        QCOMPARE(forward[0].leftBegin, int(left.indexOf(QStringLiteral("stay at forty"))));
        QCOMPARE(forward[0].rightPage, 0);
        QCOMPARE(forward[0].rightBegin, int(right.indexOf(QStringLiteral("grow to sixty"))));
        QCOMPARE(forward[1].leftBegin, int(left.indexOf(QStringLiteral("two thousand"))));
        QCOMPARE(forward[1].rightBegin, int(right.indexOf(QStringLiteral("three thousand"))));
        QCOMPARE(forward[1].leftPage, 0);
        QCOMPARE(forward[1].rightPage, 0);
        QCOMPARE(forward[2].leftPage, -1);
        QCOMPARE(forward[2].leftBegin, 0);
        QCOMPARE(forward[2].rightPage, 0);
        QCOMPARE(forward[2].rightBegin, int(right.indexOf(QStringLiteral("A new rule"))));

        // The other way round the added sentence becomes a pure removal.
        const QVector<Change> backward = changes(diffDocuments(v2, v1));
        QCOMPARE(backward.size(), 3);
        QCOMPARE(backward[2].leftPage, 0);
        QCOMPARE(backward[2].leftBegin, int(right.indexOf(QStringLiteral("A new rule"))));
        QCOMPARE(backward[2].rightPage, -1);
        QCOMPARE(backward[2].rightBegin, 0);

        // A replacement split over several lines and pages is still one change.
        const QVector<PageTextPtr> narrowLeft = makeDocument(wordsOf(kMemoV1), 1, 3);
        const QVector<PageTextPtr> narrowRight = makeDocument(wordsOf(memoV2()), 1, 3);
        const DocumentDiff narrow = diffDocuments(narrowLeft, narrowRight);
        QCOMPARE(narrow.removed.size(), 4);
        const QVector<Change> narrowChanges = changes(narrow);
        QCOMPARE(narrowChanges.size(), 3);
        for (qsizetype i = 1; i < narrowChanges.size(); ++i)
            QVERIFY(narrowChanges[i - 1].rightPage < narrowChanges[i].rightPage
                    || (narrowChanges[i - 1].rightPage == narrowChanges[i].rightPage
                        && narrowChanges[i - 1].rightBegin < narrowChanges[i].rightBegin));
    }

    void changesOfAHandBuiltDiffWithoutIndexesIsEmpty()
    {
        DocumentDiff diff;
        diff.removed = {{0, 0, 3}};
        QVERIFY(changes(diff).isEmpty());
    }

    void scriptIsShortest()
    {
        const QStringList vocabulary{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
        QRandomGenerator rng(17);
        for (int round = 0; round < 400; ++round) {
            const QStringList a = randomWords(rng, vocabulary, rng.bounded(60));
            const QStringList b = randomWords(rng, vocabulary, rng.bounded(60));
            const QVector<PageTextPtr> left = makeDocument(a, 1 + rng.bounded(6), 1 + rng.bounded(4));
            const QVector<PageTextPtr> right = makeDocument(b, 1 + rng.bounded(6), 1 + rng.bounded(4));
            const DocumentDiff diff = diffDocuments(left, right);
            verifyScript(left, right, diff);
            QCOMPARE(diff.unchangedWords, lcsLength(a, b));
        }
    }

    void largeDocumentsWithScatteredEdits()
    {
        QRandomGenerator rng(3);
        constexpr int kWords = 100000;
        const QStringList original = randomWords(rng, kVocabulary, kWords);
        QStringList edited = original;
        // 50 edits, one in each 2000-word stretch, from the back so earlier indexes stay valid:
        // 20 replacements, 15 insertions and 15 deletions. Inserted words appear nowhere else.
        for (int edit = 49; edit >= 0; --edit) {
            const int at = edit * 2000 + rng.bounded(1000);
            const QString fresh = QStringLiteral("edit%1").arg(edit);
            if (edit % 10 < 4)
                edited[at] = fresh;
            else if (edit % 10 < 7)
                edited.insert(at, fresh);
            else
                edited.removeAt(at);
        }
        const QVector<PageTextPtr> left = makeDocument(original, 12, 40);
        const QVector<PageTextPtr> right = makeDocument(edited, 9, 50);

        QElapsedTimer timer;
        timer.start();
        const DocumentDiff diff = diffDocuments(left, right);
        const qint64 ms = timer.elapsed();
        qInfo("diff of %d and %d words with 50 edits took %lld ms", kWords, int(edited.size()), qlonglong(ms));

        verifyScript(left, right, diff);
        QCOMPARE(diff.removedWords, 20 + 15);
        QCOMPARE(diff.addedWords, 20 + 15);
        QCOMPARE(diff.unchangedWords, kWords - 35);
        QVERIFY2(ms < 2000, qPrintable(QStringLiteral("took %1 ms").arg(ms)));
    }

    void completelyDifferentDocumentsFinish_data()
    {
        QTest::addColumn<int>("words");
        QTest::addColumn<bool>("sharedVocabulary");
        QTest::newRow("20000 words, none in common") << 20000 << false;
        QTest::newRow("20000 words, same vocabulary") << 20000 << true;
        // An uncapped search takes about 18 seconds here (measured), so this row catches its loss.
        QTest::newRow("100000 words, none in common") << 100000 << false;
    }

    void completelyDifferentDocumentsFinish()
    {
        QFETCH(int, words);
        QFETCH(bool, sharedVocabulary);
        const int kWords = words;
        QRandomGenerator rng(9);
        QStringList other = kVocabulary;
        if (!sharedVocabulary)
            for (QString &word : other)
                word = word.toUpper();
        const QVector<PageTextPtr> left = makeDocument(randomWords(rng, kVocabulary, kWords), 10, 40);
        const QVector<PageTextPtr> right = makeDocument(randomWords(rng, other, kWords), 10, 40);

        QElapsedTimer timer;
        timer.start();
        const DocumentDiff diff = diffDocuments(left, right);
        const qint64 ms = timer.elapsed();
        qInfo("diff of two different documents (%s) took %lld ms, %d words unchanged", QTest::currentDataTag(),
              qlonglong(ms), diff.unchangedWords);

        verifyScript(left, right, diff);
        if (!sharedVocabulary) {
            QCOMPARE(diff.unchangedWords, 0);
            QCOMPARE(diff.removedWords, kWords);
            QCOMPARE(diff.addedWords, kWords);
        }
        QVERIFY2(ms < 2000, qPrintable(QStringLiteral("took %1 ms").arg(ms)));
    }
};

QTEST_GUILESS_MAIN(TestDiff)
#include "tst_diff.moc"
