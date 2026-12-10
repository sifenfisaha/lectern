// SPDX-License-Identifier: GPL-3.0-or-later
// Pointer, wheel and key handling of the page view, and what they do to the selection and the
// annotations.
#include "core/pdf_view.h"

#include "core/text_index.h"

#include <QGuiApplication>
#include <QStyleHints>

#include <cmath>

namespace lectern {

namespace {

constexpr double kWheelStep = 120.0; ///< Pixels per wheel notch.
constexpr double kDragThreshold = 4.0;

double length(const QPointF &p)
{
    return std::hypot(p.x(), p.y());
}

bool isMarkupTool(PdfView::Tool tool)
{
    return tool == PdfView::Highlight || tool == PdfView::Underline || tool == PdfView::Strikeout
           || tool == PdfView::Squiggly;
}

AnnotationKind markupKind(PdfView::Tool tool)
{
    switch (tool) {
    case PdfView::Underline: return AnnotationKind::Underline;
    case PdfView::Strikeout: return AnnotationKind::Strikeout;
    case PdfView::Squiggly: return AnnotationKind::Squiggly;
    default: return AnnotationKind::Highlight;
    }
}

QString kindName(AnnotationKind kind)
{
    switch (kind) {
    case AnnotationKind::Highlight: return QStringLiteral("highlight");
    case AnnotationKind::Underline: return QStringLiteral("underline");
    case AnnotationKind::Strikeout: return QStringLiteral("strikeout");
    case AnnotationKind::Squiggly: return QStringLiteral("squiggly");
    case AnnotationKind::Ink: return QStringLiteral("ink");
    case AnnotationKind::Note: return QStringLiteral("note");
    }
    return {};
}

double distanceToSegment(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const double lengthSquared = ab.x() * ab.x() + ab.y() * ab.y();
    const double t = lengthSquared > 0.0 ? std::clamp(QPointF::dotProduct(p - a, ab) / lengthSquared, 0.0, 1.0) : 0.0;
    const QPointF closest = a + ab * t;
    return std::hypot(p.x() - closest.x(), p.y() - closest.y());
}

bool hits(const Annotation &annotation, const QPointF &point, double slack)
{
    if (annotation.kind == AnnotationKind::Ink) {
        const double reach = annotation.strokeWidth / 2.0 + slack;
        for (const auto &stroke : annotation.strokes) {
            if (stroke.size() == 1 && std::hypot(point.x() - stroke[0].x(), point.y() - stroke[0].y()) <= reach)
                return true;
            for (qsizetype i = 1; i < stroke.size(); ++i) {
                if (distanceToSegment(point, stroke[i - 1], stroke[i]) <= reach)
                    return true;
            }
        }
        return false;
    }
    if (annotation.kind == AnnotationKind::Note)
        return annotation.bounds().contains(point);
    for (const QRectF &rect : annotation.rects) {
        if (rect.contains(point))
            return true;
    }
    return false;
}

/// The keys that move the view, as opposed to the ones that act on what is in it.
bool scrollsTheView(int key)
{
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
    case Qt::Key_Space:
    case Qt::Key_Home:
    case Qt::Key_End:
        return true;
    default:
        return false;
    }
}

} // namespace

// ---- Text and selection ------------------------------------------------------------------

PageTextPtr PdfView::textOf(PageIndex page) const
{
    return m_text ? m_text->page(page) : nullptr;
}

void PdfView::pageTextReady(int page)
{
    if (m_drag == Drag::Select && m_dragMoved)
        updateSelection();
    markDirty(page, DirtyMarks);
    if (!m_selection.isEmpty()) {
        m_selectedTextValid = false;
        emit selectionRectChanged();
    }
    if (m_pendingReveal.page == page) {
        const TextRange range = std::exchange(m_pendingReveal, TextRange());
        reveal(range);
    }
}

void PdfView::updateSelection()
{
    DocPoint from = m_selectAnchor;
    DocPoint to = m_selectFocus;
    if (from.page < 0 || to.page < 0)
        return;

    QVector<TextRange> ranges;
    if (from.page == to.page) {
        if (const PageTextPtr text = textOf(from.page)) {
            const TextRange range = text::selectionBetween(*text, from.point, to.point, m_selectUnit);
            if (!range.isEmpty())
                ranges.append(range);
        }
    } else {
        if (from.page > to.page)
            std::swap(from, to);
        for (PageIndex page = from.page; page <= to.page; ++page) {
            const PageTextPtr text = textOf(page);
            if (!text) {
                if (m_text)
                    m_text->request(page);
                continue;
            }
            const int begin = page == from.page ? text::caretAt(*text, from.point) : 0;
            const int end = page == to.page ? text::caretAt(*text, to.point) : int(text->text.size());
            if (end > begin)
                ranges.append({page, begin, end});
        }
    }
    setSelection(ranges);
}

void PdfView::setSelection(const QVector<TextRange> &ranges)
{
    if (ranges == m_selection)
        return;
    for (const TextRange &range : std::as_const(m_selection))
        markDirty(range.page, DirtyMarks);
    m_selection = ranges;
    for (const TextRange &range : std::as_const(m_selection))
        markDirty(range.page, DirtyMarks);
    m_selectedTextValid = false;
    emit selectionChanged();
    emit selectionRectChanged();
}

void PdfView::clearSelection()
{
    m_selectAnchor = m_selectFocus = DocPoint();
    setSelection({});
}

void PdfView::selectAll()
{
    const PageTextPtr text = textOf(m_currentPage);
    if (text && !text->text.isEmpty())
        setSelection({TextRange{m_currentPage, 0, int(text->text.size())}});
}

QString PdfView::selectedText() const
{
    if (!m_selectedTextValid) {
        QStringList parts;
        for (const TextRange &range : m_selection) {
            // A page that left the cache still has its slim text, which is all this needs.
            PageTextPtr text = textOf(range.page);
            if (!text && m_text)
                text = m_text->slim(range.page);
            if (text)
                parts.append(text::readableText(*text, range.begin, range.end).text);
        }
        m_selectedText = parts.join(QLatin1Char('\n'));
        m_selectedTextValid = true;
    }
    return m_selectedText;
}

QVector<QRectF> PdfView::rectsOf(const TextRange &range) const
{
    const PageTextPtr text = textOf(range.page);
    return text ? text::rectsFor(*text, range.begin, range.end) : QVector<QRectF>();
}

QRectF PdfView::rectOfText(int page, const QString &words, int occurrence) const
{
    const PageTextPtr text = textOf(page);
    if (!text || words.isEmpty())
        return {};
    qsizetype at = -1;
    for (int i = 0; i <= occurrence; ++i) {
        at = text->text.indexOf(words, at + 1);
        if (at < 0)
            return {};
    }
    QRectF bounds;
    const QPointF origin = m_layout.pageRect(page).topLeft() - m_scroll;
    for (const QRectF &rect : text::rectsFor(*text, int(at), int(at + words.size()))) {
        const QRectF onScreen(origin + rect.topLeft() * m_scale, rect.size() * m_scale);
        bounds = bounds.isNull() ? onScreen : bounds.united(onScreen);
    }
    return bounds;
}

QRectF PdfView::pageRectInView(int page) const
{
    if (page < 0 || page >= pageCount())
        return {};
    return m_layout.pageRect(page).translated(-m_scroll);
}

QRectF PdfView::selectionRect() const
{
    QRectF bounds;
    const QRectF view(0, 0, width(), height());
    for (const TextRange &range : m_selection) {
        const QPointF origin = m_layout.pageRect(range.page).topLeft() - m_scroll;
        for (const QRectF &rect : rectsOf(range)) {
            const QRectF onScreen(origin + rect.topLeft() * m_scale, rect.size() * m_scale);
            if (onScreen.intersects(view))
                bounds = bounds.isNull() ? onScreen : bounds.united(onScreen);
        }
    }
    return bounds;
}

QString PdfView::markSelection(const QColor &color, Tool kind)
{
    if (!m_session)
        return {};
    QString first;
    for (const TextRange &range : std::as_const(m_selection)) {
        Annotation annotation;
        annotation.kind = markupKind(kind);
        annotation.page = range.page;
        annotation.color = color;
        annotation.rects = rectsOf(range);
        if (annotation.rects.isEmpty())
            continue;
        const QString id = m_session->addAnnotation(annotation);
        if (first.isEmpty())
            first = id;
    }
    clearSelection();
    return first;
}

// ---- Marks -------------------------------------------------------------------------------

void PdfView::setMarks(const QString &layer, const QVector<TextRange> &ranges, const QColor &color)
{
    auto found = std::find_if(m_marks.begin(), m_marks.end(), [&](const MarkLayer &l) { return l.name == layer; });
    if (found == m_marks.end()) {
        m_marks.append(MarkLayer{layer, color, {}});
        found = m_marks.end() - 1;
    }
    for (auto page = found->ranges.cbegin(); page != found->ranges.cend(); ++page)
        markDirty(page.key(), DirtyMarks);
    found->color = color;
    found->ranges.clear();
    for (const TextRange &range : ranges) {
        found->ranges[range.page].append(range);
        markDirty(range.page, DirtyMarks);
    }
    update();
}

void PdfView::clearMarks(const QString &layer)
{
    setMarks(layer, {}, QColor());
}

void PdfView::reveal(const TextRange &range)
{
    if (range.page < 0 || range.page >= pageCount())
        return;
    if (m_viewMode == ViewMode::Single)
        showSinglePage(range.page);
    const QVector<QRectF> rects = rectsOf(range);
    if (rects.isEmpty()) {
        // The page's text is on its way. Show the page now and settle on the range after.
        m_pendingReveal = range;
        if (m_text)
            m_text->request(range.page);
        const QRectF page = m_layout.pageRect(range.page);
        if (!page.intersects(viewport()))
            scrollTo(QPointF(m_scroll.x(), page.top() - PageLayout::kMargin / 2.0), true);
        return;
    }

    QRectF target = rects.first();
    for (const QRectF &rect : rects)
        target = target.united(rect);
    const QPointF origin = m_layout.pageRect(range.page).topLeft();
    const QRectF onCanvas(origin + target.topLeft() * m_scale, target.size() * m_scale);

    // Leave the range alone when it already sits in the calm middle of the viewport.
    const QRectF calm = viewport().adjusted(40, height() * 0.15, -40, -height() * 0.2);
    if (calm.contains(onCanvas))
        return;
    QPointF position = m_scroll;
    position.setY(onCanvas.center().y() - height() * 0.4);
    if (onCanvas.left() < calm.left() || onCanvas.right() > calm.right())
        position.setX(onCanvas.center().x() - width() / 2.0);
    scrollTo(position, true);
}

TextRange PdfView::readingStart() const
{
    if (!m_selection.isEmpty())
        return m_selection.first();
    const PageTextPtr text = textOf(m_currentPage);
    if (!text)
        return {m_currentPage, 0, 0};
    // The first line whose top is inside the viewport.
    const QRectF page = m_layout.pageRect(m_currentPage);
    const double top = (m_scroll.y() - page.top()) / m_scale;
    for (const TextLine &line : text->lines) {
        if (line.box.top() >= top - 2.0)
            return {m_currentPage, line.begin, line.begin};
    }
    return {m_currentPage, 0, 0};
}

// ---- Annotations -------------------------------------------------------------------------

const Annotation *PdfView::annotationAt(const DocPoint &point) const
{
    if (!m_session || point.page < 0)
        return nullptr;
    const Annotation *hit = nullptr;
    const double slack = 3.0 / m_scale;
    for (const Annotation &annotation : m_session->annotations()) {
        if (annotation.page == point.page && hits(annotation, point.point, slack))
            hit = &annotation; // The last one is drawn on top.
    }
    return hit;
}

QRectF PdfView::annotationRect(const QString &id) const
{
    const Annotation *annotation = m_session ? m_session->annotation(id) : nullptr;
    if (!annotation)
        return {};
    const QRectF bounds = annotation->bounds();
    const QPointF origin = m_layout.pageRect(annotation->page).topLeft() - m_scroll;
    return QRectF(origin + bounds.topLeft() * m_scale, bounds.size() * m_scale);
}

QVariantMap PdfView::annotationInfo(const QString &id) const
{
    const Annotation *annotation = m_session ? m_session->annotation(id) : nullptr;
    if (!annotation)
        return {};
    // The quote is copied and made into flashcards whole. The popover shows an excerpt of it.
    const QString quote = m_session->quote(annotation->id);
    return {{QStringLiteral("id"), annotation->id},
            {QStringLiteral("kind"), kindName(annotation->kind)},
            {QStringLiteral("page"), annotation->page},
            {QStringLiteral("color"), annotation->color},
            {QStringLiteral("text"), annotation->text},
            {QStringLiteral("quote"), quote},
            {QStringLiteral("quoteExcerpt"), clipped(quote, kExcerptChars)}};
}

void PdfView::setAnnotationText(const QString &id, const QString &text)
{
    const Annotation *current = m_session ? m_session->annotation(id) : nullptr;
    if (!current || current->text == text)
        return;
    Annotation changed = *current;
    changed.text = text;
    m_session->updateAnnotation(changed);
}

void PdfView::setAnnotationColor(const QString &id, const QColor &color)
{
    const Annotation *current = m_session ? m_session->annotation(id) : nullptr;
    if (!current || current->color == color)
        return;
    Annotation changed = *current;
    changed.color = color;
    m_session->updateAnnotation(changed);
}

void PdfView::finishInk()
{
    const QVector<QPointF> stroke = std::exchange(m_liveStroke, {});
    const PageIndex page = std::exchange(m_livePage, -1);
    if (page < 0 || stroke.isEmpty() || !m_session)
        return;
    Annotation annotation;
    annotation.kind = AnnotationKind::Ink;
    annotation.page = page;
    annotation.color = m_toolColor;
    annotation.strokeWidth = m_inkWidth;
    annotation.strokes = {stroke};
    m_session->addAnnotation(annotation);
}

void PdfView::eraseAt(const DocPoint &point)
{
    if (const Annotation *hit = annotationAt(point))
        m_session->removeAnnotation(QString(hit->id));
}

// ---- Links -------------------------------------------------------------------------------

std::optional<Link> PdfView::linkAt(const DocPoint &point) const
{
    if (!m_text || point.page < 0)
        return std::nullopt;
    for (const Link &link : m_text->links(point.page)) {
        if (link.area.contains(point.point))
            return link;
    }
    return std::nullopt;
}

void PdfView::activateLink(const Link &link)
{
    switch (link.kind) {
    case Link::Kind::GoTo:
        if (link.page >= 0)
            goTo(link.page, link.hasTarget ? link.target.y() : 0.0);
        break;
    case Link::Kind::Uri:
        emit urlActivated(QUrl(link.uri));
        break;
    case Link::Kind::File:
        emit fileLinkActivated(link.file, link.page);
        break;
    }
}

void PdfView::updateCursor(const QPointF &position)
{
    if (m_drag != Drag::None)
        return;
    Qt::CursorShape shape = Qt::ArrowCursor;
    QString target;
    const DocPoint at = docPointAt(position);
    const bool onPage = at.page >= 0 && QRectF(QPointF(0, 0), m_layout.pageSizePoints(at.page)).contains(at.point);

    if (m_tool == Pan) {
        shape = Qt::OpenHandCursor;
    } else if (!onPage) {
        shape = Qt::ArrowCursor;
    } else if (m_tool == Ink || m_tool == Note) {
        shape = Qt::CrossCursor;
    } else if (m_tool == Eraser) {
        shape = annotationAt(at) ? Qt::PointingHandCursor : Qt::ArrowCursor;
    } else {
        const std::optional<Link> link = m_tool == Select ? linkAt(at) : std::nullopt;
        if (link) {
            shape = Qt::PointingHandCursor;
            switch (link->kind) {
            case Link::Kind::GoTo: target = tr("Page %1").arg(link->page + 1); break;
            case Link::Kind::Uri: target = clipped(link->uri, kLabelChars); break;
            case Link::Kind::File: target = clipped(link->file, kLabelChars); break;
            }
        } else if (m_tool == Select && annotationAt(at)) {
            shape = Qt::PointingHandCursor;
        } else if (const PageTextPtr text = textOf(at.page)) {
            for (const TextLine &line : text->lines) {
                if (line.box.adjusted(-2, -1, 2, 1).contains(at.point)) {
                    shape = Qt::IBeamCursor;
                    break;
                }
            }
        }
    }
    setCursor(shape);
    if (target != m_hoveredLink) {
        m_hoveredLink = target;
        emit linkHovered(target);
    }
}

// ---- Events ------------------------------------------------------------------------------

void PdfView::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus(Qt::MouseFocusReason);
    emit userActive();
    m_pressPosition = m_lastPosition = event->position();
    m_dragMoved = false;
    m_pressedAnnotation.clear();
    m_scrollAnimating = false;
    m_coasting = false;
    m_scrollTarget = m_scroll;

    if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(event->position());
        return;
    }
    if (event->button() == Qt::MiddleButton || m_tool == Pan) {
        m_drag = Drag::Pan;
        m_panStartScroll = m_scroll;
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    const DocPoint at = docPointAt(event->position());
    if (at.page < 0)
        return;
    switch (m_tool) {
    case Ink: {
        m_drag = Drag::Ink;
        m_livePage = at.page;
        m_liveStroke = {at.point};
        markDirty(at.page, DirtyAnnotations);
        break;
    }
    case Eraser:
        m_drag = Drag::Erase;
        eraseAt(at);
        break;
    case Note:
        break; // Placed on release.
    default: {
        if (m_tool == Select) {
            if (const Annotation *hit = annotationAt(at))
                m_pressedAnnotation = hit->id;
        }
        m_drag = Drag::Select;
        if ((event->modifiers() & Qt::ShiftModifier) && m_selectAnchor.page >= 0) {
            m_selectFocus = at;
            m_dragMoved = true;
            updateSelection();
            break;
        }
        // A press right after a double click is the third click: it selects the line.
        const bool third = m_lastDoubleClick.isValid()
                           && m_lastDoubleClick.elapsed() < qGuiApp->styleHints()->mouseDoubleClickInterval();
        m_selectUnit = third ? text::Granularity::Line : text::Granularity::Character;
        m_selectAnchor = m_selectFocus = at;
        if (third)
            updateSelection();
        else
            setSelection({});
        break;
    }
    }
}

void PdfView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || (m_tool != Select && !isMarkupTool(m_tool))) {
        mousePressEvent(event);
        return;
    }
    m_pressPosition = m_lastPosition = event->position();
    m_dragMoved = false;
    m_pressedAnnotation.clear();
    m_drag = Drag::Select;
    m_selectUnit = text::Granularity::Word;
    m_selectAnchor = m_selectFocus = docPointAt(event->position());
    updateSelection();
    m_lastDoubleClick.start();
}

void PdfView::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF position = event->position();
    emit userActive();
    if (length(position - m_pressPosition) > kDragThreshold)
        m_dragMoved = true;
    m_lastPosition = position;

    switch (m_drag) {
    case Drag::Pan:
        setScrollPosition(m_panStartScroll - (position - m_pressPosition));
        break;
    case Drag::Select:
        if (m_dragMoved) {
            m_selectFocus = docPointAt(position);
            updateSelection();
            startTicker(); // Scrolls when the pointer reaches an edge.
        }
        break;
    case Drag::Ink: {
        // The stroke stays on the page it started on.
        const QRectF page = m_layout.pageRect(m_livePage);
        const QSizeF size = m_layout.pageSizePoints(m_livePage);
        QPointF point = (m_scroll + position - page.topLeft()) / m_scale;
        point.setX(std::clamp(point.x(), 0.0, size.width()));
        point.setY(std::clamp(point.y(), 0.0, size.height()));
        if (m_liveStroke.isEmpty() || length(point - m_liveStroke.last()) * m_scale > 1.5) {
            m_liveStroke.append(point);
            markDirty(m_livePage, DirtyAnnotations);
        }
        break;
    }
    case Drag::Erase:
        eraseAt(docPointAt(position));
        break;
    case Drag::None:
        break;
    }
}

void PdfView::mouseReleaseEvent(QMouseEvent *event)
{
    const Drag drag = std::exchange(m_drag, Drag::None);
    const QPointF position = event->position();
    switch (drag) {
    case Drag::Ink:
        finishInk();
        break;
    case Drag::Select: {
        if (!m_selection.isEmpty()) {
            if (isMarkupTool(m_tool))
                markSelection(m_toolColor, m_tool);
            else
                emit selectionFinished();
        } else if (!m_dragMoved && m_tool == Select) {
            if (const std::optional<Link> link = linkAt(docPointAt(position)))
                activateLink(*link);
            else if (!m_pressedAnnotation.isEmpty())
                emit annotationActivated(m_pressedAnnotation, annotationRect(m_pressedAnnotation));
        }
        break;
    }
    case Drag::None:
        if (m_tool == Note && event->button() == Qt::LeftButton && !m_dragMoved && m_session) {
            const DocPoint at = docPointAt(position);
            const QSizeF size = m_layout.pageSizePoints(at.page);
            if (at.page >= 0 && QRectF(QPointF(0, 0), size).contains(at.point)) {
                Annotation note;
                note.kind = AnnotationKind::Note;
                note.page = at.page;
                note.color = m_toolColor;
                // The icon is centred on the click and kept inside the page.
                note.position = QPointF(std::clamp(at.point.x() - kNoteIconSize / 2.0, 0.0, size.width() - kNoteIconSize),
                                        std::clamp(at.point.y() - kNoteIconSize / 2.0, 0.0, size.height() - kNoteIconSize));
                const QString id = m_session->addAnnotation(note);
                emit noteCreated(id, annotationRect(id));
            }
        }
        break;
    case Drag::Pan:
    case Drag::Erase:
        break;
    }
    updateCursor(position);
}

void PdfView::hoverMoveEvent(QHoverEvent *event)
{
    m_lastPosition = event->position();
    updateCursor(event->position());
}

void PdfView::hoverLeaveEvent(QHoverEvent *)
{
    if (!m_hoveredLink.isEmpty()) {
        m_hoveredLink.clear();
        emit linkHovered(QString());
    }
}

void PdfView::wheelEvent(QWheelEvent *event)
{
    const QPoint pixels = event->pixelDelta();
    const QPoint angle = event->angleDelta();

    if (event->modifiers() & Qt::ControlModifier) {
        emit userActive();
        if (angle.y() != 0)
            zoomTo(m_zoomTarget * std::pow(1.2, angle.y() / 120.0), event->position(), true);
        return;
    }

    const bool touchpad = !pixels.isNull() || event->phase() != Qt::NoScrollPhase;
    QPointF delta = touchpad ? QPointF(pixels) : QPointF(angle) / 120.0 * kWheelStep;
    if (!touchpad && (event->modifiers() & Qt::ShiftModifier))
        delta = delta.transposed();

    // A linked view takes the scrolling this one has no room for. The end of a touchpad gesture
    // goes where its movement went, so a flick rolls on there. Qt reports that end twice, once
    // for each axis, so the taker is remembered until the next gesture. The view that takes the
    // scrolling is the one the reader is driving, so this one reports nothing.
    const bool ends = touchpad && event->phase() == Qt::ScrollEnd;
    if (!ends)
        m_wheelTaker = scrollStandIn(delta.x() != 0.0, delta.y() != 0.0);
    if (PdfView *taker = m_wheelTaker) {
        taker->wheelEvent(event);
        return;
    }
    emit userActive();

    // A touchpad flick keeps rolling after the fingers lift, at the speed they had.
    const double sinceLast = m_wheelClock.isValid() ? m_wheelClock.restart() / 1000.0 : 1.0;
    if (!m_wheelClock.isValid())
        m_wheelClock.start();
    if (touchpad && event->phase() == Qt::ScrollEnd) {
        if (sinceLast < 0.08 && length(m_velocity) > 350.0 && m_viewMode != ViewMode::Single) {
            m_coasting = true;
            startTicker();
        }
        return;
    }
    if (delta.isNull())
        return;

    // On a single page, pushing past the top or bottom turns the page.
    if (m_viewMode == ViewMode::Single && delta.y() != 0.0
        && clampedScroll(m_scroll - QPointF(0, delta.y())).y() == m_scroll.y()) {
        if (m_edgeFlip.isValid() && m_edgeFlip.elapsed() < 320)
            return;
        m_edgePush = sinceLast > 0.4 ? -delta.y() : m_edgePush - delta.y();
        if (std::abs(m_edgePush) >= (touchpad ? 110.0 : 1.0)) {
            showSinglePage(m_singlePage + (m_edgePush > 0 ? 1 : -1), m_edgePush < 0);
            m_edgePush = 0.0;
            m_edgeFlip.start();
        }
        return;
    }
    m_edgePush = 0.0;

    if (touchpad) {
        const QPointF speed = -delta / std::clamp(sinceLast, 0.004, 0.05);
        m_velocity = sinceLast > 0.1 ? speed : m_velocity * 0.6 + speed * 0.4;
        setScrollPosition(m_scroll - delta);
    } else {
        scrollBy(-delta.x(), -delta.y(), true);
    }
}

void PdfView::keyPressEvent(QKeyEvent *event)
{
    const bool wide = m_layout.contentSize().width() > width() + 1.0;
    if (scrollsTheView(event->key())) {
        // Left and Right step through the pages unless the page is wider than the window.
        const bool sideways = wide && (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right);
        if (PdfView *taker = scrollStandIn(sideways, !sideways)) {
            taker->keyPressEvent(event);
            return;
        }
    }
    emit userActive();
    switch (event->key()) {
    case Qt::Key_Up: scrollBy(0, -kWheelStep / 2.0); break;
    case Qt::Key_Down: scrollBy(0, kWheelStep / 2.0); break;
    case Qt::Key_Left:
        if (wide)
            scrollBy(-kWheelStep / 2.0, 0);
        else
            previousPage();
        break;
    case Qt::Key_Right:
        if (wide)
            scrollBy(kWheelStep / 2.0, 0);
        else
            nextPage();
        break;
    case Qt::Key_PageUp: scrollScreens(-1); break;
    case Qt::Key_PageDown: scrollScreens(1); break;
    case Qt::Key_Space: scrollScreens(event->modifiers() & Qt::ShiftModifier ? -1 : 1); break;
    case Qt::Key_Home: scrollToStart(); break;
    case Qt::Key_End: scrollToEnd(); break;
    case Qt::Key_Escape:
        if (m_selection.isEmpty()) {
            event->ignore();
            return;
        }
        clearSelection();
        break;
    default:
        event->ignore();
        return;
    }
    event->accept();
}

bool PdfView::event(QEvent *event)
{
    if (event->type() == QEvent::NativeGesture) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            zoomTo(m_zoomTarget * (1.0 + gesture->value()), gesture->position(), false);
            return true;
        }
    }
    return QQuickItem::event(event);
}

} // namespace lectern
