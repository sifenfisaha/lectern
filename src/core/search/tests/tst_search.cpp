// SPDX-License-Identifier: GPL-3.0-or-later
#include "search/search.h"
#include "synthetic_page.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QtTest>

using namespace lectern;
using namespace lectern::search;
using lectern::testing::makePage;

namespace {

// The memo sentences of tests/fixtures/src/gen.py.
const QStringList kMemo = {
    QStringLiteral("The committee met on Monday to review the reading room plan."),
    QStringLiteral("Seating will stay at forty desks along the north wall."),
    QStringLiteral("Opening hours remain nine to five on weekdays."),
    QStringLiteral("The budget for new lamps is two thousand dollars."),
    QStringLiteral("Members agreed to keep the quiet rule in force."),
    QStringLiteral("A follow up meeting is planned for next month."),
};

Pattern compiled(const QString &query, Options options = {})
{
    auto pattern = Pattern::compile(query, options);
    if (!pattern)
        qFatal("compile(%s) failed: %s", qPrintable(query), qPrintable(pattern.error()));
    return *pattern;
}

QStringList matchedTexts(const Pattern &pattern, const PageText &page)
{
    QStringList texts;
    for (const TextRange &r : pattern.findAll(page))
        texts += page.text.mid(r.begin, r.length());
    return texts;
}

PageText rawPage(PageIndex page, const QString &text)
{
    PageText t;
    t.page = page;
    t.text = text;
    t.boxes.fill(QRectF(0, 0, 5, 12), text.size());
    return t;
}

} // namespace

class TestSearch : public QObject {
    Q_OBJECT

private slots:
    void compileKeepsQueryAndOptions()
    {
        const Options options{.caseSensitive = true, .wholeWord = true, .regex = false};
        const Pattern pattern = compiled(QStringLiteral("forty desks"), options);
        QCOMPARE(pattern.query(), QStringLiteral("forty desks"));
        QCOMPARE(pattern.options().caseSensitive, true);
        QCOMPARE(pattern.options().wholeWord, true);
        QCOMPARE(pattern.options().regex, false);
    }

    void plainQueryIgnoresCaseByDefault()
    {
        const PageText page = makePage(0, {QStringLiteral("The reading room. THE plan. the end.")});
        QCOMPARE(matchedTexts(compiled(QStringLiteral("the")), page),
                 (QStringList{QStringLiteral("The"), QStringLiteral("THE"), QStringLiteral("the")}));
        QCOMPARE(matchedTexts(compiled(QStringLiteral("tHe")), page).size(), 3);
    }

    void caseSensitiveIsHonoured()
    {
        const PageText page = makePage(0, {QStringLiteral("The reading room. THE plan. the end.")});
        const Options options{.caseSensitive = true};
        const QVector<TextRange> hits = compiled(QStringLiteral("THE"), options).findAll(page);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().begin, int(page.text.indexOf(QStringLiteral("THE"))));
        QVERIFY(compiled(QStringLiteral("Reading"), options).findAll(page).isEmpty());
    }

    void wholeWordIsHonoured()
    {
        const PageText page = makePage(0, {QStringLiteral("A card, two cards, discard the card."),
                                           QStringLiteral("card")});
        const Options options{.wholeWord = true};
        const QVector<TextRange> hits = compiled(QStringLiteral("card"), options).findAll(page);
        QCOMPARE(hits.size(), 3);
        for (const TextRange &r : hits) {
            QCOMPARE(page.text.mid(r.begin, r.length()), QStringLiteral("card"));
            QVERIFY(r.begin == 0 || !page.text[r.begin - 1].isLetterOrNumber());
            QVERIFY(!page.text[r.end].isLetterOrNumber());
        }
        // Without wholeWord the same query also finds "cards" and "discard".
        QCOMPARE(compiled(QStringLiteral("card")).findAll(page).size(), 5);
        // Punctuation at the edge of a query does not stop a whole-word match.
        const PageText cpp = makePage(0, {QStringLiteral("We use C++ daily and C++20 rarely.")});
        QCOMPARE(compiled(QStringLiteral("C++"), options).findAll(cpp).size(), 1);
    }

    void spaceMatchesLineBreakAndWhitespaceRuns()
    {
        const PageText page = makePage(3, {QStringLiteral("review the reading"), QStringLiteral("room plan today")});
        const QVector<TextRange> hits = compiled(QStringLiteral("reading room")).findAll(page);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(page.text.mid(hits[0].begin, hits[0].length()), QStringLiteral("reading\nroom"));
        QCOMPARE(hits[0].page, 3);

        // A run of whitespace in the query matches a single separator on the page.
        QCOMPARE(compiled(QStringLiteral("  reading \t  room  ")).findAll(page), hits);

        // And a single space in the query matches a run on the page.
        const PageText loose = rawPage(0, QStringLiteral("the reading \n\t room plan\n"));
        const QVector<TextRange> looseHits = compiled(QStringLiteral("reading room")).findAll(loose);
        QCOMPARE(looseHits.size(), 1);
        QCOMPARE(loose.text.mid(looseHits[0].begin, looseHits[0].length()), QStringLiteral("reading \n\t room"));
    }

    void hyphenatedWordIsFoundByItsUnbrokenSpelling()
    {
        const PageText page = makePage(0, {QStringLiteral("this is an exam-"), QStringLiteral("ple of a break")});
        const QVector<TextRange> hits = compiled(QStringLiteral("example")).findAll(page);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(page.text.mid(hits[0].begin, hits[0].length()), QStringLiteral("exam-\nple"));

        QCOMPARE(compiled(QStringLiteral("an example of"), {.wholeWord = true}).findAll(page).size(), 1);
        // The query's own spelling still matches the page verbatim.
        QCOMPARE(compiled(QStringLiteral("exam- ple")).findAll(page).size(), 1);
        // A hyphen inside a line is a real compound, not a break.
        const PageText compound = makePage(0, {QStringLiteral("an exam-ple here")});
        QVERIFY(compiled(QStringLiteral("example")).findAll(compound).isEmpty());
    }

    void regexAlternationClassesAndAnchors()
    {
        const PageText page = makePage(0, kMemo);
        const Options regex{.regex = true};
        QCOMPARE(matchedTexts(compiled(QStringLiteral("forty|two|nine"), regex), page),
                 (QStringList{QStringLiteral("forty"), QStringLiteral("nine"), QStringLiteral("two")}));
        QCOMPARE(matchedTexts(compiled(QStringLiteral("\\b[MT]\\w+"), {.caseSensitive = true, .regex = true}), page),
                 (QStringList{QStringLiteral("The"), QStringLiteral("Monday"), QStringLiteral("The"),
                              QStringLiteral("Members")}));
        // ^ and $ anchor at line starts and ends.
        QCOMPARE(matchedTexts(compiled(QStringLiteral("^The \\w+"), regex), page),
                 (QStringList{QStringLiteral("The committee"), QStringLiteral("The budget")}));
        QCOMPARE(matchedTexts(compiled(QStringLiteral("\\w+\\.$"), regex), page),
                 (QStringList{QStringLiteral("plan."), QStringLiteral("wall."), QStringLiteral("weekdays."),
                              QStringLiteral("dollars."), QStringLiteral("force."), QStringLiteral("month.")}));
        QVERIFY(compiled(QStringLiteral("^committee"), regex).findAll(page).isEmpty());
        // wholeWord also applies to a regular expression.
        QCOMPARE(matchedTexts(compiled(QStringLiteral("t\\w+"), {.wholeWord = true, .regex = true}), page),
                 (QStringList{QStringLiteral("The"), QStringLiteral("to"), QStringLiteral("the"),
                              QStringLiteral("the"), QStringLiteral("to"), QStringLiteral("The"),
                              QStringLiteral("two"), QStringLiteral("thousand"), QStringLiteral("to"),
                              QStringLiteral("the")}));
    }

    void invalidRegexIsAnError()
    {
        for (const QString &query : {QStringLiteral("("), QStringLiteral("[a-"), QStringLiteral("a{2,1}"),
                                     QStringLiteral("*x")}) {
            const auto pattern = Pattern::compile(query, {.regex = true});
            QVERIFY2(!pattern.has_value(), qPrintable(query));
            QVERIFY(!pattern.error().isEmpty());
        }
        // The same text is fine as a plain query.
        QVERIFY(Pattern::compile(QStringLiteral("("), {}).has_value());
    }

    void emptyQueryIsAnError()
    {
        for (const Options options : {Options{}, Options{.regex = true}, Options{.wholeWord = true}}) {
            for (const QString &query : {QString(), QStringLiteral(""), QStringLiteral("  \n\t ")}) {
                const auto pattern = Pattern::compile(query, options);
                QVERIFY(!pattern.has_value());
                QVERIFY(!pattern.error().isEmpty());
            }
        }
    }

    void matchesAreNonEmptyOrderedAndDisjoint()
    {
        const PageText page = makePage(7, {QStringLiteral("banana aaa bob"), QStringLiteral("a")});
        const QVector<TextRange> hits = compiled(QStringLiteral("a*"), {.regex = true}).findAll(page);
        // Every maximal run of 'a', and nothing else.
        QCOMPARE(matchedTexts(compiled(QStringLiteral("a*"), {.regex = true}), page),
                 (QStringList{QStringLiteral("a"), QStringLiteral("a"), QStringLiteral("a"), QStringLiteral("aaa"),
                              QStringLiteral("a")}));
        for (int i = 0; i < hits.size(); ++i) {
            QCOMPARE(hits[i].page, 7);
            QVERIFY(!hits[i].isEmpty());
            if (i > 0)
                QVERIFY(hits[i - 1].end <= hits[i].begin);
        }
        QVERIFY(compiled(QStringLiteral("x*|^|$|\\b"), {.regex = true}).findAll(page).isEmpty());

        const PageText run = makePage(2, {QStringLiteral("aaaaa")});
        QCOMPARE(compiled(QStringLiteral("aa")).findAll(run),
                 (QVector<TextRange>{{2, 0, 2}, {2, 2, 4}}));
    }

    void emptyPageHasNoMatches()
    {
        QVERIFY(compiled(QStringLiteral("a")).findAll(PageText{}).isEmpty());
        QVERIFY(compiled(QStringLiteral("a*"), {.regex = true}).findAll(PageText{}).isEmpty());
        QVERIFY(Pattern{}.findAll(makePage(0, kMemo)).isEmpty());
    }

    void specialCharactersInPlainQueryAreLiteral()
    {
        const PageText page = makePage(0, {QStringLiteral("axb a.b (x) $5 c++ [y] a\\d ^z|w")});
        QCOMPARE(matchedTexts(compiled(QStringLiteral("a.b")), page), QStringList{QStringLiteral("a.b")});
        for (const QString &literal : {QStringLiteral("(x)"), QStringLiteral("$5"), QStringLiteral("c++"),
                                       QStringLiteral("[y]"), QStringLiteral("a\\d"), QStringLiteral("^z|w")})
            QCOMPARE(matchedTexts(compiled(literal), page), QStringList{literal});
        QVERIFY(compiled(QStringLiteral("x*")).findAll(page).isEmpty());
    }

    void snippetTrimsToWordsAndFlattensLines()
    {
        const PageText page = makePage(0, kMemo);
        const QString flat = QString(page.text).replace(QLatin1Char('\n'), QLatin1Char(' '));
        const QVector<TextRange> hits = compiled(QStringLiteral("forty desks")).findAll(page);
        QCOMPARE(hits.size(), 1);

        for (const int context : {0, 1, 5, 13, 20, 48, 500}) {
            const Snippet s = snippetFor(page, hits[0], context);
            QCOMPARE(s.match, QStringLiteral("forty desks"));
            QVERIFY(s.before.size() <= context && s.after.size() <= context);
            const QString joined = s.before + s.match + s.after;
            QCOMPARE(flat.mid(hits[0].begin - s.before.size(), joined.size()), joined);
            QVERIFY(!joined.contains(QLatin1Char('\n')));
            // Both ends sit on word boundaries and carry no padding.
            const int from = hits[0].begin - int(s.before.size());
            const int to = hits[0].end + int(s.after.size());
            QVERIFY(from == 0 || flat[from - 1].isSpace());
            QVERIFY(to == flat.size() || flat[to].isSpace());
            QVERIFY(!joined.front().isSpace() && !joined.back().isSpace());
        }

        // 24 characters before the match reach into "plan.", which is dropped as a partial word;
        // 24 after reach into "Opening", which is dropped too.
        const Snippet s = snippetFor(page, hits[0], 24);
        QCOMPARE(s.before, QStringLiteral("Seating will stay at "));
        QCOMPARE(s.after, QStringLiteral(" along the north wall."));
        // 20 before start inside "Seating".
        QCOMPARE(snippetFor(page, hits[0], 20).before, QStringLiteral("will stay at "));
        QCOMPARE(snippetFor(page, hits[0], 0).before, QString());
    }

    void snippetFlattensLineBreaksInsideTheMatch()
    {
        const PageText page = makePage(0, {QStringLiteral("this is an exam-"), QStringLiteral("ple of a break")});
        const QVector<TextRange> hits = compiled(QStringLiteral("example")).findAll(page);
        QCOMPARE(hits.size(), 1);
        const Snippet s = snippetFor(page, hits[0]);
        QCOMPARE(s.before, QStringLiteral("this is an "));
        QCOMPARE(s.match, QStringLiteral("exam- ple"));
        QCOMPARE(s.after, QStringLiteral(" of a break"));
    }

    // A pattern such as (?s).+ matches a whole page, and a result row is no place for a page.
    void snippetShowsTheStartOfALongMatch()
    {
        const PageText page = makePage(0, {QStringLiteral("start ") + QStringLiteral("word ").repeated(400) + QStringLiteral("end")});
        const QVector<TextRange> hits = compiled(QStringLiteral(".+"), Options{.regex = true}).findAll(page);
        QCOMPARE(hits.size(), 1);
        QVERIFY(hits[0].end - hits[0].begin > 2000);
        const Snippet s = snippetFor(page, hits[0]);
        QVERIFY(s.match.startsWith(QStringLiteral("start word")));
        QVERIFY(s.match.endsWith(u'…'));
        QCOMPARE(s.match.size(), 501);
    }

    void snippetClampsOutOfRangeInput()
    {
        const PageText page = makePage(0, {QStringLiteral("one two three")});
        const Snippet s = snippetFor(page, {0, 8, 1000}, 4);
        QCOMPARE(s.match, QStringLiteral("three "));
        QCOMPARE(s.after, QString());
        QCOMPARE(s.before, QStringLiteral("two "));
        const Snippet none = snippetFor(PageText{}, {0, 3, 9});
        QVERIFY(none.before.isEmpty() && none.match.isEmpty() && none.after.isEmpty());
    }

    void findAllIsFastOnManyPages()
    {
        const QStringList vocabulary = QStringLiteral(
            "reader page margin note memory recall interval attention column glyph ink paper sentence "
            "chapter figure index theory practice pattern signal habit session focus speed measure review "
            "answer question card link graph outline heading source method")
                                           .split(QLatin1Char(' '));
        QRandomGenerator rng(42);
        QStringList lines;
        QString line;
        int characters = 0;
        while (characters < 3000) {
            const QString word = vocabulary[rng.bounded(int(vocabulary.size()))];
            if (line.size() + word.size() + 1 > 70) {
                lines += line;
                characters += int(line.size()) + 1;
                line.clear();
            }
            line += line.isEmpty() ? word : QLatin1Char(' ') + word;
        }
        lines += line;
        const PageText page = makePage(0, lines);
        const int perPage = int(page.text.count(QStringLiteral("review")));
        QVERIFY2(perPage >= 5, qPrintable(QString::number(perPage)));

        const Pattern pattern = compiled(QStringLiteral("review"));
        constexpr int kPages = 3000;
        qsizetype found = 0;
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < kPages; ++i)
            found += pattern.findAll(page).size();
        const qint64 ms = timer.elapsed();
        qInfo("findAll over %d pages of %d characters found %lld matches in %lld ms", kPages,
              int(page.text.size()), qlonglong(found), qlonglong(ms));
        QCOMPARE(found, qsizetype(perPage) * kPages);
        QVERIFY2(ms < 500, qPrintable(QStringLiteral("took %1 ms").arg(ms)));
    }
};

QTEST_GUILESS_MAIN(TestSearch)
#include "tst_search.moc"
