// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugins/panel.h"

#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextTable>

#include <random>

using namespace lectern::plugins;
using namespace Qt::StringLiterals;

namespace {

/// What the reader of the text makes of an excerpt.
struct Read {
    int cells = 0;
    int blocks = 0;
    int pictures = 0;
    QString text;
};

void countCells(const QTextFrame *frame, int &cells)
{
    if (const auto *table = qobject_cast<const QTextTable *>(frame))
        cells += table->rows() * table->columns();
    for (const QTextFrame *child : frame->childFrames())
        countCells(child, cells);
}

Read read(const QString &markdown)
{
    QTextDocument document;
    readPanelMarkdown(document, markdown);
    Read result;
    countCells(document.rootFrame(), result.cells);
    result.blocks = document.blockCount();
    result.text = document.toPlainText();
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it)
            result.pictures += it.fragment().charFormat().isImageFormat() ? 1 : 0;
    }
    return result;
}

QString table(int columns, int rows, const QString &lineEnd = u"\n"_s)
{
    const auto row = [columns](const QString &cell) { return u"|"_s + (cell + u"|"_s).repeated(columns); };
    QStringList lines{row(u"h"_s), row(u"-"_s)};
    for (int i = 0; i < rows; ++i)
        lines.append(row(u"c"_s));
    return lines.join(lineEnd);
}

} // namespace

class PanelTest : public QObject {
    Q_OBJECT

private slots:
    void aShortTextIsShownWhole()
    {
        for (const QString &text : {QString(), u"one line"_s, u"# Title\n\nTwo paragraphs.\n\nAnd a third.\n"_s}) {
            const PanelExcerpt excerpt = panelExcerpt(text);
            QCOMPARE(excerpt.text, text);
            QVERIFY(!excerpt.cut);
        }
    }

    void aLongTextEndsAtALine_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<qsizetype>("shown");

        QTest::newRow("401 lines") << u"line\n"_s.repeated(401) << qsizetype(5 * 400);
        // md4c ends a line at \r as well. Counting only \n would let 4,000 lines pass as one.
        QTest::newRow("lines ending in \\r") << u"line\r"_s.repeated(4000) << qsizetype(5 * 400);
        QTest::newRow("lines ending in \\r\\n") << u"line\r\n"_s.repeated(4000) << qsizetype(6 * 400);
        // Lines of 99 characters and a line end, a few more than fit.
        QTest::newRow("too many characters") << (u"x"_s.repeated(99) + u'\n').repeated(kPanelChars / 100 + 3)
                                             << qsizetype(100 * (kPanelChars / 100));
        QTest::newRow("a long last line") << (u"short\n"_s + u"x"_s.repeated(20000)) << qsizetype(6);
    }

    void aLongTextEndsAtALine()
    {
        QFETCH(QString, text);
        QFETCH(qsizetype, shown);
        const PanelExcerpt excerpt = panelExcerpt(text);
        QVERIFY(excerpt.cut);
        QCOMPARE(excerpt.text.size(), shown);
        QCOMPARE(excerpt.text, text.first(shown));
    }

    void exactlyTheLimitsFit()
    {
        const QString lines = u"line\n"_s.repeated(kPanelLines);
        QVERIFY(!panelExcerpt(lines).cut);
        const QString characters = u"x"_s.repeated(kPanelChars);
        QVERIFY(!panelExcerpt(characters).cut);
        QCOMPARE(panelExcerpt(characters).text, characters);
    }

    void oneLineThatIsTooLongShowsItsStart()
    {
        const PanelExcerpt excerpt = panelExcerpt(u"x"_s.repeated(kPanelChars + 1));
        QVERIFY(excerpt.cut);
        QCOMPARE(excerpt.text, u"x"_s.repeated(kPanelChars) + u'…');
    }

    // `- - - x` is three lists, one inside the other, and each is an item to draw.
    void aLineCountsOnceForEachListItOpens_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<qsizetype>("shown");

        QTest::newRow("one line of 8,000 bullets") << u"- "_s.repeated(8000) + u"x"_s << qsizetype(0);
        QTest::newRow("one line of 8,000 numbers") << u"1. "_s.repeated(8000) + u"x"_s << qsizetype(0);
        QTest::newRow("bullets behind quote marks") << u"> - "_s.repeated(4000) + u"x"_s << qsizetype(0);
        QTest::newRow("tabs after the bullets") << u"-\t"_s.repeated(8000) + u"x"_s << qsizetype(0);
        QTest::newRow("mixed markers") << u"- 1) + * "_s.repeated(2000) + u"x"_s << qsizetype(0);
        // 40 lists a line: ten lines make 400.
        QTest::newRow("forty a line") << (u"- "_s.repeated(40) + u"x\n"_s).repeated(50) << qsizetype(82 * 10);
    }

    void aLineCountsOnceForEachListItOpens()
    {
        QFETCH(QString, text);
        QFETCH(qsizetype, shown);
        // Unbounded, each of these is more than a thousand items.
        QVERIFY2(read(text).blocks > 1000, qPrintable(u"only %1 blocks"_s.arg(read(text).blocks)));
        const PanelExcerpt excerpt = panelExcerpt(text);
        QVERIFY(excerpt.cut);
        QCOMPARE(excerpt.text, text.first(shown));
        const int blocks = read(excerpt.text).blocks;
        QVERIFY2(blocks <= kPanelLines, qPrintable(u"%1 blocks"_s.arg(blocks)));
    }

    void honestLinesAreNotTakenForLists()
    {
        // Rules, separators, numbers and emphasis at the start of a line open no list.
        const QString text = u"-----\n*****\n**bold** words\n2026 was the year\n-not a list\n1.5 is a number\n1234567890. too long for a list\n"_s
                                 .repeated(50);
        QVERIFY(!panelExcerpt(text).cut);
    }

    void aTableKeepsItsFirstCells()
    {
        // 5 columns: a heading row and 79 more make 400 cells.
        const QString fits = table(5, 79);
        QVERIFY(!panelExcerpt(fits).cut);
        QCOMPARE(read(fits).cells, 400);

        const PanelExcerpt excerpt = panelExcerpt(table(5, 5000));
        QVERIFY(excerpt.cut);
        QCOMPARE(excerpt.text, fits + u'\n');
        QCOMPARE(read(excerpt.text).cells, 400);
    }

    void textWithPipesIsNotTakenForATable()
    {
        // 300 lines of a listing with pipes in them, and no row of hyphens: all of it is shown.
        const QString listing = u"if (a || b) | c;\n"_s.repeated(300);
        QVERIFY(!panelExcerpt(listing).cut);
        QCOMPARE(read(listing).cells, 0);
    }

    // The limit holds for what md4c makes of the excerpt, whatever shape the table hides in.
    void noShapeOfTablePassesTheLimit_data()
    {
        QTest::addColumn<QString>("text");

        // md4c gives a row all its columns even when the line names one cell. It makes no table
        // of a much wider heading row with rows like these, so 8 columns is the shape to hold.
        const QString wide = table(8, 0) + u'\n';
        QTest::newRow("rows without pipes") << wide + u"x\n"_s.repeated(390);
        QTest::newRow("line ends \\r") << table(8, 300, u"\r"_s);
        QTest::newRow("line ends \\r\\n") << table(8, 300, u"\r\n"_s);
        QTest::newRow("in a quote") << u"> "_s + table(8, 300, u"\n> "_s);
        QTest::newRow("in a list") << u"- "_s + table(8, 300, u"\n  "_s);
        QTest::newRow("form feeds between rows") << wide + u"x\n\f\n"_s.repeated(190);
        QTest::newRow("rows of hyphens as rows") << wide + (u"|"_s + u"-|"_s.repeated(8) + u'\n').repeated(390);
        // A heading does not end a table. Its line is one more row.
        QTest::newRow("a heading inside") << table(8, 100) + u"\n# Next\n"_s + u"|c|c|c|c|c|c|c|c|\n"_s.repeated(200);
        QTest::newRow("many small tables") << (table(3, 2) + u"\n\n"_s).repeated(90);
        QTest::newRow("no outer pipes") << u"a|b|c\n-|-|-\n"_s + u"1|2|3\n"_s.repeated(390);
    }

    void noShapeOfTablePassesTheLimit()
    {
        QFETCH(QString, text);
        // Each shape is a real flood before the excerpt is taken.
        QVERIFY2(read(text).cells > 2 * kPanelCells, qPrintable(u"only %1 cells"_s.arg(read(text).cells)));
        const PanelExcerpt excerpt = panelExcerpt(text);
        QVERIFY(excerpt.cut);
        const int cells = read(excerpt.text).cells;
        QVERIFY2(cells <= kPanelCells, qPrintable(u"%1 cells"_s.arg(cells)));
        // And the limit is not met by showing nothing.
        QVERIFY2(cells > kPanelCells / 4, qPrintable(u"only %1 cells"_s.arg(cells)));
    }

    // The count of cells is an estimate made without reading the Markdown. Here md4c reads 3,000
    // texts built from the pieces tables are made of, and the estimate is never under its count.
    void theEstimateIsNeverUnderWhatIsRead()
    {
        const QStringList pieces{
            u"|"_s, u"|"_s, u"-"_s, u"-"_s, u"--"_s, u":"_s, u" "_s, u"\t"_s, u"a"_s, u"b|c"_s, u"|-|-|"_s, u"-|-"_s,
            u"> "_s, u"- "_s, u"1. "_s, u"# "_s, u"```"_s, u"\v"_s, u"\f"_s, u" "_s, u"\\|"_s, u"`|`"_s,
        };
        const QStringList ends{u"\n"_s, u"\n"_s, u"\n"_s, u"\r"_s, u"\r\n"_s, u"\n\n"_s, u"\n \n"_s};
        std::mt19937 random(20261210);
        const auto pick = [&random](const QStringList &from) { return from.at(int(random() % from.size())); };
        int withTables = 0;
        int most = 0;
        int mostBlocks = 0;
        for (int round = 0; round < 3000; ++round) {
            QString text;
            const int lines = 2 + int(random() % 200);
            for (int line = 0; line < lines; ++line) {
                // Half the lines repeat the line before, which is how a table grows.
                if (line > 1 && random() % 2 == 0) {
                    const qsizetype from = text.lastIndexOf(u'\n', text.size() - 2);
                    text += text.mid(from + 1);
                    continue;
                }
                for (int piece = int(random() % 12); piece >= 0; --piece)
                    text += pick(pieces);
                text += pick(ends);
            }
            const PanelExcerpt excerpt = panelExcerpt(text);
            const Read made = read(excerpt.text);
            QVERIFY2(made.cells <= kPanelCells,
                     qPrintable(u"round %1: %2 cells from %3"_s.arg(round).arg(made.cells).arg(QString::fromUtf8(excerpt.text.toUtf8().toPercentEncoding()))));
            // Every cell is a block to draw, and so is every list a line opens.
            QVERIFY2(made.blocks <= kPanelLines + kPanelCells + 2,
                     qPrintable(u"round %1: %2 blocks from %3"_s.arg(round).arg(made.blocks).arg(QString::fromUtf8(excerpt.text.toUtf8().toPercentEncoding()))));
            mostBlocks = std::max(mostBlocks, made.blocks);
            withTables += made.cells > 0 ? 1 : 0;
            most = std::max(most, made.cells);
        }
        // The texts do exercise tables, and some come close to the limit.
        QVERIFY2(withTables > 300, qPrintable(u"%1 texts had a table"_s.arg(withTables)));
        QVERIFY2(most > kPanelCells / 2, qPrintable(u"the largest had %1 cells"_s.arg(most)));
        QVERIFY2(mostBlocks > kPanelLines / 2, qPrintable(u"the largest had %1 blocks"_s.arg(mostBlocks)));
    }

    void aPictureIsReplacedByItsDescription_data()
    {
        QTest::addColumn<QString>("markdown");
        QTest::addColumn<QString>("shown");

        // /dev/zero never ends. The app read it until memory ran out.
        QTest::newRow("a file") << u"before ![a red picture](file:///dev/zero) after"_s << u"before a red picture after"_s;
        QTest::newRow("no description") << u"before ![](file:///dev/zero) after"_s << u"before  after"_s;
        QTest::newRow("an address") << u"![chart](https://example.com/chart.png?words=secret)"_s << u"chart"_s;
        QTest::newRow("two alike") << u"![a](x.png)![a](x.png)"_s << u"aa"_s;
        QTest::newRow("in a link") << u"[![logo](logo.png)](https://example.com/)"_s << u"logo"_s;
        QTest::newRow("in a heading") << u"# Title ![mark](mark.svg)\n\ntext"_s << u"Title mark\ntext"_s;
        QTest::newRow("in a table") << u"|a|b|\n|-|-|\n|![one](1.png)|![two](2.png)|"_s << u"a\nb\none\ntwo"_s;
    }

    void aPictureIsReplacedByItsDescription()
    {
        QFETCH(QString, markdown);
        QFETCH(QString, shown);
        const Read made = read(markdown);
        QCOMPARE(made.pictures, 0);
        QCOMPARE(made.text.trimmed(), shown);

        QTextDocument document;
        readPanelMarkdown(document, markdown);
        const QString html = document.toHtml();
        QVERIFY2(!html.contains(u"<img"_s), qPrintable(html));
        QVERIFY2(!html.contains(u"/dev/zero"_s) && !html.contains(u".png"_s) && !html.contains(u".svg"_s), qPrintable(html));
    }

    void htmlInTheTextStaysText_data()
    {
        QTest::addColumn<QString>("markdown");

        QTest::newRow("a picture") << u"One <img src=\"file:///dev/zero\"> two"_s;
        QTest::newRow("a table") << u"<table><tr><td>a</td><td>b</td></tr></table>"_s;
        QTest::newRow("a background") << u"<body background=\"file:///dev/zero\">text</body>"_s;
        QTest::newRow("a style") << u"<div style=\"background-image: url(file:///dev/zero)\">text</div>"_s;
    }

    void htmlInTheTextStaysText()
    {
        QFETCH(QString, markdown);
        const Read made = read(markdown);
        QCOMPARE(made.pictures, 0);
        QCOMPARE(made.cells, 0);
        QCOMPARE(made.text.trimmed(), markdown);
    }
};

QTEST_MAIN(PanelTest)
#include "tst_panel.moc"
