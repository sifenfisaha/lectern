// SPDX-License-Identifier: GPL-3.0-or-later
// The page view: draws the pages of a document, scrolls and zooms them, and turns pointer
// input into selections, annotations and navigation.
//
// The view is the size of its viewport. It lays pages out on a virtual canvas in double
// precision and draws only the ones in view, so a document of any length scrolls the same.
// Pages are drawn from textures rendered on worker threads: a small preview first, then a
// sharp render at the exact zoom, as one image for a modest page or as tiles when zoomed in.
#pragma once

#include "core/document_session.h"
#include "core/materials.h"
#include "core/page_layout.h"
#include "core/render_service.h"
#include "text/page_text.h"

#include <QAbstractAnimation>
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QTimer>

#include <optional>

namespace lectern {

class TextIndex;

/// Names one rendered image of a page.
struct TileKey {
    PageIndex page = -1;
    int scale = 0; ///< Device pixels per point, times 10000.
    int column = 0;
    int row = 0;
    bool preview = false;

    friend bool operator==(const TileKey &, const TileKey &) = default;
};
size_t qHash(const TileKey &key, size_t seed = 0) noexcept;

/// A place in a document: a page and a point on it, in points.
struct DocPoint {
    PageIndex page = -1;
    QPointF point;
};

class PdfView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(lectern::ViewModes::ViewMode viewMode READ viewMode WRITE setViewMode NOTIFY viewModeChanged)
    Q_PROPERTY(lectern::ViewModes::ZoomMode zoomMode READ zoomMode WRITE setZoomMode NOTIFY zoomModeChanged)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(int currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pageCountChanged)
    Q_PROPERTY(double scrollX READ scrollX WRITE setScrollX NOTIFY scrollChanged)
    Q_PROPERTY(double scrollY READ scrollY WRITE setScrollY NOTIFY scrollChanged)
    Q_PROPERTY(double contentWidth READ contentWidth NOTIFY contentSizeChanged)
    Q_PROPERTY(double contentHeight READ contentHeight NOTIFY contentSizeChanged)
    Q_PROPERTY(int anchorPage READ anchorPage NOTIFY scrollChanged)
    Q_PROPERTY(double anchorOffset READ anchorOffset NOTIFY scrollChanged)
    Q_PROPERTY(bool moving READ isMoving NOTIFY movingChanged)

    Q_PROPERTY(QColor paperColor READ paperColor WRITE setPaperColor NOTIFY pageColorsChanged)
    Q_PROPERTY(QColor inkColor READ inkColor WRITE setInkColor NOTIFY pageColorsChanged)
    Q_PROPERTY(double recolorAmount READ recolorAmount WRITE setRecolorAmount NOTIFY pageColorsChanged)
    Q_PROPERTY(double chroma READ chroma WRITE setChroma NOTIFY pageColorsChanged)
    Q_PROPERTY(double contrast READ contrast WRITE setContrast NOTIFY pageColorsChanged)
    Q_PROPERTY(double pictureDim READ pictureDim WRITE setPictureDim NOTIFY pageColorsChanged)
    Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY selectionColorChanged)

    Q_PROPERTY(Tool tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(QColor toolColor READ toolColor WRITE setToolColor NOTIFY toolColorChanged)
    Q_PROPERTY(double inkWidth READ inkWidth WRITE setInkWidth NOTIFY inkWidthChanged)

    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
    Q_PROPERTY(QRectF selectionRect READ selectionRect NOTIFY selectionRectChanged)
    Q_PROPERTY(int selectionPage READ selectionPage NOTIFY selectionChanged)

    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)

public:
    enum Tool { Select, Pan, Highlight, Underline, Strikeout, Squiggly, Ink, Note, Eraser };
    Q_ENUM(Tool)

    explicit PdfView(QQuickItem *parent = nullptr);
    ~PdfView() override;

    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);

    ViewMode viewMode() const { return m_viewMode; }
    void setViewMode(ViewMode mode);
    ZoomMode zoomMode() const { return m_zoomMode; }
    void setZoomMode(ZoomMode mode);
    /// 1.0 shows the page at its real size on a 96 dpi screen.
    double zoom() const { return m_zoomTarget; }
    void setZoom(double zoom);

    int currentPage() const { return m_currentPage; }
    void setCurrentPage(int page);
    int pageCount() const { return m_layout.pageCount(); }

    double scrollX() const { return m_scroll.x(); }
    double scrollY() const { return m_scroll.y(); }
    void setScrollX(double x);
    void setScrollY(double y);
    double contentWidth() const { return m_layout.contentSize().width(); }
    double contentHeight() const { return m_layout.contentSize().height(); }
    /// The page at the top of the viewport and how far down it the viewport starts (0 to 1).
    int anchorPage() const { return topAnchor().page; }
    double anchorOffset() const { return topAnchor().offset; }
    bool isMoving() const { return m_moving; }

    QColor paperColor() const { return m_colors.paper; }
    void setPaperColor(const QColor &color);
    QColor inkColor() const { return m_colors.ink; }
    void setInkColor(const QColor &color);
    double recolorAmount() const { return m_colors.amount; }
    void setRecolorAmount(double amount);
    double chroma() const { return m_colors.chroma; }
    void setChroma(double chroma);
    double contrast() const { return m_colors.contrast; }
    void setContrast(double contrast);
    double pictureDim() const { return m_colors.pictureDim; }
    void setPictureDim(double dim);
    QColor selectionColor() const { return m_selectionColor; }
    void setSelectionColor(const QColor &color);

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    QColor toolColor() const { return m_toolColor; }
    void setToolColor(const QColor &color);
    double inkWidth() const { return m_inkWidth; }
    void setInkWidth(double width);

    bool hasSelection() const { return !m_selection.isEmpty(); }
    QString selectedText() const;
    /// The selection's bounds in view coordinates. Null when nothing selected is in view.
    QRectF selectionRect() const;
    int selectionPage() const { return m_selection.isEmpty() ? -1 : m_selection.first().page; }
    const QVector<TextRange> &selection() const { return m_selection; }

    bool canGoBack() const { return !m_back.isEmpty(); }
    bool canGoForward() const { return !m_forward.isEmpty(); }

    /// Jumps to a page, remembering where the reader was.
    Q_INVOKABLE void goToPage(int page);
    /// Jumps to a point `top` points down a page, remembering where the reader was.
    Q_INVOKABLE void goTo(int page, double top);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    /// Puts a page at the top of the viewport, `offset` (0 to 1) of its height scrolled away.
    /// Does not touch the history.
    Q_INVOKABLE void restoreView(int page, double offset);
    /// For a document seen for the first time: fits the width, unless that would zoom past
    /// `limit`, in which case the zoom becomes `comfortable`. Decided once, when the first
    /// layout exists.
    Q_INVOKABLE void fitWidthWithin(double comfortable, double limit);

    /// While this view has nowhere to scroll, its wheel and scroll keys go to `view` instead.
    /// For two views that scroll as one, where the shorter document can fit its pane whole.
    void setScrollStandIn(PdfView *view);
    Q_INVOKABLE void scrollBy(double dx, double dy, bool animated = true);
    /// Moves by whole screens, or by whole pages in single-page mode.
    Q_INVOKABLE void scrollScreens(int screens);
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void previousPage();
    Q_INVOKABLE void scrollToStart();
    Q_INVOKABLE void scrollToEnd();
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    /// Multiplies the zoom, keeping the point under `anchor` (view coordinates) where it is.
    Q_INVOKABLE void zoomBy(double factor, const QPointF &anchor);

    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAll();
    /// Turns the selection into text markup of the given kind and clears it. Returns the id of
    /// the first annotation made.
    Q_INVOKABLE QString markSelection(const QColor &color, lectern::PdfView::Tool kind = Highlight);
    /// Describes an annotation for the UI: id, kind, page, color, text and the quoted words.
    Q_INVOKABLE QVariantMap annotationInfo(const QString &id) const;
    Q_INVOKABLE void setAnnotationText(const QString &id, const QString &text);
    Q_INVOKABLE void setAnnotationColor(const QString &id, const QColor &color);
    /// The bounds of an annotation in view coordinates.
    Q_INVOKABLE QRectF annotationRect(const QString &id) const;
    /// Where the n-th occurrence of some words sits on a page, in view coordinates. Null when
    /// the page's text is not loaded or does not hold them. For plugins and scripted runs.
    Q_INVOKABLE QRectF rectOfText(int page, const QString &words, int occurrence = 0) const;
    /// The page rectangle in view coordinates.
    Q_INVOKABLE QRectF pageRectInView(int page) const;
    /// What the reader saw of the pages in view, counted per painted frame since the last
    /// reset. `sharp`: every page at full quality. `coarse`: a page stood in by a coarser
    /// image. `blank`: a page with nothing drawn on its paper. Also `frames`, their sum.
    Q_INVOKABLE QVariantMap paintStats() const;
    Q_INVOKABLE void resetPaintStats();
    /// The words under a text markup annotation.
    QString quoteOf(const Annotation &annotation) const;

    /// Tints text ranges on a named layer, replacing what the layer held. Layers draw in the
    /// order they were first used.
    void setMarks(const QString &layer, const QVector<TextRange> &ranges, const QColor &color);
    void clearMarks(const QString &layer);
    /// Scrolls just enough to bring a text range comfortably into view.
    void reveal(const TextRange &range);
    /// Where reading aloud should start: the selection, or the first text in view.
    TextRange readingStart() const;

    DocPoint docPointAt(const QPointF &viewPosition) const;
    QPointF viewPositionOf(const DocPoint &point) const;

signals:
    void sessionChanged();
    void viewModeChanged();
    void zoomModeChanged();
    void zoomChanged();
    void currentPageChanged();
    void pageCountChanged();
    void scrollChanged();
    void contentSizeChanged();
    void movingChanged();
    void pageColorsChanged();
    void selectionColorChanged();
    void toolChanged();
    void toolColorChanged();
    void inkWidthChanged();
    void selectionChanged();
    void selectionRectChanged();
    void historyChanged();

    /// The reader finished a selection with the pointer.
    void selectionFinished();
    /// The reader clicked an annotation. `rect` is its bounds in view coordinates.
    void annotationActivated(const QString &id, const QRectF &rect);
    /// The reader placed a new note. The UI opens its editor.
    void noteCreated(const QString &id, const QRectF &rect);
    void urlActivated(const QUrl &url);
    void fileLinkActivated(const QString &file, int page);
    /// The pointer is over a link (empty when it left).
    void linkHovered(const QString &target);
    void contextMenuRequested(const QPointF &position);
    /// Any pointer or key input, for telling reading apart from an idle window.
    void userActive();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void updatePolish() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void releaseResources() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;

private:
    friend class PdfViewTicker;
    friend struct PdfViewNodes;

    struct Anchor {
        PageIndex page = 0;
        double offset = 0.0;
    };
    struct Tile {
        qint64 bytes = 0;
        quint64 lastUsed = 0;
    };
    struct PageExtras {
        QVector<QRectF> pictures; ///< Normalized rects of photographs, known once previewed.
        bool previewed = false;
    };
    /// A page the next frame draws: where it sits on the canvas and its sharp tiles.
    struct VisiblePage {
        PageIndex page = -1;
        QRectF rect;
        QVector<TileKey> tiles;
    };
    struct MarkLayer {
        QString name;
        QColor color;
        QHash<PageIndex, QVector<TextRange>> ranges;
    };
    enum Dirty { DirtyTiles = 1, DirtyAnnotations = 2, DirtyMarks = 4, DirtyAll = 7 };
    enum class Drag { None, Select, Pan, Ink, Erase };

    // Document.
    void adoptDocument();

    // Layout and motion.
    double devicePixelRatio() const;
    double snappedScale(double zoom) const;
    QRectF viewport() const { return QRectF(m_scroll, QSizeF(width(), height())); }
    Anchor topAnchor() const;
    void applyAnchor(const Anchor &anchor);
    void applyPendingAnchor();
    void relayout();
    void refit();
    void setScale(double scale, const QPointF &viewAnchor);
    void setScrollPosition(QPointF position, bool fromAnimation = false);
    void scrollTo(QPointF position, bool animated);
    bool usesScrollInput(bool sideways, bool upDown) const;
    PdfView *scrollStandIn(bool sideways, bool upDown) const;
    QPointF clampedScroll(QPointF position) const;
    void showSinglePage(PageIndex page, bool atBottom = false);
    void updateCurrentPage();
    void pushHistory();
    void startTicker();
    void tick(double seconds);
    void setMoving(bool moving);

    // Tiles.
    void resetTiles();
    void scheduleTiles();
    void updateTiles();
    int scaleKey() const;
    int previewScaleKey(PageIndex page) const;
    bool isWholePage(PageIndex page, int scale) const;
    /// The pixels of the page a tile holds, at the tile's own scale.
    QRect tilePixels(const TileKey &key) const;
    /// The part of the page a tile covers, in points.
    QRectF tileRect(const TileKey &key) const;
    QVector<TileKey> tilesCovering(PageIndex page, int scale, const QRectF &areaInPoints) const;
    void requestTile(const TileKey &key, RenderService::Priority priority);
    void tileRendered(const TileKey &key, const QImage &image, const QVector<QRectF> &pictures, int epoch);
    void dropTile(const TileKey &key);
    void evictTiles();
    void markDirty(PageIndex page, int what);
    void markAllDirty(int what);

    // Text, selection and marks.
    PageTextPtr textOf(PageIndex page) const;
    void pageTextReady(int page);
    void updateSelection();
    void setSelection(const QVector<TextRange> &ranges);
    QVector<QRectF> rectsOf(const TextRange &range) const;

    // Input.
    const Annotation *annotationAt(const DocPoint &point) const;
    std::optional<Link> linkAt(const DocPoint &point) const;
    void activateLink(const Link &link);
    void updateCursor(const QPointF &position);
    void finishInk();
    void eraseAt(const DocPoint &point);
    void zoomTo(double zoom, const QPointF &anchor, bool animated);

    DocumentSession *m_session = nullptr;
    TextIndex *m_text = nullptr;
    PageLayout m_layout;
    ViewMode m_viewMode = ViewMode::Continuous;
    ZoomMode m_zoomMode = ZoomMode::FitWidth;
    double m_zoom = 1.0;       ///< What is on screen now.
    double m_zoomTarget = 1.0; ///< Where an animated zoom is heading.
    double m_scale = 96.0 / 72.0; ///< Logical pixels per point.
    QPointF m_zoomAnchor;
    QPointF m_scroll;
    QPointF m_scrollTarget;
    QPointF m_velocity; ///< Coasting speed after a touchpad flick, in pixels per second.
    bool m_scrollAnimating = false;
    bool m_coasting = false;
    QPointer<PdfView> m_scrollStandIn; ///< Takes this view's scroll input while it has nowhere to scroll.
    QPointer<PdfView> m_wheelTaker;    ///< The view the latest scroll gesture was passed on to, if it was.
    bool m_moving = false;
    PageIndex m_singlePage = 0;
    PageIndex m_currentPage = 0;
    double m_edgePush = 0.0; ///< Wheel travel past the edge of a single page.
    QVector<Anchor> m_back;
    QVector<Anchor> m_forward;
    Anchor m_pendingAnchor; ///< Applied when the document or the first geometry arrives.
    double m_openingLimit = 0; ///< Above zero until fitWidthWithin() has been decided.
    double m_openingZoom = 0;
    bool m_hasPendingAnchor = false;

    PageColors m_colors;
    QColor m_selectionColor = QColor(0x3b, 0x82, 0xf6);
    Tool m_tool = Select;
    QColor m_toolColor = QColor(0xff, 0xd5, 0x4a);
    double m_inkWidth = 2.0;

    // Tiles. All of this lives on the UI thread; updatePaintNode reads it while that thread waits.
    int m_epoch = 0;
    quint64 m_frame = 0;
    struct PaintStats {
        int sharp = 0;
        int coarse = 0;
        int blank = 0;
    };
    PaintStats m_paintStats; ///< Written while painting, when the GUI thread stands still.
    QHash<TileKey, JobHandle> m_jobs;
    QHash<TileKey, QImage> m_uploads;       ///< Rendered, waiting to become textures.
    QHash<TileKey, Tile> m_tiles;           ///< On the GPU.
    QHash<PageIndex, QVector<TileKey>> m_tilesByPage;
    QVector<TileKey> m_releases;            ///< Textures to delete at the next frame.
    QSet<TileKey> m_wanted;
    QSet<TileKey> m_failed;                 ///< Renders that came back empty. Not retried.
    QVector<VisiblePage> m_visible;
    QHash<PageIndex, quint64> m_signatures; ///< What each page drew last, to spot changes.
    QHash<PageIndex, PageExtras> m_extras;
    QHash<PageIndex, int> m_dirty;
    int m_dirtyEverywhere = DirtyAll;
    qint64 m_tileBytes = 0;
    bool m_zoomSettling = false;
    QTimer m_settleTimer;

    // Selection, marks and pointer state.
    QVector<TextRange> m_selection;
    mutable QString m_selectedText;
    mutable bool m_selectedTextValid = false;
    DocPoint m_selectAnchor;
    DocPoint m_selectFocus;
    text::Granularity m_selectUnit = text::Granularity::Character;
    QVector<MarkLayer> m_marks;
    TextRange m_pendingReveal;
    Drag m_drag = Drag::None;
    QPointF m_pressPosition;
    QPointF m_lastPosition;
    QPointF m_panStartScroll;
    bool m_dragMoved = false;
    QString m_pressedAnnotation;
    QElapsedTimer m_lastDoubleClick;
    QVector<QPointF> m_liveStroke; ///< The ink stroke being drawn, in points of m_livePage.
    PageIndex m_livePage = -1;
    QElapsedTimer m_wheelClock;
    QElapsedTimer m_edgeFlip; ///< Since a wheel push last turned a single page.
    QString m_hoveredLink;

    QAbstractAnimation *m_ticker = nullptr;
    Mailbox<PdfView> m_mailbox{this};
};

} // namespace lectern
