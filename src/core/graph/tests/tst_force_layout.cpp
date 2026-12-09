// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph/library_graph.h"

#include <QElapsedTimer>
#include <QTest>

#include <algorithm>
#include <cmath>

using namespace lectern::graph;

namespace {

constexpr int kSettleCap = 5000;

double distance(QPointF a, QPointF b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

int settle(ForceLayout &layout)
{
    int steps = 0;
    while (layout.step() && steps < kSettleCap)
        ++steps;
    return steps;
}

bool allFinite(const QVector<QPointF> &positions)
{
    return std::all_of(positions.begin(), positions.end(),
                       [](QPointF p) { return std::isfinite(p.x()) && std::isfinite(p.y()); });
}

double closestPair(const QVector<QPointF> &positions)
{
    double best = INFINITY;
    for (int i = 0; i < positions.size(); ++i) {
        for (int j = i + 1; j < positions.size(); ++j)
            best = std::min(best, distance(positions[i], positions[j]));
    }
    return best;
}

// Four rings of six with one chord each, joined in a chain by single bridges.
QVector<Edge> clusteredGraph(int &nodeCount)
{
    QVector<Edge> edges;
    for (int c = 0; c < 4; ++c) {
        const int base = c * 6;
        for (int i = 0; i < 6; ++i)
            edges.append({base + i, base + (i + 1) % 6, EdgeKind::Link, 1.0});
        edges.append({base, base + 3, EdgeKind::Mention, 0.5});
        if (c > 0)
            edges.append({base - 6 + 1, base, EdgeKind::Similarity, 0.3});
    }
    nodeCount = 24;
    return edges;
}

QVector<Edge> randomGraph(int nodes, int edgeCount, quint32 seed)
{
    QVector<Edge> edges;
    quint32 state = seed;
    auto next = [&state] { state = state * 1664525u + 1013904223u; return state >> 8; };
    while (edges.size() < edgeCount) {
        const int a = int(next() % nodes);
        const int b = int(next() % nodes);
        if (a != b)
            edges.append({a, b, EdgeKind::Link, 0.2 + (next() % 80) / 100.0});
    }
    return edges;
}

} // namespace

class ForceLayoutTest : public QObject {
    Q_OBJECT

private slots:
    void sameSeedGivesSamePositions()
    {
        int n = 0;
        const QVector<Edge> edges = clusteredGraph(n);
        ForceLayout a(n, edges, 7), b(n, edges, 7), c(n, edges, 8);
        QCOMPARE(a.positions(), b.positions());
        for (int i = 0; i < 120; ++i) {
            a.step();
            b.step();
            c.step();
        }
        QCOMPARE(a.positions(), b.positions());
        QVERIFY(a.positions() != c.positions());
    }

    void settledLayoutShowsTheStructure()
    {
        int n = 0;
        const QVector<Edge> edges = clusteredGraph(n);
        ForceLayout layout(n, edges, 3);
        const int steps = settle(layout);
        QVERIFY2(steps < kSettleCap, "never came to rest");
        QVERIFY(!layout.step());
        const QVector<QPointF> &p = layout.positions();
        QVERIFY(allFinite(p));

        QSet<std::pair<int, int>> linked;
        for (const Edge &e : edges)
            linked.insert({std::min(e.from, e.to), std::max(e.from, e.to)});
        double unlinkedSum = 0.0;
        int unlinkedCount = 0;
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (!linked.contains({i, j})) {
                    unlinkedSum += distance(p[i], p[j]);
                    ++unlinkedCount;
                }
            }
        }
        const double unlinkedAverage = unlinkedSum / unlinkedCount;
        for (const auto &[i, j] : linked)
            QVERIFY2(distance(p[i], p[j]) < unlinkedAverage,
                     qPrintable(QStringLiteral("%1-%2: %3 vs %4").arg(i).arg(j).arg(distance(p[i], p[j])).arg(unlinkedAverage)));
        QVERIFY(closestPair(p) >= ForceLayout::kMinDistance);

        // Centred near the origin.
        QPointF mean;
        for (QPointF q : p)
            mean += q / n;
        QVERIFY(distance(mean, QPointF()) < 2 * ForceLayout::kMinDistance);
    }

    void nodesOnOnePointSeparateWithoutNaN()
    {
        int n = 0;
        const QVector<Edge> edges = clusteredGraph(n);
        ForceLayout layout(n, edges, 1);
        for (int i = 0; i < n; ++i)
            layout.pin(i, QPointF(5, 5));
        for (int i = 0; i < n; ++i)
            layout.unpin(i);
        QCOMPARE(layout.positions()[0], layout.positions()[n - 1]);
        QVERIFY(layout.step());
        QVERIFY(allFinite(layout.positions()));
        QVERIFY(closestPair(layout.positions()) >= ForceLayout::kMinDistance);
        QVERIFY(settle(layout) < kSettleCap);
        QVERIFY(allFinite(layout.positions()));
        QVERIFY(closestPair(layout.positions()) >= ForceLayout::kMinDistance);
    }

    void emptyAndSingleNode()
    {
        ForceLayout empty(0, {});
        QVERIFY(!empty.step());
        QVERIFY(empty.positions().isEmpty());
        empty.reheat();
        empty.pin(0, QPointF(1, 1));
        empty.unpin(0);
        QVERIFY(!empty.step());

        ForceLayout negative(-3, {{0, 1}});
        QVERIFY(!negative.step());

        // Edges to missing nodes and self loops are ignored.
        ForceLayout one(1, {{0, 0}, {0, 4}, {-1, 0}});
        QCOMPARE(one.positions().size(), 1);
        QVERIFY(settle(one) < kSettleCap);
        QVERIFY(allFinite(one.positions()));
        QVERIFY(distance(one.positions()[0], QPointF()) < 1.0);
    }

    void pinnedNodeStaysWhileOthersMove()
    {
        int n = 0;
        const QVector<Edge> edges = clusteredGraph(n);
        ForceLayout layout(n, edges, 5);
        settle(layout);
        const QPointF held(400.0, -250.0);
        layout.pin(4, held);
        layout.pin(4, QPointF(qQNaN(), 0)); // rejected: the node keeps its pin
        layout.pin(99, held);               // no such node
        QCOMPARE(layout.positions()[4], held);

        const QVector<QPointF> before = layout.positions();
        QVERIFY(layout.step());
        int moved = 0;
        for (int i = 0; i < n; ++i)
            moved += i != 4 && layout.positions()[i] != before[i];
        QVERIFY(moved > 0);
        QVERIFY(settle(layout) < kSettleCap);
        QCOMPARE(layout.positions()[4], held);
        // Its neighbours were pulled towards it.
        QVERIFY(distance(layout.positions()[3], held) < distance(before[3], held));

        // Pinned onto another node, it stays put and the other one is pushed away.
        const QPointF occupied = layout.positions()[10];
        layout.pin(4, occupied);
        layout.step();
        QCOMPARE(layout.positions()[4], occupied);
        QVERIFY(distance(layout.positions()[10], occupied) >= ForceLayout::kMinDistance);

        layout.unpin(4);
        layout.reheat();
        for (int i = 0; i < 50; ++i)
            layout.step();
        QVERIFY(layout.positions()[4] != occupied);
    }

    void reheatWakesASettledLayout()
    {
        int n = 0;
        const QVector<Edge> edges = clusteredGraph(n);
        ForceLayout layout(n, edges);
        settle(layout);
        QVERIFY(!layout.step());
        const QVector<QPointF> rest = layout.positions();
        QCOMPARE(layout.positions(), rest);
        layout.reheat();
        QVERIFY(layout.step());
        QVERIFY(settle(layout) < kSettleCap);
        QVERIFY(!layout.step());
    }

    void threeHundredNodesStayUnderTwoMilliseconds()
    {
        const int n = 300;
        const QVector<Edge> edges = randomGraph(n, 600, 42);
        QVector<double> perRunMedian;
        for (int run = 0; run < 3; ++run) {
            ForceLayout layout(n, edges, run + 1);
            QVector<double> ms;
            QElapsedTimer timer;
            bool moving = true;
            while (moving && ms.size() < kSettleCap) {
                timer.start();
                moving = layout.step();
                ms.append(timer.nsecsElapsed() / 1e6);
            }
            QVERIFY(ms.size() < kSettleCap);
            QVERIFY(allFinite(layout.positions()));
            QVERIFY(closestPair(layout.positions()) >= ForceLayout::kMinDistance);

            std::sort(ms.begin(), ms.end());
            const double median = ms[ms.size() / 2];
            const double p95 = ms[int(ms.size() * 0.95)];
            double sum = 0.0;
            for (double v : ms)
                sum += v;
            qInfo("run %d: %lld steps, ms per step: mean %.3f median %.3f p95 %.3f max %.3f", run,
                  qlonglong(ms.size()), sum / ms.size(), median, p95, ms.last());
            QVERIFY2(p95 < 2.0, qPrintable(QStringLiteral("p95 %1 ms").arg(p95)));
            perRunMedian.append(median);
        }
        QVERIFY(*std::max_element(perRunMedian.begin(), perRunMedian.end()) < 2.0);
    }
};

QTEST_GUILESS_MAIN(ForceLayoutTest)
#include "tst_force_layout.moc"
