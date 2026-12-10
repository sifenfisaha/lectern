// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/models.h"

#include "core/text_index.h"
#include "text/page_text.h"

namespace lectern {

QString annotationKindName(AnnotationKind kind)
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

QVector<OutlineNode> outlineOf(const DocumentSession *session, bool *guessed)
{
    if (guessed)
        *guessed = false;
    if (!session || session->status() != DocumentSession::Status::Ready)
        return {};
    if (!session->outline().isEmpty())
        return session->outline();
    if (guessed)
        *guessed = true;
    return session->text() ? text::detectOutline(session->text()->slimPages()) : QVector<OutlineNode>();
}

namespace {

// Where an annotation starts on its page, for reading order.
double topOf(const Annotation &annotation)
{
    if (!annotation.rects.isEmpty())
        return annotation.rects.first().top();
    if (!annotation.strokes.isEmpty() && !annotation.strokes.first().isEmpty())
        return annotation.strokes.first().first().y();
    return annotation.position.y();
}

} // namespace

// ---- OutlineModel ------------------------------------------------------------------------

void OutlineModel::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    if (m_session)
        m_session->disconnect(this);
    m_session = session;
    if (session)
        connect(session, &DocumentSession::statusChanged, this, &OutlineModel::rebuild);
    emit sessionChanged();
    rebuild();
}

void OutlineModel::setWanted(bool wanted)
{
    if (m_wanted == wanted)
        return;
    m_wanted = wanted;
    emit wantedChanged();
    if (wanted && m_pending && m_session && m_session->text())
        m_session->text()->indexAll();
}

void OutlineModel::textProgressed()
{
    if (m_pending && m_session && m_session->text() && m_session->text()->isComplete())
        rebuild();
}

void OutlineModel::flatten(const QVector<OutlineNode> &nodes, int depth)
{
    for (const OutlineNode &node : nodes) {
        const int at = int(m_entries.size());
        m_entries.append({node.title.simplified(), node.uri, node.page, node.top, depth, 0, false});
        flatten(node.children, depth + 1);
        m_entries[at].descendants = int(m_entries.size()) - at - 1;
    }
}

void OutlineModel::rebuild()
{
    beginResetModel();
    m_entries.clear();
    m_visible.clear();
    m_guessed = false;
    m_pending = false;
    if (m_session && m_session->status() == DocumentSession::Status::Ready) {
        TextIndex *text = m_session->text();
        if (m_session->outline().isEmpty() && text && !text->isComplete()) {
            // Headings can only be told from body text once every page has been read.
            m_pending = true;
            connect(text, &TextIndex::progressChanged, this, &OutlineModel::textProgressed, Qt::UniqueConnection);
            if (m_wanted)
                text->indexAll();
        } else {
            flatten(outlineOf(m_session, &m_guessed), 0);
        }
    }
    // A short outline opens fully. A long one opens level by level while it stays readable.
    for (int depth = 0; depth < 8; ++depth) {
        int shown = 0;
        for (const Entry &entry : std::as_const(m_entries))
            shown += entry.depth <= depth + 1;
        if (shown > 60 && depth > 0)
            break;
        for (Entry &entry : m_entries) {
            if (entry.depth == depth)
                entry.expanded = entry.descendants > 0;
        }
        if (shown > 60)
            break;
    }
    for (int i = 0; i < m_entries.size();) {
        m_visible.append(i);
        i += m_entries[i].expanded ? 1 : m_entries[i].descendants + 1;
    }
    endResetModel();
    emit countChanged();
    emit sourceChanged();
}

int OutlineModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_visible.size());
}

QVariant OutlineModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_visible.size())
        return {};
    const Entry &entry = m_entries.at(m_visible.at(index.row()));
    switch (role) {
    case TitleRole: return entry.title;
    case PageRole: return entry.page;
    case TopRole: return entry.top;
    case DepthRole: return entry.depth;
    case HasChildrenRole: return entry.descendants > 0;
    case ExpandedRole: return entry.expanded;
    case UriRole: return entry.uri;
    }
    return {};
}

QHash<int, QByteArray> OutlineModel::roleNames() const
{
    return {{TitleRole, "title"},     {PageRole, "page"},         {TopRole, "offset"}, {DepthRole, "depth"},
            {HasChildrenRole, "hasChildren"}, {ExpandedRole, "expanded"}, {UriRole, "uri"}};
}

QVector<int> OutlineModel::visibleUnder(int entry) const
{
    QVector<int> shown;
    const int end = entry + m_entries[entry].descendants + 1;
    for (int i = entry + 1; i < end;) {
        shown.append(i);
        i += m_entries[i].expanded ? 1 : m_entries[i].descendants + 1;
    }
    return shown;
}

void OutlineModel::toggle(int row)
{
    if (row < 0 || row >= m_visible.size())
        return;
    const int at = m_visible.at(row);
    Entry &entry = m_entries[at];
    if (entry.descendants == 0)
        return;
    if (entry.expanded) {
        const int shown = int(visibleUnder(at).size());
        beginRemoveRows({}, row + 1, row + shown);
        m_visible.remove(row + 1, shown);
        entry.expanded = false;
        endRemoveRows();
    } else {
        entry.expanded = true;
        const QVector<int> shown = visibleUnder(at);
        beginInsertRows({}, row + 1, row + int(shown.size()));
        for (int i = 0; i < shown.size(); ++i)
            m_visible.insert(row + 1 + i, shown.at(i));
        endInsertRows();
    }
    emit dataChanged(index(row), index(row), {ExpandedRole});
    emit countChanged();
}

int OutlineModel::rowFor(int page) const
{
    int found = -1;
    for (int row = 0; row < m_visible.size(); ++row) {
        const int start = m_entries.at(m_visible.at(row)).page;
        if (start >= 0 && start <= page)
            found = row;
    }
    return found;
}

// ---- AnnotationModel ---------------------------------------------------------------------

void AnnotationModel::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    if (m_session)
        m_session->disconnect(this);
    m_session = session;
    if (session) {
        connect(session, &DocumentSession::annotationsChanged, this, &AnnotationModel::rebuild);
        connect(session, &DocumentSession::annotationsReset, this, &AnnotationModel::rebuild);
        connect(session, &DocumentSession::quotesChanged, this, [this] {
            if (!m_rows.isEmpty())
                emit dataChanged(index(0), index(int(m_rows.size()) - 1), {QuoteRole});
        });
    }
    emit sessionChanged();
    rebuild();
}

void AnnotationModel::rebuild()
{
    beginResetModel();
    m_rows = m_session ? m_session->annotations() : QVector<Annotation>();
    std::stable_sort(m_rows.begin(), m_rows.end(), [](const Annotation &a, const Annotation &b) {
        return a.page != b.page ? a.page < b.page : topOf(a) < topOf(b);
    });
    endResetModel();
    emit countChanged();
    if (m_session)
        m_session->resolveQuotes();
}

int AnnotationModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant AnnotationModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Annotation &annotation = m_rows.at(index.row());
    switch (role) {
    case IdRole: return annotation.id;
    case KindRole: return annotationKindName(annotation.kind);
    case PageRole: return annotation.page;
    case ColorRole: return annotation.color;
    // A row shows a few lines. The note is edited, and the quote copied, from the popover.
    case TextRole: return clipped(annotation.text, kExcerptChars);
    case QuoteRole: return m_session ? clipped(m_session->quote(annotation.id), kExcerptChars) : QString();
    case TopRole: return topOf(annotation);
    }
    return {};
}

QHash<int, QByteArray> AnnotationModel::roleNames() const
{
    return {{IdRole, "annotationId"}, {KindRole, "kind"}, {PageRole, "page"}, {ColorRole, "color"},
            {TextRole, "note"},       {QuoteRole, "quote"}, {TopRole, "offset"}};
}

} // namespace lectern
