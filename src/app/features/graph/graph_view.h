// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the library graph on the scene graph and lets the reader move around it: pan, zoom,
// drag a node, hover to see its neighbours, click to select, double-click to open.
#pragma once

#include "graph_controller.h"

#include <QAbstractAnimation>
#include <QColor>
#include <QElapsedTimer>
#include <QPointer>
#include <QQuickItem>
#include <QTextLayout>

#include <memory>
#include <optional>
#include <vector>

namespace lectern {

class GraphView;

/// Calls the view once per frame while it runs. Driven by the window's animation driver, so
/// it keeps time with the display and costs nothing once stopped.
class GraphTicker : public QAbstractAnimation {
public:
    explicit GraphTicker(GraphView *view) : m_view(view) {}
    int duration() const override { return -1; }

protected:
    void updateCurrentTime(int) override;

private:
    GraphView *m_view;
};

class GraphView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::GraphController *controller READ controller WRITE setController NOTIFY controllerChanged)
    /// False while the page is behind another tab: nothing animates then.
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    /// Nodes whose title or author contains this are highlighted.
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY queryChanged)
    Q_PROPERTY(bool showLinks MEMBER m_showLinks NOTIFY filterChanged)
    Q_PROPERTY(bool showMentions MEMBER m_showMentions NOTIFY filterChanged)
    Q_PROPERTY(bool showSimilar MEMBER m_showSimilar NOTIFY filterChanged)
    /// The selected node, or -1.
    Q_PROPERTY(int selectedNode READ selectedNode WRITE setSelectedNode NOTIFY selectedNodeChanged)
    Q_PROPERTY(int hoveredNode READ hoveredNode NOTIFY hoveredNodeChanged)
    Q_PROPERTY(int nodeCount READ nodeCount NOTIFY graphChanged)
    /// True while the layout is still moving.
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY cameraChanged)
    /// Width at the right covered by a panel. Fitting and revealing keep nodes clear of it.
    Q_PROPERTY(double rightInset READ rightInset WRITE setRightInset NOTIFY rightInsetChanged)

    // The theme. Set from Theme so the view follows it.
    Q_PROPERTY(QVariantList clusterColors MEMBER m_clusterColors NOTIFY themeChanged)
    Q_PROPERTY(QColor neutralColor MEMBER m_neutralColor NOTIFY themeChanged)
    Q_PROPERTY(QColor edgeColor MEMBER m_edgeColor NOTIFY themeChanged)
    Q_PROPERTY(QColor accentColor MEMBER m_accentColor NOTIFY themeChanged)
    Q_PROPERTY(QColor textColor MEMBER m_textColor NOTIFY themeChanged)
    Q_PROPERTY(QColor mutedTextColor MEMBER m_mutedTextColor NOTIFY themeChanged)
    Q_PROPERTY(QColor backgroundColor MEMBER m_backgroundColor NOTIFY themeChanged)
    Q_PROPERTY(int labelPixelSize MEMBER m_labelPixelSize NOTIFY themeChanged)
    /// Length of a fade, in milliseconds. Camera moves take half again as long.
    Q_PROPERTY(int motion MEMBER m_motion NOTIFY themeChanged)

public:
    explicit GraphView(QQuickItem *parent = nullptr);
    ~GraphView() override;

    GraphController *controller() const { return m_controller; }
    void setController(GraphController *controller);
    bool isActive() const { return m_active; }
    void setActive(bool active);
    QString query() const { return m_query; }
    void setQuery(const QString &query);
    int matchCount() const { return m_matchCount; }
    int selectedNode() const { return m_selected; }
    void setSelectedNode(int node);
    int hoveredNode() const { return m_hovered; }
    int nodeCount() const { return m_data ? int(m_data->documents.size()) : 0; }
    bool isRunning() const { return m_running; }
    double zoom() const { return m_zoom; }
    double rightInset() const { return m_rightInset; }
    void setRightInset(double inset);

    /// Frames the whole graph.
    Q_INVOKABLE void fit(bool animated = true);
    /// Zooms about the middle of the visible area.
    Q_INVOKABLE void zoomBy(double factor);
    /// Moves the camera so a node sits in the middle of the visible area.
    Q_INVOKABLE void reveal(int node);
    /// Where a node is drawn, in item coordinates.
    Q_INVOKABLE QPointF nodePoint(int node) const;
    /// The node with this title, or -1.
    Q_INVOKABLE int nodeIndex(const QString &title) const;
    /// The node under a point in item coordinates, or -1.
    Q_INVOKABLE int nodeAt(double x, double y) const;
    Q_INVOKABLE bool isMatch(int node) const;
    Q_INVOKABLE QColor nodeColor(int node) const;
    /// Frame timing since resetFrameStats(), in milliseconds: frames, the mean, 95th percentile
    /// and worst wall-clock interval between frames, and the CPU time the view's own code took
    /// per frame on the GUI thread (layout) and the render thread (geometry).
    Q_INVOKABLE QVariantMap frameStats() const;
    Q_INVOKABLE void resetFrameStats();

    /// One frame of motion. Called by the ticker.
    void advance();

signals:
    void controllerChanged();
    void activeChanged();
    void queryChanged();
    void filterChanged();
    void selectedNodeChanged();
    void hoveredNodeChanged();
    void graphChanged();
    void runningChanged();
    void cameraChanged();
    void rightInsetChanged();
    void themeChanged();
    /// A node was double-clicked, or Enter was pressed on the selected node.
    void nodeActivated(int node);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;

private:
    /// What each node looks like this frame. Values ease towards their targets.
    struct NodeLook {
        double emphasis = 1.0; ///< 1 in focus, lower when dimmed.
        double label = 0.0;    ///< Label opacity.
        double appear = 0.0;   ///< 0 to 1 as a new node grows in.
        double lift = 0.0;     ///< 1 while hovered or dragged.
        double ring = 0.0;     ///< Selection ring.
        double match = 0.0;    ///< Search highlight ring.
    };
    /// Where each node is drawn this frame, in item coordinates. Written by advance().
    struct NodeFrame {
        QPointF at;
        double radius = 0.0;
        QColor fill;
        QPointF labelAt;
        QSizeF labelSize;
        double labelOpacity = 0.0;
        bool strongLabel = false;
    };
    struct Camera {
        QPointF centre; ///< The world point in the middle of the visible area.
        double zoom = 1.0;
    };
    enum class Gesture { None, Pressed, Pan, Node };

    void adopt(const GraphDataPtr &data);
    void rebuildLabels();
    void updateMatches();
    void kick();
    void stepLayout(double dt);
    void settle();
    void moveCamera(double dt);
    void easeLooks(double dt);
    void placeLabels(double dt);
    void computeFrame();
    void setHovered(int node);
    void setRunning(bool running);
    void updateCursor(QPointF at);
    void ensureVisible(int node);
    void animateCamera(const Camera &to);
    Camera fitCamera() const;
    Camera currentCamera() const;
    void applyCamera(const Camera &camera);
    QPointF viewCentre() const;
    QPointF toWorld(QPointF point) const { return (point - m_pan) / m_zoom; }
    QPointF toScreen(QPointF world) const { return world * m_zoom + m_pan; }
    double baseRadius(int node) const;
    bool edgeShown(int edge) const;
    int focusNode() const;

    QPointer<GraphController> m_controller;
    GraphDataPtr m_data;
    std::optional<graph::ForceLayout> m_layout;
    QVector<NodeLook> m_looks;
    QVector<NodeFrame> m_frame;
    QVector<int> m_drawOrder;
    std::vector<std::unique_ptr<QTextLayout>> m_labels;
    QVector<QSizeF> m_labelSizes;
    quint64 m_labelGeneration = 1; ///< Bumped when label text, font or colour changes.
    int m_labelsBuiltAt = 0;       ///< The pixel size the label layouts were made with.
    QVector<bool> m_matches;
    QVector<quint8> m_edgeArrows; ///< Per edge: 1 arrow at the target, 2 at both ends, 0 none or hidden.
    QVector<bool> m_inFocus;      ///< The node in focus and its neighbours, this frame.
    QVector<bool> m_labelAbove;   ///< Labels that sit above their node because below was taken.

    bool m_active = false;
    QString m_query;
    int m_matchCount = 0;
    bool m_showLinks = true;
    bool m_showMentions = true;
    bool m_showSimilar = true;
    double m_kindAlpha[4] = {1.0, 1.0, 1.0, 1.0};
    int m_selected = -1;
    qint64 m_selectedId = 0;
    int m_hovered = -1;
    bool m_running = false;
    double m_rightInset = 0.0;

    // Camera: screen = world * zoom + pan.
    QPointF m_pan;
    double m_zoom = 1.0;
    bool m_framed = false;       ///< The camera has been placed once.
    bool m_userCamera = false;   ///< The reader moved the camera, so it stops following the layout.
    bool m_cameraAnimating = false;
    Camera m_cameraFrom;
    Camera m_cameraTo;
    double m_cameraTime = 0.0;
    double m_zoomTarget = 1.0;
    bool m_wheelZooming = false;
    QPointF m_zoomAnchor;
    QPointF m_zoomAnchorWorld;

    // Layout.
    double m_physicsDebt = 0.0;
    int m_quietSteps = 0;
    QVector<QPointF> m_lastPositions;

    // Input.
    Gesture m_gesture = Gesture::None;
    QPointF m_pressAt;
    QPointF m_lastAt;
    int m_pressNode = -1;
    QPointF m_grabOffset;

    // Frame loop.
    GraphTicker m_ticker{this};
    QElapsedTimer m_clock;
    qint64 m_lastTickNs = -1;
    bool m_animating = false;

    // Frame statistics.
    int m_statFrames = 0;
    double m_statIntervalSum = 0.0;
    double m_statIntervalMax = 0.0;
    QVector<double> m_statIntervals;
    double m_statAdvanceSum = 0.0;
    double m_statAdvanceMax = 0.0;
    double m_statPaintSum = 0.0;
    double m_statPaintMax = 0.0;
    int m_statPaints = 0;
    double m_statAdopt = 0.0;

    // Theme.
    QVariantList m_clusterColors;
    QVector<QColor> m_palette; ///< m_clusterColors, parsed.
    QColor m_neutralColor = QColor(0x8b919d);
    QColor m_edgeColor = QColor(0x8b919d);
    QColor m_accentColor = QColor(0x4263eb);
    QColor m_textColor = QColor(0x16181d);
    QColor m_mutedTextColor = QColor(0x59606c);
    QColor m_backgroundColor = QColor(0xe4e6eb);
    int m_labelPixelSize = 12;
    int m_motion = 160;
};

} // namespace lectern
