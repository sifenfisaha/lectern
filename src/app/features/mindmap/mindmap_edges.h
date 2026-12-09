// SPDX-License-Identifier: GPL-3.0-or-later
// The connectors of a mind map, and the line under each heading below the top level, drawn as
// one piece of geometry: a map of a few hundred headings costs one draw call.
#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

Q_MOC_INCLUDE("mindmap_model.h")

namespace lectern {

class MindMapModel;

class MindMapEdges : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::MindMapModel *model READ model WRITE setModel NOTIFY modelChanged)
    /// The scale the map is shown at. Lines stay at least a pixel wide on screen.
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    /// The colours of the top-level branches, used in turn.
    Q_PROPERTY(QVariantList colors READ colors WRITE setColors NOTIFY colorsChanged)

public:
    explicit MindMapEdges(QQuickItem *parent = nullptr);

    MindMapModel *model() const { return m_model; }
    void setModel(MindMapModel *model);
    double zoom() const { return m_zoom; }
    void setZoom(double zoom);
    QVariantList colors() const { return m_colorList; }
    void setColors(const QVariantList &colors);

signals:
    void modelChanged();
    void zoomChanged();
    void colorsChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    QPointer<MindMapModel> m_model;
    double m_zoom = 1.0;
    QVariantList m_colorList;
    QVector<QColor> m_colors;
};

} // namespace lectern
