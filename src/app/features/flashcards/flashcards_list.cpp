// SPDX-License-Identifier: GPL-3.0-or-later
#include "flashcards_list.h"

#include "flashcards.h"

#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <algorithm>

namespace lectern {

FlashcardList::FlashcardList(QObject *parent) : QAbstractListModel(parent)
{
    connect(Flashcards::instance(), &Flashcards::changed, this, &FlashcardList::reload);
    reload();
}

int FlashcardList::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant FlashcardList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case CardIdRole: return row.id;
    case FrontRole: return row.front;
    case BackRole: return row.back;
    case QuoteRole: return row.quote;
    case DeckRole: return row.deck;
    case PageRole: return row.page;
    case DocTitleRole: return row.docTitle;
    case DocPathRole: return row.docPath;
    case DueTextRole: return row.dueText;
    case DueNowRole: return row.dueNow;
    }
    return {};
}

QHash<int, QByteArray> FlashcardList::roleNames() const
{
    return {{CardIdRole, "cardId"},     {FrontRole, "front"},       {BackRole, "back"},
            {QuoteRole, "quote"},       {DeckRole, "deck"},         {PageRole, "page"},
            {DocTitleRole, "docTitle"}, {DocPathRole, "docPath"},   {DueTextRole, "dueText"},
            {DueNowRole, "dueNow"}};
}

void FlashcardList::setDeck(const QString &deck)
{
    if (deck == m_deck)
        return;
    m_deck = deck;
    emit deckChanged();
    reload();
}

void FlashcardList::setSearch(const QString &search)
{
    if (search == m_search)
        return;
    m_search = search;
    emit searchChanged();
    reload();
}

void FlashcardList::reload()
{
    Flashcards *flashcards = Flashcards::instance();
    store::Store *s = flashcards->store();
    if (!s) {
        apply({});
        return;
    }
    QHash<qint64, store::DocRecord> docs;
    for (const store::DocRecord &doc : s->documents())
        docs.insert(doc.id, doc);
    const QStringList words = m_search.split(u' ', Qt::SkipEmptyParts);
    const QDateTime now = QDateTime::currentDateTime();

    QVector<Row> next;
    for (const store::Card &card : s->cards(0, m_deck)) {
        const store::DocRecord doc = docs.value(card.doc);
        const QString docTitle = doc.title.isEmpty() && !doc.path.isEmpty() ? QFileInfo(doc.path).completeBaseName() : doc.title;
        const auto matches = [&](const QString &word) {
            return card.front.contains(word, Qt::CaseInsensitive) || card.back.contains(word, Qt::CaseInsensitive)
                || card.quote.contains(word, Qt::CaseInsensitive) || card.deck.contains(word, Qt::CaseInsensitive)
                || docTitle.contains(word, Qt::CaseInsensitive);
        };
        if (!std::all_of(words.begin(), words.end(), matches))
            continue;
        const bool isNew = card.schedule.state == store::CardState::New;
        const bool dueNow = card.schedule.due <= now;
        const QString dueText = isNew ? tr("New")
            : dueNow                  ? tr("Due now")
                                      : tr("In %1").arg(flashcards->formatInterval(now.secsTo(card.schedule.due)));
        next.append({card.id, card.front, card.back, card.quote, card.deck, card.page, docTitle, doc.path, dueText, dueNow});
    }
    apply(next);
}

// Cards keep their order (newest first), so walking both lists once finds every removal,
// insertion and edit. Views keep their scroll position and their delegates.
void FlashcardList::apply(const QVector<Row> &next)
{
    const int before = int(m_rows.size());
    QSet<qint64> kept;
    for (const Row &row : next)
        kept.insert(row.id);
    int i = 0;
    for (const Row &row : next) {
        while (i < m_rows.size() && !kept.contains(m_rows.at(i).id)) {
            beginRemoveRows({}, i, i);
            m_rows.remove(i);
            endRemoveRows();
        }
        if (i < m_rows.size() && m_rows.at(i).id == row.id) {
            if (!(m_rows.at(i) == row)) {
                m_rows[i] = row;
                emit dataChanged(index(i), index(i));
            }
        } else {
            beginInsertRows({}, i, i);
            m_rows.insert(i, row);
            endInsertRows();
        }
        ++i;
    }
    if (i < m_rows.size()) {
        beginRemoveRows({}, i, int(m_rows.size()) - 1);
        m_rows.resize(i);
        endRemoveRows();
    }
    if (m_rows.size() != before)
        emit countChanged();
}

} // namespace lectern
