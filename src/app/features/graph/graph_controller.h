// SPDX-License-Identifier: GPL-3.0-or-later
// Feeds the library graph. Reads the text, links and notes of every PDF of the library on the
// render workers, caches what it read in the store, and builds the graph off the GUI thread.
#pragma once

#include "core/render_service.h"
#include "graph/library_graph.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointF>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace lectern {

/// One document of the library, as the graph shows it.
struct GraphDocument {
    qint64 id = 0;
    QString path;
    QString title;
    QString author;
    int pageCount = 0;
    int seconds = 0;
    QDateTime lastOpened;
};

/// A built graph. Never changed once published, so the view and the details panel share it.
struct GraphData {
    QVector<GraphDocument> documents; ///< Index-aligned with graph.nodes.
    graph::LibraryGraph graph;
    QVector<QVector<int>> incident;   ///< The edges of each node, as indexes into graph.edges.
    QVector<int> colorSlot;           ///< Index into the cluster colours, or -1 for a node without edges.
    QByteArray signature;             ///< Changes when the nodes or edges change, not when sizes do.
    int linkCount = 0;                ///< Links in the files and in the reader's notes.
    int mentionCount = 0;
    int similarCount = 0;
};
using GraphDataPtr = std::shared_ptr<const GraphData>;

struct GraphFileRead;

class GraphController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    /// False until the library has been looked at once, so the page does not flash a wrong state.
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY progressChanged)
    /// Documents of the library whose file exists.
    Q_PROPERTY(int documentCount READ documentCount NOTIFY progressChanged)
    /// Documents of the library whose file is gone. They stay out of the graph.
    Q_PROPERTY(int missingCount READ missingCount NOTIFY progressChanged)
    Q_PROPERTY(int readCount READ readCount NOTIFY progressChanged)
    Q_PROPERTY(bool reading READ isReading NOTIFY progressChanged)
    Q_PROPERTY(int nodeCount READ nodeCount NOTIFY dataChanged)
    Q_PROPERTY(int linkCount READ linkCount NOTIFY dataChanged)
    Q_PROPERTY(int mentionCount READ mentionCount NOTIFY dataChanged)
    Q_PROPERTY(int similarCount READ similarCount NOTIFY dataChanged)

public:
    explicit GraphController(QObject *parent = nullptr);
    ~GraphController() override;

    bool isLoaded() const { return m_loaded; }
    int documentCount() const { return int(m_documents.size()); }
    int missingCount() const { return m_missing; }
    int readCount() const { return int(m_extracts.size()); }
    bool isReading() const { return readCount() < documentCount(); }
    int nodeCount() const { return m_data ? int(m_data->documents.size()) : 0; }
    int linkCount() const { return m_data ? m_data->linkCount : 0; }
    int mentionCount() const { return m_data ? m_data->mentionCount : 0; }
    int similarCount() const { return m_data ? m_data->similarCount : 0; }

    GraphDataPtr data() const { return m_data; }

    /// Looks at the library again. Runs by itself when the library changes.
    Q_INVOKABLE void refresh();
    /// What the details panel shows about a node: id, path, title, author, pageCount, seconds,
    /// lastOpened, keywords, and the lists outgoing, incoming and similar. Each entry of a list
    /// is a map with node, title and kind ("link", "note", "mention" or "similar").
    Q_INVOKABLE QVariantMap details(int node) const;
    /// Edges of one kind of graph::EdgeKind in the graph shown now.
    Q_INVOKABLE int edgeCount(int kind) const;
    /// Replaces the library with a generated graph, for measuring the view. The library comes
    /// back with refresh().
    Q_INVOKABLE void loadSynthetic(int nodes, int edges);

    /// Where the nodes stood when the layout last came to rest, by document id, and the
    /// signature of the graph they belonged to.
    QHash<qint64, QPointF> savedLayout(QByteArray *signature) const;
    void saveLayout(const QByteArray &signature, const QHash<qint64, QPointF> &positions);

signals:
    void progressChanged();
    void dataChanged();

private:
    void scheduleRefresh();
    void pump();
    void postSlice(const std::shared_ptr<GraphFileRead> &read);
    void sliceRead(const std::shared_ptr<GraphFileRead> &read, bool finished);
    void readFailed(quint64 token);
    void finishRead(const std::shared_ptr<GraphFileRead> &read, bool persist);
    void cancelReads();
    void scheduleBuild();
    void build();
    void built(const GraphDataPtr &data, quint64 generation);

    bool m_loaded = false;
    bool m_synthetic = false;
    int m_missing = 0;
    QVector<GraphDocument> m_documents;     ///< The library's existing files, most recent first.
    QHash<qint64, QByteArray> m_extracts;   ///< Encoded extract of each document read so far.
    QVector<GraphDocument> m_queue;         ///< Documents still to read.
    QHash<quint64, std::shared_ptr<GraphFileRead>> m_reads; ///< Reads in flight, by token.
    GraphDataPtr m_data;
    quint64 m_generation = 0;
    bool m_building = false;
    bool m_buildAgain = false;
    QTimer m_refreshTimer;
    QTimer m_buildTimer;
    Mailbox<GraphController> m_mailbox{this};
};

} // namespace lectern
