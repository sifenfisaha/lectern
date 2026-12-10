// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph/library_graph.h"
#include "pdf/document.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QTest>

using namespace lectern;
using namespace lectern::graph;

namespace {

using Pair = std::pair<QString, QString>; // (from title, to title)

const QStringList kLibraryFiles = {
    QStringLiteral("Spaced-Repetition.pdf"), QStringLiteral("Memory-Models.pdf"),
    QStringLiteral("Flashcard-Design.pdf"),  QStringLiteral("Reading-Speed.pdf"),
    QStringLiteral("Typography-Basics.pdf"), QStringLiteral("Color-And-Contrast.pdf"),
};

// The citations written into tests/fixtures/src/gen.py (LIB table).
const QSet<Pair> kCitations = {
    {"Spaced Repetition", "Memory Models"},  {"Spaced Repetition", "Flashcard Design"},
    {"Memory Models", "Spaced Repetition"},  {"Flashcard Design", "Spaced Repetition"},
    {"Flashcard Design", "Reading Speed"},   {"Reading Speed", "Typography Basics"},
    {"Typography Basics", "Color And Contrast"},
};

bool namesPdf(const QString &uri)
{
    QString target = uri;
    target.truncate(target.indexOf('#') >= 0 ? target.indexOf('#') : target.size());
    return target.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive);
}

DocSummary summarize(const QString &path)
{
    auto view = pdf::View::open(path);
    auto doc = pdf::Document::open(path);
    if (!view || !doc)
        return {};
    DocSummary s;
    s.id = QFileInfo(path).fileName();
    s.path = path;
    s.title = (*doc)->info().title;
    for (int page = 0; page < (*view)->pageCount(); ++page) {
        for (const RawWord &word : (*view)->words(page))
            s.text += word.text + QLatin1Char(' ');
        for (const Link &link : (*view)->links(page)) {
            if (link.kind == Link::Kind::File)
                s.linkedFiles << link.file;
            else if (link.kind == Link::Kind::Uri && namesPdf(link.uri))
                s.linkedFiles << link.uri;
        }
    }
    return s;
}

QVector<DocSummary> fixtureLibrary()
{
    QVector<DocSummary> docs;
    for (const QString &file : kLibraryFiles)
        docs.append(summarize(QStringLiteral(LECTERN_FIXTURES_DIR "/library/") + file));
    return docs;
}

QSet<Pair> pairsOf(const LibraryGraph &g, EdgeKind kind)
{
    QSet<Pair> pairs;
    for (const Edge &e : g.edges) {
        if (e.kind == kind)
            pairs.insert({g.nodes[e.from].title, g.nodes[e.to].title});
    }
    return pairs;
}

int countKind(const LibraryGraph &g, EdgeKind kind)
{
    return std::count_if(g.edges.begin(), g.edges.end(), [kind](const Edge &e) { return e.kind == kind; });
}

const Edge *edgeBetween(const LibraryGraph &g, int a, int b)
{
    for (const Edge &e : g.edges) {
        if ((e.from == a && e.to == b) || (e.from == b && e.to == a))
            return &e;
    }
    return nullptr;
}

DocSummary doc(const QString &title, const QString &text, const QString &path = {})
{
    DocSummary d;
    d.id = title;
    d.title = title;
    d.path = path.isEmpty() ? QStringLiteral("/library/") + title + QStringLiteral(".pdf") : path;
    d.text = text;
    return d;
}

// Distinct vocabularies: no word is shared between two of these lists.
const QString kPlants = QStringLiteral("photosynthesis chlorophyll stomata xylem phloem leaf root sunlight glucose");
const QString kVolcano = QStringLiteral("volcano magma tectonic eruption lava basalt crater mantle caldera");
const QString kMusic = QStringLiteral("violin orchestra concerto symphony cello tempo melody harmony baton");
const QString kDatabase = QStringLiteral("database index query transaction schema table join cursor commit");
const QString kSailing = QStringLiteral("sailing hull keel rudder spinnaker mast tack jib harbour");

QString repeat(const QString &words, int times)
{
    QStringList out;
    for (int i = 0; i < times; ++i)
        out << words;
    return out.join(QLatin1Char(' '));
}

bool hasSimilarity(const LibraryGraph &g, int a, int b)
{
    const Edge *e = edgeBetween(g, a, b);
    return e && e->kind == EdgeKind::Similarity;
}

int similarDegree(const LibraryGraph &g, int node)
{
    return std::count_if(g.edges.begin(), g.edges.end(), [node](const Edge &e) {
        return e.kind == EdgeKind::Similarity && (e.from == node || e.to == node);
    });
}

} // namespace

class LibraryGraphTest : public QObject {
    Q_OBJECT

private slots:
    void fixtureLinksBecomeLinkEdges()
    {
        const QVector<DocSummary> docs = fixtureLibrary();
        for (const DocSummary &d : docs)
            QVERIFY2(!d.text.isEmpty(), qPrintable(d.path));

        const LibraryGraph g = buildLibraryGraph(docs);
        QCOMPARE(g.nodes.size(), docs.size());
        for (int i = 0; i < docs.size(); ++i)
            QCOMPARE(g.nodes[i].id, docs[i].id);

        QCOMPARE(pairsOf(g, EdgeKind::Link), kCitations);

        QSet<std::pair<int, int>> directed;
        for (const Edge &e : g.edges) {
            QVERIFY(e.from != e.to);
            QVERIFY2(!directed.contains({e.from, e.to}), "two edges in one direction");
            directed.insert({e.from, e.to});
            QVERIFY(e.strength > 0.0 && e.strength <= 1.0);
        }
        const QSet<Pair> links = pairsOf(g, EdgeKind::Link);
        for (const Pair &mention : pairsOf(g, EdgeKind::Mention))
            QVERIFY(!links.contains(mention));
    }

    void withoutLinksTheTitlesBecomeMentions()
    {
        QVector<DocSummary> docs = fixtureLibrary();
        for (DocSummary &d : docs)
            d.linkedFiles.clear();
        const LibraryGraph g = buildLibraryGraph(docs);
        QCOMPARE(countKind(g, EdgeKind::Link), 0);
        QCOMPARE(pairsOf(g, EdgeKind::Mention), kCitations);
    }

    void mentionNeedsAWholeTitleOfTwoWordsOrMore()
    {
        const QVector<DocSummary> docs = {
            doc("Memory", "Memory memory MEMORY, everything here is about memory."),
            doc("Notes", "We read Memory and memory again."),
            doc("Color Contrast", "Nothing here."),
            doc("Paint", "Multicolor contrasts and colorcontrast are not the title."),
            doc("Print", "Good color\ncontrast matters."),
        };
        const LibraryGraph g = buildLibraryGraph(docs, {.similarityEdges = false});
        QCOMPARE(pairsOf(g, EdgeKind::Mention), (QSet<Pair>{{"Print", "Color Contrast"}}));
    }

    void noteLinksMatchTitlesIgnoringCase()
    {
        QVector<DocSummary> docs = {
            doc("Spaced Repetition", "Spaced repetition text that mentions Memory Models."),
            doc("Memory Models", "Memory text."),
            doc("Reading Speed", "Reading text."),
        };
        docs[0].noteLinks = {QStringLiteral("memory MODELS"), QStringLiteral("Unknown Paper")};
        docs[2].noteLinks = {QStringLiteral("[[SPACED repetition]]")};
        const LibraryGraph g = buildLibraryGraph(docs, {.similarityEdges = false});
        QCOMPARE(pairsOf(g, EdgeKind::NoteLink),
                 (QSet<Pair>{{"Spaced Repetition", "Memory Models"}, {"Reading Speed", "Spaced Repetition"}}));
        // The mention of Memory Models runs the same direction as the note link, which outranks it.
        QCOMPARE(countKind(g, EdgeKind::Mention), 0);
        QCOMPARE(g.edges.size(), 2);
    }

    void similarityJoinsDocumentsWithSharedVocabulary()
    {
        const QVector<DocSummary> docs = {
            doc("A", repeat(kPlants, 3) + " garden"),
            doc("B", repeat(kPlants, 2) + " botany"),
            doc("C", repeat(kVolcano, 3)),
            doc("D", repeat(kMusic, 3)),
            doc("E", repeat(kDatabase, 3)),
        };
        const LibraryGraph g = buildLibraryGraph(docs);
        QVERIFY(hasSimilarity(g, 0, 1));
        QCOMPARE(countKind(g, EdgeKind::Similarity), 1);
        const Edge *e = edgeBetween(g, 0, 1);
        QVERIFY(e->strength >= GraphOptions{}.similarityThreshold && e->strength <= 1.0);

        QCOMPARE(countKind(buildLibraryGraph(docs, {.similarityEdges = false}), EdgeKind::Similarity), 0);
        QCOMPARE(countKind(buildLibraryGraph(docs, {.similarityThreshold = 1.01}), EdgeKind::Similarity), 0);
    }

    void similarityHonoursThresholdAndPerNodeLimit()
    {
        // A hub shares half its vocabulary with each of four documents that share nothing else.
        const QVector<DocSummary> docs = {
            doc("Hub", QStringList{kPlants, kVolcano, kMusic, kDatabase}.join(' ')),
            doc("P", kPlants + ' ' + kSailing),
            doc("V", kVolcano + " quokka quasar quench quaver quibble"),
            doc("M", kMusic + " quartz quorum quiver quintet quill"),
            doc("D", kDatabase + " zebra zenith zephyr zigzag zodiac"),
        };
        GraphOptions loose;
        loose.similarityThreshold = 0.05;
        loose.maxSimilarPerNode = 10;
        const LibraryGraph all = buildLibraryGraph(docs, loose);
        QCOMPARE(similarDegree(all, 0), 4);

        for (const int limit : {1, 2, 3}) {
            GraphOptions limited = loose;
            limited.maxSimilarPerNode = limit;
            const LibraryGraph g = buildLibraryGraph(docs, limited);
            for (int i = 0; i < docs.size(); ++i)
                QVERIFY(similarDegree(g, i) <= limit);
            QCOMPARE(similarDegree(g, 0), limit);
        }

        GraphOptions none = loose;
        none.maxSimilarPerNode = 0;
        QCOMPARE(countKind(buildLibraryGraph(docs, none), EdgeKind::Similarity), 0);

        // Each pair shares about a third of its terms; a strict threshold drops them all.
        GraphOptions strict = loose;
        strict.similarityThreshold = 0.9;
        QCOMPARE(countKind(buildLibraryGraph(docs, strict), EdgeKind::Similarity), 0);
        for (const Edge &e : all.edges)
            QVERIFY(e.strength >= loose.similarityThreshold);
    }

    void similarityNeverDoublesAStrongerEdge()
    {
        QVector<DocSummary> docs = {
            doc("A", repeat(kPlants, 3)),
            doc("B", repeat(kPlants, 3)),
            doc("C", repeat(kVolcano, 3)),
        };
        docs[1].linkedFiles = {QStringLiteral("A.pdf")};
        const LibraryGraph g = buildLibraryGraph(docs);
        QCOMPARE(g.edges.size(), 1);
        QCOMPARE(g.edges[0].kind, EdgeKind::Link);
        QCOMPARE(g.edges[0].from, 1);
        QCOMPARE(g.edges[0].to, 0);
    }

    void linkedFilesMatchByFileNameIgnoringCaseAndEscaping()
    {
        QVector<DocSummary> docs = {
            doc("Citing One", "x", QStringLiteral("/home/r/papers/citing.pdf")),
            doc("Memory Models", "y", QStringLiteral("/home/r/library/Memory Models.pdf")),
            doc("Other Paper", "z", QStringLiteral("/srv/other paper.PDF")),
            doc("Citing Two", "w", QStringLiteral("/home/r/papers/citing-two.pdf")),
        };
        docs[0].linkedFiles = {QStringLiteral("Memory%20Models.pdf"), QStringLiteral("Missing.pdf"),
                               QStringLiteral("citing.pdf")};
        docs[3].linkedFiles = {QStringLiteral("file:///C:/Docs/MEMORY%20models.pdf#page=3"),
                               QStringLiteral("C:\\Archive\\OTHER PAPER.pdf")};
        const LibraryGraph g = buildLibraryGraph(docs, {.similarityEdges = false});
        QCOMPARE(pairsOf(g, EdgeKind::Link), (QSet<Pair>{{"Citing One", "Memory Models"},
                                                         {"Citing Two", "Memory Models"},
                                                         {"Citing Two", "Other Paper"}}));
        QCOMPARE(g.edges.size(), 3);
    }

    void weightGrowsWithDegreeAndReading()
    {
        QVector<DocSummary> docs = {
            doc("Hub", "alpha"), doc("Leaf One", "beta"), doc("Leaf Two", "gamma"),
            doc("Alone Unread", "delta"), doc("Alone Read", "epsilon"), doc("Alone Read More", "zeta"),
        };
        docs[0].linkedFiles = {QStringLiteral("Leaf One.pdf"), QStringLiteral("Leaf Two.pdf")};
        docs[4].secondsRead = 600;
        docs[5].secondsRead = 36000;
        const LibraryGraph g = buildLibraryGraph(docs, {.similarityEdges = false});
        for (const Node &n : g.nodes)
            QVERIFY(n.weight >= 0.0 && n.weight <= 1.0);
        QVERIFY(g.nodes[0].weight > g.nodes[1].weight);
        QVERIFY(g.nodes[1].weight > g.nodes[3].weight);
        QVERIFY(g.nodes[4].weight > g.nodes[3].weight);
        QVERIFY(g.nodes[5].weight > g.nodes[4].weight);

        DocSummary extreme = doc("Extreme", "omega");
        extreme.secondsRead = 1e12;
        QVector<DocSummary> many = {extreme};
        for (int i = 0; i < 50; ++i) {
            many.append(doc(QStringLiteral("Cited %1").arg(i), "x"));
            many[0].linkedFiles << QStringLiteral("Cited %1.pdf").arg(i);
        }
        const double w = buildLibraryGraph(many).nodes[0].weight;
        QVERIFY(w > 0.9 && w <= 1.0);
    }

    void keywordsAreDistinctiveAndSkipStopWords()
    {
        const QStringList stop = {"the", "and", "of", "to", "in", "is", "that", "with", "for", "this", "are", "was"};
        const QVector<DocSummary> fixtures = fixtureLibrary();
        QVector<DocSummary> docs = fixtures;
        docs.append(doc("Stop Heavy", "The cat and the dog of the town is that with the hat. "
                                      "This is the cat, and this is the dog, for the town."));
        docs.append(doc("Empty", ""));
        const LibraryGraph g = buildLibraryGraph(docs);
        for (int i = 0; i < docs.size() - 1; ++i) {
            QVERIFY2(!g.nodes[i].keywords.isEmpty(), qPrintable(g.nodes[i].title));
            for (const QString &k : g.nodes[i].keywords)
                QVERIFY2(!stop.contains(k), qPrintable(k));
        }
        QVERIFY(g.nodes.last().keywords.isEmpty());
        QVERIFY(g.nodes[docs.size() - 2].keywords.contains(QStringLiteral("cat")));
        // Reading Speed's best keyword is one of its own topic words (gen.py LIB table).
        const QStringList readingVocabulary =
            QStringLiteral("reading speed words minute pace attention session measure").split(' ');
        QVERIFY2(readingVocabulary.contains(g.nodes[3].keywords.first()), qPrintable(g.nodes[3].keywords.join(',')));
    }

    // A keyword is drawn whole on a chip. A PDF can hold one "word" of any length.
    void aKeywordIsAWordNotARunOfLetters()
    {
        QVector<DocSummary> docs = fixtureLibrary();
        const QString run(6000, u'x');
        docs.append(doc(QStringLiteral("Run"), QStringLiteral("lantern %1 lantern harbour %1 harbour %1").arg(run)));
        const LibraryGraph g = buildLibraryGraph(docs);
        QVERIFY(!g.nodes.last().keywords.isEmpty());
        for (const QString &keyword : g.nodes.last().keywords)
            QVERIFY2(keyword.size() <= 40, qPrintable(QStringLiteral("a keyword of %1 letters").arg(keyword.size())));
    }

    void clustersFollowDenseGroupsDeterministically()
    {
        // Two triangles joined by one bridge, plus a loner.
        QVector<DocSummary> docs;
        for (int i = 0; i < 7; ++i)
            docs.append(doc(QStringLiteral("Doc %1").arg(i), QStringLiteral("word%1").arg(i)));
        auto link = [&](int a, int b) { docs[a].linkedFiles << QStringLiteral("Doc %1.pdf").arg(b); };
        link(0, 1); link(1, 2); link(2, 0);
        link(3, 4); link(4, 5); link(5, 3);
        link(2, 3);
        const LibraryGraph g = buildLibraryGraph(docs);
        const auto c = [&](int i) { return g.nodes[i].cluster; };
        QCOMPARE(c(0), c(1));
        QCOMPARE(c(1), c(2));
        QCOMPARE(c(3), c(4));
        QCOMPARE(c(4), c(5));
        QVERIFY(c(0) != c(3));
        QVERIFY(c(6) != c(0) && c(6) != c(3));

        for (int run = 0; run < 5; ++run) {
            const LibraryGraph again = buildLibraryGraph(docs);
            for (int i = 0; i < docs.size(); ++i)
                QCOMPARE(again.nodes[i].cluster, g.nodes[i].cluster);
        }
    }

    void titleFallsBackToFileName()
    {
        DocSummary untitled = doc(QString(), "text", QStringLiteral("/x/Harbour Field Notes.pdf"));
        DocSummary citing = doc("Citing", "As Harbour Field Notes says.");
        const LibraryGraph g = buildLibraryGraph({untitled, citing}, {.similarityEdges = false});
        QCOMPARE(g.nodes[0].title, QStringLiteral("Harbour Field Notes"));
        QCOMPARE(pairsOf(g, EdgeKind::Mention), (QSet<Pair>{{"Citing", "Harbour Field Notes"}}));
    }

    void emptyLibrary()
    {
        const LibraryGraph g = buildLibraryGraph({});
        QVERIFY(g.nodes.isEmpty());
        QVERIFY(g.edges.isEmpty());

        const LibraryGraph one = buildLibraryGraph({doc("Only One", "")});
        QCOMPARE(one.nodes.size(), 1);
        QVERIFY(one.edges.isEmpty());
        QCOMPARE(one.nodes[0].weight, 0.0);
    }
};

QTEST_GUILESS_MAIN(LibraryGraphTest)
#include "tst_library_graph.moc"
