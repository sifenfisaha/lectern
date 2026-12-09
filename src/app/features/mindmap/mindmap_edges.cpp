// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindmap_edges.h"

#include "mindmap_model.h"

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lectern {

namespace {

using Vertex = QSGGeometry::ColoredPoint2D;
using Row = MindMapModel::Row;

// Line widths in map units. Lines from the root taper as they leave it.
constexpr double kRootStart = 4.5;
constexpr double kRootEnd = 2.5;
constexpr double kBranchWidth = 2.0;
constexpr double kTopicWidth = 1.5;
constexpr double kMarkWidth = 1.25;

/// A heading below the top level is drawn as text on a line, and its connectors meet that line.
bool onLine(const Row &row)
{
    return row.kind == mindmap::NodeKind::Heading && row.depth >= 2;
}

double lineY(const Row &row, const QRectF &rect)
{
    return onLine(row) ? rect.bottom() - 1.0 : rect.center().y();
}

struct Painter {
    QVector<Vertex> &out;
    double zoom;

    /// A horizontal S-curve from `a` to `b` as a strip of triangles, `w0` wide at `a` and `w1` at `b`.
    void curve(QPointF a, QPointF b, double w0, double w1, const QColor &color, double alpha)
    {
        const double minimum = 1.0 / zoom;
        w0 = std::max(w0, minimum);
        w1 = std::max(w1, minimum);
        const double half = (b.x() - a.x()) / 2.0;
        const QPointF c1(a.x() + half, a.y());
        const QPointF c2(b.x() - half, b.y());
        const bool straight = std::abs(a.y() - b.y()) < 0.01;
        const int segments = straight ? 1 : std::clamp(int(std::hypot(b.x() - a.x(), b.y() - a.y()) * zoom / 6.0), 6, 40);
        const uchar red = uchar(std::lround(color.red() * alpha));
        const uchar green = uchar(std::lround(color.green() * alpha));
        const uchar blue = uchar(std::lround(color.blue() * alpha));
        const uchar opacity = uchar(std::lround(255 * alpha));
        auto vertex = [&](const QPointF &p) {
            Vertex v;
            v.set(float(p.x()), float(p.y()), red, green, blue, opacity);
            out.append(v);
        };
        QPointF previousLeft;
        QPointF previousRight;
        for (int i = 0; i <= segments; ++i) {
            const double t = double(i) / segments;
            const double u = 1.0 - t;
            const QPointF p = u * u * u * a + 3 * u * u * t * c1 + 3 * u * t * t * c2 + t * t * t * b;
            QPointF d = 3 * u * u * (c1 - a) + 6 * u * t * (c2 - c1) + 3 * t * t * (b - c2);
            double length = std::hypot(d.x(), d.y());
            if (length < 1e-9) {
                d = b - a;
                length = std::max(1e-9, std::hypot(d.x(), d.y()));
            }
            const QPointF normal(-d.y() / length, d.x() / length);
            const double w = (w0 + (w1 - w0) * t) / 2.0;
            const QPointF left = p + normal * w;
            const QPointF right = p - normal * w;
            if (i > 0) {
                vertex(previousLeft);
                vertex(previousRight);
                vertex(left);
                vertex(previousRight);
                vertex(right);
                vertex(left);
            }
            previousLeft = left;
            previousRight = right;
        }
    }
};

} // namespace

MindMapEdges::MindMapEdges(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

void MindMapEdges::setModel(MindMapModel *model)
{
    if (m_model == model)
        return;
    if (m_model)
        m_model->disconnect(this);
    m_model = model;
    if (model) {
        connect(model, &MindMapModel::progressChanged, this, &QQuickItem::update);
        connect(model, &MindMapModel::arranged, this, &QQuickItem::update);
        connect(model, &QAbstractItemModel::dataChanged, this, &QQuickItem::update);
        connect(model, &QAbstractItemModel::rowsInserted, this, &QQuickItem::update);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &QQuickItem::update);
        connect(model, &QAbstractItemModel::modelReset, this, &QQuickItem::update);
    }
    emit modelChanged();
    update();
}

void MindMapEdges::setZoom(double zoom)
{
    if (qFuzzyCompare(m_zoom, zoom) || zoom <= 0.0)
        return;
    m_zoom = zoom;
    emit zoomChanged();
    update();
}

void MindMapEdges::setColors(const QVariantList &colors)
{
    m_colorList = colors;
    m_colors.clear();
    for (const QVariant &c : colors)
        m_colors.append(c.typeId() == QMetaType::QString ? QColor::fromString(c.toString()) : c.value<QColor>());
    emit colorsChanged();
    update();
}

QSGNode *MindMapEdges::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGGeometryNode *>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    }

    QVector<Vertex> vertices;
    if (m_model && !m_colors.isEmpty()) {
        const QVector<Row> &rows = m_model->rows();
        vertices.reserve(int(rows.size()) * 120);
        Painter painter{vertices, m_zoom};
        for (const Row &row : rows) {
            const double alpha = std::clamp(m_model->currentOpacity(row), 0.0, 1.0);
            if (alpha <= 0.0)
                continue;
            const QColor &color = m_colors[row.branch % m_colors.size()];
            const QRectF rect = m_model->currentRect(row);
            const double width = row.depth == 2 ? kBranchWidth : kTopicWidth;
            if (onLine(row))
                painter.curve({rect.left(), lineY(row, rect)}, {rect.right(), lineY(row, rect)}, width, width, color, alpha);
            if (row.parentRow < 0)
                continue;
            const Row &parent = rows[row.parentRow];
            const QRectF from = m_model->currentRect(parent);
            const bool left = row.leftSide;
            const QPointF a(left ? from.left() : from.right(), lineY(parent, from));
            const QPointF b(left ? rect.right() : rect.left(), lineY(row, rect));
            if (row.kind == mindmap::NodeKind::Note || row.kind == mindmap::NodeKind::Highlight)
                painter.curve(a, b, kMarkWidth, kMarkWidth, color, alpha);
            else if (parent.depth == 0)
                painter.curve(a, b, kRootStart, kRootEnd, color, alpha);
            else
                painter.curve(a, b, width, width, color, alpha);
        }
    }

    QSGGeometry *geometry = node->geometry();
    geometry->allocate(int(vertices.size()));
    if (!vertices.isEmpty())
        std::memcpy(geometry->vertexDataAsColoredPoint2D(), vertices.constData(), vertices.size() * sizeof(Vertex));
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}

} // namespace lectern
