// SPDX-License-Identifier: GPL-3.0-or-later
// Spaced-repetition scheduling for flashcards (FSRS-4.5 with its default weights).
// Pure functions: the store persists the result.
#pragma once

#include <QDateTime>

namespace lectern::store {

enum class CardState { New, Learning, Review, Relearning };
enum class Rating { Again = 1, Hard = 2, Good = 3, Easy = 4 };

struct Schedule {
    CardState state = CardState::New;
    QDateTime due;
    double stability = 0.0;  ///< Days until recall probability falls to 90%.
    double difficulty = 0.0; ///< 1 (easy) to 10 (hard).
    int reps = 0;
    int lapses = 0;
    QDateTime lastReview;
};

/// The schedule after grading a card at `now`.
///
/// New and (re)learning cards move in short steps: Again is due in 1 minute, Hard in 5,
/// Good in 10, and Easy graduates straight to Review. A learning card graded Good graduates.
/// A Review card graded Again lapses into Relearning. Review intervals are whole days and
/// always satisfy Hard < Good < Easy.
Schedule nextSchedule(const Schedule &current, Rating rating, const QDateTime &now);

/// Probability from 0 to 1 that the card is recalled at `now`. 0 for a card never reviewed.
double retrievability(const Schedule &schedule, const QDateTime &now);

} // namespace lectern::store
