// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph/library_graph.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

#include <QVarLengthArray>

// Modelled on d3-force: forces add to velocities, velocities decay, and `alpha` cools from 1 to
// alphaMin over about 300 ticks. Many-body repulsion is computed exactly instead of with
// Barnes-Hut: for the few hundred nodes a library graph has, the O(n^2) loop is fast enough and
// needs no tree. Collision is a hard constraint applied to positions after each tick, so the
// minimum distance holds exactly rather than on average.
namespace lectern::graph {
namespace {

constexpr double kAlphaMin = 0.001;
const double kAlphaDecay = 1.0 - std::pow(kAlphaMin, 1.0 / 300.0);
constexpr double kWakeAlpha = 0.3;
constexpr double kVelocityKeep = 0.6;
constexpr double kLinkDistance = 60.0;
constexpr double kCharge = -120.0;
constexpr double kCentring = 0.04;
constexpr int kCollisionPasses = 8;

quint32 nextRandom(quint32 &state)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

double unitRandom(quint32 &state)
{
    return nextRandom(state) / 4294967296.0;
}

// `d` itself, or a tiny vector in a seeded random direction when the two points coincide.
QPointF apart(QPointF d, quint32 &random)
{
    if (d.x() != 0.0 || d.y() != 0.0)
        return d;
    const double angle = 2.0 * std::numbers::pi * unitRandom(random);
    return QPointF(std::cos(angle), std::sin(angle)) * 1e-6;
}

double length(QPointF d)
{
    return std::sqrt(d.x() * d.x() + d.y() * d.y());
}

} // namespace

ForceLayout::ForceLayout(int nodeCount, const QVector<Edge> &edges, quint32 seed)
{
    const int n = std::max(0, nodeCount);
    m_random = seed ^ 0x9E3779B9u;
    if (m_random == 0)
        m_random = 1;

    m_positions.resize(n);
    m_velocities.resize(n);
    m_pinned.fill(false, n);
    m_degree.fill(0, n);

    // d3's phyllotaxis start, turned by a seeded angle and spaced past the minimum distance.
    const double turn = 2.0 * std::numbers::pi * unitRandom(m_random);
    const double goldenAngle = std::numbers::pi * (3.0 - std::sqrt(5.0));
    for (int i = 0; i < n; ++i) {
        const double radius = 0.75 * kMinDistance * std::sqrt(0.5 + i);
        const double angle = turn + i * goldenAngle;
        m_positions[i] = QPointF(radius * std::cos(angle), radius * std::sin(angle));
    }

    for (const Edge &e : edges) {
        if (e.from < 0 || e.from >= n || e.to < 0 || e.to >= n || e.from == e.to)
            continue;
        const double strength = std::isfinite(e.strength) ? std::clamp(e.strength, 0.0, 1.0) : 1.0;
        m_springs.append({e.from, e.to, strength});
        ++m_degree[e.from];
        ++m_degree[e.to];
    }
    for (Spring &s : m_springs)
        s.strength /= std::min(m_degree[s.a], m_degree[s.b]);
}

bool ForceLayout::step()
{
    const int n = m_positions.size();
    if (n == 0 || m_alpha < kAlphaMin)
        return false;
    m_alpha -= m_alpha * kAlphaDecay;

    for (const Spring &s : m_springs) {
        QPointF d = apart(m_positions[s.b] + m_velocities[s.b] - m_positions[s.a] - m_velocities[s.a], m_random);
        const double l = length(d);
        d *= (l - kLinkDistance) / l * m_alpha * s.strength;
        const double bias = double(m_degree[s.a]) / (m_degree[s.a] + m_degree[s.b]);
        m_velocities[s.b] -= d * bias;
        m_velocities[s.a] += d * (1.0 - bias);
    }

    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            const QPointF d = apart(m_positions[j] - m_positions[i], m_random);
            double l2 = d.x() * d.x() + d.y() * d.y();
            if (l2 < 1.0)
                l2 = std::sqrt(l2); // d3's distanceMin of 1 caps the push between close nodes
            const QPointF push = d * (kCharge * m_alpha / l2);
            m_velocities[i] += push;
            m_velocities[j] -= push;
        }
    }

    for (int i = 0; i < n; ++i) {
        if (m_pinned[i]) {
            m_velocities[i] = QPointF();
            continue;
        }
        m_velocities[i] -= m_positions[i] * (kCentring * m_alpha);
        m_velocities[i] *= kVelocityKeep;
        m_positions[i] += m_velocities[i];
    }

    // Separate overlapping pairs to just past the minimum distance; a pinned node never moves.
    // Candidates come from a grid of kMinDistance cells, rebuilt each pass, so a pass that moves
    // nothing has checked every pair against current positions.
    const double target = kMinDistance + 1e-6;
    const double min2 = kMinDistance * kMinDistance;
    auto cell = [](double v) { return qint64(std::clamp(std::floor(v / kMinDistance), -1e9, 1e9)); };
    auto key = [](qint64 cx, qint64 cy) { return quint64(cx) << 32 ^ quint64(cy & 0xffffffff); };
    std::unordered_map<quint64, QVector<int>> grid;
    for (int pass = 0; pass < kCollisionPasses; ++pass) {
        grid.clear();
        for (int i = 0; i < n; ++i)
            grid[key(cell(m_positions[i].x()), cell(m_positions[i].y()))].append(i);
        bool moved = false;
        for (int i = 0; i < n; ++i) {
            const qint64 cx = cell(m_positions[i].x());
            const qint64 cy = cell(m_positions[i].y());
            QVarLengthArray<int, 32> near;
            for (qint64 dx = -1; dx <= 1; ++dx) {
                for (qint64 dy = -1; dy <= 1; ++dy) {
                    const auto found = grid.find(key(cx + dx, cy + dy));
                    if (found != grid.end())
                        near.append(found->second.constData(), found->second.size());
                }
            }
            std::sort(near.begin(), near.end());
            for (const int j : near) {
                if (j <= i || (m_pinned[i] && m_pinned[j]))
                    continue;
                const QPointF raw = m_positions[j] - m_positions[i];
                if (raw.x() * raw.x() + raw.y() * raw.y() >= min2)
                    continue;
                const QPointF d = apart(raw, m_random);
                const double l = length(d);
                const QPointF push = d * ((target - l) / l);
                if (m_pinned[i]) {
                    m_positions[j] += push;
                } else if (m_pinned[j]) {
                    m_positions[i] -= push;
                } else {
                    m_positions[i] -= push / 2.0;
                    m_positions[j] += push / 2.0;
                }
                moved = true;
            }
        }
        if (!moved)
            break;
    }

    return m_alpha >= kAlphaMin;
}

void ForceLayout::pin(int node, const QPointF &position)
{
    if (node < 0 || node >= m_positions.size() || !std::isfinite(position.x()) || !std::isfinite(position.y()))
        return;
    m_pinned[node] = true;
    m_positions[node] = position;
    m_velocities[node] = QPointF();
    reheat();
}

void ForceLayout::unpin(int node)
{
    if (node >= 0 && node < m_pinned.size())
        m_pinned[node] = false;
}

void ForceLayout::reheat()
{
    m_alpha = std::max(m_alpha, kWakeAlpha);
}

} // namespace lectern::graph
