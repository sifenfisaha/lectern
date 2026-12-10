// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindmap_model.h"

#include "core/app.h"
#include "core/text_index.h"
#include "text/page_text.h"

#include <QGuiApplication>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <limits>
#include <cmath>

namespace lectern {

using mindmap::Node;
using mindmap::NodeKind;

namespace {

// The shapes of the nodes. MindMapNode.qml draws them with the same numbers, from metrics().
constexpr int kRootFont = 18;
constexpr int kBranchFont = 15;
constexpr int kTopicFont = 13;
constexpr int kMarkFont = 12;
constexpr double kRootHeight = 46;
constexpr double kRootPadding = 20;
constexpr double kRootIcon = 18;
constexpr double kRootGap = 10;
constexpr double kRootMaxText = 320;
constexpr double kBranchHeight = 34;
constexpr double kBranchPadding = 16;
constexpr double kBranchMaxText = 260;
constexpr double kTopicHeight = 28;
constexpr double kTopicPadding = 4;
constexpr double kTopicMaxText = 240;
constexpr double kMarkPaddingX = 10;
constexpr double kMarkPaddingY = 7;
constexpr double kMarkIcon = 18;
constexpr double kMarkGap = 8;
constexpr double kMarkMaxText = 220;
constexpr int kMarkMaxLines = 3;
constexpr double kLevelGap = 64;
constexpr double kSiblingGap = 10;
// A map opens with as many whole levels unfolded as keep it to about this many nodes.
constexpr int kOpeningNodes = 80;
/// Up to this many nodes, "unfold all" opens everything at once.
constexpr int kUnfoldAtOnce = 600;

const QString kRootKey = QStringLiteral("h:");

bool isMark(NodeKind kind)
{
    return kind == NodeKind::Note || kind == NodeKind::Highlight;
}

QString keyOf(const Node &node, const QString &path)
{
    return isMark(node.kind) ? QStringLiteral("a:") + node.annotationId : QStringLiteral("h:") + path;
}

QString childPath(const QString &path, int index)
{
    return path.isEmpty() ? QString::number(index) : path + QLatin1Char('/') + QString::number(index);
}

/// Calls `visit(node, path, depth)` for every node below `node`, parents first.
template <typename Visit>
void walk(const Node &node, const QString &path, int depth, const Visit &visit)
{
    for (int i = 0; i < node.children.size(); ++i) {
        const QString p = childPath(path, i);
        visit(node.children[i], p, depth + 1);
        walk(node.children[i], p, depth + 1, visit);
    }
}

int descendants(const Node &node)
{
    int count = int(node.children.size());
    for (const Node &child : node.children)
        count += descendants(child);
    return count;
}

/// A rect of `size` against the outer edge of `anchor`, where a child joins it.
QRectF docked(const QSizeF &size, const QRectF &anchor, bool leftSide)
{
    const double x = leftSide ? anchor.left() - size.width() : anchor.right();
    return QRectF(QPointF(x, anchor.center().y() - size.height() / 2.0), size);
}

QRectF mix(const QRectF &a, const QRectF &b, double t)
{
    return QRectF(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t,
                  a.width() + (b.width() - a.width()) * t, a.height() + (b.height() - a.height()) * t);
}

QFont fontOf(int pixelSize, QFont::Weight weight)
{
    QFont font = QGuiApplication::font();
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    return font;
}

// Top-level branches keep the side they first took, so unfolding one never sends another across
// the map. Each side is then stacked again around the root, as the core layout stacks it.
void keepSides(mindmap::Layout &layout, const QVector<QString> &keys, QHash<QString, bool> &sides, double gap)
{
    struct Branch {
        int begin = 0;
        int end = 0;
        double top = 0.0;
        double bottom = 0.0;
    };
    QVector<Branch> right;
    QVector<Branch> left;
    QVector<mindmap::Placed> &nodes = layout.nodes;
    // Nodes come depth first, so each top-level branch is one run of them.
    for (int begin = 1; begin < nodes.size();) {
        int end = begin + 1;
        while (end < nodes.size() && nodes[end].parent != 0)
            ++end;
        if (!sides.contains(keys[begin]))
            sides.insert(keys[begin], nodes[begin].leftSide);
        const bool leftSide = sides.value(keys[begin]);
        Branch branch{begin, end, nodes[begin].rect.top(), nodes[begin].rect.bottom()};
        for (int i = begin; i < end; ++i) {
            QRectF &r = nodes[i].rect;
            if (nodes[i].leftSide != leftSide) {
                r.moveLeft(-r.right()); // the root is centred on x = 0
                nodes[i].leftSide = leftSide;
            }
            branch.top = std::min(branch.top, r.top());
            branch.bottom = std::max(branch.bottom, r.bottom());
        }
        (leftSide ? left : right).append(branch);
        begin = end;
    }
    for (const QVector<Branch> *side : {&right, &left}) {
        double total = side->isEmpty() ? 0.0 : gap * double(side->size() - 1);
        for (const Branch &b : *side)
            total += b.bottom - b.top;
        double y = -total / 2.0;
        for (const Branch &b : *side) {
            for (int i = b.begin; i < b.end; ++i)
                nodes[i].rect.translate(0.0, y - b.top);
            y += b.bottom - b.top + gap;
        }
    }
    QRectF bounds = nodes.isEmpty() ? QRectF() : nodes[0].rect;
    for (const mindmap::Placed &p : std::as_const(nodes))
        bounds = bounds.united(p.rect);
    layout.bounds = bounds;
}

} // namespace

MindMapModel::MindMapModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_rootFont(fontOf(kRootFont, QFont::DemiBold))
    , m_branchFont(fontOf(kBranchFont, QFont::DemiBold))
    , m_topicFont(fontOf(kTopicFont, QFont::Medium))
    , m_subtopicFont(fontOf(kTopicFont, QFont::Normal))
    , m_markFont(fontOf(kMarkFont, QFont::Normal))
{
    m_motion.setStartValue(0.0);
    m_motion.setEndValue(1.0);
    m_motion.setDuration(160);
    m_motion.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_motion, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_progress = value.toDouble();
        emit progressChanged();
    });
    connect(&m_motion, &QVariantAnimation::finished, this, &MindMapModel::settle);

    // Edits and quotes arrive in bursts. One rebuild follows each burst.
    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(0);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &MindMapModel::rebuild);

    connect(&m_guess, &QFutureWatcher<QVector<OutlineNode>>::finished, this, [this] {
        if (m_guess.isCanceled())
            return;
        m_outline = m_guess.result();
        m_guessed = true;
        m_headingsKnown = true;
        rebuild();
    });
}

MindMapModel::~MindMapModel() = default;

void MindMapModel::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    if (m_session) {
        m_session->disconnect(this);
        if (m_session->text())
            m_session->text()->disconnect(this);
    }
    beginResetModel();
    m_session = session;
    m_rows.clear();
    m_rowOfKey.clear();
    m_headingsKnown = false;
    m_foldChosen = false;
    m_folded.clear();
    m_leftSide.clear();
    m_selectedKey.clear();
    endResetModel();
    if (session) {
        connect(session, &DocumentSession::statusChanged, this, &MindMapModel::refresh);
        connect(session, &DocumentSession::annotationsChanged, this, &MindMapModel::scheduleRebuild);
        connect(session, &DocumentSession::annotationsReset, this, &MindMapModel::scheduleRebuild);
        connect(session, &DocumentSession::quotesChanged, this, &MindMapModel::scheduleRebuild);
    }
    emit sessionChanged();
    refresh();
}

void MindMapModel::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void MindMapModel::refresh()
{
    if (!m_session)
        return setState(State::Opening);
    switch (m_session->status()) {
    case DocumentSession::Status::Loading: return setState(State::Opening);
    case DocumentSession::Status::NeedsPassword: return setState(State::Locked);
    case DocumentSession::Status::Failed: return setState(State::Failed);
    case DocumentSession::Status::Ready: break;
    }
    if (m_headingsKnown)
        scheduleRebuild();
    else
        findHeadings();
}

void MindMapModel::findHeadings()
{
    if (m_headingsKnown || !m_session || m_session->status() != DocumentSession::Status::Ready)
        return;
    if (!m_session->outline().isEmpty()) {
        m_outline = m_session->outline();
        m_guessed = false;
        m_headingsKnown = true;
        rebuild();
        return;
    }
    // With no outline of its own, headings are told from body text, which needs every page.
    TextIndex *index = m_session->text();
    if (!index)
        return;
    setState(State::Reading);
    if (m_guess.isRunning())
        return;
    if (!index->isComplete()) {
        connect(index, &TextIndex::progressChanged, this, &MindMapModel::findHeadings, Qt::UniqueConnection);
        index->indexAll();
        return;
    }
    disconnect(index, &TextIndex::progressChanged, this, &MindMapModel::findHeadings);
    // The guess reads every page's text. On a long book that takes a while, so not here.
    m_guess.setFuture(QtConcurrent::run([pages = index->slimPages()] { return text::detectOutline(pages); }));
}

void MindMapModel::scheduleRebuild()
{
    if (m_headingsKnown)
        m_rebuildTimer.start();
}

void MindMapModel::rebuild()
{
    m_rebuildTimer.stop();
    if (!m_session || !m_headingsKnown || m_session->status() != DocumentSession::Status::Ready)
        return;

    QVector<mindmap::Marked> marked;
    for (const Annotation &a : m_session->annotations())
        marked.append({a, m_session->quote(a.id)});
    m_root = mindmap::build(m_session->title(), m_outline, marked);
    m_sizes.clear();

    // What the hover card shows in full: the core shortens titles.
    QHash<QString, std::pair<QString, QString>> words;
    for (const mindmap::Marked &m : std::as_const(marked)) {
        const QString quote = clipped(m.quote.simplified(), kDescriptionChars);
        const QString text = clipped(m.annotation.text.trimmed(), kDescriptionChars);
        if (m.annotation.isTextMarkup())
            words.insert(m.annotation.id, quote.isEmpty() ? std::pair{text, QString()} : std::pair{quote, text});
        else
            words.insert(m.annotation.id, {text.isEmpty() ? quote : text, QString()});
    }

    m_headingCount = m_highlightCount = m_noteCount = 0;
    QSet<QString> foldable;
    auto visit = [&](Node &node, const QString &path, auto &self) -> void {
        for (int i = 0; i < node.children.size(); ++i) {
            Node &child = node.children[i];
            const QString p = childPath(path, i);
            if (child.kind == NodeKind::Heading)
                ++m_headingCount;
            else if (child.kind == NodeKind::Highlight)
                ++m_highlightCount;
            else
                ++m_noteCount;
            if (!child.children.isEmpty())
                foldable.insert(p);
            if (isMark(child.kind) && child.title.isEmpty()) {
                child.title = child.kind == NodeKind::Highlight ? tr("Highlight on page %1").arg(child.page + 1)
                                                                : tr("Note on page %1").arg(child.page + 1);
            }
            self(child, p, self);
        }
    };
    visit(m_root, QString(), visit);
    m_markWords = std::move(words);

    if (!m_foldChosen) {
        foldToFit();
        m_foldChosen = true;
    }
    m_folded.intersect(foldable);
    emit treeChanged();
    // Laid out before the state turns Ready, so the view has bounds to fit.
    const int selected = selectedRow();
    arrange(selected >= 0 && !m_rows[selected].leaving ? m_selectedKey : kRootKey);
    emit stateChanged(); // `guessed` may have changed with the headings
    setState(m_root.children.isEmpty() ? State::Empty : State::Ready);
    // Quotes come in as their pages are read; quotesChanged() then rebuilds once more.
    m_session->resolveQuotes();
}

void MindMapModel::foldToFit()
{
    QVector<int> perDepth(2, 0);
    walk(m_root, QString(), 0, [&](const Node &, const QString &, int depth) {
        if (perDepth.size() <= depth)
            perDepth.resize(depth + 1);
        ++perDepth[depth];
    });
    int deepest = 1;
    for (int shown = perDepth[1]; deepest + 1 < perDepth.size(); ++deepest) {
        shown += perDepth[deepest + 1];
        if (shown > kOpeningNodes)
            break;
    }
    m_folded.clear();
    walk(m_root, QString(), 0, [&](const Node &node, const QString &path, int depth) {
        if (depth == deepest && !node.children.isEmpty())
            m_folded.insert(path);
    });
}

QSizeF MindMapModel::measure(const Node &node, int depth)
{
    if (const auto known = m_sizes.constFind(&node); known != m_sizes.cend())
        return *known;
    auto advance = [](const QFont &font, const QString &text, double limit) {
        return std::min(std::ceil(QFontMetricsF(font).horizontalAdvance(text)) + 1.0, limit);
    };
    QSizeF size;
    if (node.kind == NodeKind::Root) {
        size = {2 * kRootPadding + kRootIcon + kRootGap + advance(m_rootFont, node.title, kRootMaxText), kRootHeight};
    } else if (node.kind == NodeKind::Heading && depth == 1) {
        size = {2 * kBranchPadding + advance(m_branchFont, node.title, kBranchMaxText), kBranchHeight};
    } else if (node.kind == NodeKind::Heading) {
        const QFont &font = depth == 2 ? m_topicFont : m_subtopicFont;
        size = {2 * kTopicPadding + advance(font, node.title, kTopicMaxText), kTopicHeight};
    } else {
        const QFontMetricsF metrics(m_markFont);
        const QRectF wrapped = metrics.boundingRect(QRectF(0, 0, kMarkMaxText, 1e6), Qt::TextWordWrap, node.title);
        const int lines = std::clamp(int(std::lround(wrapped.height() / metrics.height())), 1, kMarkMaxLines);
        const double width = lines > 1 ? kMarkMaxText : advance(m_markFont, node.title, kMarkMaxText);
        size = {2 * kMarkPaddingX + kMarkIcon + kMarkGap + width, 2 * kMarkPaddingY + std::ceil(lines * metrics.height())};
    }
    m_sizes.insert(&node, size);
    return size;
}

void MindMapModel::arrange(const QString &anchorKey)
{
    mindmap::Layout layout = mindmap::layout(
        m_root, [this](const Node &node, int depth) { return measure(node, depth); }, m_folded,
        mindmap::LayoutOptions{kLevelGap, kSiblingGap});
    const int count = int(layout.nodes.size());
    QVector<QString> keys(count);
    QHash<QString, int> placedOf;
    for (int i = 0; i < count; ++i) {
        keys[i] = keyOf(*layout.nodes[i].node, layout.nodes[i].path);
        placedOf.insert(keys[i], i);
    }
    keepSides(layout, keys, m_leftSide, kSiblingGap);

    // The anchor keeps its place and the map moves around it.
    QPointF shift;
    const QString anchor = placedOf.contains(anchorKey) && m_rowOfKey.contains(anchorKey) ? anchorKey : kRootKey;
    if (const int row = m_rowOfKey.value(anchor, -1); row >= 0)
        shift = m_rows[row].to.center() - layout.nodes[placedOf.value(anchor)].rect.center();
    for (mindmap::Placed &p : layout.nodes)
        p.rect.translate(shift);
    m_bounds = layout.bounds.translated(shift);

    auto fill = [&](Row &row, int i) {
        const mindmap::Placed &p = layout.nodes[i];
        const Node &node = *p.node;
        row.key = keys[i];
        row.parentKey = p.parent >= 0 ? keys[p.parent] : QString();
        row.kind = node.kind;
        row.title = node.title;
        const auto words = m_markWords.value(node.annotationId);
        row.fullText = isMark(node.kind) ? words.first : node.title;
        row.comment = words.second;
        row.page = node.page;
        row.top = node.top;
        row.color = node.color;
        row.depth = p.depth;
        row.branch = p.branch;
        row.leftSide = p.leftSide;
        row.hasChildren = p.hasChildren;
        row.folded = p.collapsed;
        row.hiddenCount = p.collapsed ? descendants(node) : 0;
        row.to = p.rect;
        row.toOpacity = 1.0;
        row.leaving = false;
    };

    const bool first = m_rows.isEmpty();
    QVector<QRectF> now(m_rows.size());
    for (int r = 0; r < m_rows.size(); ++r) {
        now[r] = currentRect(m_rows[r]);
        m_rows[r].fromOpacity = currentOpacity(m_rows[r]);
        m_rows[r].from = now[r];
    }
    for (Row &row : m_rows) {
        if (const int i = placedOf.value(row.key, -1); i >= 0) {
            fill(row, i);
            continue;
        }
        // Folded away: it slides into the nearest node that stays, and fades.
        QString ancestor = row.parentKey;
        while (!placedOf.contains(ancestor))
            ancestor = m_rows[m_rowOfKey.value(ancestor)].parentKey;
        row.to = docked(row.from.size(), layout.nodes[placedOf.value(ancestor)].rect, row.leftSide);
        row.toOpacity = 0.0;
        row.leaving = true;
    }
    QVector<Row> added;
    for (int i = 0; i < count; ++i) {
        if (m_rowOfKey.contains(keys[i]))
            continue;
        Row row;
        fill(row, i);
        row.from = row.to;
        row.fromOpacity = first ? 1.0 : 0.0;
        // A new node grows out of the nearest node that was already on the map.
        int origin = layout.nodes[i].parent;
        while (origin >= 0 && !m_rowOfKey.contains(keys[origin]))
            origin = layout.nodes[origin].parent;
        if (origin >= 0)
            row.from = docked(row.to.size(), now[m_rowOfKey.value(keys[origin])], row.leftSide);
        added.append(row);
    }

    // The selection follows a folded node into the branch that hides it.
    if (!m_selectedKey.isEmpty() && !placedOf.contains(m_selectedKey)) {
        QString key = m_selectedKey;
        while (m_rowOfKey.contains(key) && !placedOf.contains(key))
            key = m_rows[m_rowOfKey.value(key)].parentKey;
        m_selectedKey = placedOf.contains(key) ? key : QString();
    }

    m_progress = first ? 1.0 : 0.0;
    reindex();
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1));
    if (!added.isEmpty()) {
        beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + added.size()) - 1);
        m_rows += added;
        reindex();
        endInsertRows();
    }
    emit arranged();
    emit selectionChanged();
    emit progressChanged();
    m_motion.stop();
    if (first || m_motion.duration() <= 0)
        settle();
    else
        m_motion.start();
}

void MindMapModel::reindex()
{
    m_rowOfKey.clear();
    for (int r = 0; r < m_rows.size(); ++r)
        m_rowOfKey.insert(m_rows[r].key, r);
    for (Row &row : m_rows)
        row.parentRow = m_rowOfKey.value(row.parentKey, -1);
}

void MindMapModel::settle()
{
    m_progress = 1.0;
    for (Row &row : m_rows) {
        row.from = row.to;
        row.fromOpacity = row.toOpacity;
    }
    bool removed = false;
    for (int end = int(m_rows.size()) - 1; end >= 0;) {
        if (!m_rows[end].leaving) {
            --end;
            continue;
        }
        int begin = end;
        while (begin > 0 && m_rows[begin - 1].leaving)
            --begin;
        beginRemoveRows({}, begin, end);
        m_rows.remove(begin, end - begin + 1);
        reindex();
        endRemoveRows();
        removed = true;
        end = begin - 1;
    }
    emit progressChanged();
    if (removed)
        emit selectionChanged();
}

QRectF MindMapModel::currentRect(const Row &row) const
{
    return m_progress >= 1.0 ? row.to : mix(row.from, row.to, m_progress);
}

double MindMapModel::currentOpacity(const Row &row) const
{
    return row.fromOpacity + (row.toOpacity - row.fromOpacity) * m_progress;
}

int MindMapModel::nodeCount() const
{
    return int(std::count_if(m_rows.cbegin(), m_rows.cend(), [](const Row &row) { return !row.leaving; }));
}

bool MindMapModel::canFold() const
{
    return std::any_of(m_rows.cbegin(), m_rows.cend(), [](const Row &row) {
        return !row.leaving && row.depth > 0 && row.hasChildren && !row.folded;
    });
}

void MindMapModel::setDuration(int ms)
{
    if (m_motion.duration() == ms)
        return;
    m_motion.setDuration(std::max(0, ms));
    emit durationChanged();
}

QVariantMap MindMapModel::metrics() const
{
    return {
        {QStringLiteral("rootFont"), kRootFont},           {QStringLiteral("branchFont"), kBranchFont},
        {QStringLiteral("topicFont"), kTopicFont},         {QStringLiteral("markFont"), kMarkFont},
        {QStringLiteral("rootPadding"), kRootPadding},     {QStringLiteral("rootIcon"), kRootIcon},
        {QStringLiteral("rootGap"), kRootGap},             {QStringLiteral("branchPadding"), kBranchPadding},
        {QStringLiteral("topicPadding"), kTopicPadding},   {QStringLiteral("markPaddingX"), kMarkPaddingX},
        {QStringLiteral("markPaddingY"), kMarkPaddingY},   {QStringLiteral("markIcon"), kMarkIcon},
        {QStringLiteral("markGap"), kMarkGap},             {QStringLiteral("markMaxLines"), kMarkMaxLines},
        {QStringLiteral("levelGap"), kLevelGap},
    };
}

int MindMapModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant MindMapModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case KindRole:
        switch (row.kind) {
        case NodeKind::Root: return QStringLiteral("root");
        case NodeKind::Heading: return QStringLiteral("heading");
        case NodeKind::Note: return QStringLiteral("note");
        case NodeKind::Highlight: return QStringLiteral("highlight");
        }
        return {};
    case TitleRole: return row.title;
    case FullTextRole: return row.fullText;
    case CommentRole: return row.comment;
    case PageRole: return row.page;
    case OffsetRole: return row.top;
    case DepthRole: return row.depth;
    case BranchRole: return row.branch;
    case LeftSideRole: return row.leftSide;
    case HasChildrenRole: return row.hasChildren;
    case FoldedRole: return row.folded;
    case HiddenCountRole: return row.hiddenCount;
    case MarkColorRole: return row.color.isValid() ? row.color : QColor(Qt::transparent);
    case FromRectRole: return row.from;
    case ToRectRole: return row.to;
    case FromOpacityRole: return row.fromOpacity;
    case ToOpacityRole: return row.toOpacity;
    }
    return {};
}

QHash<int, QByteArray> MindMapModel::roleNames() const
{
    return {{KindRole, "kind"},           {TitleRole, "title"},         {FullTextRole, "fullText"},
            {CommentRole, "comment"},     {PageRole, "page"},           {OffsetRole, "offset"},
            {DepthRole, "depth"},         {BranchRole, "branch"},       {LeftSideRole, "leftSide"},
            {HasChildrenRole, "hasChildren"}, {FoldedRole, "folded"},   {HiddenCountRole, "hiddenCount"},
            {MarkColorRole, "markColor"}, {FromRectRole, "fromRect"},   {ToRectRole, "toRect"},
            {FromOpacityRole, "fromOpacity"}, {ToOpacityRole, "toOpacity"}};
}

void MindMapModel::toggle(int row)
{
    if (row < 0 || row >= m_rows.size())
        return;
    const Row &target = m_rows[row];
    if (target.leaving || !target.hasChildren || target.kind == NodeKind::Root)
        return;
    const QString path = target.key.mid(2);
    if (!m_folded.remove(path))
        m_folded.insert(path);
    arrange(target.key);
}

void MindMapModel::foldAll()
{
    walk(m_root, QString(), 0, [this](const Node &node, const QString &path, int) {
        if (!node.children.isEmpty())
            m_folded.insert(path);
    });
    arrange(kRootKey);
}

bool MindMapModel::unfoldsByLevel() const
{
    return m_headingCount + m_highlightCount + m_noteCount > kUnfoldAtOnce;
}

void MindMapModel::unfoldAll()
{
    if (!unfoldsByLevel()) {
        m_folded.clear();
        arrange(kRootKey);
        return;
    }
    // Thousands of nodes take seconds to build in one go, and nobody reads them at once. A
    // large map opens its shallowest folded level, and what that reveals stays folded.
    int shallowest = std::numeric_limits<int>::max();
    walk(m_root, QString(), 0, [&](const Node &, const QString &path, int depth) {
        if (m_folded.contains(path))
            shallowest = std::min(shallowest, depth);
    });
    QSet<QString> opened;
    walk(m_root, QString(), 0, [&](const Node &node, const QString &path, int depth) {
        if (depth == shallowest && m_folded.remove(path))
            opened.insert(path);
        else if (depth == shallowest + 1 && !node.children.isEmpty()
                 && opened.contains(path.left(path.lastIndexOf(QLatin1Char('/')))))
            m_folded.insert(path);
    });
    arrange(kRootKey);
}

void MindMapModel::setSelectedKey(const QString &key)
{
    if (m_selectedKey == key)
        return;
    m_selectedKey = key;
    emit selectionChanged();
}

void MindMapModel::select(int row)
{
    setSelectedKey(row >= 0 && row < m_rows.size() && !m_rows[row].leaving ? m_rows[row].key : QString());
}

void MindMapModel::navigate(Direction direction)
{
    const int current = selectedRow();
    if (current < 0) {
        setSelectedKey(m_rowOfKey.contains(kRootKey) ? kRootKey : QString());
        return;
    }
    const Row &from = m_rows[current];
    const QPointF centre = from.to.center();
    int best = -1;
    double bestDistance = 0.0;
    auto consider = [&](int r, double distance) {
        if (best < 0 || distance < bestDistance) {
            best = r;
            bestDistance = distance;
        }
    };

    if (direction == Direction::Left || direction == Direction::Right) {
        const bool towardLeft = direction == Direction::Left;
        if (from.depth > 0 && from.leftSide != towardLeft)
            return select(from.parentRow);
        if (from.hasChildren && from.folded)
            return toggle(current);
        for (int r = 0; r < m_rows.size(); ++r) {
            const Row &row = m_rows[r];
            if (!row.leaving && row.parentRow == current && row.leftSide == towardLeft)
                consider(r, std::abs(row.to.center().y() - centre.y()));
        }
    } else if (from.depth > 0) {
        const double sign = direction == Direction::Up ? -1.0 : 1.0;
        for (int r = 0; r < m_rows.size(); ++r) {
            const Row &row = m_rows[r];
            const double dy = (row.to.center().y() - centre.y()) * sign;
            if (r != current && !row.leaving && row.depth == from.depth && row.leftSide == from.leftSide && dy > 0.5)
                consider(r, dy + std::abs(row.to.center().x() - centre.x()) * 0.01);
        }
    }
    if (best >= 0)
        select(best);
}

void MindMapModel::open(int row)
{
    if (!m_session || row < 0 || row >= m_rows.size())
        return;
    const Row &target = m_rows[row];
    App::instance()->showInDocument(m_session, std::max(0, target.page), target.page >= 0 ? target.top : 0.0);
}

QRectF MindMapModel::targetRect(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows[row].to : QRectF();
}

QString MindMapModel::markdown() const
{
    return m_state == State::Ready || m_state == State::Empty ? mindmap::toMarkdown(m_root) : QString();
}

} // namespace lectern
