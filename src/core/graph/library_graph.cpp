// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph/library_graph.h"

#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

namespace lectern::graph {
namespace {

constexpr int kVectorTerms = 32; // terms in each document's keyword vector
constexpr int kKeywordCount = 8;
constexpr int kMinTermLength = 3;
/// Longer than any word: a run of 6,000 letters in a PDF is not a keyword, and a keyword is
/// drawn whole.
constexpr int kMaxTermLength = 40;

double kindStrength(EdgeKind kind)
{
    switch (kind) {
    case EdgeKind::Link: return 1.0;
    case EdgeKind::NoteLink: return 0.8;
    case EdgeKind::Mention: return 0.5;
    case EdgeKind::Similarity: break;
    }
    return 0.0;
}

const QSet<QString> &stopWords()
{
    static const QSet<QString> words = [] {
        const char *list[] = {
            "a", "about", "above", "after", "again", "against", "all", "also", "am", "an", "and",
            "any", "are", "as", "at", "be", "because", "been", "before", "being", "below",
            "between", "both", "but", "by", "can", "could", "did", "do", "does", "doing", "down",
            "during", "each", "even", "few", "for", "from", "further", "had", "has", "have",
            "having", "he", "her", "here", "hers", "herself", "him", "himself", "his", "how", "however",
            "i", "if", "in", "into", "is", "it", "its", "itself", "just", "may", "me", "might",
            "more", "most", "much", "must", "my", "myself", "no", "nor", "not", "now", "of", "off",
            "on", "once", "one", "only", "or", "other", "our", "ours", "ourselves", "out", "over",
            "own", "same", "she", "should", "so", "some", "such", "than", "that", "the", "their",
            "theirs", "them", "themselves", "then", "there", "these", "they", "this", "those",
            "through", "thus", "to", "too", "two", "under", "until", "up", "upon", "us", "use",
            "used", "using", "very", "via", "was", "we", "were", "what", "when", "where", "which",
            "while", "who", "whom", "why", "will", "with", "within", "without", "would", "yet",
            "you", "your", "yours", "yourself", "yourselves", "et", "al", "eg", "ie", "etc",
            "pdf", "http", "https", "www", "fig", "figure", "table", "page", "pp", "vol",
        };
        QSet<QString> set;
        for (const char *word : list)
            set.insert(QString::fromLatin1(word));
        return set;
    }();
    return words;
}

// Case-folded runs of letters and digits. Everything else separates words, so a title matches
// only whole words and never the inside of a longer one.
QStringList words(const QString &text)
{
    QStringList out;
    int start = -1;
    for (int i = 0; i <= text.size(); ++i) {
        const bool inWord = i < text.size() && (text[i].isLetterOrNumber() || text[i].isMark());
        if (inWord && start < 0) {
            start = i;
        } else if (!inWord && start >= 0) {
            out.append(text.mid(start, i - start).toCaseFolded());
            start = -1;
        }
    }
    return out;
}

bool isTerm(const QString &word)
{
    if (word.size() < kMinTermLength || word.size() > kMaxTermLength || stopWords().contains(word))
        return false;
    return std::any_of(word.begin(), word.end(), [](QChar c) { return c.isLetter(); });
}

// A linked file reduced to the key it is matched on: its file name, unescaped and case-folded.
QString linkKey(QString target)
{
    for (const QChar cut : {QChar('#'), QChar('?')}) {
        const int at = target.indexOf(cut);
        if (at >= 0)
            target.truncate(at);
    }
    target = QUrl::fromPercentEncoding(target.toUtf8());
    const int slash = std::max(target.lastIndexOf('/'), target.lastIndexOf('\\'));
    return target.mid(slash + 1).trimmed().toCaseFolded();
}

// "[[Title|alias]]" and "[[Title#Heading]]" name Title.
QString noteKey(QString note)
{
    note = note.trimmed();
    if (note.startsWith(QLatin1String("[[")) && note.endsWith(QLatin1String("]]")))
        note = note.mid(2, note.size() - 4);
    for (const QChar cut : {QChar('|'), QChar('#')}) {
        const int at = note.indexOf(cut);
        if (at >= 0)
            note.truncate(at);
    }
    return note.simplified().toCaseFolded();
}

QString displayTitle(const DocSummary &doc)
{
    const QString title = doc.title.simplified();
    return title.isEmpty() ? QFileInfo(doc.path).completeBaseName() : title;
}

using TermVector = QHash<QString, double>; // unit length

// TF-IDF over the library, cut to each document's strongest terms.
QVector<QVector<std::pair<QString, double>>> rankedTerms(const QVector<QStringList> &docWords)
{
    const int n = docWords.size();
    QVector<QHash<QString, int>> counts(n);
    QHash<QString, int> documentFrequency;
    for (int i = 0; i < n; ++i) {
        for (const QString &word : docWords[i]) {
            if (isTerm(word))
                ++counts[i][word];
        }
        for (auto it = counts[i].cbegin(); it != counts[i].cend(); ++it)
            ++documentFrequency[it.key()];
    }

    QVector<QVector<std::pair<QString, double>>> ranked(n);
    for (int i = 0; i < n; ++i) {
        auto &terms = ranked[i];
        for (auto it = counts[i].cbegin(); it != counts[i].cend(); ++it) {
            const double tf = 1.0 + std::log(double(it.value()));
            const double idf = std::log((1.0 + n) / documentFrequency.value(it.key()));
            terms.append({it.key(), tf * idf});
        }
        std::sort(terms.begin(), terms.end(), [](const auto &a, const auto &b) {
            return a.second != b.second ? a.second > b.second : a.first < b.first;
        });
        if (terms.size() > kVectorTerms)
            terms.resize(kVectorTerms);
    }
    return ranked;
}

TermVector unitVector(const QVector<std::pair<QString, double>> &terms)
{
    double norm = 0.0;
    for (const auto &term : terms)
        norm += term.second * term.second;
    norm = std::sqrt(norm);
    TermVector vector;
    if (norm > 0.0) {
        for (const auto &term : terms)
            vector.insert(term.first, term.second / norm);
    }
    return vector;
}

// Sums in `a`'s ranked order so the result is the same on every run.
double cosine(const QVector<std::pair<QString, double>> &a, const TermVector &unitA, const TermVector &unitB)
{
    double dot = 0.0;
    for (const auto &term : a)
        dot += unitA.value(term.first) * unitB.value(term.first);
    return dot;
}

// One level of Louvain local moving: each node joins the neighbouring community with the best
// modularity gain, in index order, until nothing moves. Communities never cross a connected
// component, so this refines the components. Plain label propagation merges two cliques joined
// by one edge; this does not.
QVector<int> communities(int n, const QVector<Edge> &edges)
{
    // Ordered maps keep every floating-point sum in the same order on every run.
    QVector<std::map<int, double>> adjacency(n);
    for (const Edge &e : edges) {
        adjacency[e.from][e.to] += e.strength;
        adjacency[e.to][e.from] += e.strength;
    }
    QVector<double> degree(n, 0.0);
    double total = 0.0;
    for (int i = 0; i < n; ++i) {
        for (const auto &[_, w] : adjacency[i])
            degree[i] += w;
        total += degree[i];
    }

    QVector<int> community(n);
    std::iota(community.begin(), community.end(), 0);
    if (total <= 0.0)
        return community;

    QVector<double> communityDegree = degree;
    constexpr double kEpsilon = 1e-12;
    for (int round = 0; round < 64; ++round) {
        bool moved = false;
        for (int v = 0; v < n; ++v) {
            if (adjacency[v].empty())
                continue;
            const int current = community[v];
            communityDegree[current] -= degree[v];

            std::map<int, double> linkTo;
            for (const auto &[u, w] : adjacency[v])
                linkTo[community[u]] += w;
            auto gain = [&](int c) {
                const auto it = linkTo.find(c);
                return (it == linkTo.end() ? 0.0 : it->second) - communityDegree[c] * degree[v] / total;
            };

            // Ties keep the current community, then go to the lowest-numbered one.
            int best = current;
            double bestGain = gain(current);
            for (const auto &[c, _] : linkTo) {
                const double g = gain(c);
                if (g > bestGain + kEpsilon || (std::abs(g - bestGain) <= kEpsilon && best != current && c < best)) {
                    best = c;
                    bestGain = g;
                }
            }
            communityDegree[best] += degree[v];
            if (best != current) {
                community[v] = best;
                moved = true;
            }
        }
        if (!moved)
            break;
    }

    QHash<int, int> renumber;
    for (int &c : community)
        c = renumber.contains(c) ? renumber.value(c) : renumber.insert(c, renumber.size()).value();
    return community;
}

} // namespace

LibraryGraph buildLibraryGraph(const QVector<DocSummary> &documents, const GraphOptions &options)
{
    const int n = documents.size();
    LibraryGraph graph;
    graph.nodes.resize(n);

    QVector<QStringList> docWords(n);
    QHash<QString, QVector<int>> byFileName;
    QHash<QString, QVector<int>> byTitle;
    for (int i = 0; i < n; ++i) {
        const DocSummary &doc = documents[i];
        graph.nodes[i].id = doc.id;
        graph.nodes[i].title = displayTitle(doc);
        docWords[i] = words(doc.text);
        const QString fileName = QFileInfo(doc.path).fileName().toCaseFolded();
        if (!fileName.isEmpty())
            byFileName[fileName].append(i);
        byTitle[graph.nodes[i].title.toCaseFolded()].append(i);
    }

    std::map<std::pair<int, int>, EdgeKind> strongest;
    auto connect = [&strongest](int from, int to, EdgeKind kind) {
        if (from == to)
            return;
        const auto [it, inserted] = strongest.try_emplace({from, to}, kind);
        if (!inserted && kind < it->second)
            it->second = kind;
    };

    for (int i = 0; i < n; ++i) {
        for (const QString &file : documents[i].linkedFiles) {
            const QString key = linkKey(file);
            if (!key.isEmpty()) {
                for (const int j : byFileName.value(key))
                    connect(i, j, EdgeKind::Link);
            }
        }
        for (const QString &note : documents[i].noteLinks) {
            for (const int j : byTitle.value(noteKey(note)))
                connect(i, j, EdgeKind::NoteLink);
        }
    }

    // Mentions: index the titles of two or more words by their first word, then scan each text once.
    QVector<QStringList> titleWords(n);
    QHash<QString, QVector<int>> titlesByFirstWord;
    for (int j = 0; j < n; ++j) {
        titleWords[j] = words(graph.nodes[j].title);
        if (titleWords[j].size() >= 2)
            titlesByFirstWord[titleWords[j].first()].append(j);
    }
    for (int i = 0; i < n; ++i) {
        const QStringList &text = docWords[i];
        for (int at = 0; at < text.size(); ++at) {
            const auto candidates = titlesByFirstWord.constFind(text[at]);
            if (candidates == titlesByFirstWord.cend())
                continue;
            for (const int j : *candidates) {
                const QStringList &title = titleWords[j];
                if (j == i || at + title.size() > text.size())
                    continue;
                if (std::equal(title.begin(), title.end(), text.begin() + at))
                    connect(i, j, EdgeKind::Mention);
            }
        }
    }

    const auto ranked = rankedTerms(docWords);
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < std::min<int>(kKeywordCount, ranked[i].size()); ++k)
            graph.nodes[i].keywords.append(ranked[i][k].first);
    }

    for (const auto &[pair, kind] : strongest)
        graph.edges.append({pair.first, pair.second, kind, kindStrength(kind)});

    if (options.similarityEdges && options.maxSimilarPerNode > 0) {
        QVector<TermVector> vectors(n);
        for (int i = 0; i < n; ++i)
            vectors[i] = unitVector(ranked[i]);

        struct Candidate {
            int a, b;
            double score;
        };
        QVector<Candidate> candidates;
        for (int a = 0; a < n; ++a) {
            for (int b = a + 1; b < n; ++b) {
                if (strongest.contains({a, b}) || strongest.contains({b, a}))
                    continue;
                const double score = cosine(ranked[a], vectors[a], vectors[b]);
                if (score >= options.similarityThreshold && score > 0.0)
                    candidates.append({a, b, score});
            }
        }
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const Candidate &x, const Candidate &y) { return x.score > y.score; });
        QVector<int> similarCount(n, 0);
        for (const Candidate &c : candidates) {
            if (similarCount[c.a] >= options.maxSimilarPerNode || similarCount[c.b] >= options.maxSimilarPerNode)
                continue;
            ++similarCount[c.a];
            ++similarCount[c.b];
            graph.edges.append({c.a, c.b, EdgeKind::Similarity, std::min(1.0, c.score)});
        }
    }

    QVector<QSet<int>> neighbours(n);
    for (const Edge &e : graph.edges) {
        neighbours[e.from].insert(e.to);
        neighbours[e.to].insert(e.from);
    }
    const QVector<int> cluster = communities(n, graph.edges);
    for (int i = 0; i < n; ++i) {
        // Both terms saturate, so a weight means the same thing in a library of 5 or 500.
        const double degree = neighbours[i].size();
        const double seconds = documents[i].secondsRead > 0.0 && std::isfinite(documents[i].secondsRead)
                                   ? documents[i].secondsRead
                                   : 0.0;
        graph.nodes[i].weight = 0.6 * degree / (degree + 3.0) + 0.4 * seconds / (seconds + 3600.0);
        graph.nodes[i].cluster = cluster[i];
    }
    return graph;
}

} // namespace lectern::graph
