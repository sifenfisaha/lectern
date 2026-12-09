// SPDX-License-Identifier: GPL-3.0-or-later
#include "store/scheduler.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace lectern::store {
namespace {

// FSRS-4.5 default weights.
constexpr std::array<double, 17> w = {0.4872, 1.4003, 3.7145, 13.8206, 5.1618, 1.2298,
                                      0.8975, 0.031,  1.6474, 0.1367,  1.0461, 2.1072,
                                      0.0793, 0.3246, 1.587,  0.2272,  2.8755};
constexpr double kDecay = -0.5;
constexpr double kFactor = 19.0 / 81.0;
constexpr double kMinStability = 0.01;
constexpr double kMaxStability = 36500;
constexpr double kMsPerDay = 86'400'000.0;

// Short steps for Again, Hard and Good while a card is new or (re)learning.
constexpr std::array<int, 3> kStepMinutes = {1, 5, 10};

// The state after grading, by current state (rows, in CardState order) and grade
// (columns: Again, Hard, Good, Easy).
constexpr CardState kNextState[4][4] = {
    {CardState::Learning, CardState::Learning, CardState::Learning, CardState::Review},
    {CardState::Learning, CardState::Learning, CardState::Review, CardState::Review},
    {CardState::Relearning, CardState::Review, CardState::Review, CardState::Review},
    {CardState::Relearning, CardState::Relearning, CardState::Review, CardState::Review},
};

double initialDifficulty(int grade)
{
    return std::clamp(w[4] - (grade - 3) * w[5], 1.0, 10.0);
}

double nextDifficulty(double d, int grade)
{
    return std::clamp(w[7] * initialDifficulty(3) + (1 - w[7]) * (d - w[6] * (grade - 3)), 1.0, 10.0);
}

double forgettingCurve(double days, double s)
{
    return std::pow(1 + kFactor * days / std::max(s, kMinStability), kDecay);
}

// Stability after grading `card`, whose recall probability at this review is r.
double nextStability(const Schedule &card, int grade, double r)
{
    if (card.state == CardState::New)
        return w[grade - 1];
    const double s = std::max(card.stability, kMinStability);
    const double d = card.difficulty;
    if (grade == 1) {
        // A lapse never leaves the memory stronger than before, which the raw formula can
        // for a card with low stability that was reviewed very late.
        const double lapsed = w[11] * std::pow(d, -w[12]) * (std::pow(s + 1, w[13]) - 1)
            * std::exp(w[14] * (1 - r));
        return std::clamp(lapsed, kMinStability, s);
    }
    const double bonus = (grade == 2 ? w[15] : 1.0) * (grade == 4 ? w[16] : 1.0);
    const double grown = s * (1 + std::exp(w[8]) * (11 - d) * std::pow(s, -w[9])
                                  * (std::exp(w[10] * (1 - r)) - 1) * bonus);
    return std::min(grown, kMaxStability);
}

// With a desired retention of 0.9 the interval in days equals the stability.
int intervalDays(double stability)
{
    return std::max(1, int(std::lround(stability)));
}

} // namespace

Schedule nextSchedule(const Schedule &current, Rating rating, const QDateTime &now)
{
    const int grade = static_cast<int>(rating);
    const int state = static_cast<int>(current.state);
    if (grade < 1 || grade > 4 || state < 0 || state > 3 || !now.isValid())
        return current;

    const double r = current.state == CardState::New ? 1.0 : retrievability(current, now);

    Schedule next = current;
    next.state = kNextState[state][grade - 1];
    next.stability = nextStability(current, grade, r);
    next.difficulty = current.state == CardState::New ? initialDifficulty(grade)
                                                      : nextDifficulty(current.difficulty, grade);
    next.reps = current.reps + 1;
    next.lapses = current.lapses + (current.state == CardState::Review && grade == 1 ? 1 : 0);
    next.lastReview = now;

    if (next.state != CardState::Review) {
        next.due = now.addSecs(60 * kStepMinutes[grade - 1]);
        return next;
    }
    // Rounding can put neighbouring grades on the same day. Push each grade that lands in
    // Review past the one below it, so they always satisfy Hard < Good < Easy.
    int days = 0;
    for (int g = 2; g <= grade; ++g) {
        if (kNextState[state][g - 1] == CardState::Review)
            days = std::max(intervalDays(nextStability(current, g, r)), days + 1);
    }
    next.due = now.addDays(days);
    return next;
}

double retrievability(const Schedule &schedule, const QDateTime &now)
{
    if (!schedule.lastReview.isValid() || !now.isValid())
        return 0.0;
    return forgettingCurve(std::max(0.0, schedule.lastReview.msecsTo(now) / kMsPerDay), schedule.stability);
}

} // namespace lectern::store
