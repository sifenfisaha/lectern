// SPDX-License-Identifier: GPL-3.0-or-later
// One study session: the due cards of a deck, one at a time, each shown, turned and graded.
// A card graded Again comes back at the end of the same session.
#pragma once

#include "store/scheduler.h"

#include <QDateTime>
#include <QObject>
#include <QSet>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace lectern {

class FlashcardReview : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Phase phase READ phase NOTIFY updated)
    /// The deck being studied. Empty for every deck.
    Q_PROPERTY(QString deck READ deck NOTIFY updated)
    /// The card in front, as Flashcards.card gives it.
    Q_PROPERTY(QVariantMap card READ card NOTIFY updated)
    /// When the card would come back for each grade, Again to Easy: "1 min", "10 min", "4 days"...
    Q_PROPERTY(QStringList intervals READ intervals NOTIFY updated)
    /// Grades given so far. A card graded Again and seen once more counts twice.
    Q_PROPERTY(int done READ done NOTIFY updated)
    /// Different cards graded so far.
    Q_PROPERTY(int studied READ studied NOTIFY updated)
    /// Cards still to grade, the one in front included.
    Q_PROPERTY(int remaining READ remaining NOTIFY updated)
    /// How often each grade was given, Again to Easy.
    Q_PROPERTY(QList<int> tally READ tally NOTIFY updated)
    /// Seconds from the start to the last grade.
    Q_PROPERTY(int seconds READ seconds NOTIFY updated)

public:
    enum Phase { Idle, Question, Answer, Finished };
    Q_ENUM(Phase)

    explicit FlashcardReview(QObject *parent = nullptr);

    Phase phase() const { return m_phase; }
    QString deck() const { return m_deck; }
    QVariantMap card() const { return m_card; }
    QStringList intervals() const { return m_intervals; }
    int done() const { return m_done; }
    int studied() const { return int(m_studied.size()); }
    int remaining() const { return int(m_queue.size()) + (m_phase == Question || m_phase == Answer ? 1 : 0); }
    QList<int> tally() const { return m_tally; }
    int seconds() const { return m_seconds; }

    /// Starts on the cards of `deck` (every deck when empty) that are due now.
    Q_INVOKABLE void start(const QString &deck);
    /// Turns the card: the answer shows and the grades can be given.
    Q_INVOKABLE void reveal();
    /// Grades the card in front, 1 (Again) to 4 (Easy), and moves to the next.
    Q_INVOKABLE void grade(int rating);
    Q_INVOKABLE void stop();

signals:
    void updated();

private:
    void next();
    /// Reads the card in front again after an edit, or moves on when it was deleted.
    void reread();

    Phase m_phase = Idle;
    QString m_deck;
    QVector<qint64> m_queue;
    qint64 m_cardId = 0;
    store::Schedule m_schedule;
    QVariantMap m_card;
    QStringList m_intervals;
    int m_done = 0;
    QSet<qint64> m_studied;
    QList<int> m_tally{0, 0, 0, 0};
    QDateTime m_started;
    int m_seconds = 0;
};

} // namespace lectern
