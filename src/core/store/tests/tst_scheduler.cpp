// SPDX-License-Identifier: GPL-3.0-or-later
// Expected numbers come from the FSRS-4.5 formulas with the default weights, worked out by hand:
// S0(G) = w[G-1], D0(G) = w4 - (G-3)*w5, R(t,S) = (1 + 19/81*t/S)^-0.5, interval = round(S).
#include "store/scheduler.h"

#include <QTest>
#include <QTimeZone>

using namespace lectern::store;
using namespace Qt::StringLiterals;

Q_DECLARE_METATYPE(lectern::store::Rating)

namespace {

const QDateTime t0(QDate(2026, 1, 5), QTime(9, 0), QTimeZone::UTC);
constexpr qint64 kMsPerDay = 86'400'000;

double daysUntilDue(const Schedule &s, const QDateTime &now)
{
    return double(now.msecsTo(s.due)) / kMsPerDay;
}

Schedule review(double stability, double difficulty, const QDateTime &lastReview)
{
    return {.state = CardState::Review,
            .due = lastReview.addDays(qMax(1, qRound(stability))),
            .stability = stability,
            .difficulty = difficulty,
            .reps = 3,
            .lapses = 0,
            .lastReview = lastReview};
}

void compareSchedules(const Schedule &a, const Schedule &b)
{
    QCOMPARE(a.state, b.state);
    QCOMPARE(a.due, b.due);
    QCOMPARE(a.stability, b.stability);
    QCOMPARE(a.difficulty, b.difficulty);
    QCOMPARE(a.reps, b.reps);
    QCOMPARE(a.lapses, b.lapses);
    QCOMPARE(a.lastReview, b.lastReview);
}

} // namespace

class TestScheduler : public QObject {
    Q_OBJECT

private slots:
    void newCardTakesShortSteps_data()
    {
        QTest::addColumn<Rating>("rating");
        QTest::addColumn<int>("minutes");
        QTest::addColumn<double>("stability");
        QTest::addColumn<double>("difficulty");
        QTest::newRow("again") << Rating::Again << 1 << 0.4872 << 7.6214;
        QTest::newRow("hard") << Rating::Hard << 5 << 1.4003 << 6.3916;
        QTest::newRow("good") << Rating::Good << 10 << 3.7145 << 5.1618;
    }
    void newCardTakesShortSteps()
    {
        QFETCH(Rating, rating);
        QFETCH(int, minutes);
        QFETCH(double, stability);
        QFETCH(double, difficulty);
        const Schedule next = nextSchedule(Schedule{}, rating, t0);
        QCOMPARE(next.state, CardState::Learning);
        QCOMPARE(next.due, t0.addSecs(60 * minutes));
        QCOMPARE(next.stability, stability);
        QVERIFY(qAbs(next.difficulty - difficulty) < 1e-9);
        QCOMPARE(next.reps, 1);
        QCOMPARE(next.lapses, 0);
        QCOMPARE(next.lastReview, t0);
    }

    void newCardGradedEasyGraduates()
    {
        const Schedule next = nextSchedule(Schedule{}, Rating::Easy, t0);
        QCOMPARE(next.state, CardState::Review);
        QCOMPARE(next.stability, 13.8206);
        QVERIFY(qAbs(next.difficulty - 3.932) < 1e-9);
        QCOMPARE(next.due, t0.addDays(14));
    }

    void learningCardStepsOrGraduates()
    {
        const Schedule learning = nextSchedule(Schedule{}, Rating::Good, t0);
        const QDateTime now = learning.due;

        const Schedule again = nextSchedule(learning, Rating::Again, now);
        QCOMPARE(again.state, CardState::Learning);
        QCOMPARE(again.due, now.addSecs(60));

        const Schedule hard = nextSchedule(learning, Rating::Hard, now);
        QCOMPARE(hard.state, CardState::Learning);
        QCOMPARE(hard.due, now.addSecs(5 * 60));

        const Schedule good = nextSchedule(learning, Rating::Good, now);
        QCOMPARE(good.state, CardState::Review);
        // Ten minutes after the first review recall is near certain, so stability barely moves
        // from S0(Good) = 3.7145 and the interval rounds to 4 days.
        QCOMPARE(daysUntilDue(good, now), 4.0);

        const Schedule easy = nextSchedule(learning, Rating::Easy, now);
        QCOMPARE(easy.state, CardState::Review);
        QVERIFY(daysUntilDue(easy, now) > daysUntilDue(good, now));
        QCOMPARE(easy.lapses, 0);
    }

    void reviewMatchesFsrsFormulas()
    {
        // Reviewed exactly `stability` days later, so R = 0.9.
        const Schedule card = review(10.0, 5.0, t0);
        const QDateTime now = t0.addDays(10);
        struct Expected {
            Rating rating;
            double stability, difficulty;
            int days;
        };
        for (const Expected &e : {Expected{Rating::Hard, 15.699061, 5.874693, 16},
                                  Expected{Rating::Good, 35.083894, 5.005016, 35},
                                  Expected{Rating::Easy, 82.128738, 4.135338, 82}}) {
            const Schedule next = nextSchedule(card, e.rating, now);
            QCOMPARE(next.state, CardState::Review);
            QVERIFY2(qAbs(next.stability - e.stability) < 1e-5, qPrintable(QString::number(next.stability)));
            QVERIFY2(qAbs(next.difficulty - e.difficulty) < 1e-5, qPrintable(QString::number(next.difficulty)));
            QCOMPARE(daysUntilDue(next, now), double(e.days));
            QCOMPARE(next.reps, card.reps + 1);
        }
    }

    void reviewIntervalsAreOrdered_data()
    {
        QTest::addColumn<double>("stability");
        QTest::addColumn<double>("difficulty");
        QTest::addColumn<int>("elapsedDays");
        QTest::newRow("fragile, hard card, on time") << 0.5 << 9.5 << 1;
        QTest::newRow("young card, on time") << 3.0 << 5.0 << 3;
        QTest::newRow("mature, easy card, on time") << 60.0 << 2.0 << 60;
        QTest::newRow("reviewed early") << 20.0 << 5.0 << 1;
        QTest::newRow("reviewed very late") << 5.0 << 6.0 << 120;
        QTest::newRow("hardest card") << 200.0 << 10.0 << 200;
        QTest::newRow("same day") << 1.0 << 8.0 << 0;
    }
    void reviewIntervalsAreOrdered()
    {
        QFETCH(double, stability);
        QFETCH(double, difficulty);
        QFETCH(int, elapsedDays);
        const Schedule card = review(stability, difficulty, t0);
        const QDateTime now = t0.addDays(elapsedDays);
        const double hard = daysUntilDue(nextSchedule(card, Rating::Hard, now), now);
        const double good = daysUntilDue(nextSchedule(card, Rating::Good, now), now);
        const double easy = daysUntilDue(nextSchedule(card, Rating::Easy, now), now);
        QVERIFY2(1.0 <= hard && hard < good && good < easy,
                 qPrintable(u"hard %1 good %2 easy %3"_s.arg(hard).arg(good).arg(easy)));
        for (double days : {hard, good, easy})
            QCOMPARE(days, std::floor(days));
    }

    void onTimeGoodReviewsGrowTheInterval()
    {
        Schedule s = nextSchedule(nextSchedule(Schedule{}, Rating::Good, t0), Rating::Good, t0.addSecs(600));
        QCOMPARE(s.state, CardState::Review);
        double previous = 0;
        for (int i = 0; i < 10; ++i) {
            const QDateTime now = s.due;
            s = nextSchedule(s, Rating::Good, now);
            const double interval = daysUntilDue(s, now);
            QVERIFY2(interval > previous, qPrintable(u"review %1: %2 days after %3"_s.arg(i).arg(interval).arg(previous)));
            previous = interval;
        }
        QCOMPARE(s.lapses, 0);
    }

    void againLapsesIntoRelearning()
    {
        const Schedule card = review(20.0, 5.0, t0);
        const QDateTime now = t0.addDays(20);
        const Schedule lapsed = nextSchedule(card, Rating::Again, now);
        QCOMPARE(lapsed.state, CardState::Relearning);
        QCOMPARE(lapsed.lapses, card.lapses + 1);
        QCOMPARE(lapsed.due, now.addSecs(60));
        QVERIFY(lapsed.stability < card.stability);
        // w11 * D^-w12 * ((S+1)^w13 - 1) * e^(w14 * (1-R)) with S = 20, D = 5, R = 0.9.
        QVERIFY2(qAbs(lapsed.stability - 3.666023) < 1e-5, qPrintable(QString::number(lapsed.stability)));
        QVERIFY(lapsed.difficulty > card.difficulty);

        const Schedule again = nextSchedule(lapsed, Rating::Again, now.addSecs(60));
        QCOMPARE(again.state, CardState::Relearning);
        QCOMPARE(again.due, now.addSecs(120));
        QCOMPARE(again.lapses, lapsed.lapses);

        const Schedule hard = nextSchedule(lapsed, Rating::Hard, now.addSecs(60));
        QCOMPARE(hard.state, CardState::Relearning);
        QCOMPARE(hard.due, now.addSecs(60 + 5 * 60));

        const Schedule relearned = nextSchedule(lapsed, Rating::Good, now.addSecs(60));
        QCOMPARE(relearned.state, CardState::Review);
        QCOMPARE(relearned.lapses, lapsed.lapses);
        QVERIFY(daysUntilDue(relearned, now.addSecs(60)) >= 1.0);
    }

    void lapseNeverRaisesStability()
    {
        // A fragile card reviewed months late: the raw lapse formula would give about 1.3.
        const Schedule card = review(0.5, 5.0, t0);
        const Schedule lapsed = nextSchedule(card, Rating::Again, t0.addDays(400));
        QVERIFY(lapsed.stability <= card.stability);
        QVERIFY(lapsed.stability > 0);
    }

    void difficultyStaysWithinBounds()
    {
        Schedule s;
        QDateTime now = t0;
        for (int i = 0; i < 60; ++i) {
            s = nextSchedule(s, Rating::Again, now);
            QVERIFY2(s.difficulty >= 1.0 && s.difficulty <= 10.0, qPrintable(QString::number(s.difficulty)));
            now = now.addSecs(60);
        }
        QCOMPARE(s.difficulty, 10.0);
        for (int i = 0; i < 40; ++i) {
            s = nextSchedule(s, Rating::Easy, now);
            QVERIFY2(s.difficulty >= 1.0 && s.difficulty <= 10.0, qPrintable(QString::number(s.difficulty)));
            now = s.due;
        }
        QCOMPARE(s.difficulty, 1.0);
    }

    void retrievabilityFollowsTheForgettingCurve()
    {
        QCOMPARE(retrievability(Schedule{}, t0), 0.0);

        const Schedule s = review(12.0, 5.0, t0);
        QCOMPARE(retrievability(s, t0), 1.0);
        QVERIFY(qAbs(retrievability(s, t0.addDays(12)) - 0.9) < 1e-12);
        double previous = 1.0;
        for (int days : {1, 5, 12, 30, 365}) {
            const double r = retrievability(s, t0.addDays(days));
            QVERIFY2(r < previous && r > 0.0, qPrintable(u"day %1: %2"_s.arg(days).arg(r)));
            previous = r;
        }
        // A clock that went backwards does not push recall above certain.
        QCOMPARE(retrievability(s, t0.addDays(-3)), 1.0);
    }

    void invalidInputLeavesScheduleUnchanged()
    {
        const Schedule card = review(10.0, 5.0, t0);
        compareSchedules(nextSchedule(card, Rating(0), t0.addDays(10)), card);
        compareSchedules(nextSchedule(card, Rating(5), t0.addDays(10)), card);
        compareSchedules(nextSchedule(card, Rating::Good, QDateTime()), card);
    }

    void sameInputGivesSameSchedule()
    {
        const Schedule card = review(7.0, 4.0, t0);
        compareSchedules(nextSchedule(card, Rating::Hard, t0.addDays(9)), nextSchedule(card, Rating::Hard, t0.addDays(9)));
    }
};

QTEST_GUILESS_MAIN(TestScheduler)
#include "tst_scheduler.moc"
