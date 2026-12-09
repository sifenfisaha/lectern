// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph_view.h"

#include <QCursor>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QMatrix4x4>
#include <QNativeGestureEvent>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGOpacityNode>
#include <QSGTextNode>
#include <QSGVertexColorMaterial>
#include <QStyleHints>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <limits>
#include <numbers>
#include <numeric>

namespace lectern {

namespace {

using graph::EdgeKind;
using Vertex = QSGGeometry::ColoredPoint2D;

// CPU time used by the calling thread, in milliseconds. The cost of a frame is measured with
// it, so a busy machine that sets the thread aside mid-frame does not count as the view's work.
double threadCpuMs()
{
#if defined(Q_OS_UNIX)
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return double(now.tv_sec) * 1e3 + double(now.tv_nsec) / 1e6;
#else
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

constexpr double kMinZoom = 0.08;
constexpr double kMaxZoom = 4.0;
constexpr double kFitMaxZoom = 2.4; // a small library fills the page instead of huddling in the middle
constexpr double kStepSeconds = 1.0 / 60.0; // the layout's ticks are tuned for 60 a second
constexpr int kMaxStepsPerFrame = 3;
constexpr double kQuietDistance = 0.04; // world units per tick under which the layout counts as still
constexpr int kQuietSteps = 24;
// ForceLayout cools from 1 to 0.001 in 300 ticks; 60 ticks take it below the 0.3 that
// pin() and reheat() wake it to, so a woken layout starts gently.
constexpr int kCoolSteps = 60;
constexpr double kLabelGap = 4.0;
constexpr double kLabelMaxWidth = 200.0;
// Ordinary labels may cover this share of the view. An overview of a large library then names
// its best-connected documents, and zooming in names the rest.
constexpr double kLabelAreaShare = 0.06;
constexpr double kHitSlop = 4.0;
constexpr double kDimHover = 0.14;
constexpr double kDimSearch = 0.2;
constexpr double kDimSelect = 0.45;

enum ArrowMode : quint8 { Hidden = 0, ArrowAtTarget = 1, ArrowsBothEnds = 2, NoArrow = 3 };

// Moves `value` towards `target` the way a critically damped spring would over time constant `tau`.
double ease(double value, double target, double dt, double tau)
{
    if (tau <= 0.0)
        return target;
    const double next = value + (target - value) * (1.0 - std::exp(-dt / tau));
    return std::abs(next - target) < 0.002 ? target : next;
}

QPointF ease(QPointF value, QPointF target, double dt, double tau)
{
    const double k = tau <= 0.0 ? 1.0 : 1.0 - std::exp(-dt / tau);
    return value + (target - value) * k;
}

double easeInOutCubic(double t)
{
    return t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
}

double easeOutBack(double t)
{
    constexpr double c1 = 1.3;
    constexpr double c3 = c1 + 1.0;
    return 1.0 + c3 * std::pow(t - 1.0, 3.0) + c1 * std::pow(t - 1.0, 2.0);
}

double smoothstep(double edge0, double edge1, double x)
{
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double length(QPointF d)
{
    return std::sqrt(d.x() * d.x() + d.y() * d.y());
}

QColor mix(const QColor &from, const QColor &to, double t)
{
    return QColor::fromRgbF(float(from.redF() + (to.redF() - from.redF()) * t),
                            float(from.greenF() + (to.greenF() - from.greenF()) * t),
                            float(from.blueF() + (to.blueF() - from.blueF()) * t),
                            float(from.alphaF() + (to.alphaF() - from.alphaF()) * t));
}

struct Rgba {
    uchar r = 0, g = 0, b = 0, a = 0;
};

// The vertex colour material expects premultiplied alpha.
Rgba premultiplied(const QColor &color, double alpha)
{
    const double a = std::clamp(color.alphaF() * alpha, 0.0, 1.0);
    return {uchar(std::lround(color.redF() * a * 255.0)), uchar(std::lround(color.greenF() * a * 255.0)),
            uchar(std::lround(color.blueF() * a * 255.0)), uchar(std::lround(a * 255.0))};
}

const QVector<QPointF> &unitCircle(int segments)
{
    static const std::array<QVector<QPointF>, 65> circles = [] {
        std::array<QVector<QPointF>, 65> all;
        for (int s = 3; s < int(all.size()); ++s) {
            for (int i = 0; i <= s; ++i) {
                const double angle = 2.0 * std::numbers::pi * i / s;
                all[s].append(QPointF(std::cos(angle), std::sin(angle)));
            }
        }
        return all;
    }();
    return circles[std::clamp(segments, 3, 64)];
}

// Triangles in item coordinates with a colour per vertex. The window draws with 4x
// multisampling, which smooths their edges.
class Mesh {
public:
    void clear() { m_vertices.resize(0); }
    int size() const { return int(m_vertices.size()); }
    const Vertex *data() const { return m_vertices.constData(); }

    void triangle(QPointF a, QPointF b, QPointF c, Rgba color)
    {
        push(a, color);
        push(b, color);
        push(c, color);
    }
    void quad(QPointF a, QPointF b, QPointF c, QPointF d, Rgba color)
    {
        triangle(a, b, c, color);
        triangle(a, c, d, color);
    }
    void bar(QPointF from, QPointF to, QPointF normal, double width, Rgba color)
    {
        const QPointF n = normal * (width / 2.0);
        quad(from + n, to + n, to - n, from - n, color);
    }
    void disc(QPointF centre, double radius, Rgba color)
    {
        const QVector<QPointF> &circle = unitCircle(segmentsFor(radius));
        for (int i = 0; i + 1 < circle.size(); ++i)
            triangle(centre, centre + circle[i] * radius, centre + circle[i + 1] * radius, color);
    }
    void ring(QPointF centre, double inner, double outer, Rgba color)
    {
        const QVector<QPointF> &circle = unitCircle(segmentsFor(outer));
        for (int i = 0; i + 1 < circle.size(); ++i)
            quad(centre + circle[i] * inner, centre + circle[i] * outer, centre + circle[i + 1] * outer,
                 centre + circle[i + 1] * inner, color);
    }

private:
    static int segmentsFor(double radius) { return std::clamp(int(radius * 1.4) + 6, 10, 64); }
    void push(QPointF p, Rgba c) { m_vertices.append(Vertex{float(p.x()), float(p.y()), c.r, c.g, c.b, c.a}); }
    QVector<Vertex> m_vertices;
};

struct LabelNode {
    QSGOpacityNode *opacity = nullptr;
    QSGTextNode *text = nullptr;
    quint64 generation = 0;
    bool strong = false;
};

class GraphRoot : public QSGNode {
public:
    QSGGeometryNode *edges = nullptr;
    QSGGeometryNode *nodes = nullptr;
    QSGNode *labels = nullptr;
    QVector<LabelNode> labelNodes;
    const GraphData *data = nullptr; ///< The graph the label nodes were made for.
    Mesh mesh;
};

QSGGeometryNode *meshNode()
{
    auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    geometry->setVertexDataPattern(QSGGeometry::StreamPattern);
    auto *node = new QSGGeometryNode;
    node->setGeometry(geometry);
    node->setMaterial(new QSGVertexColorMaterial);
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial | QSGNode::OwnedByParent);
    return node;
}

void upload(QSGGeometryNode *node, const Mesh &mesh)
{
    QSGGeometry *geometry = node->geometry();
    if (geometry->vertexCount() != mesh.size())
        geometry->allocate(mesh.size());
    if (mesh.size() > 0)
        std::memcpy(geometry->vertexDataAsColoredPoint2D(), mesh.data(), size_t(mesh.size()) * sizeof(Vertex));
    node->markDirty(QSGNode::DirtyGeometry);
}

// Clips the segment from `a` to `b` to `rect`. Returns the kept part as fractions of the segment.
bool clipSegment(QPointF a, QPointF b, const QRectF &rect, double &t0, double &t1)
{
    t0 = 0.0;
    t1 = 1.0;
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double p[4] = {-dx, dx, -dy, dy};
    const double q[4] = {a.x() - rect.left(), rect.right() - a.x(), a.y() - rect.top(), rect.bottom() - a.y()};
    for (int i = 0; i < 4; ++i) {
        if (p[i] == 0.0) {
            if (q[i] < 0.0)
                return false;
            continue;
        }
        const double t = q[i] / p[i];
        if (p[i] < 0.0)
            t0 = std::max(t0, t);
        else
            t1 = std::min(t1, t);
    }
    return t0 < t1;
}

int kindSlot(EdgeKind kind)
{
    switch (kind) {
    case EdgeKind::Link:
    case EdgeKind::NoteLink: return 0;
    case EdgeKind::Mention: return 1;
    case EdgeKind::Similarity: break;
    }
    return 2;
}

} // namespace

void GraphTicker::updateCurrentTime(int)
{
    m_view->advance();
}

GraphView::GraphView(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    m_clock.start();
    connect(this, &GraphView::themeChanged, this, [this] {
        m_palette.clear();
        for (const QVariant &value : std::as_const(m_clusterColors))
            m_palette.append(value.metaType() == QMetaType::fromType<QColor>() ? value.value<QColor>() : QColor::fromString(value.toString()));
        if (m_data && m_labelsBuiltAt != m_labelPixelSize)
            rebuildLabels();
        ++m_labelGeneration;
        kick();
    });
    connect(this, &GraphView::filterChanged, this, &GraphView::kick);
}

GraphView::~GraphView()
{
    m_ticker.stop();
}

void GraphView::setController(GraphController *controller)
{
    if (m_controller == controller)
        return;
    if (m_controller)
        disconnect(m_controller, nullptr, this, nullptr);
    m_controller = controller;
    if (m_controller) {
        connect(m_controller, &GraphController::dataChanged, this, [this] { adopt(m_controller->data()); });
        adopt(m_controller->data());
    }
    emit controllerChanged();
}

void GraphView::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    if (m_active) {
        kick();
    } else {
        m_ticker.stop();
        setHovered(-1);
    }
    emit activeChanged();
}

void GraphView::setQuery(const QString &query)
{
    if (m_query == query)
        return;
    m_query = query;
    updateMatches();
    emit queryChanged();
    kick();
}

void GraphView::setSelectedNode(int node)
{
    if (node < -1 || node >= nodeCount())
        node = -1;
    if (m_selected == node)
        return;
    m_selected = node;
    m_selectedId = node >= 0 ? m_data->documents[node].id : 0;
    emit selectedNodeChanged();
    kick();
}

void GraphView::setRightInset(double inset)
{
    if (qFuzzyCompare(m_rightInset, inset))
        return;
    m_rightInset = inset;
    emit rightInsetChanged();
    if (m_selected >= 0)
        ensureVisible(m_selected);
}

// ---- Data ---------------------------------------------------------------------------------

void GraphView::adopt(const GraphDataPtr &data)
{
    if (data == m_data)
        return;
    QElapsedTimer clock;
    clock.start();

    QHash<qint64, QPointF> prior;
    QHash<qint64, NodeLook> priorLooks;
    QByteArray priorSignature;
    if (m_data && m_layout) {
        for (int i = 0; i < m_data->documents.size(); ++i) {
            prior.insert(m_data->documents[i].id, m_layout->positions()[i]);
            priorLooks.insert(m_data->documents[i].id, m_looks[i]);
        }
        priorSignature = m_data->signature;
    } else if (m_controller && data && !data->documents.isEmpty()) {
        prior = m_controller->savedLayout(&priorSignature);
    }

    m_data = data;
    const int n = nodeCount();
    m_gesture = Gesture::None;
    m_hovered = -1;
    m_looks = QVector<NodeLook>(n);
    m_frame = QVector<NodeFrame>(n);
    m_labelAbove.fill(false, n);
    m_drawOrder.resize(n);
    std::iota(m_drawOrder.begin(), m_drawOrder.end(), 0);

    if (n == 0) {
        m_layout.reset();
        m_edgeArrows.clear();
        m_labels.clear();
        m_labelSizes.clear();
        m_matches.clear();
        m_matchCount = 0;
        m_selected = -1;
        setRunning(false);
        emit selectedNodeChanged();
        emit hoveredNodeChanged();
        emit queryChanged();
        emit graphChanged();
        update();
        return;
    }

    const auto &edges = m_data->graph.edges;
    graph::ForceLayout layout(n, edges, 1);
    QVector<bool> known(n, false);
    int placed = 0;
    QPointF low(std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
    QPointF high(std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest());
    for (int i = 0; i < n; ++i) {
        const auto found = prior.constFind(m_data->documents[i].id);
        if (found == prior.cend())
            continue;
        layout.pin(i, *found);
        known[i] = true;
        ++placed;
        low = QPointF(std::min(low.x(), found->x()), std::min(low.y(), found->y()));
        high = QPointF(std::max(high.x(), found->x()), std::max(high.y(), found->y()));
    }
    if (placed > 0) {
        const QRectF bounds(low, high);
        // A new node starts beside the known nodes it connects to, or just outside the graph.
        for (int i = 0; i < n; ++i) {
            if (known[i])
                continue;
            QPointF sum;
            int count = 0;
            for (const int e : m_data->incident[i]) {
                const int other = edges[e].from == i ? edges[e].to : edges[e].from;
                if (known[other]) {
                    sum += layout.positions()[other];
                    ++count;
                }
            }
            const double angle = 2.0 * std::numbers::pi * double(quint32(m_data->documents[i].id * 2654435761u)) / 4294967296.0;
            const QPointF direction(std::cos(angle), std::sin(angle));
            const double reach = std::max(bounds.width(), bounds.height()) / 2.0 + 40.0;
            layout.pin(i, count > 0 ? sum / count + direction * 30.0 : bounds.center() + direction * reach);
        }
        // Held in place, the layout cools without moving, so waking it later is gentle.
        for (int step = 0; step < kCoolSteps; ++step)
            layout.step();
        for (int i = 0; i < n; ++i)
            layout.unpin(i);
    }
    const bool wasRunning = m_running;
    m_layout = std::move(layout);
    m_quietSteps = 0;
    m_physicsDebt = 0.0;
    if (placed == 0) {
        setRunning(true);
    } else if (placed < n || priorSignature != m_data->signature || wasRunning) {
        m_layout->reheat();
        setRunning(true);
    } else {
        setRunning(false);
    }

    // Nodes seen before keep their look. On a first showing the graph grows out from its middle.
    QPointF middle;
    double reach = 1.0;
    for (const QPointF &p : m_layout->positions())
        middle += p / n;
    for (const QPointF &p : m_layout->positions())
        reach = std::max(reach, length(p - middle));
    for (int i = 0; i < n; ++i) {
        const auto found = priorLooks.constFind(m_data->documents[i].id);
        if (found != priorLooks.cend()) {
            m_looks[i] = *found;
        } else if (priorLooks.isEmpty()) {
            m_looks[i].appear = -0.45 * length(m_layout->positions()[i] - middle) / reach;
        }
    }

    // Two documents that link to each other share one line with an arrow at each end.
    m_edgeArrows.fill(Hidden, edges.size());
    QHash<QPair<int, int>, int> directed;
    for (int e = 0; e < edges.size(); ++e) {
        if (edges[e].kind == EdgeKind::Similarity) {
            m_edgeArrows[e] = NoArrow;
            continue;
        }
        const auto reverse = directed.constFind({edges[e].to, edges[e].from});
        if (reverse != directed.cend() && kindSlot(edges[*reverse].kind) == kindSlot(edges[e].kind)) {
            m_edgeArrows[*reverse] = ArrowsBothEnds;
            continue;
        }
        directed.insert({edges[e].from, edges[e].to}, e);
        m_edgeArrows[e] = ArrowAtTarget;
    }

    const int previousSelected = m_selected;
    m_selected = -1;
    for (int i = 0; i < n && m_selectedId != 0; ++i) {
        if (m_data->documents[i].id == m_selectedId)
            m_selected = i;
    }
    if (m_selected < 0)
        m_selectedId = 0;
    if (m_selected != previousSelected)
        emit selectedNodeChanged();
    emit hoveredNodeChanged();

    rebuildLabels();
    updateMatches();
    emit queryChanged();
    if (!m_framed && width() > 0 && height() > 0) {
        fit(false);
        m_framed = true;
    }
    m_statAdopt = clock.nsecsElapsed() / 1e6;
    emit graphChanged();
    kick();
}

void GraphView::rebuildLabels()
{
    QFont font = QGuiApplication::font();
    font.setPixelSize(m_labelPixelSize);
    const QFontMetricsF metrics(font);
    const int n = nodeCount();
    m_labels.clear();
    m_labels.reserve(n);
    m_labelSizes.resize(n);
    for (int i = 0; i < n; ++i) {
        const QString text = metrics.elidedText(m_data->documents[i].title, Qt::ElideRight, kLabelMaxWidth);
        auto layout = std::make_unique<QTextLayout>(text, font);
        layout->setCacheEnabled(true);
        layout->beginLayout();
        QTextLine line = layout->createLine();
        line.setLineWidth(kLabelMaxWidth + 40.0);
        line.setPosition(QPointF(0, 0));
        layout->endLayout();
        m_labelSizes[i] = QSizeF(std::ceil(line.naturalTextWidth()), std::ceil(line.height()));
        m_labels.push_back(std::move(layout));
    }
    m_labelsBuiltAt = m_labelPixelSize;
    ++m_labelGeneration;
}

void GraphView::updateMatches()
{
    const int n = nodeCount();
    const QString needle = m_query.simplified();
    m_matches.fill(false, n);
    m_matchCount = 0;
    if (needle.isEmpty())
        return;
    for (int i = 0; i < n; ++i) {
        const GraphDocument &doc = m_data->documents[i];
        if (doc.title.contains(needle, Qt::CaseInsensitive) || doc.author.contains(needle, Qt::CaseInsensitive)) {
            m_matches[i] = true;
            ++m_matchCount;
        }
    }
}

// ---- Frame loop ---------------------------------------------------------------------------

void GraphView::kick()
{
    update();
    if (!m_active || !isVisible() || !window())
        return;
    if (m_ticker.state() != QAbstractAnimation::Running) {
        m_lastTickNs = -1;
        m_ticker.start();
    }
}

void GraphView::setRunning(bool running)
{
    if (m_running == running)
        return;
    m_running = running;
    emit runningChanged();
}

void GraphView::advance()
{
    const double cpuStart = threadCpuMs();
    const qint64 now = m_clock.nsecsElapsed();
    double dt = kStepSeconds;
    if (m_lastTickNs >= 0) {
        dt = (now - m_lastTickNs) / 1e9;
        const double interval = dt * 1000.0;
        ++m_statFrames;
        m_statIntervalSum += interval;
        m_statIntervalMax = std::max(m_statIntervalMax, interval);
        m_statIntervals.append(interval);
    }
    m_lastTickNs = now;
    dt = std::clamp(dt, 0.0, 0.05);

    if (m_data && m_layout) {
        stepLayout(dt);
        moveCamera(dt);
        easeLooks(dt);
        computeFrame();
        placeLabels(dt);
    } else {
        m_animating = false;
    }
    update();

    const bool busy = m_running || m_cameraAnimating || m_wheelZooming || m_animating;
    if (!busy || !m_active) {
        m_ticker.stop();
        m_lastTickNs = -1;
    }
    const double spent = threadCpuMs() - cpuStart;
    m_statAdvanceSum += spent;
    m_statAdvanceMax = std::max(m_statAdvanceMax, spent);
}

void GraphView::stepLayout(double dt)
{
    if (!m_running)
        return;
    m_physicsDebt = std::min(m_physicsDebt + dt, kStepSeconds * kMaxStepsPerFrame);
    while (m_physicsDebt >= kStepSeconds) {
        m_physicsDebt -= kStepSeconds;
        m_lastPositions = m_layout->positions();
        const bool warm = m_layout->step();
        double moved = 0.0;
        const QVector<QPointF> &positions = m_layout->positions();
        for (int i = 0; i < positions.size(); ++i)
            moved = std::max(moved, (positions[i] - m_lastPositions[i]).manhattanLength());
        m_quietSteps = moved < kQuietDistance ? m_quietSteps + 1 : 0;
        if (!warm || m_quietSteps >= kQuietSteps) {
            settle();
            return;
        }
    }
}

void GraphView::settle()
{
    setRunning(false);
    m_physicsDebt = 0.0;
    if (!m_controller || !m_data)
        return;
    QHash<qint64, QPointF> positions;
    for (int i = 0; i < m_data->documents.size(); ++i)
        positions.insert(m_data->documents[i].id, m_layout->positions()[i]);
    m_controller->saveLayout(m_data->signature, positions);
}

void GraphView::moveCamera(double dt)
{
    if (m_cameraAnimating) {
        m_cameraTime += dt;
        const double duration = m_motion * 1.5 / 1000.0;
        const double t = duration > 0.0 ? std::min(1.0, m_cameraTime / duration) : 1.0;
        const double k = easeInOutCubic(t);
        Camera camera;
        camera.centre = m_cameraFrom.centre + (m_cameraTo.centre - m_cameraFrom.centre) * k;
        camera.zoom = m_cameraFrom.zoom * std::pow(m_cameraTo.zoom / m_cameraFrom.zoom, k);
        applyCamera(camera);
        if (t >= 1.0)
            m_cameraAnimating = false;
    } else if (m_wheelZooming) {
        const double tau = m_motion / 1000.0 / 2.5;
        const double logZoom = ease(std::log(m_zoom), std::log(m_zoomTarget), dt, tau);
        m_zoom = std::exp(logZoom);
        if (std::abs(logZoom - std::log(m_zoomTarget)) < 0.002) {
            m_zoom = m_zoomTarget;
            m_wheelZooming = false;
        }
        m_pan = m_zoomAnchor - m_zoomAnchorWorld * m_zoom;
        emit cameraChanged();
    } else if (m_running && !m_userCamera && m_gesture == Gesture::None) {
        // Until the reader takes the camera, it follows the layout as it spreads out.
        const Camera target = fitCamera();
        const Camera now = currentCamera();
        const double tau = 0.35;
        Camera camera;
        camera.centre = ease(now.centre, target.centre, dt, tau);
        camera.zoom = std::exp(ease(std::log(now.zoom), std::log(target.zoom), dt, tau));
        applyCamera(camera);
    }
}

int GraphView::focusNode() const
{
    return m_gesture == Gesture::Node ? m_pressNode : m_hovered;
}

bool GraphView::edgeShown(int edge) const
{
    switch (kindSlot(m_data->graph.edges[edge].kind)) {
    case 0: return m_showLinks;
    case 1: return m_showMentions;
    default: return m_showSimilar;
    }
}

void GraphView::easeLooks(double dt)
{
    const int n = nodeCount();
    const double tau = m_motion / 1000.0 / 2.2;
    const int focus = focusNode();
    const int centre = focus >= 0 ? focus : (m_query.simplified().isEmpty() ? m_selected : -1);
    const auto &edges = m_data->graph.edges;

    m_inFocus.fill(false, n);
    if (centre >= 0) {
        m_inFocus[centre] = true;
        for (const int e : m_data->incident[centre]) {
            if (edgeShown(e))
                m_inFocus[edges[e].from == centre ? edges[e].to : edges[e].from] = true;
        }
    }
    const bool searching = !m_query.simplified().isEmpty();

    m_animating = false;
    for (int i = 0; i < n; ++i) {
        NodeLook &look = m_looks[i];
        double emphasis = 1.0;
        if (focus >= 0)
            emphasis = m_inFocus[i] ? 1.0 : kDimHover;
        else if (searching)
            emphasis = m_matches[i] ? 1.0 : kDimSearch;
        else if (m_selected >= 0)
            emphasis = m_inFocus[i] ? 1.0 : kDimSelect;
        // The document the panel is about stays lit while the pointer explores elsewhere.
        if (i == m_selected)
            emphasis = std::max(emphasis, 0.8);
        const NodeLook before = look;
        look.emphasis = ease(look.emphasis, emphasis, dt, tau);
        look.lift = ease(look.lift, i == focus ? 1.0 : 0.0, dt, tau);
        look.ring = ease(look.ring, i == m_selected ? 1.0 : 0.0, dt, tau);
        look.match = ease(look.match, searching && m_matches[i] ? 1.0 : 0.0, dt, tau);
        if (look.appear < 1.0)
            look.appear = std::min(1.0, look.appear + dt / (m_motion * 2.5 / 1000.0));
        if (look.emphasis != before.emphasis || look.lift != before.lift || look.ring != before.ring
            || look.match != before.match || look.appear < 1.0)
            m_animating = true;
    }
    const bool shown[3] = {m_showLinks, m_showMentions, m_showSimilar};
    for (int k = 0; k < 3; ++k) {
        const double before = m_kindAlpha[k];
        m_kindAlpha[k] = ease(m_kindAlpha[k], shown[k] ? 1.0 : 0.0, dt, tau);
        if (m_kindAlpha[k] != before)
            m_animating = true;
    }
}

double GraphView::baseRadius(int node) const
{
    return 3.5 + 9.0 * std::clamp(m_data->graph.nodes[node].weight, 0.0, 1.0);
}

QColor GraphView::nodeColor(int node) const
{
    if (!m_data || node < 0 || node >= nodeCount())
        return m_neutralColor;
    const int slot = m_data->colorSlot[node];
    if (slot < 0 || m_palette.isEmpty())
        return m_neutralColor;
    return m_palette[slot % m_palette.size()];
}

void GraphView::computeFrame()
{
    const int n = nodeCount();
    const QVector<QPointF> &positions = m_layout->positions();
    const double zoomScale = std::pow(m_zoom, 0.6);
    const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    for (int i = 0; i < n; ++i) {
        const NodeLook &look = m_looks[i];
        NodeFrame &frame = m_frame[i];
        const double appear = look.appear <= 0.0 ? 0.0 : easeOutBack(std::min(1.0, look.appear));
        frame.at = toScreen(positions[i]);
        frame.radius = baseRadius(i) * zoomScale * (1.0 + 0.2 * look.lift) * appear;
        frame.fill = mix(m_backgroundColor, nodeColor(i), 0.16 + 0.84 * look.emphasis);
        frame.labelSize = m_labelSizes.value(i);
        // Whole device pixels keep hinted text sharp.
        const double x = frame.at.x() - frame.labelSize.width() / 2.0;
        const double y = frame.at.y() + std::max(frame.radius, 2.0) + kLabelGap;
        frame.labelAt = QPointF(std::round(x * ratio) / ratio, std::round(y * ratio) / ratio);
    }
    // Dimmed nodes first, so the ones in focus draw on top.
    std::sort(m_drawOrder.begin(), m_drawOrder.end(), [this](int a, int b) {
        const double ka = m_looks[a].emphasis + m_looks[a].lift + m_looks[a].ring;
        const double kb = m_looks[b].emphasis + m_looks[b].lift + m_looks[b].ring;
        return ka != kb ? ka < kb : a < b;
    });
}

void GraphView::placeLabels(double dt)
{
    const int n = nodeCount();
    const double tau = m_motion / 1000.0 / 1.6;
    const int focus = focusNode();
    const bool searching = !m_query.simplified().isEmpty();
    const bool focusing = focus >= 0;

    QVector<int> priority(n, 0);
    for (int i = 0; i < n; ++i) {
        if (i == focus || i == m_selected)
            priority[i] = 3;
        else if ((focusing && m_inFocus[i]) || (searching && m_matches[i]))
            priority[i] = 2;
    }
    QVector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        if (priority[a] != priority[b])
            return priority[a] > priority[b];
        const double wa = m_data->graph.nodes[a].weight;
        const double wb = m_data->graph.nodes[b].weight;
        return wa != wb ? wa > wb : a < b;
    });

    // Labels go on in order of importance and give way where a more important one already is.
    const QRectF visible = boundingRect().adjusted(-60, -30, 60, 30);
    const double budget = kLabelAreaShare * std::max(0.0, width() - m_rightInset) * height();
    double used = 0.0;
    QVector<QRectF> placed;
    placed.reserve(n);
    for (const int i : std::as_const(order)) {
        NodeFrame &frame = m_frame[i];
        NodeLook &look = m_looks[i];
        double wanted = 0.0;
        if (priority[i] >= 2) {
            wanted = 1.0;
        } else if (!(focusing && !m_inFocus[i]) && !(searching && !m_matches[i])) {
            // Bigger nodes keep their labels further out.
            wanted = smoothstep(0.42, 0.72, m_zoom * (0.75 + 0.6 * m_data->graph.nodes[i].weight));
        }
        double target = 0.0;
        if (wanted > 0.01 && look.appear > 0.5) {
            // Below the node, or above it when below is taken. The side it had last frame
            // goes first, so a label does not flip back and forth as the layout moves.
            const double above = frame.at.y() - std::max(frame.radius, 2.0) - kLabelGap - frame.labelSize.height();
            const QPointF sides[2] = {frame.labelAt, QPointF(frame.labelAt.x(), std::round(above))};
            const int first = m_labelAbove.value(i) ? 1 : 0;
            auto rectAt = [&](int side) { return QRectF(sides[side], frame.labelSize).adjusted(-4, -1, 4, 1); };
            auto clear = [&](int side) {
                const QRectF rect = rectAt(side);
                return std::none_of(placed.cbegin(), placed.cend(), [&](const QRectF &r) { return r.intersects(rect); });
            };
            // The node in focus always shows its label, on its usual side if both are taken.
            const int side = clear(first) ? first : clear(1 - first) ? 1 - first : priority[i] >= 3 ? first : -1;
            const double area = frame.labelSize.width() * frame.labelSize.height();
            if (side >= 0 && rectAt(side).intersects(visible) && (priority[i] >= 2 || used + area <= budget)) {
                if (priority[i] < 2)
                    used += area;
                placed.append(rectAt(side));
                frame.labelAt = sides[side];
                m_labelAbove[i] = side == 1;
                target = wanted;
            }
        }
        if (m_labelAbove.value(i) && target == 0.0)
            frame.labelAt.setY(std::round(frame.at.y() - std::max(frame.radius, 2.0) - kLabelGap - frame.labelSize.height()));
        const double before = look.label;
        look.label = ease(look.label, target, dt, tau);
        if (look.label != before)
            m_animating = true;
        frame.labelOpacity = look.label * (0.3 + 0.7 * look.emphasis);
        frame.strongLabel = priority[i] >= 2;
    }
}

// ---- Camera -------------------------------------------------------------------------------

QPointF GraphView::viewCentre() const
{
    return QPointF(std::max(1.0, width() - m_rightInset) / 2.0, height() / 2.0);
}

GraphView::Camera GraphView::currentCamera() const
{
    return {toWorld(viewCentre()), m_zoom};
}

void GraphView::applyCamera(const Camera &camera)
{
    m_zoom = std::clamp(camera.zoom, kMinZoom, kMaxZoom);
    m_pan = viewCentre() - camera.centre * m_zoom;
    emit cameraChanged();
}

GraphView::Camera GraphView::fitCamera() const
{
    if (!m_layout || nodeCount() == 0)
        return {QPointF(), 1.0};
    const QVector<QPointF> &positions = m_layout->positions();
    double left = positions[0].x(), right = left, top = positions[0].y(), bottom = top;
    for (int i = 0; i < positions.size(); ++i) {
        const double r = baseRadius(i);
        left = std::min(left, positions[i].x() - r);
        right = std::max(right, positions[i].x() + r);
        top = std::min(top, positions[i].y() - r);
        bottom = std::max(bottom, positions[i].y() + r);
    }
    // Room at the sides for labels, more below the lowest nodes where theirs hang.
    constexpr double padSide = 64.0;
    constexpr double padTop = 48.0;
    constexpr double padBottom = 72.0;
    const double w = std::max(1.0, width() - m_rightInset - 2.0 * padSide);
    const double h = std::max(1.0, height() - padTop - padBottom);
    const double zoom = std::clamp(std::min(w / std::max(1.0, right - left), h / std::max(1.0, bottom - top)), kMinZoom, kFitMaxZoom);
    const QPointF centre((left + right) / 2.0, (top + bottom) / 2.0 + (padBottom - padTop) / 2.0 / zoom);
    return {centre, zoom};
}

void GraphView::animateCamera(const Camera &to)
{
    m_cameraFrom = currentCamera();
    m_cameraTo = to;
    m_cameraTo.zoom = std::clamp(m_cameraTo.zoom, kMinZoom, kMaxZoom);
    m_cameraTime = 0.0;
    m_cameraAnimating = true;
    m_wheelZooming = false;
    kick();
}

void GraphView::fit(bool animated)
{
    if (!m_layout || width() <= 0 || height() <= 0)
        return;
    m_userCamera = false;
    if (animated && m_active) {
        animateCamera(fitCamera());
    } else {
        m_cameraAnimating = false;
        m_wheelZooming = false;
        applyCamera(fitCamera());
        kick();
    }
}

void GraphView::zoomBy(double factor)
{
    if (!m_layout)
        return;
    m_userCamera = true;
    m_cameraAnimating = false;
    m_zoomTarget = std::clamp((m_wheelZooming ? m_zoomTarget : m_zoom) * factor, kMinZoom, kMaxZoom);
    m_zoomAnchor = viewCentre();
    m_zoomAnchorWorld = toWorld(m_zoomAnchor);
    m_wheelZooming = true;
    kick();
}

void GraphView::reveal(int node)
{
    if (!m_layout || node < 0 || node >= nodeCount())
        return;
    m_userCamera = true;
    animateCamera({m_layout->positions()[node], std::max(m_zoom, 0.8)});
}

void GraphView::ensureVisible(int node)
{
    if (!m_layout || node < 0 || node >= nodeCount() || width() <= 0)
        return;
    constexpr double margin = 72.0;
    const QPointF at = toScreen(m_layout->positions()[node]);
    const double right = width() - m_rightInset - margin;
    QPointF shift;
    if (at.x() > right)
        shift.setX(at.x() - right);
    else if (at.x() < margin)
        shift.setX(at.x() - margin);
    if (at.y() > height() - margin)
        shift.setY(at.y() - (height() - margin));
    else if (at.y() < margin)
        shift.setY(at.y() - margin);
    if (shift.isNull())
        return;
    m_userCamera = true;
    animateCamera({currentCamera().centre + shift / m_zoom, m_zoom});
}

void GraphView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (!m_framed && m_layout && width() > 0 && height() > 0) {
        fit(false);
        m_framed = true;
    }
    kick();
}

void GraphView::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemVisibleHasChanged || change == ItemSceneChange) {
        if (isVisible() && window())
            kick();
        else
            m_ticker.stop();
    }
}

// ---- Queries ------------------------------------------------------------------------------

QPointF GraphView::nodePoint(int node) const
{
    if (!m_layout || node < 0 || node >= nodeCount())
        return {};
    return toScreen(m_layout->positions()[node]);
}

int GraphView::nodeIndex(const QString &title) const
{
    for (int i = 0; i < nodeCount(); ++i) {
        if (m_data->documents[i].title.compare(title, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

int GraphView::nodeAt(double x, double y) const
{
    if (!m_layout || m_frame.size() != nodeCount())
        return -1;
    const QPointF point(x, y);
    int best = -1;
    double bestDistance = 0.0;
    for (int k = int(m_drawOrder.size()) - 1; k >= 0; --k) {
        const int i = m_drawOrder[k];
        const QPointF at = toScreen(m_layout->positions()[i]);
        const double reach = std::max(m_frame[i].radius, 3.0) + kHitSlop;
        const double distance = length(point - at);
        if (distance <= reach && (best < 0 || distance < bestDistance)) {
            best = i;
            bestDistance = distance;
        }
    }
    if (best >= 0)
        return best;
    // A label that can be read can be clicked.
    for (int k = int(m_drawOrder.size()) - 1; k >= 0; --k) {
        const int i = m_drawOrder[k];
        if (m_frame[i].labelOpacity > 0.5 && QRectF(m_frame[i].labelAt, m_frame[i].labelSize).contains(point))
            return i;
    }
    return -1;
}

bool GraphView::isMatch(int node) const
{
    return node >= 0 && node < m_matches.size() && m_matches[node];
}

QVariantMap GraphView::frameStats() const
{
    QVector<double> sorted = m_statIntervals;
    std::sort(sorted.begin(), sorted.end());
    const double p95 = sorted.isEmpty() ? 0.0 : sorted[std::min<qsizetype>(sorted.size() - 1, qsizetype(sorted.size() * 0.95))];
    return {
        {QStringLiteral("frames"), m_statFrames},
        {QStringLiteral("meanInterval"), m_statFrames ? m_statIntervalSum / m_statFrames : 0.0},
        {QStringLiteral("p95Interval"), p95},
        {QStringLiteral("maxInterval"), m_statIntervalMax},
        {QStringLiteral("meanLayout"), m_statFrames ? m_statAdvanceSum / std::max(1, m_statFrames) : 0.0},
        {QStringLiteral("maxLayout"), m_statAdvanceMax},
        {QStringLiteral("meanGeometry"), m_statPaints ? m_statPaintSum / m_statPaints : 0.0},
        {QStringLiteral("maxGeometry"), m_statPaintMax},
        {QStringLiteral("adopt"), m_statAdopt},
    };
}

void GraphView::resetFrameStats()
{
    m_statFrames = 0;
    m_statIntervalSum = 0.0;
    m_statIntervalMax = 0.0;
    m_statIntervals.clear();
    m_statAdvanceSum = 0.0;
    m_statAdvanceMax = 0.0;
    m_statPaintSum = 0.0;
    m_statPaintMax = 0.0;
    m_statPaints = 0;
}

// ---- Input --------------------------------------------------------------------------------

void GraphView::setHovered(int node)
{
    if (m_hovered == node)
        return;
    m_hovered = node;
    emit hoveredNodeChanged();
    kick();
}

void GraphView::updateCursor(QPointF at)
{
    if (m_gesture == Gesture::Pan || m_gesture == Gesture::Node)
        setCursor(Qt::ClosedHandCursor);
    else if (nodeAt(at.x(), at.y()) >= 0)
        setCursor(Qt::PointingHandCursor);
    else
        setCursor(Qt::ArrowCursor);
}

void GraphView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !m_layout) {
        event->ignore();
        return;
    }
    forceActiveFocus(Qt::MouseFocusReason);
    m_gesture = Gesture::Pressed;
    m_pressAt = event->position();
    m_lastAt = m_pressAt;
    m_pressNode = nodeAt(m_pressAt.x(), m_pressAt.y());
    event->accept();
}

void GraphView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_gesture == Gesture::None || !m_layout)
        return;
    const QPointF at = event->position();
    if (m_gesture == Gesture::Pressed) {
        if ((at - m_pressAt).manhattanLength() < QGuiApplication::styleHints()->startDragDistance())
            return;
        setKeepMouseGrab(true);
        if (m_pressNode >= 0) {
            m_gesture = Gesture::Node;
            m_grabOffset = toWorld(m_pressAt) - m_layout->positions()[m_pressNode];
            setHovered(m_pressNode);
        } else {
            m_gesture = Gesture::Pan;
            m_userCamera = true;
            m_cameraAnimating = false;
            m_wheelZooming = false;
        }
        updateCursor(at);
    }
    if (m_gesture == Gesture::Pan) {
        m_pan += at - m_lastAt;
        emit cameraChanged();
    } else if (m_gesture == Gesture::Node) {
        // Held where the pointer is; the rest of the graph answers.
        m_layout->pin(m_pressNode, toWorld(at) - m_grabOffset);
        m_quietSteps = 0;
        setRunning(true);
    }
    m_lastAt = at;
    kick();
}

void GraphView::mouseReleaseEvent(QMouseEvent *event)
{
    const Gesture gesture = m_gesture;
    m_gesture = Gesture::None;
    setKeepMouseGrab(false);
    if (gesture == Gesture::Pressed) {
        setSelectedNode(m_pressNode);
        if (m_pressNode >= 0)
            ensureVisible(m_pressNode);
    } else if (gesture == Gesture::Node && m_layout) {
        m_layout->unpin(m_pressNode);
        m_quietSteps = 0;
        setRunning(true);
    }
    setHovered(nodeAt(event->position().x(), event->position().y()));
    updateCursor(event->position());
    kick();
}

void GraphView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    // The release that follows must not count as a click.
    m_gesture = Gesture::None;
    const int node = nodeAt(event->position().x(), event->position().y());
    if (node >= 0)
        emit nodeActivated(node);
    event->accept();
}

void GraphView::mouseUngrabEvent()
{
    if (m_gesture == Gesture::Node && m_layout)
        m_layout->unpin(m_pressNode);
    m_gesture = Gesture::None;
    kick();
}

void GraphView::wheelEvent(QWheelEvent *event)
{
    if (!m_layout) {
        event->ignore();
        return;
    }
    const double steps = event->angleDelta().y() / 120.0;
    if (steps == 0.0) {
        event->ignore();
        return;
    }
    m_userCamera = true;
    m_cameraAnimating = false;
    m_zoomTarget = std::clamp((m_wheelZooming ? m_zoomTarget : m_zoom) * std::pow(1.2, steps), kMinZoom, kMaxZoom);
    m_zoomAnchor = event->position();
    m_zoomAnchorWorld = toWorld(m_zoomAnchor);
    m_wheelZooming = true;
    event->accept();
    kick();
}

void GraphView::hoverMoveEvent(QHoverEvent *event)
{
    if (m_gesture == Gesture::None)
        setHovered(nodeAt(event->position().x(), event->position().y()));
    updateCursor(event->position());
}

void GraphView::hoverLeaveEvent(QHoverEvent *)
{
    if (m_gesture == Gesture::None)
        setHovered(-1);
}

void GraphView::keyPressEvent(QKeyEvent *event)
{
    constexpr double nudge = 80.0;
    switch (event->key()) {
    case Qt::Key_Escape:
        if (m_selected < 0) {
            event->ignore();
            return;
        }
        setSelectedNode(-1);
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_selected < 0) {
            event->ignore();
            return;
        }
        emit nodeActivated(m_selected);
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal: zoomBy(1.25); break;
    case Qt::Key_Minus: zoomBy(0.8); break;
    case Qt::Key_0: fit(); break;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const QPointF shift(event->key() == Qt::Key_Left ? -nudge : event->key() == Qt::Key_Right ? nudge : 0.0,
                            event->key() == Qt::Key_Up ? -nudge : event->key() == Qt::Key_Down ? nudge : 0.0);
        m_userCamera = true;
        animateCamera({currentCamera().centre + shift / m_zoom, m_zoom});
        break;
    }
    default: event->ignore(); return;
    }
    event->accept();
}

bool GraphView::event(QEvent *event)
{
    if (event->type() == QEvent::NativeGesture && m_layout) {
        const auto *gesture = static_cast<QNativeGestureEvent *>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            const QPointF anchor = gesture->position();
            const QPointF world = toWorld(anchor);
            m_zoom = std::clamp(m_zoom * (1.0 + gesture->value()), kMinZoom, kMaxZoom);
            m_zoomTarget = m_zoom;
            m_wheelZooming = false;
            m_cameraAnimating = false;
            m_userCamera = true;
            m_pan = anchor - world * m_zoom;
            emit cameraChanged();
            kick();
            return true;
        }
    }
    return QQuickItem::event(event);
}

// ---- Drawing ------------------------------------------------------------------------------

QSGNode *GraphView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    const double cpuStart = threadCpuMs();
    auto *root = static_cast<GraphRoot *>(old);
    if (!root) {
        root = new GraphRoot;
        root->edges = meshNode();
        root->nodes = meshNode();
        root->labels = new QSGNode;
        root->appendChildNode(root->edges);
        root->appendChildNode(root->nodes);
        root->appendChildNode(root->labels);
    }
    const int n = nodeCount();
    if (root->data != m_data.get() || root->labelNodes.size() != n) {
        root->labels->removeAllChildNodes();
        for (const LabelNode &label : std::as_const(root->labelNodes))
            delete label.opacity;
        root->labelNodes = QVector<LabelNode>(n);
        root->data = m_data.get();
    }
    Mesh &mesh = root->mesh;
    if (n == 0 || m_frame.size() != n || !m_layout) {
        mesh.clear();
        upload(root->edges, mesh);
        upload(root->nodes, mesh);
        return root;
    }

    const QRectF visible = boundingRect().adjusted(-8, -8, 8, 8);
    const int focus = focusNode();
    const int centre = focus >= 0 ? focus : m_selected;
    const double zoomScale = std::clamp(std::pow(m_zoom, 0.3), 0.75, 1.3);

    // Edges. Links are solid, mentions dotted, similar documents dashed; directed kinds end in
    // an arrow at the document they point to.
    mesh.clear();
    const auto &edges = m_data->graph.edges;
    // The edges of the node in focus go last, so they draw over the rest.
    for (int pass = 0; pass < 2; ++pass)
    for (int e = 0; e < edges.size(); ++e) {
        const quint8 arrows = m_edgeArrows.value(e, Hidden);
        if (arrows == Hidden)
            continue;
        const graph::Edge &edge = edges[e];
        if ((centre >= 0 && (edge.from == centre || edge.to == centre)) != (pass == 1))
            continue;
        const int slot = kindSlot(edge.kind);
        const double kindAlpha = m_kindAlpha[slot];
        if (kindAlpha < 0.01)
            continue;
        const NodeFrame &a = m_frame[edge.from];
        const NodeFrame &b = m_frame[edge.to];
        if (!visible.intersects(QRectF(a.at, b.at).normalized().adjusted(-1, -1, 1, 1)))
            continue;
        const QPointF d = b.at - a.at;
        const double len = length(d);
        const double gap = 2.0;
        const double room = len - a.radius - b.radius - 2.0 * gap;
        if (len < 0.5 || room < 2.0)
            continue;
        const NodeLook &la = m_looks[edge.from];
        const NodeLook &lb = m_looks[edge.to];
        const double appear = std::clamp(std::min(la.appear, lb.appear), 0.0, 1.0);
        const bool touches = centre >= 0 && (edge.from == centre || edge.to == centre) && edgeShown(e);
        const double base = slot == 0 ? 0.62 : slot == 1 ? 0.6 : 0.5;
        const double alpha = kindAlpha * appear * (touches ? 0.95 : base * std::min(la.emphasis, lb.emphasis));
        if (alpha < 0.01)
            continue;
        const Rgba color = premultiplied(touches ? m_accentColor : m_edgeColor, alpha);
        const double width = (touches ? 1.7 : 1.15) * zoomScale;

        const QPointF u = d / len;
        const QPointF normal(-u.y(), u.x());
        const QPointF start = a.at + u * (a.radius + gap);
        const QPointF end = b.at - u * (b.radius + gap);
        const double arrowLength = 7.0 * zoomScale;
        const double arrowHalf = 3.4 * zoomScale;
        const bool fits = room > arrowLength * 2.5;
        const bool arrowEnd = fits && (arrows == ArrowAtTarget || arrows == ArrowsBothEnds);
        const bool arrowStart = fits && arrows == ArrowsBothEnds;
        const QPointF lineStart = arrowStart ? start + u * (arrowLength * 0.8) : start;
        const QPointF lineEnd = arrowEnd ? end - u * (arrowLength * 0.8) : end;

        if (slot == 0) {
            mesh.bar(lineStart, lineEnd, normal, width, color);
        } else {
            // Dots and dashes run from the citing end, clipped to what is on screen.
            const double on = slot == 1 ? width * 1.25 : 5.0 * zoomScale;
            const double period = slot == 1 ? 4.2 * zoomScale : 9.0 * zoomScale;
            const double total = length(lineEnd - lineStart);
            double t0 = 0.0;
            double t1 = 1.0;
            if (total > 0.0 && clipSegment(lineStart, lineEnd, visible, t0, t1)) {
                for (double s = std::floor(t0 * total / period) * period; s < t1 * total; s += period) {
                    const double s1 = std::min(s + on, total);
                    if (s1 > s)
                        mesh.bar(lineStart + u * s, lineStart + u * s1, normal, slot == 1 ? width * 1.15 : width, color);
                }
            }
        }
        if (arrowEnd)
            mesh.triangle(end, end - u * arrowLength + normal * arrowHalf, end - u * arrowLength - normal * arrowHalf, color);
        if (arrowStart)
            mesh.triangle(start, start + u * arrowLength + normal * arrowHalf, start + u * arrowLength - normal * arrowHalf, color);
    }
    upload(root->edges, mesh);

    // Nodes, each on a disc of the background so lines that pass under it stop short.
    mesh.clear();
    for (const int i : std::as_const(m_drawOrder)) {
        const NodeFrame &frame = m_frame[i];
        const NodeLook &look = m_looks[i];
        if (frame.radius < 0.3)
            continue;
        const double outer = frame.radius + 7.0;
        if (!visible.intersects(QRectF(frame.at.x() - outer, frame.at.y() - outer, 2 * outer, 2 * outer)))
            continue;
        const double appear = std::clamp(look.appear, 0.0, 1.0);
        mesh.disc(frame.at, frame.radius + 2.0, premultiplied(m_backgroundColor, appear));
        if (look.lift > 0.01)
            mesh.ring(frame.at, frame.radius + 1.0, frame.radius + 6.5, premultiplied(nodeColor(i), 0.22 * look.lift));
        if (look.ring > 0.01)
            mesh.ring(frame.at, frame.radius + 2.5, frame.radius + 4.5, premultiplied(m_accentColor, look.ring));
        else if (look.match > 0.01)
            mesh.ring(frame.at, frame.radius + 2.5, frame.radius + 4.0, premultiplied(m_accentColor, 0.8 * look.match));
        mesh.disc(frame.at, frame.radius, premultiplied(frame.fill, appear));
    }
    upload(root->nodes, mesh);

    // Labels: one text node each, made once and moved with a matrix.
    for (int i = 0; i < n; ++i) {
        LabelNode &label = root->labelNodes[i];
        const NodeFrame &frame = m_frame[i];
        if (frame.labelOpacity < 0.01 || i >= int(m_labels.size())) {
            if (label.opacity)
                label.opacity->setOpacity(0.0);
            continue;
        }
        if (!label.opacity) {
            label.opacity = new QSGOpacityNode;
            label.text = window()->createTextNode();
            label.text->setRenderType(QSGTextNode::NativeRendering);
            label.text->setTextStyle(QSGTextNode::Outline);
            label.opacity->appendChildNode(label.text);
            root->labels->appendChildNode(label.opacity);
        }
        if (label.generation != m_labelGeneration || label.strong != frame.strongLabel) {
            label.text->clear();
            label.text->setColor(frame.strongLabel ? m_textColor : m_mutedTextColor);
            label.text->setStyleColor(m_backgroundColor);
            label.text->addTextLayout(QPointF(0, 0), m_labels[i].get());
            label.generation = m_labelGeneration;
            label.strong = frame.strongLabel;
        }
        QMatrix4x4 matrix;
        matrix.translate(float(frame.labelAt.x()), float(frame.labelAt.y()));
        label.text->setMatrix(matrix);
        label.opacity->setOpacity(std::clamp(frame.labelOpacity, 0.0, 1.0));
    }

    const double spent = threadCpuMs() - cpuStart;
    ++m_statPaints;
    m_statPaintSum += spent;
    m_statPaintMax = std::max(m_statPaintMax, spent);
    return root;
}

} // namespace lectern
