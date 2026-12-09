// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindmap/mindmap.h"

#include <QElapsedTimer>
#include <QTest>

#include <cmath>

using namespace lectern;
using namespace lectern::mindmap;

namespace {

constexpr double kEpsilon = 1e-9;

OutlineNode heading(const QString &title, PageIndex page, double top, QVector<OutlineNode> children = {})
{
    OutlineNode n;
    n.title = title;
    n.page = page;
    n.top = top;
    n.children = std::move(children);
    return n;
}

Marked highlight(const QString &id, PageIndex page, double top, const QString &quote)
{
    Marked m;
    m.annotation.id = id;
    m.annotation.kind = AnnotationKind::Highlight;
    m.annotation.page = page;
    m.annotation.color = QColor(255, 220, 0);
    m.annotation.rects = {QRectF(72, top, 200, 12), QRectF(72, top + 14, 120, 12)};
    m.quote = quote;
    return m;
}

Marked note(const QString &id, PageIndex page, double top, const QString &text)
{
    Marked m;
    m.annotation.id = id;
    m.annotation.kind = AnnotationKind::Note;
    m.annotation.page = page;
    m.annotation.color = QColor(80, 160, 255);
    m.annotation.position = QPointF(300, top);
    m.annotation.text = text;
    return m;
}

Marked ink(const QString &id, PageIndex page, double top, const QString &comment)
{
    Marked m;
    m.annotation.id = id;
    m.annotation.kind = AnnotationKind::Ink;
    m.annotation.page = page;
    m.annotation.strokeWidth = 2.0;
    m.annotation.strokes = {{QPointF(50, top), QPointF(90, top + 30)}};
    m.annotation.text = comment;
    return m;
}

QStringList titles(const Node &n)
{
    QStringList out;
    for (const Node &c : n.children)
        out << c.title;
    return out;
}

QStringList ids(const Node &n)
{
    QStringList out;
    for (const Node &c : n.children)
        out << c.annotationId;
    return out;
}

QSizeF measureByTitle(const Node &node, int depth)
{
    return QSizeF(16 + 7 * std::min<qsizetype>(node.title.size(), 30), depth == 0 ? 40 : 18 + 6 * (node.title.size() % 4));
}

// A tree of `count` nodes: each new node hangs under one of the 40 most recent, so the tree is
// both wide and several levels deep.
Node generatedTree(int count)
{
    QVector<int> parent(count, -1);
    QVector<QVector<int>> children(count);
    quint32 state = 12345;
    auto next = [&state] { state = state * 1664525u + 1013904223u; return state >> 8; };
    for (int i = 1; i < count; ++i) {
        parent[i] = i <= 7 ? 0 : int(std::max(1, i - 40) + next() % std::min(i - 1, 40));
        children[parent[i]].append(i);
    }
    auto make = [&](auto &self, int i) -> Node {
        Node n;
        n.kind = i == 0 ? NodeKind::Root : NodeKind::Heading;
        n.title = QStringLiteral("Node %1 ").arg(i) + QString(int(next() % 30), QLatin1Char('x'));
        n.page = i;
        for (int c : children[i])
            n.children.append(self(self, c));
        return n;
    };
    return make(make, 0);
}

const Node *nodeAt(const Node &root, const QString &path)
{
    const Node *n = &root;
    if (path.isEmpty())
        return n;
    for (const QString &part : path.split(QLatin1Char('/'))) {
        const int i = part.toInt();
        if (i < 0 || i >= n->children.size())
            return nullptr;
        n = &n->children[i];
    }
    return n;
}

int visibleCount(const Node &n, const QString &path, const QSet<QString> &collapsed)
{
    if (!n.children.isEmpty() && collapsed.contains(path))
        return 1;
    int count = 1;
    for (int i = 0; i < n.children.size(); ++i)
        count += visibleCount(n.children[i], path.isEmpty() ? QString::number(i) : path + '/' + QString::number(i), collapsed);
    return count;
}

// Every property layout() promises, checked from the outside.
void verifyLayout(const Node &root, const Layout &l, const QSet<QString> &collapsed, const LayoutOptions &options = {})
{
    QCOMPARE(l.nodes.size(), visibleCount(root, QString(), collapsed));
    const Placed &top = l.nodes[0];
    QCOMPARE(top.path, QString());
    QCOMPARE(top.parent, -1);
    QCOMPARE(top.node, &root);
    QVERIFY(std::abs(top.rect.center().x()) < kEpsilon && std::abs(top.rect.center().y()) < kEpsilon);

    QSet<QString> paths;
    QVector<QVector<int>> kids(l.nodes.size());
    for (int i = 0; i < l.nodes.size(); ++i) {
        const Placed &p = l.nodes[i];
        QVERIFY2(nodeAt(root, p.path) == p.node, qPrintable(p.path));
        QVERIFY(!paths.contains(p.path));
        paths.insert(p.path);
        QCOMPARE(p.hasChildren, !p.node->children.isEmpty());
        QCOMPARE(p.collapsed, p.hasChildren && collapsed.contains(p.path));
        QVERIFY(l.bounds.contains(p.rect));
        if (i == 0)
            continue;

        QVERIFY(p.parent >= 0 && p.parent < i);
        kids[p.parent].append(i);
        const Placed &up = l.nodes[p.parent];
        QVERIFY(!up.collapsed);
        QCOMPARE(p.depth, up.depth + 1);
        QCOMPARE(p.branch, p.path.split('/').first().toInt());
        if (p.parent != 0)
            QCOMPARE(p.leftSide, up.leftSide);
        if (p.leftSide) {
            QVERIFY(p.rect.right() <= up.rect.left() - options.levelGap + kEpsilon);
            QVERIFY(p.rect.center().x() < up.rect.center().x());
        } else {
            QVERIFY(p.rect.left() >= up.rect.right() + options.levelGap - kEpsilon);
            QVERIFY(p.rect.center().x() > up.rect.center().x());
        }
    }

    for (int i = 0; i < l.nodes.size(); ++i) {
        QCOMPARE(kids[i].isEmpty(), !l.nodes[i].hasChildren || l.nodes[i].collapsed);
        if (kids[i].isEmpty())
            continue;
        double spanTop = INFINITY, spanBottom = -INFINITY;
        for (int c : kids[i]) {
            spanTop = std::min(spanTop, l.nodes[c].rect.top());
            spanBottom = std::max(spanBottom, l.nodes[c].rect.bottom());
        }
        const double centre = l.nodes[i].rect.center().y();
        QVERIFY2(centre >= spanTop - kEpsilon && centre <= spanBottom + kEpsilon, qPrintable(l.nodes[i].path));
    }

    for (int i = 0; i < l.nodes.size(); ++i) {
        for (int j = i + 1; j < l.nodes.size(); ++j) {
            const QRectF overlap = l.nodes[i].rect.intersected(l.nodes[j].rect);
            QVERIFY2(overlap.width() * overlap.height() <= kEpsilon,
                     qPrintable(l.nodes[i].path + QStringLiteral(" overlaps ") + l.nodes[j].path));
        }
    }

    // Each side's height is the sum of its branches' heights; they differ by at most the tallest.
    QHash<int, std::pair<double, double>> extent;
    QHash<int, bool> branchLeft;
    for (int i = 1; i < l.nodes.size(); ++i) {
        const Placed &p = l.nodes[i];
        auto it = extent.find(p.branch);
        if (it == extent.end())
            it = extent.insert(p.branch, {p.rect.top(), p.rect.bottom()});
        it->first = std::min(it->first, p.rect.top());
        it->second = std::max(it->second, p.rect.bottom());
        branchLeft[p.branch] = p.leftSide;
    }
    double left = 0.0, right = 0.0, tallest = 0.0;
    for (auto it = extent.cbegin(); it != extent.cend(); ++it) {
        const double h = it->second - it->first;
        (branchLeft[it.key()] ? left : right) += h;
        tallest = std::max(tallest, h);
    }
    QVERIFY2(std::abs(left - right) <= tallest + kEpsilon,
             qPrintable(QStringLiteral("left %1 right %2 tallest %3").arg(left).arg(right).arg(tallest)));
}

} // namespace

class MindMapTest : public QObject {
    Q_OBJECT

private slots:
    void outlineBecomesHeadingsAndNotesHangUnderTheirSection()
    {
        const QVector<OutlineNode> outline = {
            heading("Introduction", 0, 50, {heading("Background", 1, 100), heading("Scope", 3, 100)}),
            heading("Methods", 5, 0, {heading("Sampling", 5, 300)}),
            heading("Results", 9, 0),
            heading("Further reading", -1, 0),
        };
        const QVector<Marked> marked = {
            highlight("h4", 12, 40, "late result"),
            highlight("h1", 5, 200, "methods text"),
            ink("silent", 9, 100, " "),
            highlight("h2", 5, 400, "sampling text"),
            note("n1", 0, 10, "before everything"),
            highlight("h3", 4, 900, "end of scope"),
            note("n2", 5, 0, "at the Methods heading"),
            ink("drawn", 9, 100, "see figure"),
        };
        const Node root = build("Paper", outline, marked);

        QCOMPARE(root.kind, NodeKind::Root);
        QCOMPARE(root.title, QStringLiteral("Paper"));
        QCOMPARE(titles(root), (QStringList{"Introduction", "Methods", "Results", "Further reading", "before everything"}));
        const Node &intro = root.children[0];
        const Node &methods = root.children[1];
        const Node &results = root.children[2];
        QCOMPARE(titles(intro), (QStringList{"Background", "Scope"}));
        QCOMPARE(ids(intro.children[1]), QStringList{"h3"});
        QVERIFY(intro.children[0].children.isEmpty());
        QCOMPARE(titles(methods), (QStringList{"Sampling", "at the Methods heading", "methods text"}));
        QCOMPARE(ids(methods.children[0]), QStringList{"h2"});
        QCOMPARE(ids(results), (QStringList{"drawn", "h4"}));
        QVERIFY(root.children[3].children.isEmpty());

        for (const auto &[n, o] : {std::pair{&intro, &outline[0]}, std::pair{&methods, &outline[1]},
                                   std::pair{&intro.children[1], &outline[0].children[1]}}) {
            QCOMPARE(n->kind, NodeKind::Heading);
            QCOMPARE(n->title, o->title);
            QCOMPARE(n->page, o->page);
            QCOMPARE(n->top, o->top);
        }
        QCOMPARE(root.children[3].page, -1);

        const Node &h1 = methods.children[2];
        QCOMPARE(h1.kind, NodeKind::Highlight);
        QCOMPARE(h1.page, 5);
        QCOMPARE(h1.top, 200.0);
        QCOMPARE(h1.color, QColor(255, 220, 0));
        const Node &n2 = methods.children[1];
        QCOMPARE(n2.kind, NodeKind::Note);
        QCOMPARE(n2.annotationId, QStringLiteral("n2"));
        const Node &drawn = results.children[0];
        QCOMPARE(drawn.kind, NodeKind::Note);
        QCOMPARE(drawn.title, QStringLiteral("see figure"));
    }

    void longTitlesAreShortenedOnAWordBoundary()
    {
        // Character 80 falls inside "would", so a plain cut at 80 would split a word.
        const QString quote = QStringLiteral("In practice, spaced repetition schedules each review just before the memory would fade, "
                                             "which keeps recall effortful and durable over many months");
        QVERIFY(quote.size() > 100);
        const Node root = build("Doc", {}, {highlight("h", 0, 0, quote), note("n", 0, 50, QString(200, 'w')),
                                            note("s", 0, 60, "  short\n note  ")});
        const QString title = root.children[0].title;
        QVERIFY(title.endsWith(QChar(0x2026)));
        QVERIFY2(title.size() >= 60 && title.size() <= 81, qPrintable(title));
        const QString head = title.chopped(1);
        QVERIFY(quote.startsWith(head));
        QVERIFY(!quote[head.size()].isLetterOrNumber());
        QVERIFY(head[head.size() - 1].isLetterOrNumber());

        const QString word = root.children[1].title;
        QVERIFY(word.endsWith(QChar(0x2026)));
        QVERIFY(word.size() <= 81 && word.size() >= 70);

        QCOMPARE(root.children[2].title, QStringLiteral("short note"));
    }

    void emptyInputGivesALoneRoot()
    {
        const Node root = build("Empty", {}, {});
        QCOMPARE(root.kind, NodeKind::Root);
        QCOMPARE(root.title, QStringLiteral("Empty"));
        QVERIFY(root.children.isEmpty());

        const Layout l = layout(root, measureByTitle);
        QCOMPARE(l.nodes.size(), 1);
        QCOMPARE(l.nodes[0].rect.center(), QPointF(0, 0));
        QVERIFY(!l.nodes[0].hasChildren);
        QVERIFY(l.bounds.contains(l.nodes[0].rect));
        verifyLayout(root, l, {});

        const Layout unmeasured = layout(root, {});
        QCOMPARE(unmeasured.nodes.size(), 1);
        QCOMPARE(unmeasured.nodes[0].rect.size(), QSizeF(0, 0));
    }

    void layoutOfALargeTree()
    {
        const Node root = generatedTree(400);
        QElapsedTimer timer;
        timer.start();
        const Layout l = layout(root, measureByTitle);
        const double ms = timer.nsecsElapsed() / 1e6;
        qInfo("layout of 400 nodes: %.3f ms", ms);
        verifyLayout(root, l, {});
        QVERIFY(std::any_of(l.nodes.begin(), l.nodes.end(), [](const Placed &p) { return p.leftSide; }));
        QVERIFY(std::any_of(l.nodes.begin() + 1, l.nodes.end(), [](const Placed &p) { return !p.leftSide; }));

        QVector<double> runs;
        for (int i = 0; i < 20; ++i) {
            timer.start();
            const Layout again = layout(root, measureByTitle);
            runs.append(timer.nsecsElapsed() / 1e6);
            QCOMPARE(again.nodes.size(), l.nodes.size());
        }
        std::sort(runs.begin(), runs.end());
        qInfo("layout of 400 nodes over 20 runs: min %.3f median %.3f max %.3f ms", runs.first(), runs[10], runs.last());

        LayoutOptions wide;
        wide.levelGap = 120;
        wide.siblingGap = 0;
        verifyLayout(root, layout(root, measureByTitle, {}, wide), {}, wide);
    }

    void collapsedPathsHideTheirSubtrees()
    {
        const Node root = generatedTree(400);
        QSet<QString> collapsed;
        for (int i = 0; i < root.children.size(); i += 2) {
            const Node &branch = root.children[i];
            if (!branch.children.isEmpty())
                collapsed.insert(QString::number(i));
        }
        const Node &kept = root.children[1];
        for (int j = 0; j < kept.children.size(); ++j) {
            if (!kept.children[j].children.isEmpty()) {
                collapsed.insert(QStringLiteral("1/%1").arg(j));
                break;
            }
        }
        collapsed.insert(QStringLiteral("9/9/9/9")); // no such node
        QVERIFY(collapsed.size() >= 3);

        const Layout full = layout(root, measureByTitle);
        const Layout l = layout(root, measureByTitle, collapsed);
        verifyLayout(root, l, collapsed);
        QVERIFY(l.nodes.size() < full.nodes.size());
        int collapsedShown = 0;
        for (const Placed &p : l.nodes)
            collapsedShown += p.collapsed;
        QCOMPARE(collapsedShown, collapsed.size() - 1);

        const Layout rootOnly = layout(root, measureByTitle, {QString()});
        QCOMPARE(rootOnly.nodes.size(), 1);
        QVERIFY(rootOnly.nodes[0].collapsed);
    }

    void sidesBalanceWithFewBranches()
    {
        for (int branches = 1; branches <= 6; ++branches) {
            Node root;
            root.kind = NodeKind::Root;
            root.title = "Root";
            for (int i = 0; i < branches; ++i) {
                Node b;
                b.title = QStringLiteral("Branch %1").arg(i);
                for (int k = 0; k < (i * 3) % 5; ++k)
                    b.children.append(Node{NodeKind::Note, QStringLiteral("leaf %1").arg(k)});
                root.children.append(b);
            }
            verifyLayout(root, layout(root, measureByTitle), {});
        }
    }

    void markdownNestsWithPageNumbers()
    {
        const Node root = build("Book", {heading("Intro", 0, 0, {heading("Part", 2, 10)}), heading("End", 7, 0)},
                                {highlight("h", 2, 500, "key idea"), note("n", 7, 30, "my\nthought")});
        QCOMPARE(toMarkdown(root), QStringLiteral("- Book\n"
                                                  "  - Intro (p. 1)\n"
                                                  "    - Part (p. 3)\n"
                                                  "      - key idea (p. 3)\n"
                                                  "  - End (p. 8)\n"
                                                  "    - my thought (p. 8)\n"));
        QCOMPARE(toMarkdown(build("Empty", {}, {})), QStringLiteral("- Empty\n"));
    }
};

QTEST_GUILESS_MAIN(MindMapTest)
#include "tst_mindmap.moc"
