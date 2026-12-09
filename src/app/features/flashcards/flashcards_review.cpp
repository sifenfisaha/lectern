// SPDX-License-Identifier: GPL-3.0-or-later
#include "flashcards_review.h"

#include "flashcards.h"

namespace lectern {

FlashcardReview::FlashcardReview(QObject *parent) : QObject(parent)
{
    connect(Flashcards::instance(), &Flashcards::changed, this, &FlashcardReview::reread);
}

void FlashcardReview::reread()
{
    store::Store *s = Flashcards::instance()->store();
    if (!s || (m_phase != Question && m_phase != Answer))
        return;
    if (const auto card = s->card(m_cardId)) {
        m_card = Flashcards::instance()->toMap(*card);
        emit updated();
    } else {
        next();
    }
}

void FlashcardReview::start(const QString &deck)
{
    m_deck = deck;
    m_queue.clear();
    m_done = 0;
    m_studied.clear();
    m_tally = {0, 0, 0, 0};
    m_started = QDateTime::currentDateTime();
    m_seconds = 0;
    if (store::Store *s = Flashcards::instance()->store()) {
        for (const store::Card &card : s->dueCards(m_started)) {
            if (deck.isEmpty() || card.deck == deck)
                m_queue.append(card.id);
        }
    }
    next();
}

void FlashcardReview::reveal()
{
    if (m_phase != Question)
        return;
    const QDateTime now = QDateTime::currentDateTime();
    m_intervals.clear();
    for (const store::Rating rating : {store::Rating::Again, store::Rating::Hard, store::Rating::Good, store::Rating::Easy})
        m_intervals.append(Flashcards::instance()->formatInterval(now.secsTo(store::nextSchedule(m_schedule, rating, now).due)));
    m_phase = Answer;
    emit updated();
}

void FlashcardReview::grade(int rating)
{
    // The rating comes from QML: anything but 1 to 4 is a slip, not a grade.
    if (m_phase != Answer || rating < 1 || rating > 4)
        return;
    Flashcards *flashcards = Flashcards::instance();
    const QDateTime now = QDateTime::currentDateTime();
    if (!flashcards->store() || !flashcards->store()->reviewCard(m_cardId, store::Rating(rating), now)) {
        next();
        return;
    }
    ++m_done;
    m_studied.insert(m_cardId);
    ++m_tally[rating - 1];
    m_seconds = int(m_started.secsTo(now));
    if (store::Rating(rating) == store::Rating::Again)
        m_queue.append(m_cardId);
    next();
    flashcards->notifyChanged();
}

void FlashcardReview::stop()
{
    m_queue.clear();
    m_cardId = 0;
    m_card.clear();
    m_phase = Idle;
    emit updated();
}

void FlashcardReview::next()
{
    store::Store *s = Flashcards::instance()->store();
    while (s && !m_queue.isEmpty()) {
        // A card deleted since the session started is skipped.
        if (const auto card = s->card(m_queue.takeFirst())) {
            m_cardId = card->id;
            m_schedule = card->schedule;
            m_card = Flashcards::instance()->toMap(*card);
            m_intervals.clear();
            m_phase = Question;
            emit updated();
            return;
        }
    }
    m_cardId = 0;
    m_card.clear();
    m_phase = Finished;
    emit updated();
}

} // namespace lectern
