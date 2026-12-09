// SPDX-License-Identifier: GPL-3.0-or-later
// The graph that links the PDFs of a library to each other, and a force-directed layout for it.
// Pure: the app supplies what it knows about each document.
#pragma once

#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVector>

namespace lectern::graph {

/// What the builder knows about one document.
struct DocSummary {
    QString id;              ///< Stable key chosen by the caller.
    QString path;
    QString title;
    QString author;
    QString text;            ///< A sample of the text: the first pages, a few thousand words.
    QStringList linkedFiles; ///< Targets of file links and of URIs that name a PDF.
    QStringList noteLinks;   ///< Titles written as [[Title]] in the reader's notes on this document.
    double secondsRead = 0.0;
};

enum class EdgeKind {
    Link,       ///< The document links to the other file.
    NoteLink,   ///< A note on the document names the other one as [[Title]].
    Mention,    ///< The document's text contains the other one's title.
    Similarity, ///< The two share distinctive vocabulary.
};

struct Node {
    QString id;
    QString title;
    QStringList keywords; ///< Its most distinctive terms, best first.
    double weight = 0.0;  ///< 0..1 size hint from how connected and how much read it is.
    int cluster = 0;      ///< Nodes that belong together share a cluster number.
};

struct Edge {
    int from = 0; ///< Index into LibraryGraph::nodes.
    int to = 0;
    EdgeKind kind = EdgeKind::Link;
    double strength = 1.0; ///< 0..1.
};

struct LibraryGraph {
    QVector<Node> nodes; ///< Same order as the summaries passed in.
    QVector<Edge> edges;
};

struct GraphOptions {
    bool similarityEdges = true;
    double similarityThreshold = 0.22; ///< Minimum cosine similarity of the keyword vectors.
    int maxSimilarPerNode = 3;
};

/// Builds the graph. Link, NoteLink and Mention edges run from the citing document to the cited
/// one. A linked file matches a document by file name, ignoring case and URL escaping. A title
/// is a Mention only when it has at least two words and appears as a whole phrase. Similarity
/// edges compare TF-IDF vectors over the whole library, skip stop words, and are added only
/// between documents that no stronger edge already joins. Between any two documents there is at
/// most one edge per direction: the strongest kind wins, in the order listed on EdgeKind.
LibraryGraph buildLibraryGraph(const QVector<DocSummary> &documents, const GraphOptions &options = {});

/// A force-directed layout: linked nodes pull together, all nodes push apart, and a weak pull
/// keeps the graph around the origin. Deterministic for a given seed.
class ForceLayout {
public:
    /// No two node centres come closer than this once a step has run, unless both are pinned.
    static constexpr double kMinDistance = 24.0;

    ForceLayout(int nodeCount, const QVector<Edge> &edges, quint32 seed = 1);

    /// Advances the simulation one tick. Returns false once the layout has come to rest.
    bool step();
    const QVector<QPointF> &positions() const { return m_positions; }

    /// Holds a node at `position` (while it is dragged) and wakes the simulation.
    void pin(int node, const QPointF &position);
    void unpin(int node);
    /// Wakes a settled simulation.
    void reheat();

private:
    struct Spring {
        int a = 0;
        int b = 0;
        double strength = 1.0;
    };
    QVector<QPointF> m_positions;
    QVector<QPointF> m_velocities;
    QVector<bool> m_pinned;
    QVector<Spring> m_springs;
    QVector<int> m_degree;
    double m_alpha = 1.0;
    quint32 m_random = 1;
};

} // namespace lectern::graph
