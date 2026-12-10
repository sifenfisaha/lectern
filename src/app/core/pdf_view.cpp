// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/pdf_view.h"

#include "core/text_index.h"
#include "recolor/recolor.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QStyleHints>

#include <cmath>

namespace lectern {

namespace {

constexpr double kPointsToPixels = 96.0 / 72.0;
constexpr double kMinZoom = 0.1;
constexpr double kMaxZoom = 8.0;
constexpr int kTileSize = 1024;
// A page up to this many pixels is rendered as one image. Past it, only the tiles in view are.
constexpr qint64 kWholePagePixels = 6'500'000;
constexpr double kPreviewWidth = 360.0;
constexpr qint64 kTextureBudget = 384ll * 1024 * 1024;
constexpr double kRenderMargin = 240.0; ///< Pixels around the viewport that are rendered ahead.
constexpr double kCoastDecay = 4.2;     ///< Share of a fling's speed lost per second, as an exponent.
constexpr double kFetchAheadScreens = 3.0; ///< How far toward a moving view's landing place pages are fetched.
constexpr double kZoomLadder[] = {0.1, 0.17, 0.25, 0.33, 0.5, 0.67, 0.75, 0.9, 1.0, 1.1, 1.25,
                                  1.5, 1.75, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0};

double length(const QPointF &p)
{
    return std::hypot(p.x(), p.y());
}

} // namespace

size_t qHash(const TileKey &key, size_t seed) noexcept
{
    return qHashMulti(seed, key.page, key.scale, key.column, key.row, key.preview);
}

// Drives scrolling and zooming once per frame while something is in motion.
class PdfViewTicker : public QAbstractAnimation {
public:
    explicit PdfViewTicker(PdfView *view) : QAbstractAnimation(view), m_view(view) {}
    int duration() const override { return -1; }

protected:
    void updateCurrentTime(int time) override
    {
        const double seconds = std::clamp((time - m_last) / 1000.0, 0.0, 0.05);
        m_last = time;
        if (seconds > 0.0)
            m_view->tick(seconds);
    }
    void updateState(State newState, State) override
    {
        if (newState == Running)
            m_last = 0;
    }

private:
    PdfView *m_view;
    int m_last = 0;
};

PdfView::PdfView(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    m_ticker = new PdfViewTicker(this);

    // Sharp tiles are rendered once the zoom has stopped changing.
    m_settleTimer.setSingleShot(true);
    m_settleTimer.setInterval(130);
    connect(&m_settleTimer, &QTimer::timeout, this, [this] {
        m_zoomSettling = false;
        setScale(snappedScale(m_zoom), m_zoomAnchor);
        scheduleTiles();
    });
}

PdfView::~PdfView()
{
    for (JobHandle &job : m_jobs)
        job.cancel();
}

// ---- Document ----------------------------------------------------------------------------

void PdfView::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    if (m_session)
        m_session->disconnect(this);
    m_session = session;
    if (m_session) {
        connect(m_session, &DocumentSession::statusChanged, this, &PdfView::adoptDocument);
        connect(m_session, &DocumentSession::annotationsChanged, this,
                [this](int page) { markDirty(page, DirtyAnnotations); });
        connect(m_session, &DocumentSession::annotationsReset, this, [this] { markAllDirty(DirtyAnnotations); });
        connect(m_session, &QObject::destroyed, this, [this] { setSession(nullptr); });
    }
    m_back.clear();
    m_forward.clear();
    m_marks.clear();
    emit historyChanged();
    adoptDocument();
    emit sessionChanged();
}

void PdfView::adoptDocument()
{
    const bool ready = m_session && m_session->status() == DocumentSession::Status::Ready;
    if (m_text)
        m_text->disconnect(this);
    m_text = ready ? m_session->text() : nullptr;
    if (m_text)
        connect(m_text, &TextIndex::pageReady, this, &PdfView::pageTextReady);

    resetTiles();
    setSelection({});
    m_layout.setPageSizes(ready ? m_session->pageSizes() : QVector<QSizeF>());
    m_singlePage = 0;
    m_scroll = m_scrollTarget = QPointF();
    refit();
    relayout();
    emit pageCountChanged();
    emit scrollChanged();
    applyPendingAnchor();
    updateCurrentPage();
    scheduleTiles();
}

// ---- Properties --------------------------------------------------------------------------

void PdfView::setViewMode(ViewMode mode)
{
    if (m_viewMode == mode)
        return;
    const Anchor anchor = topAnchor();
    m_viewMode = mode;
    m_singlePage = anchor.page;
    emit viewModeChanged();
    refit();
    relayout();
    // A single page starts at its top. The other modes stay where the reader was.
    applyAnchor(mode == ViewMode::Single ? Anchor{anchor.page, 0.0} : anchor);
    markAllDirty(DirtyAll);
    scheduleTiles();
}

void PdfView::fitWidthWithin(double comfortable, double limit)
{
    m_openingZoom = comfortable;
    m_openingLimit = limit;
    if (m_zoomMode != ZoomMode::FitWidth) {
        setZoomMode(ZoomMode::FitWidth);
        return;
    }
    const Anchor anchor = topAnchor();
    refit();
    relayout();
    applyAnchor(anchor);
    markAllDirty(DirtyAll);
}

void PdfView::setZoomMode(ZoomMode mode)
{
    if (m_zoomMode == mode)
        return;
    const Anchor anchor = topAnchor();
    m_zoomMode = mode;
    emit zoomModeChanged();
    if (mode == ZoomMode::Custom)
        return;
    refit();
    relayout();
    applyAnchor(anchor);
    markAllDirty(DirtyAll);
    scheduleTiles();
}

void PdfView::setZoom(double zoom)
{
    zoomTo(zoom, QPointF(width() / 2.0, height() / 2.0), false);
}

void PdfView::setCurrentPage(int page)
{
    if (page != m_currentPage)
        goToPage(page);
}

void PdfView::setScrollX(double x)
{
    setScrollPosition(QPointF(x, m_scroll.y()));
}

void PdfView::setScrollY(double y)
{
    setScrollPosition(QPointF(m_scroll.x(), y));
}

void PdfView::setPaperColor(const QColor &color)
{
    if (m_colors.paper == color)
        return;
    m_colors.paper = color;
    markAllDirty(DirtyAll);
    emit pageColorsChanged();
}

void PdfView::setInkColor(const QColor &color)
{
    if (m_colors.ink == color)
        return;
    m_colors.ink = color;
    markAllDirty(DirtyAll);
    emit pageColorsChanged();
}

void PdfView::setRecolorAmount(double amount)
{
    if (m_colors.amount == float(amount))
        return;
    m_colors.amount = float(amount);
    markAllDirty(DirtyAll);
    emit pageColorsChanged();
}

void PdfView::setChroma(double chroma)
{
    if (m_colors.chroma == float(chroma))
        return;
    m_colors.chroma = float(chroma);
    markAllDirty(DirtyAll);
    emit pageColorsChanged();
}

void PdfView::setContrast(double contrast)
{
    if (m_colors.contrast == float(contrast))
        return;
    m_colors.contrast = float(contrast);
    markAllDirty(DirtyAll);
    emit pageColorsChanged();
}

void PdfView::setPictureDim(double dim)
{
    if (m_colors.pictureDim == float(dim))
        return;
    m_colors.pictureDim = float(dim);
    markAllDirty(DirtyTiles);
    emit pageColorsChanged();
}

void PdfView::setSelectionColor(const QColor &color)
{
    if (m_selectionColor == color)
        return;
    m_selectionColor = color;
    markAllDirty(DirtyMarks);
    emit selectionColorChanged();
}

void PdfView::setTool(Tool tool)
{
    if (m_tool == tool)
        return;
    m_tool = tool;
    emit toolChanged();
    updateCursor(m_lastPosition);
}

void PdfView::setToolColor(const QColor &color)
{
    if (m_toolColor == color)
        return;
    m_toolColor = color;
    emit toolColorChanged();
}

void PdfView::setInkWidth(double width)
{
    if (m_inkWidth == width)
        return;
    m_inkWidth = width;
    emit inkWidthChanged();
}

// ---- Layout ------------------------------------------------------------------------------

double PdfView::devicePixelRatio() const
{
    return window() ? window()->effectiveDevicePixelRatio() : qGuiApp->devicePixelRatio();
}

// Tiles are rendered at a whole number of ten-thousandths of a device pixel per point. Snapping
// the view's scale to the same grid makes a sharp tile land exactly on the screen's pixels.
double PdfView::snappedScale(double zoom) const
{
    const double dpr = devicePixelRatio();
    return std::max(1.0, std::round(zoom * kPointsToPixels * dpr * 10000.0)) / (10000.0 * dpr);
}

void PdfView::relayout()
{
    const QSizeF before = m_layout.contentSize();
    m_layout.update(m_viewMode, m_scale, QSizeF(width(), height()), m_singlePage);
    if (m_layout.contentSize() != before)
        emit contentSizeChanged();
}

void PdfView::refit()
{
    if (m_zoomMode == ZoomMode::Custom || pageCount() == 0 || width() <= 0 || height() <= 0) {
        m_scale = snappedScale(m_zoom);
        return;
    }
    const PageIndex page = m_viewMode == ViewMode::Single ? m_singlePage : m_currentPage;
    const double fit = m_layout.fitScale(m_zoomMode, m_viewMode, QSizeF(width(), height()), page);
    double zoom = std::clamp(fit / kPointsToPixels, kMinZoom, kMaxZoom);
    if (m_openingLimit > 0) {
        // The first real fit of a document nobody has zoomed yet.
        const bool tooLarge = m_zoomMode == ZoomMode::FitWidth && zoom > m_openingLimit;
        m_openingLimit = 0;
        if (tooLarge) {
            zoom = m_openingZoom;
            m_zoomMode = ZoomMode::Custom;
            emit zoomModeChanged();
        }
    }
    m_scale = snappedScale(zoom);
    if (zoom != m_zoomTarget) {
        m_zoom = m_zoomTarget = zoom;
        emit zoomChanged();
    }
}

DocPoint PdfView::docPointAt(const QPointF &viewPosition) const
{
    const QPointF canvas = m_scroll + viewPosition;
    const PageIndex page = m_layout.pageAt(canvas);
    if (page < 0)
        return {};
    return {page, (canvas - m_layout.pageRect(page).topLeft()) / m_scale};
}

QPointF PdfView::viewPositionOf(const DocPoint &point) const
{
    return m_layout.pageRect(point.page).topLeft() + point.point * m_scale - m_scroll;
}

void PdfView::setScale(double scale, const QPointF &viewAnchor)
{
    const DocPoint held = docPointAt(viewAnchor);
    if (scale != m_scale) {
        m_scale = scale;
        relayout();
        markAllDirty(DirtyTiles);
    }
    if (held.page >= 0) {
        const QPointF canvas = m_layout.pageRect(held.page).topLeft() + held.point * m_scale;
        setScrollPosition(canvas - viewAnchor);
    }
}

QPointF PdfView::clampedScroll(QPointF position) const
{
    const QSizeF content = m_layout.contentSize();
    return {std::clamp(position.x(), 0.0, std::max(0.0, content.width() - width())),
            std::clamp(position.y(), 0.0, std::max(0.0, content.height() - height()))};
}

void PdfView::setScrollPosition(QPointF position, bool fromAnimation)
{
    position = clampedScroll(position);
    if (!fromAnimation) {
        m_scrollTarget = position;
        m_scrollAnimating = false;
        m_coasting = false;
    }
    if (position == m_scroll)
        return;
    m_scroll = position;
    emit scrollChanged();
    updateCurrentPage();
    if (!m_selection.isEmpty())
        emit selectionRectChanged();
    scheduleTiles();
}

void PdfView::scrollTo(QPointF position, bool animated)
{
    position = clampedScroll(position);
    // A long glide would crawl through hundreds of pages, so far targets are jumps.
    if (!animated || length(position - m_scroll) > 3.0 * std::max(height(), 1.0)) {
        setScrollPosition(position);
        return;
    }
    m_scrollTarget = position;
    m_scrollAnimating = true;
    m_coasting = false;
    startTicker();
}

PdfView::Anchor PdfView::topAnchor() const
{
    if (pageCount() == 0)
        return {};
    const PageIndex page = m_viewMode == ViewMode::Single
                               ? m_singlePage
                               : m_layout.pageAt(m_scroll + QPointF(width() / 2.0, 1.0));
    const QRectF rect = m_layout.pageRect(page);
    return {page, rect.height() > 0 ? (m_scroll.y() - rect.top()) / rect.height() : 0.0};
}

void PdfView::applyAnchor(const Anchor &anchor)
{
    if (pageCount() == 0)
        return;
    const PageIndex page = std::clamp(anchor.page, 0, pageCount() - 1);
    if (m_viewMode == ViewMode::Single && page != m_singlePage) {
        m_singlePage = page;
        relayout();
        markAllDirty(DirtyAll);
    }
    const QRectF rect = m_layout.pageRect(page);
    const double x = std::max(0.0, (m_layout.contentSize().width() - width()) / 2.0);
    setScrollPosition(QPointF(x, rect.top() + anchor.offset * rect.height()));
    updateCurrentPage();
    scheduleTiles();
}

void PdfView::applyPendingAnchor()
{
    if (!m_hasPendingAnchor || pageCount() == 0 || width() <= 0 || height() <= 0)
        return;
    m_hasPendingAnchor = false;
    applyAnchor(m_pendingAnchor);
}

void PdfView::restoreView(int page, double offset)
{
    m_pendingAnchor = {page, offset};
    m_hasPendingAnchor = true;
    applyPendingAnchor();
}

void PdfView::showSinglePage(PageIndex page, bool atBottom)
{
    page = std::clamp(page, 0, std::max(0, pageCount() - 1));
    if (page == m_singlePage)
        return;
    m_singlePage = page;
    if (m_zoomMode == ZoomMode::FitPage)
        refit();
    relayout();
    markAllDirty(DirtyAll);
    const double x = std::max(0.0, (m_layout.contentSize().width() - width()) / 2.0);
    setScrollPosition(QPointF(x, atBottom ? m_layout.contentSize().height() : 0.0));
    updateCurrentPage();
    scheduleTiles();
}

void PdfView::updateCurrentPage()
{
    PageIndex current = m_singlePage;
    if (m_viewMode != ViewMode::Single && pageCount() > 0) {
        const QRectF view = viewport();
        const auto [first, last] = m_layout.pagesIn(view);
        double best = -1.0;
        current = std::clamp(m_currentPage, 0, pageCount() - 1);
        for (PageIndex page = first; page <= last; ++page) {
            const QRectF shown = m_layout.pageRect(page).intersected(view);
            const double area = shown.width() * shown.height();
            // Pages that show equally, as the two of a grid row do, go to the first of them.
            // Their areas differ in the last bits, so "larger" means by a pixel or more.
            if (area > best + 1.0) {
                best = area;
                current = page;
            }
        }
        // When a grid row is wider than the window its second page can show a little more than
        // its first. The row is still one place in the document, and its first page names it
        // until the reader has scrolled sideways far enough to leave that page mostly hidden.
        const QRectF bestRect = m_layout.pageRect(current);
        for (PageIndex page = first; page < current; ++page) {
            const QRectF rect = m_layout.pageRect(page);
            const bool sameRow = rect.top() < bestRect.bottom() && rect.bottom() > bestRect.top();
            const QRectF shown = rect.intersected(view);
            if (sameRow && shown.width() * shown.height() >= best / 2.0) {
                current = page;
                break;
            }
        }
    }
    if (current != m_currentPage) {
        m_currentPage = current;
        emit currentPageChanged();
    }
}

void PdfView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() == oldGeometry.size())
        return;
    const Anchor anchor = topAnchor();
    refit();
    relayout();
    if (m_hasPendingAnchor)
        applyPendingAnchor();
    else
        applyAnchor(anchor);
    markAllDirty(DirtyTiles);
    emit scrollChanged();
    scheduleTiles();
}

void PdfView::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
        refit();
        relayout();
        markAllDirty(DirtyAll);
        scheduleTiles();
    }
}

// ---- Navigation --------------------------------------------------------------------------

void PdfView::pushHistory()
{
    const Anchor here = topAnchor();
    if (!m_back.isEmpty() && m_back.last().page == here.page && std::abs(m_back.last().offset - here.offset) < 0.02)
        return;
    m_back.append(here);
    if (m_back.size() > 200)
        m_back.removeFirst();
    m_forward.clear();
    emit historyChanged();
}

void PdfView::goToPage(int page)
{
    goTo(page, 0.0);
}

void PdfView::goTo(int page, double top)
{
    if (pageCount() == 0)
        return;
    page = std::clamp(page, 0, pageCount() - 1);
    pushHistory();
    if (m_viewMode == ViewMode::Single)
        showSinglePage(page);
    const QRectF rect = m_layout.pageRect(page);
    // Leave a little air above the target, and none when the target is the page's top.
    const double lead = top > 0.0 ? 24.0 : PageLayout::kMargin / 2.0;
    scrollTo(QPointF(m_scroll.x(), rect.top() + top * m_scale - lead), true);
}

void PdfView::goBack()
{
    if (m_back.isEmpty())
        return;
    m_forward.append(topAnchor());
    applyAnchor(m_back.takeLast());
    emit historyChanged();
}

void PdfView::goForward()
{
    if (m_forward.isEmpty())
        return;
    m_back.append(topAnchor());
    applyAnchor(m_forward.takeLast());
    emit historyChanged();
}

void PdfView::scrollBy(double dx, double dy, bool animated)
{
    const QPointF from = m_scrollAnimating ? m_scrollTarget : m_scroll;
    scrollTo(from + QPointF(dx, dy), animated);
}

void PdfView::setScrollStandIn(PdfView *view)
{
    m_scrollStandIn = view;
}

// Whether scrolling along these axes does anything here: there is more document than window
// that way, or the view turns pages instead.
bool PdfView::usesScrollInput(bool sideways, bool upDown) const
{
    const QSizeF content = m_layout.contentSize();
    return m_viewMode == ViewMode::Single || (sideways && content.width() > width()) || (upDown && content.height() > height());
}

// The view that takes this one's scroll input: only when this one has no use for it and that one has.
PdfView *PdfView::scrollStandIn(bool sideways, bool upDown) const
{
    const bool passOn = m_scrollStandIn && !usesScrollInput(sideways, upDown) && m_scrollStandIn->usesScrollInput(sideways, upDown);
    return passOn ? m_scrollStandIn.data() : nullptr;
}

void PdfView::scrollScreens(int screens)
{
    if (m_viewMode == ViewMode::Single) {
        const double step = screens * height() * 0.9;
        const QPointF target = clampedScroll(m_scroll + QPointF(0, step));
        if (std::abs(target.y() - m_scroll.y()) > 1.0)
            scrollTo(target, true);
        else
            showSinglePage(m_singlePage + (screens > 0 ? 1 : -1), screens < 0);
        return;
    }
    scrollBy(0, screens * height() * 0.9);
}

void PdfView::nextPage()
{
    if (m_viewMode == ViewMode::Single) {
        showSinglePage(m_singlePage + 1);
        return;
    }
    const int step = m_viewMode == ViewMode::Grid ? 2 : 1;
    const PageIndex page = std::min(pageCount() - 1, topAnchor().page + step);
    scrollTo(QPointF(m_scroll.x(), m_layout.pageRect(page).top() - PageLayout::kMargin / 2.0), true);
}

void PdfView::previousPage()
{
    if (m_viewMode == ViewMode::Single) {
        showSinglePage(m_singlePage - 1);
        return;
    }
    const Anchor anchor = topAnchor();
    const int step = m_viewMode == ViewMode::Grid ? 2 : 1;
    // From the middle of a page, "previous" first returns to that page's top.
    const PageIndex page = anchor.offset > 0.05 ? anchor.page : std::max(0, anchor.page - step);
    scrollTo(QPointF(m_scroll.x(), m_layout.pageRect(page).top() - PageLayout::kMargin / 2.0), true);
}

void PdfView::scrollToStart()
{
    if (m_viewMode == ViewMode::Single)
        showSinglePage(0);
    setScrollPosition(QPointF(m_scroll.x(), 0.0));
}

void PdfView::scrollToEnd()
{
    if (m_viewMode == ViewMode::Single)
        showSinglePage(pageCount() - 1);
    setScrollPosition(QPointF(m_scroll.x(), m_layout.contentSize().height()));
}

void PdfView::zoomIn()
{
    double next = kMaxZoom;
    for (double level : kZoomLadder) {
        if (level > m_zoomTarget * 1.01) {
            next = level;
            break;
        }
    }
    zoomTo(next, QPointF(width() / 2.0, height() / 2.0), true);
}

void PdfView::zoomOut()
{
    double next = kMinZoom;
    for (double level : kZoomLadder) {
        if (level < m_zoomTarget * 0.99)
            next = level;
    }
    zoomTo(next, QPointF(width() / 2.0, height() / 2.0), true);
}

void PdfView::zoomBy(double factor, const QPointF &anchor)
{
    zoomTo(m_zoomTarget * factor, anchor, true);
}

void PdfView::zoomTo(double zoom, const QPointF &anchor, bool animated)
{
    zoom = std::clamp(zoom, kMinZoom, kMaxZoom);
    m_openingLimit = 0; // The reader chose a zoom. The first-look choice no longer applies.
    if (m_zoomMode != ZoomMode::Custom) {
        m_zoomMode = ZoomMode::Custom;
        emit zoomModeChanged();
    }
    m_zoomAnchor = anchor;
    if (zoom == m_zoomTarget)
        return;
    m_zoomTarget = zoom;
    emit zoomChanged();
    m_zoomSettling = true;
    m_settleTimer.start();
    if (animated) {
        startTicker();
    } else {
        m_zoom = zoom;
        setScale(zoom * kPointsToPixels, anchor);
    }
}

// ---- Motion ------------------------------------------------------------------------------

void PdfView::startTicker()
{
    if (m_ticker->state() != QAbstractAnimation::Running)
        m_ticker->start();
    setMoving(true);
}

void PdfView::setMoving(bool moving)
{
    if (m_moving == moving)
        return;
    m_moving = moving;
    emit movingChanged();
}

void PdfView::tick(double seconds)
{
    bool active = false;

    if (m_zoom != m_zoomTarget) {
        // Zoom is a ratio, so it eases in log space: each frame closes the same share of the gap.
        const double share = 1.0 - std::exp(-seconds * 20.0);
        double zoom = m_zoom * std::pow(m_zoomTarget / m_zoom, share);
        if (std::abs(zoom / m_zoomTarget - 1.0) < 0.003)
            zoom = m_zoomTarget;
        m_zoom = zoom;
        setScale(zoom * kPointsToPixels, m_zoomAnchor);
        m_zoomSettling = true;
        m_settleTimer.start();
        active = m_zoom != m_zoomTarget;
    }

    if (m_scrollAnimating) {
        const double share = 1.0 - std::exp(-seconds * 16.0);
        QPointF next = m_scroll + (m_scrollTarget - m_scroll) * share;
        if (length(m_scrollTarget - next) < 0.5) {
            next = m_scrollTarget;
            m_scrollAnimating = false;
        }
        setScrollPosition(next, true);
        active = active || m_scrollAnimating;
    } else if (m_coasting) {
        m_velocity *= std::exp(-seconds * kCoastDecay);
        const QPointF before = m_scroll;
        setScrollPosition(m_scroll + m_velocity * seconds, true);
        m_scrollTarget = m_scroll;
        if (length(m_velocity) < 25.0 || m_scroll == before)
            m_coasting = false;
        active = active || m_coasting;
    }

    if (m_drag == Drag::Select && m_dragMoved) {
        // Dragging a selection past an edge scrolls, faster the further out the pointer is.
        const double edge = 28.0;
        double push = 0.0;
        if (m_lastPosition.y() < edge)
            push = m_lastPosition.y() - edge;
        else if (m_lastPosition.y() > height() - edge)
            push = m_lastPosition.y() - (height() - edge);
        if (push != 0.0) {
            setScrollPosition(m_scroll + QPointF(0, std::clamp(push, -120.0, 120.0) * 14.0 * seconds));
            m_selectFocus = docPointAt(m_lastPosition);
            updateSelection();
        }
        active = true;
    }

    if (!active) {
        m_ticker->stop();
        setMoving(false);
    }
}

// ---- Tiles -------------------------------------------------------------------------------

void PdfView::resetTiles()
{
    ++m_epoch;
    for (JobHandle &job : m_jobs)
        job.cancel();
    m_jobs.clear();
    m_uploads.clear();
    for (auto it = m_tiles.cbegin(); it != m_tiles.cend(); ++it)
        m_releases.append(it.key());
    m_tiles.clear();
    m_tilesByPage.clear();
    m_tileBytes = 0;
    m_wanted.clear();
    m_failed.clear();
    m_extras.clear();
    m_visible.clear();
    m_liveStroke.clear();
    m_livePage = -1;
    markAllDirty(DirtyAll);
}

void PdfView::scheduleTiles()
{
    polish();
    update();
}

void PdfView::updatePolish()
{
    updateTiles();
}

int PdfView::scaleKey() const
{
    return std::max(1, qRound(m_scale * devicePixelRatio() * 10000.0));
}

int PdfView::previewScaleKey(PageIndex page) const
{
    const QSizeF size = m_layout.pageSizePoints(page);
    const double scale = std::min(kPreviewWidth / std::max(1.0, size.width()),
                                  2.0 * kPreviewWidth / std::max(1.0, size.height()));
    return std::max(1, qRound(scale * 10000.0));
}

bool PdfView::isWholePage(PageIndex page, int scale) const
{
    const QSizeF size = m_layout.pageSizePoints(page) * (scale / 10000.0);
    return std::ceil(size.width()) * std::ceil(size.height()) <= double(kWholePagePixels);
}

QRect PdfView::tilePixels(const TileKey &key) const
{
    const QSizeF size = m_layout.pageSizePoints(key.page) * (key.scale / 10000.0);
    const int width = std::max(1, int(std::ceil(size.width())));
    const int height = std::max(1, int(std::ceil(size.height())));
    if (key.preview || isWholePage(key.page, key.scale))
        return QRect(0, 0, width, height);
    return QRect(key.column * kTileSize, key.row * kTileSize, std::min(kTileSize, width - key.column * kTileSize),
                 std::min(kTileSize, height - key.row * kTileSize));
}

QVariantMap PdfView::paintStats() const
{
    return {{QStringLiteral("frames"), m_paintStats.sharp + m_paintStats.coarse + m_paintStats.blank},
            {QStringLiteral("sharp"), m_paintStats.sharp},
            {QStringLiteral("coarse"), m_paintStats.coarse},
            {QStringLiteral("blank"), m_paintStats.blank}};
}

void PdfView::resetPaintStats()
{
    m_paintStats = {};
}

QRectF PdfView::tileRect(const TileKey &key) const
{
    // A preview is drawn over the whole page, whatever size the engine rounded its image to.
    if (key.preview)
        return QRectF(QPointF(0, 0), m_layout.pageSizePoints(key.page));
    const double scale = key.scale / 10000.0;
    const QRect pixels = tilePixels(key);
    return QRectF(pixels.x() / scale, pixels.y() / scale, pixels.width() / scale, pixels.height() / scale);
}

QVector<TileKey> PdfView::tilesCovering(PageIndex page, int scale, const QRectF &areaInPoints) const
{
    if (isWholePage(page, scale))
        return {TileKey{page, scale, 0, 0, false}};

    const double s = scale / 10000.0;
    const QSizeF size = m_layout.pageSizePoints(page) * s;
    const QRect pixels = QRectF(areaInPoints.topLeft() * s, areaInPoints.size() * s)
                             .toAlignedRect()
                             .intersected(QRect(0, 0, int(std::ceil(size.width())), int(std::ceil(size.height()))));
    QVector<TileKey> keys;
    if (pixels.isEmpty())
        return keys;
    for (int row = pixels.top() / kTileSize; row <= pixels.bottom() / kTileSize; ++row) {
        for (int column = pixels.left() / kTileSize; column <= pixels.right() / kTileSize; ++column)
            keys.append(TileKey{page, scale, column, row, false});
    }
    return keys;
}

void PdfView::updateTiles()
{
    m_visible.clear();
    if (!m_session || pageCount() == 0 || width() <= 0 || height() <= 0)
        return;
    ++m_frame;

    const QRectF view = viewport();
    QRectF ahead = view.adjusted(-kRenderMargin, -kRenderMargin, kRenderMargin, kRenderMargin);
    // A glide knows where it will land, and a fling where it comes to rest. The pages on the
    // way are fetched before the view reaches them, so fast paging does not run into bare paper.
    QRectF route;
    if (m_scrollAnimating || m_coasting) {
        QPointF travel = m_scrollAnimating ? m_scrollTarget - m_scroll : m_velocity / kCoastDecay;
        const double limit = kFetchAheadScreens * height();
        if (length(travel) > limit)
            travel *= limit / length(travel);
        route = view.united(QRectF(clampedScroll(m_scroll + travel), view.size()));
        ahead = ahead.united(route.adjusted(-kRenderMargin, -kRenderMargin, kRenderMargin, kRenderMargin));
    }
    const auto [first, last] = m_layout.pagesIn(ahead);
    const int exact = scaleKey();
    QSet<TileKey> wanted;

    auto have = [this](const TileKey &key) { return m_tiles.contains(key) || m_uploads.contains(key); };
    auto want = [&](const TileKey &key, RenderService::Priority priority) {
        wanted.insert(key);
        if (auto tile = m_tiles.find(key); tile != m_tiles.end())
            tile->lastUsed = m_frame;
        else if (!m_uploads.contains(key) && !m_jobs.contains(key) && !m_failed.contains(key))
            requestTile(key, priority);
    };

    for (PageIndex page = first; page <= last; ++page) {
        const QRectF rect = m_layout.pageRect(page);
        const QRectF shown = rect.intersected(ahead);
        if (shown.isEmpty())
            continue;
        const bool inView = rect.intersects(view);
        if (inView && m_text && !m_text->page(page))
            m_text->request(page);

        VisiblePage visible;
        visible.page = page;
        visible.rect = rect;
        visible.tiles = tilesCovering(page, exact, QRectF((shown.topLeft() - rect.topLeft()) / m_scale, shown.size() / m_scale));

        bool complete = true;  // Every sharp tile is rendered.
        bool uploaded = true;  // Every sharp tile is on the GPU.
        for (const TileKey &key : std::as_const(visible.tiles)) {
            complete = complete && have(key);
            uploaded = uploaded && m_tiles.contains(key);
            // While the zoom is still changing, the scale of the moment is not worth rendering.
            if (!m_zoomSettling)
                want(key, inView ? RenderService::Visible : RenderService::Ahead);
        }

        // The preview gives the page something to show at once, and finds its pictures. A page
        // the view is about to cross needs one as much as a page already in view.
        const TileKey preview{page, previewScaleKey(page), 0, 0, true};
        const bool nothingToShow = !complete && m_tilesByPage.value(page).isEmpty();
        const bool seenSoon = inView || (route.isValid() && rect.intersects(route));
        if (nothingToShow || !m_extras.value(page).previewed)
            want(preview, nothingToShow && seenSoon ? RenderService::Preview : RenderService::Ahead);

        // Once the page is sharp on screen, renders of it at other zoom levels are dead weight.
        if (uploaded) {
            const QVector<TileKey> owned = m_tilesByPage.value(page);
            for (const TileKey &key : owned) {
                if (!key.preview && key.scale != exact)
                    dropTile(key);
            }
        }

        // The set of tiles a page draws changes as it scrolls when it is tiled.
        quint64 signature = qHashMulti(0, exact, visible.tiles.size(), uploaded);
        if (!visible.tiles.isEmpty())
            signature = qHashMulti(signature, visible.tiles.first().column, visible.tiles.first().row);
        if (m_signatures.value(page) != signature) {
            m_signatures.insert(page, signature);
            markDirty(page, DirtyTiles);
        }
        m_visible.append(std::move(visible));
    }

    for (auto job = m_jobs.begin(); job != m_jobs.end();) {
        if (wanted.contains(job.key())) {
            ++job;
        } else {
            job->cancel();
            job = m_jobs.erase(job);
        }
    }
    m_wanted = wanted;
    if (m_signatures.size() > 4096)
        m_signatures.clear();
    evictTiles();
}

void PdfView::requestTile(const TileKey &key, RenderService::Priority priority)
{
    const double scale = key.scale / 10000.0;
    const QRect pixels = key.preview ? QRect() : tilePixels(key);
    const auto address = m_mailbox.address();
    const int epoch = m_epoch;
    m_jobs.insert(key, RenderService::instance()->post(
                           m_session->ref(), priority, [=](pdf::View &view, const auto &cancelled) {
                               QImage image = view.render(key.page, scale, pixels, cancelled);
                               if (cancelled())
                                   return;
                               if (!image.isNull() && image.format() != QImage::Format_RGB32
                                   && image.format() != QImage::Format_ARGB32_Premultiplied)
                                   image = image.convertToFormat(QImage::Format_RGB32);
                               QVector<QRectF> pictures;
                               if (key.preview && !image.isNull())
                                   pictures = recolor::pictureRegions(image);
                               address.post([=](PdfView &self) { self.tileRendered(key, image, pictures, epoch); });
                           }));
}

void PdfView::tileRendered(const TileKey &key, const QImage &image, const QVector<QRectF> &pictures, int epoch)
{
    if (epoch != m_epoch)
        return;
    m_jobs.remove(key);
    if (image.isNull()) {
        m_failed.insert(key);
        return;
    }
    if (key.preview) {
        PageExtras &extras = m_extras[key.page];
        extras.previewed = true;
        extras.pictures = pictures;
    }
    m_uploads.insert(key, image);
    markDirty(key.page, DirtyTiles);
    scheduleTiles();
}

void PdfView::dropTile(const TileKey &key)
{
    const auto tile = m_tiles.constFind(key);
    if (tile == m_tiles.cend())
        return;
    m_tileBytes -= tile->bytes;
    m_tiles.erase(tile);
    m_tilesByPage[key.page].removeOne(key);
    m_releases.append(key);
    markDirty(key.page, DirtyTiles);
}

void PdfView::evictTiles()
{
    if (m_tileBytes <= kTextureBudget)
        return;
    QVector<std::pair<quint64, TileKey>> idle;
    for (auto tile = m_tiles.cbegin(); tile != m_tiles.cend(); ++tile) {
        if (!m_wanted.contains(tile.key()))
            idle.append({tile->lastUsed, tile.key()});
    }
    std::sort(idle.begin(), idle.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &[used, key] : std::as_const(idle)) {
        if (m_tileBytes <= kTextureBudget * 8 / 10)
            break;
        dropTile(key);
    }
}

void PdfView::markDirty(PageIndex page, int what)
{
    m_dirty[page] |= what;
    update();
}

void PdfView::markAllDirty(int what)
{
    m_dirtyEverywhere |= what;
    update();
}

void PdfView::releaseResources()
{
    // The scene graph is about to drop the textures. updatePaintNode notices and starts over.
}

} // namespace lectern
