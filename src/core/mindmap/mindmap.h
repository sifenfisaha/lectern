// SPDX-License-Identifier: GPL-3.0-or-later
// A mind map of one document, generated from its headings and the reader's notes. Pure.
#pragma once

#include "base/types.h"

#include <QSet>

#include <functional>

namespace lectern::mindmap {

enum class NodeKind { Root, Heading, Note, Highlight };

struct Node {
    NodeKind kind = NodeKind::Heading;
    QString title;
    PageIndex page = -1;
    double top = 0.0;      ///< Position on that page in points, for jumping to it.
    QColor color;          ///< The annotation's colour for Note and Highlight nodes.
    QString annotationId;
    QVector<Node> children;
};

/// A note or highlight with the text it marks.
struct Marked {
    Annotation annotation;
    QString quote; ///< The marked text. Empty for ink and for a note not placed on text.
};

/// Builds the map. The outline becomes the heading tree under a root titled `documentTitle`.
/// Each note and each highlight hangs under the last heading that starts at or before it,
/// in page order; one that comes before every heading hangs under the root. A highlight's
/// title is its quote, a note's title is its text, both shortened to about 80 characters.
/// Ink without a comment is left out.
Node build(const QString &documentTitle, const QVector<OutlineNode> &outline, const QVector<Marked> &marked);

/// A node of the laid-out map.
struct Placed {
    QString path;       ///< Child indexes from the root, like "2/0/1". The root's path is "".
    QRectF rect;
    int parent = -1;    ///< Index into Layout::nodes, -1 for the root.
    int depth = 0;
    int branch = 0;     ///< Index of the top-level branch it belongs to, for colouring.
    bool leftSide = false;
    bool hasChildren = false;
    bool collapsed = false;
    const Node *node = nullptr; ///< Points into the tree passed to layout().
};

struct Layout {
    QVector<Placed> nodes; ///< Parents come before their children.
    QRectF bounds;
};

struct LayoutOptions {
    double levelGap = 56.0;   ///< Horizontal space between a node and its children.
    double siblingGap = 10.0; ///< Vertical space between neighbouring subtrees.
};

/// Returns the size a node's label needs at a given depth.
using Measure = std::function<QSizeF(const Node &node, int depth)>;

/// Lays the tree out as a two-sided mind map: the root at the origin, its branches split left
/// and right so both sides are about equally tall, every subtree stacked without overlap, and
/// each parent vertically centred on its children. The subtree of a node whose path is in
/// `collapsed` is left out.
Layout layout(const Node &root, const Measure &measure, const QSet<QString> &collapsed = {},
              const LayoutOptions &options = {});

/// The map as a nested Markdown list, with page numbers.
QString toMarkdown(const Node &root);

} // namespace lectern::mindmap
