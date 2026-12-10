// SPDX-License-Identifier: GPL-3.0-or-later
// Turns the page view's state into scene graph nodes. Runs on the render thread while the UI
// thread waits, so it may read the view freely.
//
// Each page in view is a transform node whose children are drawn in page points:
//   tiles        paper, page images, protected pictures, the page's outline
//   annotations  highlights (blended), then underlines, ink and note icons
//   marks        selection, search hits and the other tinted text ranges (blended)
#include "core/pdf_view.h"

#include "core/text_index.h"

#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGTransformNode>
#include <QSGVertexColorMaterial>

#include <cmath>
#include <numbers>

namespace lectern {

namespace {

using Vertex = QSGGeometry::ColoredPoint2D;

constexpr qint64 kUploadPixelsPerFrame = 9'000'000;

struct Rgba {
    uchar r = 0, g = 0, b = 0, a = 0;
};

Rgba premultiplied(const QColor &color, double opacity = 1.0)
{
    const double alpha = color.alphaF() * opacity;
    return {uchar(std::lround(color.redF() * alpha * 255.0)), uchar(std::lround(color.greenF() * alpha * 255.0)),
            uchar(std::lround(color.blueF() * alpha * 255.0)), uchar(std::lround(alpha * 255.0))};
}

// The colour a tinted range sends to the blend materials. On light paper the tint multiplies,
// like a highlighter. On dark paper it lifts the paper towards the tint and leaves the light
// text alone, at a strength that keeps the text readable.
Rgba tint(const QColor &color, bool dark)
{
    return premultiplied(color, dark ? 0.42 : 1.0);
}

void appendTriangle(QVector<Vertex> &out, const QPointF &a, const QPointF &b, const QPointF &c, Rgba color)
{
    for (const QPointF &p : {a, b, c}) {
        Vertex vertex;
        vertex.set(float(p.x()), float(p.y()), color.r, color.g, color.b, color.a);
        out.append(vertex);
    }
}

void appendQuad(QVector<Vertex> &out, const QRectF &rect, Rgba color)
{
    appendTriangle(out, rect.topLeft(), rect.topRight(), rect.bottomLeft(), color);
    appendTriangle(out, rect.topRight(), rect.bottomRight(), rect.bottomLeft(), color);
}

QPointF unit(const QPointF &v)
{
    const double length = std::hypot(v.x(), v.y());
    return length > 0.0 ? v / length : QPointF();
}

// A fan covering the arc from `from` to `to` radians around `centre`.
void appendArc(QVector<Vertex> &out, const QPointF &centre, double radius, double from, double to, int segments, Rgba color)
{
    QPointF previous = centre + QPointF(std::cos(from), std::sin(from)) * radius;
    for (int i = 1; i <= segments; ++i) {
        const double angle = from + (to - from) * i / segments;
        const QPointF next = centre + QPointF(std::cos(angle), std::sin(angle)) * radius;
        appendTriangle(out, centre, previous, next, color);
        previous = next;
    }
}

// A polyline as a ribbon of the given width with round ends. Corners are mitred, and the mitre
// is capped so a sharp turn cannot shoot a spike.
void appendStroke(QVector<Vertex> &out, const QVector<QPointF> &raw, double width, Rgba color)
{
    const double half = std::max(width, 0.1) / 2.0;
    QVector<QPointF> points;
    points.reserve(raw.size());
    for (const QPointF &p : raw) {
        if (points.isEmpty() || std::hypot(p.x() - points.last().x(), p.y() - points.last().y()) > 1e-3)
            points.append(p);
    }
    if (points.isEmpty())
        return;
    const double pi = std::numbers::pi;
    if (points.size() == 1) {
        appendArc(out, points.first(), half, 0.0, 2.0 * pi, 16, color);
        return;
    }

    const qsizetype count = points.size();
    QVector<QPointF> left(count), right(count);
    for (qsizetype i = 0; i < count; ++i) {
        const QPointF in = unit(points[std::max<qsizetype>(i, 1)] - points[std::max<qsizetype>(i, 1) - 1]);
        const QPointF out_ = i + 1 < count ? unit(points[i + 1] - points[i]) : in;
        QPointF tangent = unit(in + out_);
        if (tangent.isNull())
            tangent = out_; // The line doubles back on itself.
        const QPointF normal(-tangent.y(), tangent.x());
        const double cosine = QPointF::dotProduct(normal, QPointF(-out_.y(), out_.x()));
        const double reach = half / std::max(cosine, 0.4);
        left[i] = points[i] + normal * reach;
        right[i] = points[i] - normal * reach;
    }
    for (qsizetype i = 0; i + 1 < count; ++i) {
        appendTriangle(out, left[i], right[i], left[i + 1], color);
        appendTriangle(out, right[i], right[i + 1], left[i + 1], color);
    }
    const QPointF start = unit(points[1] - points[0]);
    const QPointF end = unit(points[count - 1] - points[count - 2]);
    const double startAngle = std::atan2(start.y(), start.x());
    const double endAngle = std::atan2(end.y(), end.x());
    appendArc(out, points.first(), half, startAngle + pi / 2.0, startAngle + 3.0 * pi / 2.0, 8, color);
    appendArc(out, points.last(), half, endAngle - pi / 2.0, endAngle + pi / 2.0, 8, color);
}

void appendRoundedRect(QVector<Vertex> &out, const QRectF &rect, double radius, Rgba color)
{
    const double pi = std::numbers::pi;
    radius = std::min({radius, rect.width() / 2.0, rect.height() / 2.0});
    appendQuad(out, rect.adjusted(radius, 0, -radius, 0), color);
    appendQuad(out, QRectF(rect.left(), rect.top() + radius, radius, rect.height() - 2 * radius), color);
    appendQuad(out, QRectF(rect.right() - radius, rect.top() + radius, radius, rect.height() - 2 * radius), color);
    appendArc(out, rect.topLeft() + QPointF(radius, radius), radius, pi, 1.5 * pi, 5, color);
    appendArc(out, rect.topRight() + QPointF(-radius, radius), radius, 1.5 * pi, 2.0 * pi, 5, color);
    appendArc(out, rect.bottomRight() + QPointF(-radius, -radius), radius, 0.0, 0.5 * pi, 5, color);
    appendArc(out, rect.bottomLeft() + QPointF(radius, -radius), radius, 0.5 * pi, pi, 5, color);
}

// A speech bubble inside the note's icon box: a dark rim, the note's colour, two text lines.
void appendNoteIcon(QVector<Vertex> &out, const QPointF &origin, const QColor &color)
{
    const QColor rim = color.darker(190);
    const Rgba fill = premultiplied(color);
    const Rgba edge = premultiplied(rim);
    auto at = [&origin](double x, double y) { return origin + QPointF(x, y); };

    appendRoundedRect(out, QRectF(at(1.5, 2.0), QSizeF(17.0, 13.5)), 3.6, edge);
    appendTriangle(out, at(4.6, 14.5), at(4.6, 19.2), at(10.4, 14.5), edge);
    appendRoundedRect(out, QRectF(at(2.5, 3.0), QSizeF(15.0, 11.5)), 2.8, fill);
    appendTriangle(out, at(5.6, 14.0), at(5.6, 17.2), at(9.2, 14.0), fill);
    appendRoundedRect(out, QRectF(at(5.2, 6.2), QSizeF(9.6, 1.5)), 0.75, edge);
    appendRoundedRect(out, QRectF(at(5.2, 9.6), QSizeF(6.4, 1.5)), 0.75, edge);
}

QSGGeometryNode *colouredNode(const QVector<Vertex> &vertices, QSGMaterial *material)
{
    auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), int(vertices.size()));
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    std::memcpy(geometry->vertexData(), vertices.constData(), size_t(vertices.size()) * sizeof(Vertex));
    auto *node = new QSGGeometryNode;
    node->setGeometry(geometry);
    node->setMaterial(material);
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial | QSGNode::OwnedByParent);
    return node;
}

QSGGeometryNode *flatNode(const QRectF &rect, const QColor &color)
{
    auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 4);
    geometry->setDrawingMode(QSGGeometry::DrawTriangleStrip);
    QSGGeometry::updateRectGeometry(geometry, rect);
    auto *material = new QSGFlatColorMaterial;
    material->setColor(color);
    auto *node = new QSGGeometryNode;
    node->setGeometry(geometry);
    node->setMaterial(material);
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial | QSGNode::OwnedByParent);
    return node;
}

QSGGeometryNode *tileNode(QSGTexture *texture, const QRectF &rect, const QRectF &source, const PageColors &colors,
                          bool recolor, float gain)
{
    auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4);
    geometry->setDrawingMode(QSGGeometry::DrawTriangleStrip);
    QSGGeometry::updateTexturedRectGeometry(geometry, rect, source);
    auto *material = new TileMaterial;
    material->texture = texture;
    material->colors = colors;
    material->recolor = recolor;
    material->gain = gain;
    auto *node = new QSGGeometryNode;
    node->setGeometry(geometry);
    node->setMaterial(material);
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial | QSGNode::OwnedByParent);
    return node;
}

void clearChildren(QSGNode *group)
{
    while (QSGNode *child = group->firstChild()) {
        group->removeChildNode(child);
        delete child;
    }
}

class PageNode : public QSGTransformNode {
public:
    PageNode()
    {
        for (QSGNode *group : {tiles, annotations, marks}) {
            group->setFlag(QSGNode::OwnedByParent);
            appendChildNode(group);
        }
    }
    QSGNode *tiles = new QSGNode;
    QSGNode *annotations = new QSGNode;
    QSGNode *marks = new QSGNode;
};

class RootNode : public QSGNode {
public:
    ~RootNode() override { qDeleteAll(textures); }
    QHash<TileKey, QSGTexture *> textures;
    QHash<PageIndex, PageNode *> pages;
};

} // namespace

struct PdfViewNodes {
    static void rebuildTiles(PdfView &view, RootNode &root, PageNode &node, const PdfView::VisiblePage &visible)
    {
        clearChildren(node.tiles);
        const PageIndex page = visible.page;
        const QRectF paper(QPointF(0, 0), view.m_layout.pageSizePoints(page));
        const PageColors &colors = view.m_colors;
        node.tiles->appendChildNode(flatNode(paper, colors.apply(Qt::white)));

        // Sharp tiles when they are here. Until then, whatever else the page has, coarse first.
        struct Drawn {
            QSGTexture *texture;
            QRectF rect;
        };
        QVector<Drawn> drawn;
        bool complete = !visible.tiles.isEmpty();
        for (const TileKey &key : visible.tiles)
            complete = complete && root.textures.contains(key);
        if (!complete) {
            QVector<TileKey> others;
            for (const TileKey &key : view.m_tilesByPage.value(page)) {
                if (!visible.tiles.contains(key) && root.textures.contains(key))
                    others.append(key);
            }
            std::sort(others.begin(), others.end(), [](const TileKey &a, const TileKey &b) { return a.scale < b.scale; });
            for (const TileKey &key : std::as_const(others))
                drawn.append({root.textures.value(key), view.tileRect(key)});
        }
        for (const TileKey &key : visible.tiles) {
            if (QSGTexture *texture = root.textures.value(key))
                drawn.append({texture, view.tileRect(key)});
        }
        for (const Drawn &tile : std::as_const(drawn))
            node.tiles->appendChildNode(tileNode(tile.texture, tile.rect, QRectF(0, 0, 1, 1), colors, true, 1.0f));

        // Photographs are drawn again from the same textures, without the recolouring.
        if (colors.amount > 0.001f) {
            const float gain = 1.0f + (colors.pictureDim - 1.0f) * colors.amount;
            for (const QRectF &normalized : view.m_extras.value(page).pictures) {
                const QRectF picture(normalized.x() * paper.width(), normalized.y() * paper.height(),
                                     normalized.width() * paper.width(), normalized.height() * paper.height());
                for (const Drawn &tile : std::as_const(drawn)) {
                    const QRectF part = picture.intersected(tile.rect);
                    if (part.isEmpty())
                        continue;
                    const QRectF source((part.x() - tile.rect.x()) / tile.rect.width(),
                                        (part.y() - tile.rect.y()) / tile.rect.height(),
                                        part.width() / tile.rect.width(), part.height() / tile.rect.height());
                    node.tiles->appendChildNode(tileNode(tile.texture, part, source, colors, false, gain));
                }
            }
        }

        // A hairline around the sheet, one device pixel wide at any zoom.
        const double hair = 1.0 / (view.m_scale * view.devicePixelRatio());
        const Rgba line = premultiplied(colors.isDark() ? QColor(255, 255, 255, 26) : QColor(0, 0, 0, 34));
        QVector<Vertex> outline;
        appendQuad(outline, QRectF(paper.left() - hair, paper.top() - hair, paper.width() + 2 * hair, hair), line);
        appendQuad(outline, QRectF(paper.left() - hair, paper.bottom(), paper.width() + 2 * hair, hair), line);
        appendQuad(outline, QRectF(paper.left() - hair, paper.top(), hair, paper.height()), line);
        appendQuad(outline, QRectF(paper.right(), paper.top(), hair, paper.height()), line);
        node.tiles->appendChildNode(colouredNode(outline, new QSGVertexColorMaterial));
    }

    static void rebuildAnnotations(PdfView &view, PageNode &node, PageIndex page)
    {
        clearChildren(node.annotations);
        if (!view.m_session)
            return;
        const PageColors &colors = view.m_colors;
        const bool dark = colors.isDark();
        QVector<Vertex> blended;
        QVector<Vertex> solid;

        for (const Annotation &annotation : view.m_session->annotations()) {
            if (annotation.page != page)
                continue;
            const Rgba ink = premultiplied(colors.apply(annotation.color));
            switch (annotation.kind) {
            case AnnotationKind::Highlight:
                for (const QRectF &rect : annotation.rects)
                    appendQuad(blended, rect, tint(annotation.color, dark));
                break;
            case AnnotationKind::Underline:
            case AnnotationKind::Strikeout:
                for (const QRectF &rect : annotation.rects) {
                    const double weight = std::clamp(rect.height() * 0.07, 0.6, 1.8);
                    const double y = annotation.kind == AnnotationKind::Underline ? rect.bottom() - weight * 1.6
                                                                                  : rect.center().y() + rect.height() * 0.04;
                    appendQuad(solid, QRectF(rect.left(), y, rect.width(), weight), ink);
                }
                break;
            case AnnotationKind::Squiggly:
                for (const QRectF &rect : annotation.rects) {
                    const double weight = std::clamp(rect.height() * 0.06, 0.5, 1.4);
                    const double wave = std::clamp(rect.height() * 0.12, 1.0, 2.4);
                    const double base = rect.bottom() - wave * 0.9;
                    QVector<QPointF> points;
                    int i = 0;
                    for (double x = rect.left(); x < rect.right() + wave; x += wave, ++i)
                        points.append(QPointF(std::min(x, rect.right()), base + (i % 2 ? wave * 0.5 : -wave * 0.5)));
                    appendStroke(solid, points, weight, ink);
                }
                break;
            case AnnotationKind::Ink:
                for (const auto &stroke : annotation.strokes)
                    appendStroke(solid, stroke, annotation.strokeWidth, ink);
                break;
            case AnnotationKind::Note:
                appendNoteIcon(solid, annotation.position, colors.apply(annotation.color));
                break;
            }
        }
        if (view.m_livePage == page && !view.m_liveStroke.isEmpty())
            appendStroke(solid, view.m_liveStroke, view.m_inkWidth, premultiplied(colors.apply(view.m_toolColor)));

        if (!blended.isEmpty())
            node.annotations->appendChildNode(
                colouredNode(blended, new BlendMaterial(dark ? BlendMaterial::Screen : BlendMaterial::Multiply)));
        if (!solid.isEmpty())
            node.annotations->appendChildNode(colouredNode(solid, new QSGVertexColorMaterial));
    }

    static void rebuildMarks(PdfView &view, PageNode &node, PageIndex page)
    {
        clearChildren(node.marks);
        const bool dark = view.m_colors.isDark();
        QVector<Vertex> blended;
        for (const PdfView::MarkLayer &layer : std::as_const(view.m_marks)) {
            const auto ranges = layer.ranges.constFind(page);
            if (ranges == layer.ranges.cend())
                continue;
            const Rgba color = tint(layer.color, dark);
            for (const TextRange &range : *ranges) {
                for (const QRectF &rect : view.rectsOf(range))
                    appendQuad(blended, rect, color);
            }
        }
        QColor selection = view.m_selectionColor;
        selection.setAlphaF(dark ? 1.0f : 0.38f);
        for (const TextRange &range : std::as_const(view.m_selection)) {
            if (range.page != page)
                continue;
            for (const QRectF &rect : view.rectsOf(range))
                appendQuad(blended, rect, tint(selection, dark));
        }
        if (!blended.isEmpty())
            node.marks->appendChildNode(
                colouredNode(blended, new BlendMaterial(dark ? BlendMaterial::Screen : BlendMaterial::Multiply)));
    }

    static QSGNode *update(PdfView &view, QSGNode *old)
    {
        auto *root = static_cast<RootNode *>(old);
        if (!root) {
            root = new RootNode;
            // A new scene graph has none of the textures the view thinks it uploaded.
            if (!view.m_tiles.isEmpty()) {
                view.m_tiles.clear();
                view.m_tilesByPage.clear();
                view.m_tileBytes = 0;
                QMetaObject::invokeMethod(&view, [&view] { view.scheduleTiles(); }, Qt::QueuedConnection);
            }
            view.m_releases.clear();
            view.m_dirtyEverywhere = PdfView::DirtyAll;
        }

        for (const TileKey &key : std::as_const(view.m_releases))
            delete root->textures.take(key);
        view.m_releases.clear();

        // Uploads are spread over frames, previews first: they are small and fill blank pages.
        qint64 budget = kUploadPixelsPerFrame;
        for (const bool previews : {true, false}) {
            for (auto upload = view.m_uploads.begin(); upload != view.m_uploads.end() && budget > 0;) {
                const TileKey key = upload.key();
                if (key.preview != previews) {
                    ++upload;
                    continue;
                }
                const QImage &image = upload.value();
                QSGTexture *texture = view.window()->createTextureFromImage(image, QQuickWindow::TextureIsOpaque);
                texture->setFiltering(QSGTexture::Linear);
                texture->setHorizontalWrapMode(QSGTexture::ClampToEdge);
                texture->setVerticalWrapMode(QSGTexture::ClampToEdge);
                delete root->textures.take(key);
                root->textures.insert(key, texture);

                const qint64 bytes = qint64(image.width()) * image.height() * 4;
                if (auto known = view.m_tiles.find(key); known != view.m_tiles.end()) {
                    view.m_tileBytes -= known->bytes;
                } else {
                    view.m_tilesByPage[key.page].append(key);
                }
                view.m_tiles.insert(key, {bytes, view.m_frame});
                view.m_tileBytes += bytes;
                view.m_dirty[key.page] |= PdfView::DirtyTiles;
                budget -= qint64(image.width()) * image.height();
                upload = view.m_uploads.erase(upload);
            }
        }
        if (!view.m_uploads.isEmpty())
            QMetaObject::invokeMethod(&view, [&view] { view.update(); }, Qt::QueuedConnection);

        const double dpr = view.devicePixelRatio();
        const QRectF inView = view.viewport();
        enum Quality { Sharp, Coarse, Blank };
        int worst = -1; // Of the pages the reader can see in this frame.
        QSet<PageIndex> shown;
        for (const PdfView::VisiblePage &visible : std::as_const(view.m_visible)) {
            shown.insert(visible.page);
            if (visible.rect.intersects(inView)) {
                // Sharp tiles count where they reach into the window, not in the margin around it.
                bool sharp = !visible.tiles.isEmpty();
                for (const TileKey &key : visible.tiles) {
                    const QRectF tile = view.tileRect(key);
                    const QRectF placed(visible.rect.topLeft() + tile.topLeft() * view.m_scale, tile.size() * view.m_scale);
                    sharp = sharp && (!placed.intersects(inView) || root->textures.contains(key));
                }
                bool any = sharp;
                for (const TileKey &key : view.m_tilesByPage.value(visible.page))
                    any = any || root->textures.contains(key);
                worst = std::max(worst, sharp ? int(Sharp) : any ? int(Coarse) : int(Blank));
            }
            int dirty = view.m_dirtyEverywhere | view.m_dirty.value(visible.page);
            PageNode *&node = root->pages[visible.page];
            if (!node) {
                node = new PageNode;
                root->appendChildNode(node);
                dirty = PdfView::DirtyAll;
            }
            if (dirty & PdfView::DirtyTiles)
                rebuildTiles(view, *root, *node, visible);
            if (dirty & PdfView::DirtyAnnotations)
                rebuildAnnotations(view, *node, visible.page);
            if (dirty & PdfView::DirtyMarks)
                rebuildMarks(view, *node, visible.page);

            // The page's corner lands on a whole device pixel, so sharp tiles stay sharp.
            const QPointF origin = visible.rect.topLeft() - view.m_scroll;
            QMatrix4x4 matrix;
            matrix.translate(float(std::round(origin.x() * dpr) / dpr), float(std::round(origin.y() * dpr) / dpr));
            matrix.scale(float(view.m_scale));
            node->setMatrix(matrix);
        }
        for (auto page = root->pages.begin(); page != root->pages.end();) {
            if (shown.contains(page.key())) {
                ++page;
            } else {
                root->removeChildNode(page.value());
                delete page.value();
                page = root->pages.erase(page);
            }
        }
        view.m_dirty.clear();
        view.m_dirtyEverywhere = 0;
        if (worst == Sharp)
            ++view.m_paintStats.sharp;
        else if (worst == Coarse)
            ++view.m_paintStats.coarse;
        else if (worst == Blank)
            ++view.m_paintStats.blank;
        return root;
    }
};

QSGNode *PdfView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    return PdfViewNodes::update(*this, old);
}

} // namespace lectern
