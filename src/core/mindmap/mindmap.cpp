// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindmap/mindmap.h"

#include <algorithm>
#include <cmath>

namespace lectern::mindmap {
namespace {

constexpr int kTitleLimit = 80;

QString shorten(const QString &text)
{
    const QString s = text.simplified();
    if (s.size() <= kTitleLimit)
        return s;
    int cut = s.lastIndexOf(QLatin1Char(' '), kTitleLimit);
    if (cut < kTitleLimit / 2) { // one very long word: cut inside it
        cut = kTitleLimit - 1;
        if (s[cut - 1].isHighSurrogate())
            --cut;
    }
    QString head = s.left(cut);
    while (!head.isEmpty() && (head.back().isSpace() || head.back().isPunct()))
        head.chop(1);
    return head + QChar(0x2026);
}

struct Position {
    PageIndex page = -1;
    double top = 0.0;
    friend auto operator<=>(const Position &, const Position &) = default;
};

Position positionOf(const Annotation &a)
{
    return {a.page, a.bounds().top()};
}

void collectHeadingStarts(const QVector<OutlineNode> &outline, QVector<Position> &starts)
{
    for (const OutlineNode &entry : outline) {
        starts.append({entry.page, entry.top});
        collectHeadingStarts(entry.children, starts);
    }
}

Node markedNode(const Marked &m)
{
    const Annotation &a = m.annotation;
    Node node;
    node.kind = a.isTextMarkup() ? NodeKind::Highlight : NodeKind::Note;
    const QString &primary = node.kind == NodeKind::Highlight ? m.quote : a.text;
    const QString &fallback = node.kind == NodeKind::Highlight ? a.text : m.quote;
    node.title = shorten(primary.trimmed().isEmpty() ? fallback : primary);
    node.page = a.page;
    node.top = positionOf(a).top;
    node.color = a.color;
    node.annotationId = a.id;
    return node;
}

// Headings come first among a heading's children and its notes after them, so adding or
// removing a note never changes the path of a heading (paths key the collapsed state).
QVector<Node> headingNodes(const QVector<OutlineNode> &outline, int &next, const QVector<QVector<Node>> &notes)
{
    QVector<Node> nodes;
    for (const OutlineNode &entry : outline) {
        const int index = next++;
        Node heading;
        heading.kind = NodeKind::Heading;
        heading.title = shorten(entry.title);
        heading.page = entry.page;
        heading.top = entry.top;
        heading.children = headingNodes(entry.children, next, notes);
        heading.children += notes[index];
        nodes.append(std::move(heading));
    }
    return nodes;
}

double sanitized(double v)
{
    return std::isfinite(v) && v > 0.0 ? v : 0.0;
}

} // namespace

Node build(const QString &documentTitle, const QVector<OutlineNode> &outline, const QVector<Marked> &marked)
{
    QVector<Position> starts;
    collectHeadingStarts(outline, starts);

    // Heading indexes in preorder, sorted by where they start. Equal starts keep preorder, so
    // the deepest heading at a position is the last one and wins.
    QVector<int> byStart;
    for (int i = 0; i < starts.size(); ++i) {
        if (starts[i].page >= 0)
            byStart.append(i);
    }
    std::stable_sort(byStart.begin(), byStart.end(), [&](int a, int b) { return starts[a] < starts[b]; });

    QVector<const Marked *> ordered;
    for (const Marked &m : marked) {
        const bool silentInk = m.annotation.kind == AnnotationKind::Ink && m.annotation.text.trimmed().isEmpty();
        if (!silentInk)
            ordered.append(&m);
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const Marked *a, const Marked *b) {
        return positionOf(a->annotation) < positionOf(b->annotation);
    });

    QVector<QVector<Node>> notes(starts.size());
    QVector<Node> rootNotes;
    for (const Marked *m : ordered) {
        const Position at = positionOf(m->annotation);
        const auto after = std::upper_bound(byStart.cbegin(), byStart.cend(), at,
                                            [&](const Position &p, int heading) { return p < starts[heading]; });
        if (after == byStart.cbegin())
            rootNotes.append(markedNode(*m));
        else
            notes[*(after - 1)].append(markedNode(*m));
    }

    Node root;
    root.kind = NodeKind::Root;
    root.title = shorten(documentTitle);
    int next = 0;
    root.children = headingNodes(outline, next, notes);
    root.children += rootNotes;
    return root;
}

Layout layout(const Node &root, const Measure &measure, const QSet<QString> &collapsed, const LayoutOptions &options)
{
    const double levelGap = sanitized(options.levelGap);
    const double siblingGap = sanitized(options.siblingGap);

    Layout out;
    QVector<QSizeF> sizes;
    QVector<QVector<int>> kids;

    auto collect = [&](auto &self, const Node &node, int parent, const QString &path, int depth, int branch) -> void {
        const int index = out.nodes.size();
        Placed placed;
        placed.path = path;
        placed.parent = parent;
        placed.depth = depth;
        placed.branch = branch;
        placed.hasChildren = !node.children.isEmpty();
        placed.collapsed = placed.hasChildren && collapsed.contains(path);
        placed.node = &node;
        out.nodes.append(placed);
        const QSizeF size = measure ? measure(node, depth) : QSizeF();
        sizes.append(QSizeF(sanitized(size.width()), sanitized(size.height())));
        kids.append(QVector<int>());
        if (parent >= 0)
            kids[parent].append(index);
        if (placed.collapsed)
            return;
        for (int i = 0; i < node.children.size(); ++i) {
            const QString childPath = path.isEmpty() ? QString::number(i) : path + QLatin1Char('/') + QString::number(i);
            self(self, node.children[i], index, childPath, depth + 1, depth == 0 ? i : branch);
        }
    };
    collect(collect, root, -1, QString(), 0, 0);

    // Each subtree owns a horizontal band as tall as its node or its stacked children, whichever
    // is taller. Bands of siblings never overlap, so neither do the subtrees inside them.
    const int n = out.nodes.size();
    QVector<double> band(n);
    auto stackHeight = [&](const QVector<int> &list) {
        double h = 0.0;
        for (const int c : list)
            h += band[c];
        return list.isEmpty() ? 0.0 : h + siblingGap * (list.size() - 1);
    };
    for (int i = n - 1; i >= 0; --i)
        band[i] = std::max(sizes[i].height(), stackHeight(kids[i]));

    auto place = [&](auto &self, int i, double bandTop, double anchorX, bool left) -> void {
        const QSizeF size = sizes[i];
        const double centreY = bandTop + band[i] / 2.0;
        const double x = left ? anchorX - size.width() : anchorX;
        out.nodes[i].rect = QRectF(x, centreY - size.height() / 2.0, size.width(), size.height());
        out.nodes[i].leftSide = left;
        const double childX = left ? x - levelGap : x + size.width() + levelGap;
        double y = centreY - stackHeight(kids[i]) / 2.0;
        for (const int c : kids[i]) {
            self(self, c, y, childX, left);
            y += band[c] + siblingGap;
        }
    };

    const QSizeF rootSize = sizes[0];
    out.nodes[0].rect = QRectF(-rootSize.width() / 2.0, -rootSize.height() / 2.0, rootSize.width(), rootSize.height());

    // Branches keep their order: the first ones go right, the rest left, split where the summed
    // band heights of the two sides differ least.
    const QVector<int> &branches = kids[0];
    double total = 0.0;
    for (const int b : branches)
        total += band[b];
    int split = 0;
    double right = 0.0;
    double bestDifference = total;
    for (int k = 1; k <= branches.size(); ++k) {
        right += band[branches[k - 1]];
        const double difference = std::abs(right - (total - right));
        if (difference <= bestDifference) {
            bestDifference = difference;
            split = k;
        }
    }
    const QVector<int> rightSide = branches.mid(0, split);
    const QVector<int> leftSide = branches.mid(split);
    for (const auto &[side, left] : {std::pair{&rightSide, false}, std::pair{&leftSide, true}}) {
        const double anchorX = left ? out.nodes[0].rect.left() - levelGap : out.nodes[0].rect.right() + levelGap;
        double y = -stackHeight(*side) / 2.0;
        for (const int b : *side) {
            place(place, b, y, anchorX, left);
            y += band[b] + siblingGap;
        }
    }

    double l = 0.0, t = 0.0, r = 0.0, b = 0.0;
    for (const Placed &p : out.nodes) {
        l = std::min(l, p.rect.left());
        t = std::min(t, p.rect.top());
        r = std::max(r, p.rect.right());
        b = std::max(b, p.rect.bottom());
    }
    out.bounds = QRectF(QPointF(l, t), QPointF(r, b));
    return out;
}

QString toMarkdown(const Node &root)
{
    QString out;
    auto write = [&out](auto &self, const Node &node, int depth) -> void {
        out += QString(depth * 2, QLatin1Char(' ')) + QLatin1String("- ") + node.title.simplified();
        if (node.page >= 0)
            out += QStringLiteral(" (p. %1)").arg(node.page + 1);
        out += QLatin1Char('\n');
        for (const Node &child : node.children)
            self(self, child, depth + 1);
    };
    write(write, root, 0);
    return out;
}

} // namespace lectern::mindmap
