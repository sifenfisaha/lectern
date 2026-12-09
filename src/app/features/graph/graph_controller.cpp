// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph_controller.h"

#include "core/app.h"
#include "pdf/document.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QThreadPool>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <set>

namespace lectern {

namespace {

const QString kExtractKey = QStringLiteral("graph/extract");
const QString kLayoutKey = QStringLiteral("graph/layout");
// Raise to make every library file be read again after a change to what is extracted.
constexpr quint32 kExtractFormat = 1;
constexpr quint32 kLayoutFormat = 1;

constexpr int kHeadWords = 6000; // the text sample: the first pages up to this many words
constexpr int kTailPages = 3;    // plus the last pages, where a reference list names other papers
constexpr int kMaxWords = 12000;
constexpr int kTextPagesPerJob = 6;
constexpr int kLinkPagesPerJob = 32; // pages past the sample only give up their links, which is quick
constexpr qint64 kJobBudgetMs = 12;
constexpr int kParallelFiles = 2;
constexpr int kBuildIntervalMs = 500; // between rebuilds while files are still being read
constexpr int kRefreshDelayMs = 250;

// Worker keys for library files, apart from those of open documents and of thumbnails.
std::atomic<quint64> nextReadKey{quint64(1) << 41};

// Changes to a file show in its size or modification time. Reading the whole file to hash it
// would cost more than reading it again.
struct Stamp {
    qint64 size = -1;
    qint64 modified = 0;
    friend bool operator==(const Stamp &, const Stamp &) = default;
};

Stamp stampOf(const QString &path)
{
    const QFileInfo info(path);
    return {info.size(), info.lastModified().toMSecsSinceEpoch()};
}

/// What one file gives the graph.
struct Extract {
    QString text;
    QStringList linkedFiles;
    QStringList noteLinks;
};

// The stamp sits in front of the compressed payload, so checking it costs no decompression.
QByteArray encodeExtract(const Stamp &stamp, const Extract &extract)
{
    QByteArray payload;
    {
        QDataStream out(&payload, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_6_0);
        out << extract.text << extract.linkedFiles << extract.noteLinks;
    }
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << kExtractFormat << stamp.size << stamp.modified << qCompress(payload, 6);
    return bytes;
}

bool extractIsCurrent(const QByteArray &bytes, const Stamp &stamp)
{
    if (bytes.isEmpty())
        return false;
    QDataStream in(bytes);
    in.setVersion(QDataStream::Qt_6_0);
    quint32 format = 0;
    Stamp stored;
    in >> format >> stored.size >> stored.modified;
    return in.status() == QDataStream::Ok && format == kExtractFormat && stored == stamp;
}

Extract decodeExtract(const QByteArray &bytes)
{
    QDataStream in(bytes);
    in.setVersion(QDataStream::Qt_6_0);
    quint32 format = 0;
    Stamp stored;
    QByteArray compressed;
    in >> format >> stored.size >> stored.modified >> compressed;
    Extract extract;
    const QByteArray payload = qUncompress(compressed);
    QDataStream body(payload);
    body.setVersion(QDataStream::Qt_6_0);
    body >> extract.text >> extract.linkedFiles >> extract.noteLinks;
    if (body.status() != QDataStream::Ok)
        return {};
    return extract;
}

bool namesPdf(QString uri)
{
    const int cut = int(uri.indexOf(QLatin1Char('#')));
    if (cut >= 0)
        uri.truncate(cut);
    return uri.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive);
}

// A note links to another document the way Obsidian does: [[Title]].
void collectNoteLinks(const QString &note, QStringList &into)
{
    if (!note.contains(QLatin1String("[[")))
        return;
    static const QRegularExpression wikiLink(QStringLiteral("\\[\\[([^\\[\\]\\n]{1,200})\\]\\]"));
    for (const QRegularExpressionMatch &match : wikiLink.globalMatch(note))
        into.append(match.captured(1));
}

QString kindName(graph::EdgeKind kind)
{
    switch (kind) {
    case graph::EdgeKind::Link: return QStringLiteral("link");
    case graph::EdgeKind::NoteLink: return QStringLiteral("note");
    case graph::EdgeKind::Mention: return QStringLiteral("mention");
    case graph::EdgeKind::Similarity: break;
    }
    return QStringLiteral("similar");
}

// Fills in what the view needs beyond the graph itself.
void finish(GraphData &data)
{
    const auto &nodes = data.graph.nodes;
    const auto &edges = data.graph.edges;
    const int n = int(nodes.size());

    data.incident.fill({}, n);
    for (int e = 0; e < edges.size(); ++e) {
        data.incident[edges[e].from].append(e);
        data.incident[edges[e].to].append(e);
        switch (edges[e].kind) {
        case graph::EdgeKind::Link:
        case graph::EdgeKind::NoteLink: ++data.linkCount; break;
        case graph::EdgeKind::Mention: ++data.mentionCount; break;
        case graph::EdgeKind::Similarity: ++data.similarCount; break;
        }
    }

    // The biggest cluster gets the first colour. A node without edges stays neutral, so colour
    // always means "belongs with something".
    QHash<int, int> clusterSize;
    QHash<int, int> clusterFirst;
    for (int i = 0; i < n; ++i) {
        if (data.incident[i].isEmpty())
            continue;
        ++clusterSize[nodes[i].cluster];
        if (!clusterFirst.contains(nodes[i].cluster))
            clusterFirst.insert(nodes[i].cluster, i);
    }
    QVector<int> clusters = clusterSize.keys();
    std::sort(clusters.begin(), clusters.end(), [&](int a, int b) {
        return clusterSize[a] != clusterSize[b] ? clusterSize[a] > clusterSize[b] : clusterFirst[a] < clusterFirst[b];
    });
    QHash<int, int> rank;
    for (int r = 0; r < clusters.size(); ++r)
        rank.insert(clusters[r], r);
    data.colorSlot.fill(-1, n);
    for (int i = 0; i < n; ++i) {
        if (!data.incident[i].isEmpty())
            data.colorSlot[i] = rank.value(nodes[i].cluster);
    }

    // By document id, so the order of the library does not change it.
    std::vector<qint64> ids;
    for (const GraphDocument &doc : data.documents)
        ids.push_back(doc.id);
    std::sort(ids.begin(), ids.end());
    std::vector<std::tuple<qint64, qint64, int>> links;
    for (const graph::Edge &e : edges)
        links.emplace_back(data.documents[e.from].id, data.documents[e.to].id, int(e.kind));
    std::sort(links.begin(), links.end());
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (const qint64 id : ids)
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(&id), sizeof id));
    hash.addData("|");
    for (const auto &[from, to, kind] : links) {
        const qint64 row[3] = {from, to, kind};
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(row), sizeof row));
    }
    data.signature = hash.result();
}

struct BuildInput {
    GraphDocument document;
    QByteArray extract;
};

GraphDataPtr buildData(const QVector<BuildInput> &inputs)
{
    auto data = std::make_shared<GraphData>();
    QVector<graph::DocSummary> summaries;
    summaries.reserve(inputs.size());
    for (const BuildInput &input : inputs) {
        const Extract extract = decodeExtract(input.extract);
        graph::DocSummary summary;
        summary.id = QString::number(input.document.id);
        summary.path = input.document.path;
        summary.title = input.document.title;
        summary.author = input.document.author;
        summary.text = extract.text;
        summary.linkedFiles = extract.linkedFiles;
        summary.noteLinks = extract.noteLinks;
        summary.secondsRead = input.document.seconds;
        summaries.append(summary);
        data->documents.append(input.document);
    }
    data->graph = graph::buildLibraryGraph(summaries);
    finish(*data);
    return data;
}

// Clusters of related papers with links mostly inside them, like a real library at scale.
GraphDataPtr syntheticData(int nodes, int edges)
{
    auto data = std::make_shared<GraphData>();
    nodes = std::clamp(nodes, 0, 5000);
    edges = std::clamp(edges, 0, nodes * (nodes - 1) / 2);
    quint32 random = 2463534242u;
    auto next = [&random] {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    constexpr int kClusterSize = 18;
    for (int i = 0; i < nodes; ++i) {
        GraphDocument doc;
        doc.id = i + 1;
        doc.title = QStringLiteral("Synthetic paper %1").arg(i + 1, 3, 10, QLatin1Char('0'));
        doc.path = QStringLiteral("/synthetic/%1.pdf").arg(doc.id);
        doc.pageCount = 8 + int(next() % 40);
        data->documents.append(doc);
        graph::Node node;
        node.id = QString::number(doc.id);
        node.title = doc.title;
        node.cluster = i / kClusterSize;
        data->graph.nodes.append(node);
    }
    std::set<std::pair<int, int>> used;
    QVector<int> degree(nodes, 0);
    for (int attempt = 0; data->graph.edges.size() < edges && attempt < edges * 50; ++attempt) {
        const int a = int(next() % quint32(nodes));
        int b = 0;
        if (next() % 5 != 0) {
            const int base = a / kClusterSize * kClusterSize;
            b = base + int(next() % quint32(std::min(kClusterSize, nodes - base)));
        } else {
            b = int(next() % quint32(nodes));
        }
        if (a == b || used.contains({a, b}) || used.contains({b, a}))
            continue;
        const quint32 roll = next() % 20;
        const graph::EdgeKind kind = roll < 8    ? graph::EdgeKind::Link
                                     : roll < 10 ? graph::EdgeKind::NoteLink
                                     : roll < 15 ? graph::EdgeKind::Mention
                                                 : graph::EdgeKind::Similarity;
        used.insert({a, b});
        ++degree[a];
        ++degree[b];
        data->graph.edges.append({a, b, kind, kind == graph::EdgeKind::Similarity ? 0.4 : 1.0});
    }
    for (int i = 0; i < nodes; ++i)
        data->graph.nodes[i].weight = 0.6 * degree[i] / (degree[i] + 3.0) + 0.2 * (next() % 100) / 100.0;
    finish(*data);
    return data;
}

} // namespace

/// One file being read, a few pages per worker job. Jobs of one file run one after another,
/// so the worker side of this needs no lock.
struct GraphFileRead {
    quint64 token = 0; ///< Also the worker key of the file.
    qint64 doc = 0;
    QString path;
    Stamp stamp;
    // Worker side.
    int nextPage = 0;
    int pageCount = -1;
    int words = 0;
    std::unique_ptr<pdf::Document> notes; ///< Annotations, for [[links]] in the reader's notes.
    Extract extract;
    // GUI side.
    JobHandle job;
};

namespace {

// A worker skips a job whose file it cannot open, without a word. The job's captures die
// with it, and this one says so.
struct JobGuard {
    std::function<void()> skipped;
    bool ran = false;
    ~JobGuard()
    {
        if (!ran)
            skipped();
    }
};

// Returns true once the last page is read.
bool readSlice(GraphFileRead &read, pdf::View &view, const std::function<bool()> &cancelled)
{
    if (read.pageCount < 0) {
        read.pageCount = view.pageCount();
        if (auto document = pdf::Document::open(read.path))
            read.notes = std::move(*document);
    }
    QElapsedTimer clock;
    clock.start();
    int done = 0;
    while (read.nextPage < read.pageCount) {
        const int page = read.nextPage;
        const bool wantsText = (read.words < kHeadWords || page >= read.pageCount - kTailPages) && read.words < kMaxWords;
        if (done >= (wantsText ? kTextPagesPerJob : kLinkPagesPerJob) || (done > 0 && clock.elapsed() >= kJobBudgetMs))
            break;
        if (cancelled())
            return false;
        if (wantsText) {
            for (const RawWord &word : view.words(page)) {
                read.extract.text += word.text;
                read.extract.text += QLatin1Char(' ');
                ++read.words;
            }
            read.extract.text += QLatin1Char('\n');
        }
        for (const Link &link : view.links(page)) {
            if (link.kind == Link::Kind::File)
                read.extract.linkedFiles.append(link.file);
            else if (link.kind == Link::Kind::Uri && namesPdf(link.uri))
                read.extract.linkedFiles.append(link.uri);
        }
        if (read.notes) {
            for (const Annotation &annotation : read.notes->annotations(page))
                collectNoteLinks(annotation.text, read.extract.noteLinks);
        }
        ++read.nextPage;
        ++done;
    }
    return read.nextPage >= read.pageCount;
}

} // namespace

GraphController::GraphController(QObject *parent) : QObject(parent)
{
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(kRefreshDelayMs);
    connect(&m_refreshTimer, &QTimer::timeout, this, &GraphController::refresh);
    m_buildTimer.setSingleShot(true);
    m_buildTimer.setInterval(kBuildIntervalMs);
    connect(&m_buildTimer, &QTimer::timeout, this, &GraphController::build);

    connect(App::instance(), &App::libraryChanged, this, &GraphController::scheduleRefresh);
    // Reading time changes how big a node is drawn.
    connect(App::instance(), &App::readingRecorded, this, &GraphController::scheduleRefresh);
    refresh();
}

GraphController::~GraphController()
{
    cancelReads();
}

void GraphController::scheduleRefresh()
{
    if (!m_synthetic)
        m_refreshTimer.start();
}

void GraphController::refresh()
{
    m_refreshTimer.stop();
    if (m_synthetic) {
        m_synthetic = false;
        m_extracts.clear();
        m_data.reset();
        emit dataChanged();
    }

    store::Store *store = App::instance()->store();
    QVector<GraphDocument> documents;
    int missing = 0;
    if (store) {
        for (const store::DocRecord &record : store->documents()) {
            if (!QFileInfo(record.path).isFile()) {
                ++missing;
                continue;
            }
            GraphDocument doc;
            doc.id = record.id;
            doc.path = record.path;
            doc.title = record.title.isEmpty() ? QFileInfo(record.path).completeBaseName() : record.title;
            doc.author = record.author;
            doc.pageCount = record.pageCount;
            doc.seconds = store->totals(record.id).seconds;
            doc.lastOpened = record.lastOpened;
            documents.append(doc);
        }
    }

    QHash<qint64, std::shared_ptr<GraphFileRead>> readingNow;
    for (const auto &read : std::as_const(m_reads))
        readingNow.insert(read->doc, read);

    QHash<qint64, QByteArray> extracts;
    QVector<GraphDocument> queue;
    QSet<quint64> keep;
    for (const GraphDocument &doc : std::as_const(documents)) {
        const Stamp stamp = stampOf(doc.path);
        QByteArray bytes = m_extracts.value(doc.id);
        if (!extractIsCurrent(bytes, stamp) && store)
            bytes = store->documentValue(doc.id, kExtractKey);
        if (extractIsCurrent(bytes, stamp)) {
            extracts.insert(doc.id, bytes);
        } else if (const auto read = readingNow.value(doc.id); read && read->stamp == stamp) {
            keep.insert(read->token);
        } else {
            queue.append(doc);
        }
    }
    for (auto it = m_reads.begin(); it != m_reads.end();) {
        if (keep.contains(it.key())) {
            ++it;
            continue;
        }
        it.value()->job.cancel();
        RenderService::instance()->forget(it.key());
        it = m_reads.erase(it);
    }

    m_documents = documents;
    m_extracts = extracts;
    m_queue = queue;
    m_missing = missing;
    m_loaded = true;
    emit progressChanged();
    pump();
    scheduleBuild();
}

void GraphController::pump()
{
    while (m_reads.size() < kParallelFiles && !m_queue.isEmpty()) {
        const GraphDocument doc = m_queue.takeFirst();
        auto read = std::make_shared<GraphFileRead>();
        read->token = nextReadKey++;
        read->doc = doc.id;
        read->path = doc.path;
        read->stamp = stampOf(doc.path);
        m_reads.insert(read->token, read);
        postSlice(read);
    }
}

void GraphController::postSlice(const std::shared_ptr<GraphFileRead> &read)
{
    const auto mail = m_mailbox.address();
    auto guard = std::make_shared<JobGuard>();
    guard->skipped = [mail, token = read->token] {
        mail.post([token](GraphController &controller) { controller.readFailed(token); });
    };
    const DocRef file{read->token, 0, read->path, {}};
    read->job = RenderService::instance()->post(
        file, RenderService::Background, [read, guard, mail](pdf::View &view, const std::function<bool()> &cancelled) {
            guard->ran = true;
            const bool finished = readSlice(*read, view, cancelled);
            if (!cancelled())
                mail.post([read, finished](GraphController &controller) { controller.sliceRead(read, finished); });
        });
}

void GraphController::sliceRead(const std::shared_ptr<GraphFileRead> &read, bool finished)
{
    if (m_reads.value(read->token) != read)
        return;
    if (finished)
        finishRead(read, true);
    else
        postSlice(read);
}

void GraphController::readFailed(quint64 token)
{
    const auto read = m_reads.value(token);
    if (!read)
        return;
    // A locked or damaged file still belongs to the library: it shows, without connections.
    // It is not cached, so a later visit tries again.
    read->extract = {};
    finishRead(read, false);
}

void GraphController::finishRead(const std::shared_ptr<GraphFileRead> &read, bool persist)
{
    m_reads.remove(read->token);
    RenderService::instance()->forget(read->token);
    read->notes.reset();
    read->extract.linkedFiles.removeDuplicates();
    read->extract.noteLinks.removeDuplicates();
    const QByteArray bytes = encodeExtract(read->stamp, read->extract);
    if (persist) {
        if (store::Store *store = App::instance()->store())
            store->setDocumentValue(read->doc, kExtractKey, bytes);
    }
    m_extracts.insert(read->doc, bytes);
    emit progressChanged();
    pump();
    scheduleBuild();
}

void GraphController::cancelReads()
{
    for (auto it = m_reads.cbegin(); it != m_reads.cend(); ++it) {
        it.value()->job.cancel();
        RenderService::instance()->forget(it.key());
    }
    m_reads.clear();
    m_queue.clear();
}

void GraphController::scheduleBuild()
{
    if (m_synthetic)
        return;
    if (m_building) {
        m_buildAgain = true;
        return;
    }
    // The first files show at once. While the rest are read the graph grows in steps, so the
    // layout is not shaken by every file.
    if (isReading() && m_data && !m_data->documents.isEmpty()) {
        if (!m_buildTimer.isActive())
            m_buildTimer.start();
        return;
    }
    build();
}

void GraphController::build()
{
    m_buildTimer.stop();
    QVector<BuildInput> inputs;
    for (const GraphDocument &doc : std::as_const(m_documents)) {
        if (const auto extract = m_extracts.constFind(doc.id); extract != m_extracts.cend())
            inputs.append({doc, *extract});
    }
    m_building = true;
    const quint64 generation = ++m_generation;
    const auto mail = m_mailbox.address();
    QThreadPool::globalInstance()->start([inputs = std::move(inputs), mail, generation] {
        const GraphDataPtr data = buildData(inputs);
        mail.post([data, generation](GraphController &controller) { controller.built(data, generation); });
    });
}

void GraphController::built(const GraphDataPtr &data, quint64 generation)
{
    m_building = false;
    if (generation == m_generation && !m_synthetic) {
        m_data = data;
        emit dataChanged();
    }
    if (m_buildAgain) {
        m_buildAgain = false;
        scheduleBuild();
    }
}

void GraphController::loadSynthetic(int nodes, int edges)
{
    cancelReads();
    m_buildTimer.stop();
    m_synthetic = true;
    ++m_generation;
    m_data = syntheticData(nodes, edges);
    m_documents = m_data->documents;
    m_extracts.clear();
    for (const GraphDocument &doc : std::as_const(m_documents))
        m_extracts.insert(doc.id, {});
    m_missing = 0;
    m_loaded = true;
    emit progressChanged();
    emit dataChanged();
}

int GraphController::edgeCount(int kind) const
{
    if (!m_data)
        return 0;
    return int(std::count_if(m_data->graph.edges.cbegin(), m_data->graph.edges.cend(),
                             [kind](const graph::Edge &e) { return int(e.kind) == kind; }));
}

QVariantMap GraphController::details(int node) const
{
    if (!m_data || node < 0 || node >= m_data->documents.size())
        return {};
    const GraphDocument &doc = m_data->documents[node];
    const auto &edges = m_data->graph.edges;
    QVariantList outgoing;
    QVariantList incoming;
    QVariantList similar;
    // Strongest first, then by title, so the list reads the same on every visit.
    QVector<int> order = m_data->incident[node];
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        if (edges[a].kind != edges[b].kind)
            return edges[a].kind < edges[b].kind;
        const int otherA = edges[a].from == node ? edges[a].to : edges[a].from;
        const int otherB = edges[b].from == node ? edges[b].to : edges[b].from;
        return m_data->documents[otherA].title.localeAwareCompare(m_data->documents[otherB].title) < 0;
    });
    for (const int e : std::as_const(order)) {
        const graph::Edge &edge = edges[e];
        const int other = edge.from == node ? edge.to : edge.from;
        const QVariantMap entry{{QStringLiteral("node"), other},
                                {QStringLiteral("title"), m_data->documents[other].title},
                                {QStringLiteral("kind"), kindName(edge.kind)}};
        if (edge.kind == graph::EdgeKind::Similarity)
            similar.append(entry);
        else if (edge.from == node)
            outgoing.append(entry);
        else
            incoming.append(entry);
    }
    return {
        {QStringLiteral("id"), doc.id},
        {QStringLiteral("path"), doc.path},
        {QStringLiteral("title"), doc.title},
        {QStringLiteral("author"), doc.author},
        {QStringLiteral("pageCount"), doc.pageCount},
        {QStringLiteral("seconds"), doc.seconds},
        {QStringLiteral("lastOpened"), doc.lastOpened},
        {QStringLiteral("keywords"), m_data->graph.nodes[node].keywords.mid(0, 6)},
        {QStringLiteral("outgoing"), outgoing},
        {QStringLiteral("incoming"), incoming},
        {QStringLiteral("similar"), similar},
    };
}

QHash<qint64, QPointF> GraphController::savedLayout(QByteArray *signature) const
{
    QHash<qint64, QPointF> positions;
    store::Store *store = App::instance()->store();
    if (m_synthetic || !store)
        return positions;
    const QByteArray bytes = store->value(kLayoutKey);
    QDataStream in(bytes);
    in.setVersion(QDataStream::Qt_6_0);
    quint32 format = 0;
    QByteArray saved;
    qint32 count = 0;
    in >> format >> saved >> count;
    if (in.status() != QDataStream::Ok || format != kLayoutFormat || count < 0)
        return positions;
    for (qint32 i = 0; i < count && in.status() == QDataStream::Ok; ++i) {
        qint64 id = 0;
        double x = 0.0;
        double y = 0.0;
        in >> id >> x >> y;
        if (std::isfinite(x) && std::isfinite(y))
            positions.insert(id, QPointF(x, y));
    }
    if (in.status() != QDataStream::Ok)
        return {};
    if (signature)
        *signature = saved;
    return positions;
}

void GraphController::saveLayout(const QByteArray &signature, const QHash<qint64, QPointF> &positions)
{
    store::Store *store = App::instance()->store();
    if (m_synthetic || !store)
        return;
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << kLayoutFormat << signature << qint32(positions.size());
    for (auto it = positions.cbegin(); it != positions.cend(); ++it)
        out << it.key() << it.value().x() << it.value().y();
    store->setValue(kLayoutKey, bytes);
}

} // namespace lectern
