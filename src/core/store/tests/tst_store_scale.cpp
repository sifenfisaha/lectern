// SPDX-License-Identifier: GPL-3.0-or-later
// A year of reading history: 200,000 five-second readings, then every stats query timed.
#include "store/store.h"

#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <functional>

using namespace lectern::store;
using namespace Qt::StringLiterals;

namespace {

// Two half-hour sessions a day, 08:00 and 20:00, each in that day's book (day % kBooks).
// A page takes 10 readings of 5 s and has 300 words: 50 s a page, 360 words per minute.
constexpr int kBooks = 5;
constexpr int kDays = 250;
constexpr int kSessionsPerDay = 2;
constexpr int kReadingsPerSession = 400;
constexpr int kReadingsPerPage = 10;
constexpr int kReadingMs = 5000;
constexpr int kWordsPerPage = 300;
constexpr int kReadings = kDays * kSessionsPerDay * kReadingsPerSession;
constexpr int kPagesPerSession = kReadingsPerSession / kReadingsPerPage;
constexpr int kSessionSeconds = kReadingsPerSession * kReadingMs / 1000;
static_assert(kReadings == 200'000);

const QDate kFirstDay(2025, 12, 1);
const int kStartHours[kSessionsPerDay] = {8, 20};

// The stats panel makes several of these calls at once; 50 ms for one is already a visible stall.
constexpr double kSlowMs = 50;

// Runs `query` several times, prints the median and slowest time, and fails on a slow median.
void timeQuery(const char *name, const std::function<void()> &query)
{
    constexpr int kRuns = 7;
    std::array<double, kRuns> ms{};
    for (double &m : ms) {
        QElapsedTimer timer;
        timer.start();
        query();
        m = timer.nsecsElapsed() / 1e6;
    }
    std::sort(ms.begin(), ms.end());
    qInfo("%-34s median %8.3f ms   max %8.3f ms", name, ms[kRuns / 2], ms.back());
    QVERIFY2(ms[kRuns / 2] < kSlowMs, name);
}

} // namespace

class TestStoreScale : public QObject {
    Q_OBJECT

    QTemporaryDir dir;
    std::unique_ptr<Store> store;
    QVector<DocId> books;

private slots:
    void initTestCase()
    {
        QVERIFY(dir.isValid());
        auto opened = Store::open(dir.filePath(u"lectern.db"_s));
        QVERIFY2(opened, qPrintable(opened.error_or(QString())));
        store = std::move(*opened);
        for (int b = 0; b < kBooks; ++b) {
            books.append(store->touchDocument({.path = u"/books/%1.pdf"_s.arg(b),
                                               .fingerprint = u"sha-%1"_s.arg(b),
                                               .pageCount = 5000},
                                              QDateTime(kFirstDay, QTime(7, 0))));
        }

        QVector<int> nextPage(kBooks, 0);
        QElapsedTimer timer;
        timer.start();
        for (int day = 0; day < kDays; ++day) {
            const int book = day % kBooks;
            for (int hour : kStartHours) {
                const QDateTime start(kFirstDay.addDays(day), QTime(hour, 0));
                for (int i = 0; i < kReadingsPerSession; ++i) {
                    store->addReadingTime(books[book], nextPage[book] + i / kReadingsPerPage,
                                          start.addMSecs(qint64(i) * kReadingMs), kReadingMs, kWordsPerPage);
                }
                nextPage[book] += kPagesPerSession;
            }
        }
        const double seconds = timer.nsecsElapsed() / 1e9;
        qInfo("inserted %d readings, one transaction each, in %.2f s (%.1f us each)", kReadings, seconds,
              seconds * 1e6 / kReadings);
    }

    void cleanupTestCase() { store.reset(); }

    void totals()
    {
        Totals all, one;
        timeQuery("totals(library)", [&] { all = store->totals(); });
        timeQuery("totals(book)", [&] { one = store->totals(books[2]); });
        QCOMPARE(all.seconds, kReadings * kReadingMs / 1000);
        QCOMPARE(all.pagesRead, kReadings / kReadingsPerPage);
        QCOMPARE(all.sessions, kDays * kSessionsPerDay);
        QCOMPARE(all.firstRead, QDateTime(kFirstDay, QTime(8, 0)));
        QCOMPARE(all.lastRead, QDateTime(kFirstDay.addDays(kDays - 1), QTime(20, 0)).addSecs(kSessionSeconds));
        QCOMPARE(one.seconds, all.seconds / kBooks);
        QCOMPARE(one.pagesRead, all.pagesRead / kBooks);
        QCOMPARE(one.sessions, all.sessions / kBooks);
    }

    void pageTimes()
    {
        QVector<PageTime> pages;
        timeQuery("pageTimes(book)", [&] { pages = store->pageTimes(books[1]); });
        QCOMPARE(pages.size(), kReadings / kReadingsPerPage / kBooks);
        for (int i = 0; i < pages.size(); ++i) {
            QCOMPARE(pages[i].page, i);
            QCOMPARE(pages[i].seconds, kReadingsPerPage * kReadingMs / 1000);
        }
    }

    void dailyTotals()
    {
        const QDate lastDay = kFirstDay.addDays(kDays - 1);
        QVector<DayTotal> month, year, book;
        timeQuery("dailyTotals(30 days, library)", [&] { month = store->dailyTotals(lastDay.addDays(-29), lastDay); });
        timeQuery("dailyTotals(year, library)", [&] { year = store->dailyTotals(lastDay.addDays(-364), lastDay); });
        timeQuery("dailyTotals(year, book)", [&] { book = store->dailyTotals(lastDay.addDays(-364), lastDay, books[3]); });
        QCOMPARE(month.size(), 30);
        QCOMPARE(year.size(), 365);
        for (const DayTotal &d : month) {
            QCOMPARE(d.seconds, kSessionsPerDay * kSessionSeconds);
            QCOMPARE(d.pages, kSessionsPerDay * kPagesPerSession);
            QCOMPARE(d.words, kSessionsPerDay * kPagesPerSession * kWordsPerPage);
        }
        for (const DayTotal &d : book) {
            const qint64 day = kFirstDay.daysTo(d.day);
            const bool read = day >= 0 && day % kBooks == 3;
            QCOMPARE(d.seconds, read ? kSessionsPerDay * kSessionSeconds : 0);
        }
    }

    void sessions()
    {
        QVector<Session> recent, all;
        timeQuery("sessions(20, library)", [&] { recent = store->sessions(20); });
        timeQuery("sessions(all, book)", [&] { all = store->sessions(0, books[4]); });
        QCOMPARE(recent.size(), 20);
        QCOMPARE(recent.first().start, QDateTime(kFirstDay.addDays(kDays - 1), QTime(20, 0)));
        for (const Session &s : recent) {
            QCOMPARE(s.seconds, kSessionSeconds);
            QCOMPARE(s.pages, kPagesPerSession);
        }
        QCOMPARE(all.size(), kDays * kSessionsPerDay / kBooks);
    }

    void speed()
    {
        Speed s;
        timeQuery("speed(library)", [&] { s = store->speed(); });
        timeQuery("speed(book)", [&] { store->speed(books[0]); });
        QCOMPARE(s.wordsPerMinute, kWordsPerPage * 60.0 / (kReadingsPerPage * kReadingMs / 1000));
        QCOMPARE(s.pagesPerHour, 3600.0 / (kReadingsPerPage * kReadingMs / 1000));
    }

    void streak()
    {
        Streak s;
        timeQuery("streak", [&] { s = store->streak(kFirstDay.addDays(kDays - 1)); });
        QCOMPARE(s.current, kDays);
        QCOMPARE(s.longest, kDays);
    }

    void addReadingTime()
    {
        int i = 0;
        const QDateTime later(kFirstDay.addDays(kDays + 1), QTime(12, 0));
        timeQuery("addReadingTime", [&] {
            store->addReadingTime(books[0], 9000 + i, later.addMSecs(qint64(i) * kReadingMs), kReadingMs, kWordsPerPage);
            ++i;
        });
    }
};

int main(int argc, char *argv[])
{
    // A fixed zone with no daylight saving, so every day has 24 hours.
    qputenv("TZ", "LCT-10");
    QCoreApplication app(argc, argv);
    TestStoreScale test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_store_scale.moc"
