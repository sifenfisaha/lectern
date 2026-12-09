// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/search_controller.h"

#include "core/pdf_view.h"
#include "core/text_index.h"

#include <QElapsedTimer>

namespace lectern {

namespace {
constexpr int kMaxMatches = 5000;
const QString kLayer = QStringLiteral("search");
const QString kCurrentLayer = QStringLiteral("search-current");
} // namespace

SearchController::SearchController(QObject *parent) : QAbstractListModel(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(110);
    connect(&m_debounce, &QTimer::timeout, this, &SearchController::restart);
    m_worker.setInterval(0);
    connect(&m_worker, &QTimer::timeout, this, &SearchController::work);
}

SearchController::~SearchController()
{
    if (m_view) {
        m_view->clearMarks(kLayer);
        m_view->clearMarks(kCurrentLayer);
    }
}

void SearchController::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    if (m_session) {
        m_session->disconnect(this);
        if (m_session->text())
            m_session->text()->disconnect(this);
    }
    m_session = session;
    if (session)
        connect(session, &DocumentSession::statusChanged, this, &SearchController::restart);
    emit sessionChanged();
    restart();
}

void SearchController::setView(PdfView *view)
{
    if (m_view == view)
        return;
    m_view = view;
    emit viewChanged();
    updateMarks();
}

void SearchController::setQuery(const QString &query)
{
    if (m_query == query)
        return;
    m_query = query;
    emit queryChanged();
    m_debounce.start();
}

void SearchController::setCaseSensitive(bool on)
{
    if (m_options.caseSensitive == on)
        return;
    m_options.caseSensitive = on;
    emit optionsChanged();
    restart();
}

void SearchController::setWholeWord(bool on)
{
    if (m_options.wholeWord == on)
        return;
    m_options.wholeWord = on;
    emit optionsChanged();
    restart();
}

void SearchController::setRegex(bool on)
{
    if (m_options.regex == on)
        return;
    m_options.regex = on;
    emit optionsChanged();
    restart();
}

void SearchController::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void SearchController::restart()
{
    m_debounce.stop();
    m_worker.stop();
    // Drop the current match before the rows go, so a list bound to it never asks for a row
    // that is no longer there.
    if (m_current != -1) {
        m_current = -1;
        emit currentChanged();
    }
    beginResetModel();
    m_matches.clear();
    endResetModel();
    m_truncated = false;
    m_pattern.reset();
    m_nextPage = 0;
    m_pickFirst = true;
    emit countChanged();

    QString error;
    if (!m_query.isEmpty()) {
        auto compiled = search::Pattern::compile(m_query, m_options);
        if (compiled)
            m_pattern = std::move(*compiled);
        else
            error = compiled.error();
    }
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
    updateMarks();

    TextIndex *text = m_session ? m_session->text() : nullptr;
    if (!m_pattern || !text) {
        setBusy(false);
        return;
    }
    connect(text, &TextIndex::pageIndexed, this, &SearchController::pageIndexed, Qt::UniqueConnection);
    text->indexAll();
    setBusy(true);
    m_worker.start();
}

// Searches pages for a few milliseconds, then yields so the window keeps drawing.
void SearchController::work()
{
    TextIndex *text = m_session ? m_session->text() : nullptr;
    if (!m_pattern || !text) {
        m_worker.stop();
        setBusy(false);
        return;
    }
    QElapsedTimer clock;
    clock.start();
    const int before = int(m_matches.size());
    while (m_nextPage < text->pageCount() && clock.elapsed() < 6 && !m_truncated) {
        // A page that has not been read yet is searched when pageIndexed() reports it.
        if (text->slim(m_nextPage))
            searchPage(m_nextPage);
        ++m_nextPage;
    }
    if (m_matches.size() != before)
        emit countChanged();

    const bool done = m_nextPage >= text->pageCount() || m_truncated;
    if (m_pickFirst && !m_matches.isEmpty()) {
        // Start from where the reader is, as a person scanning the page would.
        const int from = m_view ? m_view->currentPage() : 0;
        int pick = -1;
        for (int row = 0; row < m_matches.size(); ++row) {
            if (m_matches.at(row).range.page >= from) {
                pick = row;
                break;
            }
        }
        if (pick < 0 && done)
            pick = 0;
        if (pick >= 0) {
            m_pickFirst = false;
            setCurrent(pick, true);
        }
    }
    if (m_marksDirty)
        updateMarks();
    if (done) {
        m_worker.stop();
        setBusy(!m_truncated && !text->isComplete());
    }
}

void SearchController::searchPage(PageIndex page)
{
    const PageTextPtr slim = m_session->text()->slim(page);
    if (!slim || !m_pattern)
        return;
    const QVector<TextRange> found = m_pattern->findAll(*slim);
    if (found.isEmpty())
        return;
    // Pages usually arrive in order, so the place to insert is usually the end.
    int at = int(m_matches.size());
    while (at > 0 && m_matches.at(at - 1).range.page > page)
        --at;
    const int room = kMaxMatches - int(m_matches.size());
    const int taken = std::min(int(found.size()), room);
    if (taken < found.size())
        m_truncated = true;
    if (taken <= 0)
        return;
    beginInsertRows({}, at, at + taken - 1);
    for (int i = 0; i < taken; ++i)
        m_matches.insert(at + i, {found.at(i), search::snippetFor(*slim, found.at(i))});
    endInsertRows();
    if (m_current >= at) {
        m_current += taken;
        emit currentChanged();
    }
    m_marksDirty = true;
}

void SearchController::pageIndexed(int page)
{
    TextIndex *text = m_session ? m_session->text() : nullptr;
    if (!m_pattern || !text)
        return;
    // Pages the worker has not reached yet are searched by the worker.
    if (page < m_nextPage && !m_truncated) {
        const int before = int(m_matches.size());
        searchPage(page);
        if (m_matches.size() != before) {
            emit countChanged();
            if (m_pickFirst && !m_worker.isActive()) {
                m_pickFirst = false;
                setCurrent(0, true);
            }
            updateMarks();
        }
    }
    if (!m_worker.isActive())
        setBusy(!m_truncated && !text->isComplete());
}

void SearchController::updateMarks()
{
    m_marksDirty = false;
    if (!m_view)
        return;
    QVector<TextRange> ranges;
    ranges.reserve(m_matches.size());
    for (const Match &match : std::as_const(m_matches))
        ranges.append(match.range);
    m_view->setMarks(kLayer, ranges, m_matchColor);
    if (m_current >= 0 && m_current < m_matches.size())
        m_view->setMarks(kCurrentLayer, {m_matches.at(m_current).range}, m_currentColor);
    else
        m_view->clearMarks(kCurrentLayer);
}

void SearchController::setCurrent(int row, bool reveal)
{
    if (row < 0 || row >= m_matches.size())
        return;
    if (m_current != row) {
        m_current = row;
        emit currentChanged();
    }
    if (m_view) {
        m_view->setMarks(kCurrentLayer, {m_matches.at(row).range}, m_currentColor);
        if (reveal)
            m_view->reveal(m_matches.at(row).range);
    }
}

void SearchController::next()
{
    if (!m_matches.isEmpty())
        setCurrent((m_current + 1) % int(m_matches.size()), true);
}

void SearchController::previous()
{
    if (!m_matches.isEmpty())
        setCurrent((std::max(m_current, 0) + int(m_matches.size()) - 1) % int(m_matches.size()), true);
}

void SearchController::activate(int row)
{
    m_pickFirst = false;
    setCurrent(row, true);
}

void SearchController::clear()
{
    if (m_query.isEmpty() && m_matches.isEmpty())
        return;
    m_query.clear();
    emit queryChanged();
    restart();
}

int SearchController::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_matches.size());
}

QVariant SearchController::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_matches.size())
        return {};
    const Match &match = m_matches.at(index.row());
    switch (role) {
    case PageRole: return match.range.page;
    case BeforeRole: return match.snippet.before;
    case MatchRole: return match.snippet.match;
    case AfterRole: return match.snippet.after;
    }
    return {};
}

QHash<int, QByteArray> SearchController::roleNames() const
{
    return {{PageRole, "page"}, {BeforeRole, "before"}, {MatchRole, "match"}, {AfterRole, "after"}};
}

} // namespace lectern
