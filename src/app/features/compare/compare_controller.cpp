// SPDX-License-Identifier: GPL-3.0-or-later
#include "compare_controller.h"

#include "core/pdf_view.h"
#include "core/text_index.h"

#include <QScopedValueRollback>
#include <QThreadPool>

#include <optional>

namespace lectern {

namespace {

const QString kChangeLayer = QStringLiteral("compare-change");
const QString kFocusLayer = QStringLiteral("compare-focus");

/// How far down the viewport the passage both views share sits, as a share of its height.
constexpr double kReadingLine = 0.2;

/// Where a point of a document sits on a view's canvas.
double canvasY(const PdfView *view, const ComparePoint &point)
{
    return view->viewPositionOf(DocPoint{point.page, QPointF(0.0, point.y)}).y() + view->scrollY();
}

} // namespace

CompareController::CompareController(QObject *parent) : QAbstractListModel(parent) {}

CompareController::~CompareController()
{
    for (PdfView *view : {m_first.view.data(), m_second.view.data()}) {
        if (view) {
            view->disconnect(this);
            view->clearMarks(kChangeLayer);
            view->clearMarks(kFocusLayer);
        }
    }
}

// ---- Sides -------------------------------------------------------------------------------

void CompareController::setFirst(DocumentSession *session)
{
    setSession(m_first, session);
}

void CompareController::setSecond(DocumentSession *session)
{
    setSession(m_second, session);
}

void CompareController::setFirstView(PdfView *view)
{
    setView(m_first, view);
}

void CompareController::setSecondView(PdfView *view)
{
    setView(m_second, view);
}

void CompareController::setSession(Side &side, DocumentSession *session)
{
    if (side.session == session)
        return;
    // A file compared with itself is one session on both sides; keep its connections.
    const Side &other = &side == &m_first ? m_second : m_first;
    if (side.session && side.session != other.session)
        side.session->disconnect(this);
    side.session = session;
    if (session)
        connect(session, &DocumentSession::statusChanged, this, &CompareController::evaluate, Qt::UniqueConnection);
    emit sidesChanged();
    restart();
}

void CompareController::setView(Side &side, PdfView *view)
{
    if (side.view == view)
        return;
    if (side.view) {
        side.view->disconnect(this);
        side.view->clearMarks(kChangeLayer);
        side.view->clearMarks(kFocusLayer);
    }
    side.view = view;
    if (view) {
        connect(view, &PdfView::scrollChanged, this, &CompareController::viewScrolled);
        connect(view, &PdfView::userActive, this, [this, view] { viewTouched(view); });
        connect(view, &PdfView::zoomChanged, this, [this, view] { linkZoom(view); });
        connect(view, &PdfView::zoomModeChanged, this, [this, view] { linkZoom(view); });
    }
    if (!m_leader)
        m_leader = left().view;
    linkScrollInput();
    emit sidesChanged();
    applyMarks();
}

void CompareController::setSwapped(bool swapped)
{
    if (m_swapped == swapped)
        return;
    m_swapped = swapped;
    // The diff reads the same the other way round, so the result turns over instead of rerunning.
    if (m_resultGeneration == m_generation) {
        m_result = mirrored(std::move(m_result));
        if (count() > 0)
            emit dataChanged(index(0), index(count() - 1));
        emit resultChanged();
    }
    emit swappedChanged();
    evaluate();
    applyMarks();
    follow();
}

PdfView *CompareController::partnerOf(const PdfView *view) const
{
    if (!view)
        return nullptr;
    if (view == m_first.view)
        return m_second.view;
    if (view == m_second.view)
        return m_first.view;
    return nullptr;
}

PdfView *CompareController::leadView() const
{
    return m_leader ? m_leader.data() : left().view.data();
}

// ---- Phases ------------------------------------------------------------------------------

void CompareController::restart()
{
    ++m_generation;
    beginResetModel();
    m_result = {};
    m_current = -1;
    endResetModel();
    emit resultChanged();
    emit currentChanged();
    applyMarks();
    evaluate();
}

void CompareController::evaluate()
{
    DocumentSession *l = left().session;
    DocumentSession *r = right().session;
    if (!l || !r) {
        setPhase(Phase::Opening, {});
        return;
    }
    // The file a status is about: one name, an empty name when both have it, or nothing.
    const auto withStatus = [&](DocumentSession::Status status) -> std::optional<QString> {
        const bool onLeft = l->status() == status;
        const bool onRight = r->status() == status;
        if (onLeft && onRight && l != r)
            return QString();
        if (onLeft || onRight)
            return (onLeft ? l : r)->fileName();
        return std::nullopt;
    };
    if (const auto file = withStatus(DocumentSession::Status::Failed)) {
        setPhase(Phase::Failed, *file);
        return;
    }
    if (const auto file = withStatus(DocumentSession::Status::NeedsPassword)) {
        setPhase(Phase::Locked, *file);
        return;
    }
    if (l->status() != DocumentSession::Status::Ready || r->status() != DocumentSession::Status::Ready) {
        setPhase(Phase::Opening, {});
        return;
    }

    TextIndex *leftText = l->text();
    TextIndex *rightText = r->text();
    for (TextIndex *text : {leftText, rightText}) {
        connect(text, &TextIndex::progressChanged, this, &CompareController::evaluate, Qt::UniqueConnection);
        text->indexAll();
    }
    const int pages = leftText->pageCount() + rightText->pageCount();
    const double progress = pages > 0 ? double(leftText->indexedPages() + rightText->indexedPages()) / pages : 1.0;
    if (progress != m_progress) {
        m_progress = progress;
        emit progressChanged();
    }
    if (!leftText->isComplete() || !rightText->isComplete()) {
        setPhase(Phase::Reading, {});
        return;
    }
    const bool leftEmpty = leftText->totalWords() == 0;
    const bool rightEmpty = rightText->totalWords() == 0;
    if (leftEmpty || rightEmpty) {
        setPhase(Phase::NoText, leftEmpty && rightEmpty && l != r ? QString() : (leftEmpty ? l : r)->fileName());
        return;
    }
    if (m_resultGeneration == m_generation) {
        setPhase(Phase::Ready, {});
        return;
    }
    if (m_runningGeneration != m_generation)
        startDiff();
    setPhase(Phase::Comparing, {});
}

void CompareController::setPhase(Phase phase, const QString &problemFile)
{
    if (m_phase == phase && m_problemFile == problemFile)
        return;
    m_phase = phase;
    m_problemFile = problemFile;
    emit phaseChanged();
}

void CompareController::startDiff()
{
    m_runningGeneration = m_generation;
    // Slim pages are immutable and shared, so the worker can read them while new ones arrive.
    QThreadPool::globalInstance()->start(
        [leftPages = left().session->text()->slimPages(), rightPages = right().session->text()->slimPages(),
         generation = m_generation, swapped = m_swapped, address = m_mailbox.address()] {
            CompareResult result = buildCompareResult(leftPages, rightPages);
            address.post([result = std::move(result), generation, swapped](CompareController &self) mutable {
                self.adopt(std::move(result), generation, swapped);
            });
        });
}

void CompareController::adopt(CompareResult result, int generation, bool swapped)
{
    if (generation != m_generation)
        return;
    m_runningGeneration = -1;
    if (swapped != m_swapped)
        result = mirrored(std::move(result));
    beginResetModel();
    m_result = std::move(result);
    m_current = -1;
    m_resultGeneration = generation;
    endResetModel();
    emit resultChanged();
    emit currentChanged();
    evaluate();
    applyMarks();
    follow();
    // A reader who has not started looking around is taken to the first change.
    if (!m_touched && count() > 0)
        activate(0);
}

// ---- Changes -----------------------------------------------------------------------------

int CompareController::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant CompareController::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= count())
        return {};
    const CompareEntry &entry = m_result.entries.at(index.row());
    switch (role) {
    case KindRole:
        return entry.removed.isEmpty() ? QStringLiteral("added")
               : entry.added.isEmpty() ? QStringLiteral("removed")
                                       : QStringLiteral("replaced");
    case LeftPageRole: return entry.leftSpot.page;
    case RightPageRole: return entry.rightSpot.page;
    case BeforeLeadRole: return entry.before.lead;
    case BeforeTextRole: return entry.before.changed;
    case BeforeTailRole: return entry.before.tail;
    case AfterLeadRole: return entry.after.lead;
    case AfterTextRole: return entry.after.changed;
    case AfterTailRole: return entry.after.tail;
    }
    return {};
}

QHash<int, QByteArray> CompareController::roleNames() const
{
    return {{KindRole, "kind"},           {LeftPageRole, "leftPage"},       {RightPageRole, "rightPage"},
            {BeforeLeadRole, "beforeLead"}, {BeforeTextRole, "beforeText"}, {BeforeTailRole, "beforeTail"},
            {AfterLeadRole, "afterLead"},   {AfterTextRole, "afterText"},   {AfterTailRole, "afterTail"}};
}

void CompareController::next()
{
    if (count() > 0)
        activate(focusOnScreen() ? (m_current + 1) % count() : rowNear(true));
}

void CompareController::previous()
{
    if (count() > 0)
        activate(focusOnScreen() ? (m_current + count() - 1) % count() : rowNear(false));
}

void CompareController::activate(int row)
{
    if (row < 0 || row >= count())
        return;
    setCurrent(row);
    show(row);
}

void CompareController::setCurrent(int row)
{
    if (m_current == row)
        return;
    m_current = row;
    emit currentChanged();
    applyMarks();
}

void CompareController::show(int row)
{
    const CompareEntry &entry = m_result.entries.at(row);
    PdfView *l = left().view;
    PdfView *r = right().view;
    if (!l || !r)
        return;
    if (m_scrollTogether) {
        // The side with text in this change goes to it, and the other side follows by the text.
        PdfView *primary = entry.removed.isEmpty() ? r : l;
        m_leader = primary;
        follow();
        primary->reveal(primary == l ? entry.leftSpot : entry.rightSpot);
    } else {
        l->reveal(entry.leftSpot);
        r->reveal(entry.rightSpot);
    }
}

bool CompareController::focusOnScreen() const
{
    if (m_current < 0 || m_current >= count())
        return false;
    const CompareEntry &entry = m_result.entries.at(m_current);
    const bool onLeft = !entry.removed.isEmpty();
    const PdfView *view = onLeft ? left().view : right().view;
    if (!view)
        return false;
    const double y = canvasY(view, onLeft ? entry.leftAt : entry.rightAt) - view->scrollY();
    return y >= 0.0 && y < view->height();
}

int CompareController::rowNear(bool forward) const
{
    const PdfView *view = leadView();
    if (!view || view->pageCount() == 0)
        return forward ? 0 : count() - 1;
    const bool onLeft = view == left().view;
    const auto y = [&](int row) {
        const CompareEntry &entry = m_result.entries.at(row);
        return canvasY(view, onLeft ? entry.leftAt : entry.rightAt);
    };
    const double top = view->scrollY();
    const double bottom = top + view->height();
    if (forward) {
        for (int row = 0; row < count(); ++row) {
            if (y(row) >= top)
                return row;
        }
        return 0;
    }
    for (int row = count() - 1; row >= 0; --row) {
        if (y(row) < bottom)
            return row;
    }
    return count() - 1;
}

void CompareController::applyMarks()
{
    QVector<TextRange> removed, added, removedFocus, addedFocus;
    if (m_resultGeneration == m_generation) {
        for (int row = 0; row < count(); ++row) {
            const CompareEntry &entry = m_result.entries.at(row);
            // The change in focus gets its own, stronger colour instead of a second coat.
            (row == m_current ? removedFocus : removed) += entry.removed;
            (row == m_current ? addedFocus : added) += entry.added;
        }
    }
    if (PdfView *view = left().view) {
        view->setMarks(kChangeLayer, removed, m_removedColor);
        view->setMarks(kFocusLayer, removedFocus, m_removedFocusColor);
    }
    if (PdfView *view = right().view) {
        view->setMarks(kChangeLayer, added, m_addedColor);
        view->setMarks(kFocusLayer, addedFocus, m_addedFocusColor);
    }
}

// ---- Scrolling together ------------------------------------------------------------------

void CompareController::setScrollTogether(bool on)
{
    if (m_scrollTogether == on)
        return;
    m_scrollTogether = on;
    emit scrollTogetherChanged();
    linkScrollInput();
    follow();
}

// A document that fits its pane whole has nowhere to scroll, yet the reader scrolling over it
// means the comparison. While the two scroll together, its wheel and keys go to the other one.
void CompareController::linkScrollInput()
{
    for (Side *side : {&m_first, &m_second}) {
        if (side->view)
            side->view->setScrollStandIn(m_scrollTogether ? partnerOf(side->view) : nullptr);
    }
}

void CompareController::lead(PdfView *view)
{
    if (!partnerOf(view) || view == m_leader)
        return;
    // A glide the other view started finishes before this one takes over.
    if (m_leader && m_leader->isMoving())
        return;
    m_leader = view;
}

void CompareController::viewTouched(PdfView *view)
{
    m_leader = view;
    m_touched = true;
}

void CompareController::viewScrolled()
{
    // Whichever view moved, the follower is placed again from the leader. The follower never
    // drives, so the two cannot push each other back and forth.
    if (!m_following)
        follow();
}

// The follower shows the passage that sits on the leader's reading line, found through the lines
// both documents share. Between two shared lines it moves in proportion, so it slows down while
// the leader passes text the follower does not have. Without shared lines this is the same
// relative position. Over the last screen the reading line slides to the bottom, so both views
// reach their ends together.
void CompareController::follow()
{
    if (!m_scrollTogether)
        return;
    PdfView *leader = leadView();
    PdfView *follower = partnerOf(leader);
    if (!leader || !follower || leader->pageCount() == 0 || follower->pageCount() == 0 || leader->height() <= 0)
        return;
    const bool leaderIsLeft = leader == left().view;
    static const QVector<CompareAnchor> none;
    const QVector<CompareAnchor> &anchors = m_resultGeneration == m_generation ? m_result.anchors : none;
    const int n = int(anchors.size());

    const double height = leader->height();
    const double maxY = std::max(0.0, leader->contentHeight() - height);
    double offset = height * kReadingLine;
    if (maxY > 0.0) {
        const double span = std::min(height, maxY);
        offset += std::clamp((leader->scrollY() - (maxY - span)) / span, 0.0, 1.0) * (height - offset);
    }
    const double line = leader->scrollY() + offset;

    // Anchor -1 is the start of both documents and anchor n their ends.
    const auto leaderAt = [&](int k) {
        return k < 0 ? 0.0 : k >= n ? leader->contentHeight() : canvasY(leader, leaderIsLeft ? anchors[k].left : anchors[k].right);
    };
    const auto followerAt = [&](int k) {
        return k < 0 ? 0.0 : k >= n ? follower->contentHeight() : canvasY(follower, leaderIsLeft ? anchors[k].right : anchors[k].left);
    };
    int below = -1; // The last anchor at or above the reading line.
    int above = n + 1;
    while (above - below > 1) {
        const int middle = (below + above) / 2;
        if (leaderAt(middle) <= line)
            below = middle;
        else
            above = middle;
    }
    const int after = std::min(below + 1, n);
    const double from = leaderAt(below);
    const double to = leaderAt(after);
    const double share = to > from ? std::clamp((line - from) / (to - from), 0.0, 1.0) : 0.0;
    const double target = followerAt(below) + share * (followerAt(after) - followerAt(below)) - offset;

    QScopedValueRollback guard(m_following, true);
    follower->setScrollY(target);
    const double leaderMaxX = std::max(0.0, leader->contentWidth() - leader->width());
    const double followerMaxX = std::max(0.0, follower->contentWidth() - follower->width());
    if (leaderMaxX > 0.0 && followerMaxX > 0.0)
        follower->setScrollX(leader->scrollX() / leaderMaxX * followerMaxX);
}

void CompareController::linkZoom(PdfView *source)
{
    PdfView *target = partnerOf(source);
    if (m_linkingZoom || !target)
        return;
    QScopedValueRollback guard(m_linkingZoom, true);
    if (source->zoomMode() != ZoomMode::Custom) {
        // Each side fits its own pages, which may differ in size.
        target->setZoomMode(source->zoomMode());
    } else if (std::abs(target->zoom() / source->zoom() - 1.0) > 1e-6) {
        // zoomBy glides, so both sides zoom at the same pace.
        target->zoomBy(source->zoom() / target->zoom(), QPointF(target->width() / 2.0, target->height() / 2.0));
    }
}

// ---- Colours -----------------------------------------------------------------------------

void CompareController::setRemovedColor(const QColor &color)
{
    if (m_removedColor == color)
        return;
    m_removedColor = color;
    emit colorsChanged();
    applyMarks();
}

void CompareController::setAddedColor(const QColor &color)
{
    if (m_addedColor == color)
        return;
    m_addedColor = color;
    emit colorsChanged();
    applyMarks();
}

void CompareController::setRemovedFocusColor(const QColor &color)
{
    if (m_removedFocusColor == color)
        return;
    m_removedFocusColor = color;
    emit colorsChanged();
    applyMarks();
}

void CompareController::setAddedFocusColor(const QColor &color)
{
    if (m_addedFocusColor == color)
        return;
    m_addedFocusColor = color;
    emit colorsChanged();
    applyMarks();
}

} // namespace lectern
