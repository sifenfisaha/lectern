// SPDX-License-Identifier: GPL-3.0-or-later
#include "store/store.h"

#include <QCryptographicHash>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace lectern::store;
using namespace Qt::StringLiterals;

namespace {

const QDate kDay(2026, 3, 2);

// Local time on kDay + `day`.
QDateTime at(int day, int hour, int minute, int second = 0)
{
    return QDateTime(kDay.addDays(day), QTime(hour, minute, second));
}

DocRecord doc(const QString &name)
{
    return {.path = u"/books/%1.pdf"_s.arg(name),
            .fingerprint = u"sha-%1"_s.arg(name),
            .title = name.toUpper(),
            .author = u"Author of %1"_s.arg(name),
            .pageCount = 120};
}

Card card(DocId doc, const QString &front, const QString &deck, const QDateTime &created = {})
{
    return {.doc = doc,
            .page = 4,
            .front = front,
            .back = front + u" (answer)"_s,
            .quote = u"selected text for "_s + front,
            .deck = deck,
            .created = created};
}

QStringList fronts(const QVector<Card> &cards)
{
    QStringList list;
    for (const Card &c : cards)
        list.append(c.front);
    return list;
}

QStringList paths(const QVector<DocRecord> &docs)
{
    QStringList list;
    for (const DocRecord &d : docs)
        list.append(d.path);
    return list;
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

QByteArray fileHash(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256);
}

// Runs SQL on a file through a connection of the test's own, to build or inspect databases
// the way another program would.
struct RawDb {
    explicit RawDb(const QString &path)
    {
        db = QSqlDatabase::addDatabase(u"QSQLITE"_s, name);
        db.setDatabaseName(path);
        db.open();
    }
    ~RawDb()
    {
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(name);
    }
    bool exec(const QString &sql)
    {
        QSqlQuery q(db);
        return q.exec(sql);
    }
    QVariant scalar(const QString &sql)
    {
        QSqlQuery q(db);
        return q.exec(sql) && q.next() ? q.value(0) : QVariant();
    }
    QString name = u"raw"_s;
    QSqlDatabase db;
};

} // namespace

class TestStore : public QObject {
    Q_OBJECT

    std::unique_ptr<Store> store;

private slots:
    void init()
    {
        auto opened = Store::open(u":memory:"_s);
        QVERIFY2(opened, qPrintable(opened.error_or(QString())));
        store = std::move(*opened);
    }
    void cleanup() { store.reset(); }

    void testZoneIsEastOfUtc()
    {
        // The custom main() pins TZ so that every local morning is still the previous UTC day.
        QCOMPARE(at(0, 8, 0).toUTC().date(), kDay.addDays(-1));
    }

    // --- Library ---------------------------------------------------------------------------

    void touchDocumentAddsANewDocument()
    {
        QVERIFY(store->documents().isEmpty());
        const DocId id = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        QVERIFY(id > 0);
        const std::optional<DocRecord> found = store->document(id);
        QVERIFY(found);
        QCOMPARE(found->id, id);
        QCOMPARE(found->path, u"/books/a.pdf"_s);
        QCOMPARE(found->fingerprint, u"sha-a"_s);
        QCOMPARE(found->title, u"A"_s);
        QCOMPARE(found->author, u"Author of a"_s);
        QCOMPARE(found->pageCount, 120);
        QCOMPARE(found->added, at(0, 9, 0));
        QCOMPARE(found->lastOpened, at(0, 9, 0));

        const DocId other = store->touchDocument(doc(u"b"_s), at(0, 10, 0));
        QVERIFY(other > 0);
        QVERIFY(other != id);
        QCOMPARE(store->documents().size(), 2);
    }

    void touchDocumentFindsAMovedFileByFingerprint()
    {
        const DocId id = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        DocRecord moved = doc(u"a"_s);
        moved.path = u"/archive/renamed.pdf"_s;
        moved.title = u"A, second edition"_s;
        moved.pageCount = 130;
        QCOMPARE(store->touchDocument(moved, at(1, 9, 0)), id);

        const std::optional<DocRecord> found = store->document(id);
        QCOMPARE(found->path, u"/archive/renamed.pdf"_s);
        QCOMPARE(found->title, u"A, second edition"_s);
        QCOMPARE(found->pageCount, 130);
        QCOMPARE(found->added, at(0, 9, 0));
        QCOMPARE(found->lastOpened, at(1, 9, 0));
        QCOMPARE(store->documents().size(), 1);
    }

    void touchDocumentFindsARewrittenFileByPath()
    {
        const DocId id = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        DocRecord rewritten = doc(u"a"_s);
        rewritten.fingerprint = u"sha-a-annotated"_s;
        QCOMPARE(store->touchDocument(rewritten, at(0, 11, 0)), id);
        QCOMPARE(store->document(id)->fingerprint, u"sha-a-annotated"_s);
        QCOMPARE(store->documents().size(), 1);

        // The new fingerprint is now the one that follows the file when it moves.
        rewritten.path = u"/elsewhere/a.pdf"_s;
        QCOMPARE(store->touchDocument(rewritten, at(0, 12, 0)), id);
    }

    void setFingerprintKeepsTheDocumentFindable()
    {
        const DocId id = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        store->setFingerprint(id, u"sha-after-save"_s);
        QCOMPARE(store->document(id)->fingerprint, u"sha-after-save"_s);

        DocRecord moved = doc(u"a"_s);
        moved.path = u"/moved/a.pdf"_s;
        moved.fingerprint = u"sha-after-save"_s;
        QCOMPARE(store->touchDocument(moved, at(0, 10, 0)), id);
    }

    void touchDocumentRejectsARecordWithNothingToFindItBy()
    {
        QCOMPARE(store->touchDocument(DocRecord{.title = u"untitled"_s}, at(0, 9, 0)), DocId(0));
        QCOMPARE(store->touchDocument(doc(u"a"_s), QDateTime()), DocId(0));
        QVERIFY(store->documents().isEmpty());
    }

    void documentsAreMostRecentlyOpenedFirst()
    {
        store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        store->touchDocument(doc(u"b"_s), at(0, 10, 0));
        store->touchDocument(doc(u"c"_s), at(0, 11, 0));
        store->touchDocument(doc(u"a"_s), at(0, 12, 0));
        QCOMPARE(paths(store->documents()), (QStringList{u"/books/a.pdf"_s, u"/books/c.pdf"_s, u"/books/b.pdf"_s}));
    }

    void unknownDocumentIsAbsent()
    {
        QVERIFY(!store->document(42));
        QVERIFY(!store->document(0));
    }

    void removeDocumentForgetsItsHistoryAndValuesAndDetachesItsCards()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 30));
        store->addReadingTime(a, 0, at(0, 9, 0), 60'000, 300);
        store->addReadingTime(b, 3, at(0, 10, 0), 30'000, 300);
        store->setDocumentValue(a, u"scroll"_s, "0.5");
        store->setDocumentValue(b, u"scroll"_s, "0.25");
        const CardId cardOfA = store->addCard(card(a, u"q1"_s, u"Bio"_s), at(0, 9, 5));

        store->removeDocument(a);

        QVERIFY(!store->document(a));
        QCOMPARE(paths(store->documents()), QStringList{u"/books/b.pdf"_s});
        QCOMPARE(store->totals(a).seconds, 0);
        QCOMPARE(store->totals(a).sessions, 0);
        QVERIFY(store->pageTimes(a).isEmpty());
        QCOMPARE(store->totals().seconds, 30);
        QCOMPARE(store->sessions(0).size(), 1);
        QCOMPARE(store->sessions(0).first().doc, b);
        QCOMPARE(store->dailyTotals(kDay, kDay).first().seconds, 30);
        QVERIFY(store->documentValue(a, u"scroll"_s).isEmpty());
        QCOMPARE(store->documentValue(b, u"scroll"_s), QByteArray("0.25"));

        const std::optional<Card> detached = store->card(cardOfA);
        QVERIFY(detached);
        QCOMPARE(detached->doc, DocId(0));
        QCOMPARE(detached->front, u"q1"_s);
        QVERIFY(store->cards(a).isEmpty());
        QCOMPARE(store->cards().size(), 1);

        // Opening the same file again starts a fresh record with no history.
        const DocId again = store->touchDocument(doc(u"a"_s), at(1, 9, 0));
        QVERIFY(again > 0);
        QCOMPARE(store->totals(again).seconds, 0);
    }

    // --- Saved state -----------------------------------------------------------------------

    void valuesRoundTripBinaryData()
    {
        const QByteArray binary("\x00\x01\xfe\xff\x00tail\x00", 10);
        store->setValue(u"window/geometry"_s, binary);
        QCOMPARE(store->value(u"window/geometry"_s), binary);

        store->setValue(u"window/geometry"_s, "second");
        QCOMPARE(store->value(u"window/geometry"_s), QByteArray("second"));

        QVERIFY(store->value(u"never/set"_s).isEmpty());
        QVERIFY(store->value(QString()).isEmpty());

        store->setValue(u"cleared"_s, "x");
        store->setValue(u"cleared"_s, QByteArray());
        QVERIFY(store->value(u"cleared"_s).isEmpty());
    }

    void documentValuesBelongToTheirDocument()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 0));
        const QByteArray tabs("\x02\x00\x00\x00\x07", 5);
        store->setDocumentValue(a, u"tabs"_s, tabs);
        store->setDocumentValue(a, u"zoom"_s, "1.5");
        store->setValue(u"zoom"_s, "global");

        QCOMPARE(store->documentValue(a, u"tabs"_s), tabs);
        QCOMPARE(store->documentValue(a, u"zoom"_s), QByteArray("1.5"));
        QVERIFY(store->documentValue(b, u"zoom"_s).isEmpty());
        QCOMPARE(store->value(u"zoom"_s), QByteArray("global"));
        QVERIFY(store->documentValue(a, u"unknown"_s).isEmpty());

        store->setDocumentValue(a, u"zoom"_s, "2");
        QCOMPARE(store->documentValue(a, u"zoom"_s), QByteArray("2"));

        // A value for a document the store does not know is not kept.
        store->setDocumentValue(999, u"zoom"_s, "3");
        QVERIFY(store->documentValue(999, u"zoom"_s).isEmpty());
    }

    // --- Reading history -------------------------------------------------------------------

    void emptyHistory()
    {
        const Totals t = store->totals();
        QCOMPARE(t.seconds, 0);
        QCOMPARE(t.pagesRead, 0);
        QCOMPARE(t.sessions, 0);
        QVERIFY(!t.firstRead.isValid());
        QVERIFY(!t.lastRead.isValid());
        QVERIFY(store->pageTimes(1).isEmpty());
        QVERIFY(store->sessions(10).isEmpty());
        QCOMPARE(store->speed().wordsPerMinute, 0.0);
        QCOMPARE(store->speed().pagesPerHour, 0.0);
        QCOMPARE(store->streak(kDay).current, 0);
        QCOMPARE(store->streak(kDay).longest, 0);
        const QVector<DayTotal> days = store->dailyTotals(kDay, kDay.addDays(2));
        QCOMPARE(days.size(), 3);
        for (const DayTotal &day : days)
            QVERIFY(day.seconds == 0 && day.pages == 0 && day.words == 0);
    }

    void totalsAndPageTimes()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 0));
        store->addReadingTime(a, 0, at(0, 9, 0, 0), 5000, 300);
        store->addReadingTime(a, 0, at(0, 9, 0, 5), 5000, 300);
        store->addReadingTime(a, 1, at(0, 9, 0, 10), 2000, 300); // passed through, not read
        store->addReadingTime(a, 2, at(0, 9, 0, 12), 3000, 300); // exactly the 3 s that count
        store->addReadingTime(a, 3, at(0, 9, 10, 0), 6000, 300); // a second session
        store->addReadingTime(b, 0, at(0, 10, 0, 0), 8000, 100);

        const Totals ta = store->totals(a);
        QCOMPARE(ta.seconds, 21);
        QCOMPARE(ta.pagesRead, 3);
        QCOMPARE(ta.sessions, 2);
        QCOMPARE(ta.firstRead, at(0, 9, 0, 0));
        QCOMPARE(ta.lastRead, at(0, 9, 10, 6));

        const Totals all = store->totals();
        QCOMPARE(all.seconds, 29);
        QCOMPARE(all.pagesRead, 4); // page 0 of a and page 0 of b are different pages
        QCOMPARE(all.sessions, 3);
        QCOMPARE(all.firstRead, at(0, 9, 0, 0));
        QCOMPARE(all.lastRead, at(0, 10, 0, 8));

        const QVector<PageTime> pages = store->pageTimes(a);
        QCOMPARE(pages.size(), 4);
        const int expected[4][2] = {{0, 10}, {1, 2}, {2, 3}, {3, 6}};
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(pages[i].page, expected[i][0]);
            QCOMPARE(pages[i].seconds, expected[i][1]);
        }
        QCOMPARE(store->pageTimes(b).size(), 1);
        QVERIFY(store->pageTimes(777).isEmpty());
        QCOMPARE(store->totals(777).seconds, 0);
    }

    void addReadingTimeIgnoresInvalidReadings()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        store->addReadingTime(a, 0, at(0, 9, 0), 0, 300);
        store->addReadingTime(a, 0, at(0, 9, 0), -500, 300);
        store->addReadingTime(a, -1, at(0, 9, 0), 5000, 300);
        store->addReadingTime(a, 0, QDateTime(), 5000, 300);
        store->addReadingTime(a, 0, at(0, 9, 0), 5000, -1);
        store->addReadingTime(0, 0, at(0, 9, 0), 5000, 300);
        store->addReadingTime(999, 0, at(0, 9, 0), 5000, 300);
        QCOMPARE(store->totals().seconds, 0);
        QCOMPARE(store->totals().sessions, 0);
    }

    void dailyTotalsCoverEveryDayInRange()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 0));
        store->addReadingTime(a, 0, at(1, 9, 0), 30'000, 300);
        store->addReadingTime(a, 0, at(1, 9, 1), 30'000, 300); // same page: its words count once
        store->addReadingTime(a, 1, at(1, 9, 2), 2000, 250);   // too short to count as read
        store->addReadingTime(b, 5, at(1, 23, 59), 120'000, 100); // runs past midnight
        store->addReadingTime(a, 1, at(3, 20, 0), 30'000, 250);

        const QVector<DayTotal> all = store->dailyTotals(kDay, kDay.addDays(4));
        QCOMPARE(all.size(), 5);
        const int expected[5][3] = {{0, 0, 0}, {182, 2, 400}, {0, 0, 0}, {30, 1, 250}, {0, 0, 0}};
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(all[i].day, kDay.addDays(i));
            QCOMPARE(all[i].seconds, expected[i][0]);
            QCOMPARE(all[i].pages, expected[i][1]);
            QCOMPARE(all[i].words, expected[i][2]);
        }

        const QVector<DayTotal> onlyA = store->dailyTotals(kDay.addDays(1), kDay.addDays(3), a);
        QCOMPARE(onlyA.size(), 3);
        QCOMPARE(onlyA[0].seconds, 62);
        QCOMPARE(onlyA[0].pages, 1);
        QCOMPARE(onlyA[0].words, 300);
        QCOMPARE(onlyA[1].seconds, 0);
        QCOMPARE(onlyA[2].seconds, 30);

        QCOMPARE(store->dailyTotals(kDay.addDays(1), kDay.addDays(1)).size(), 1);
        QVERIFY(store->dailyTotals(kDay.addDays(2), kDay.addDays(1)).isEmpty());
        QVERIFY(store->dailyTotals(QDate(), kDay).isEmpty());
    }

    void dailyTotalsUseTheLocalDayOfTheStart()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        // 08:00 local is 22:00 UTC on the previous day.
        store->addReadingTime(a, 0, at(5, 8, 0), 60'000, 300);
        // The same kind of moment given in UTC still lands on the local day.
        store->addReadingTime(a, 1, at(6, 8, 0).toUTC(), 60'000, 300);
        const QVector<DayTotal> days = store->dailyTotals(kDay.addDays(4), kDay.addDays(6));
        QCOMPARE(days[0].seconds, 0);
        QCOMPARE(days[1].seconds, 60);
        QCOMPARE(days[2].seconds, 60);
    }

    void sessionsSplitAtFiveMinuteGaps()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 0));
        store->addReadingTime(a, 0, at(0, 9, 0, 0), 60'000, 300);  // ends 09:01:00
        store->addReadingTime(a, 1, at(0, 9, 5, 59), 60'000, 300); // 4:59 later: same session
        store->addReadingTime(a, 1, at(0, 9, 11, 59), 30'000, 300); // 5:00 after 09:06:59: new session
        store->addReadingTime(b, 0, at(0, 9, 3, 0), 30'000, 300);  // another document, its own session

        const QVector<Session> all = store->sessions(0);
        QCOMPARE(all.size(), 3);
        QCOMPARE(all[0].doc, a);
        QCOMPARE(all[0].start, at(0, 9, 11, 59));
        QCOMPARE(all[0].end, at(0, 9, 12, 29));
        QCOMPARE(all[0].seconds, 30);
        QCOMPARE(all[0].pages, 1);
        QCOMPARE(all[1].doc, b);
        QCOMPARE(all[1].start, at(0, 9, 3, 0));
        QCOMPARE(all[2].doc, a);
        QCOMPARE(all[2].start, at(0, 9, 0, 0));
        QCOMPARE(all[2].end, at(0, 9, 6, 59));
        QCOMPARE(all[2].seconds, 120); // the 4:59 gap is not reading
        QCOMPARE(all[2].pages, 2);

        QCOMPARE(store->sessions(1).size(), 1);
        QCOMPARE(store->sessions(1).first().start, at(0, 9, 11, 59));
        QCOMPARE(store->sessions(2, a).size(), 2);
        QCOMPARE(store->sessions(0, b).size(), 1);
        QCOMPARE(store->totals(a).sessions, 2);
    }

    void aReadingThatBridgesTwoSessionsMergesThem()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        store->addReadingTime(a, 0, at(0, 9, 0), 60'000, 300);
        store->addReadingTime(a, 2, at(0, 9, 8), 60'000, 300);
        QCOMPARE(store->totals(a).sessions, 2);

        // Recorded late, between the two: 3 minutes from each.
        store->addReadingTime(a, 1, at(0, 9, 4), 60'000, 300);
        const QVector<Session> merged = store->sessions(0, a);
        QCOMPARE(merged.size(), 1);
        QCOMPARE(merged[0].start, at(0, 9, 0));
        QCOMPARE(merged[0].end, at(0, 9, 9));
        QCOMPARE(merged[0].seconds, 180);
        QCOMPARE(merged[0].pages, 3);

        // A later reading still joins the merged session.
        store->addReadingTime(a, 3, at(0, 9, 10), 60'000, 300);
        QCOMPARE(store->totals(a).sessions, 1);
        QCOMPARE(store->sessions(0, a).first().pages, 4);
    }

    void speedCountsOnlyPagesActuallyRead()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        store->addReadingTime(a, 0, at(0, 9, 0), 30'000, 300);  // page 0 over two readings:
        store->addReadingTime(a, 0, at(0, 9, 1), 30'000, 300);  //   300 words in 1 min
        store->addReadingTime(a, 1, at(0, 9, 2), 9000, 300);    // 2000 wpm: skimmed
        store->addReadingTime(a, 2, at(0, 9, 3), 600'000, 300); // 30 wpm: left open
        store->addReadingTime(a, 3, at(0, 9, 14), 120'000, 300); // 150 wpm

        // Counted: 600 words in 3 minutes over 2 pages.
        const Speed s = store->speed(a);
        QCOMPARE(s.wordsPerMinute, 200.0);
        QCOMPARE(s.pagesPerHour, 40.0);

        // The limits themselves count: 1000 wpm and 40 wpm.
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 0));
        store->addReadingTime(b, 0, at(0, 10, 0), 18'000, 300);
        store->addReadingTime(b, 1, at(0, 10, 1), 450'000, 300);
        const Speed sb = store->speed(b);
        QVERIFY(qAbs(sb.wordsPerMinute - 600.0 / (468.0 / 60)) < 1e-9);
        QVERIFY(qAbs(sb.pagesPerHour - 2.0 / (468.0 / 3600)) < 1e-9);

        const Speed all = store->speed();
        QVERIFY(qAbs(all.wordsPerMinute - 1200.0 / (648.0 / 60)) < 1e-9);
        QVERIFY(qAbs(all.pagesPerHour - 4.0 / (648.0 / 3600)) < 1e-9);

        // A page without words is never read at a countable speed.
        const DocId c = store->touchDocument(doc(u"c"_s), at(0, 9, 0));
        store->addReadingTime(c, 0, at(0, 11, 0), 60'000, 0);
        QCOMPARE(store->speed(c).wordsPerMinute, 0.0);
        QCOMPARE(store->speed(c).pagesPerHour, 0.0);
    }

    void streakEndsTodayOrYesterday()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        for (int day : {1, 2, 3, 5, 6, 8})
            store->addReadingTime(a, day, at(day, 21, 0), 30'000, 300);
        // A reading that starts before midnight belongs to that day only.
        store->addReadingTime(a, 9, at(8, 23, 59), 180'000, 300);

        const auto check = [&](int today, int current, int longest) {
            const Streak s = store->streak(kDay.addDays(today));
            QVERIFY2(s.current == current && s.longest == longest,
                     qPrintable(u"today +%1: got %2/%3, want %4/%5"_s.arg(today).arg(s.current).arg(s.longest)
                                    .arg(current).arg(longest)));
        };
        check(8, 1, 3);  // read today
        check(9, 1, 3);  // read yesterday, not yet today
        check(10, 0, 3); // missed yesterday
        check(6, 2, 3);
        check(7, 2, 3);
        check(4, 3, 3);
        check(2, 2, 2); // days after `today` are not counted yet
        check(0, 0, 0);
        QCOMPARE(store->streak(QDate()).longest, 0);
    }

    // --- Flashcards ------------------------------------------------------------------------

    void addCardStartsNewAndDueNow()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        Card input = card(a, u"What is ATP?"_s, u"Bio"_s);
        input.schedule = {.state = CardState::Review, .due = at(9, 0, 0), .stability = 9, .difficulty = 9, .reps = 7};
        const CardId id = store->addCard(input, at(0, 9, 30));
        QVERIFY(id > 0);

        const std::optional<Card> stored = store->card(id);
        QVERIFY(stored);
        QCOMPARE(stored->id, id);
        QCOMPARE(stored->doc, a);
        QCOMPARE(stored->page, 4);
        QCOMPARE(stored->front, u"What is ATP?"_s);
        QCOMPARE(stored->back, u"What is ATP? (answer)"_s);
        QCOMPARE(stored->quote, u"selected text for What is ATP?"_s);
        QCOMPARE(stored->deck, u"Bio"_s);
        QCOMPARE(stored->created, at(0, 9, 30));
        QCOMPARE(stored->schedule.state, CardState::New);
        QCOMPARE(stored->schedule.due, at(0, 9, 30));
        QCOMPARE(stored->schedule.reps, 0);
        QCOMPARE(stored->schedule.lapses, 0);
        QVERIFY(!stored->schedule.lastReview.isValid());

        // A card that already has a creation time keeps it, and one may have no document.
        const CardId loose = store->addCard(card(0, u"loose"_s, QString(), at(-3, 8, 0)), at(0, 9, 31));
        QCOMPARE(store->card(loose)->created, at(-3, 8, 0));
        QCOMPARE(store->card(loose)->doc, DocId(0));
        QCOMPARE(store->card(loose)->deck, QString());

        QCOMPARE(store->addCard(card(4242, u"orphan"_s, u"Bio"_s), at(0, 9, 32)), CardId(0));
        QVERIFY(!store->card(0));
        QVERIFY(!store->card(9999));
    }

    void updateCardChangesTextButNotSchedule()
    {
        const CardId id = store->addCard(card(0, u"front"_s, u"Bio"_s), at(0, 9, 0));
        const std::optional<Card> reviewed = store->reviewCard(id, Rating::Good, at(0, 9, 1));
        QVERIFY(reviewed);

        Card edited = *reviewed;
        edited.front = u"new front"_s;
        edited.back = u"new back"_s;
        edited.quote = u"new quote"_s;
        edited.deck = u"Chem"_s;
        edited.schedule = Schedule{.state = CardState::Review, .due = at(30, 0, 0), .stability = 99, .reps = 50};
        QVERIFY(store->updateCard(edited));

        const std::optional<Card> stored = store->card(id);
        QCOMPARE(stored->front, u"new front"_s);
        QCOMPARE(stored->back, u"new back"_s);
        QCOMPARE(stored->quote, u"new quote"_s);
        QCOMPARE(stored->deck, u"Chem"_s);
        compareSchedules(stored->schedule, reviewed->schedule);

        edited.id = 9999;
        QVERIFY(!store->updateCard(edited));
    }

    void removeCard()
    {
        const CardId id = store->addCard(card(0, u"front"_s, u"Bio"_s), at(0, 9, 0));
        QVERIFY(store->removeCard(id));
        QVERIFY(!store->card(id));
        QVERIFY(!store->removeCard(id));
        QVERIFY(store->cards().isEmpty());
    }

    void cardsFilterByDocumentAndDeckNewestFirst()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 0));
        store->addCard(card(a, u"a-bio"_s, u"Bio"_s), at(0, 10, 0));
        store->addCard(card(a, u"a-chem"_s, u"Chem"_s), at(0, 11, 0));
        store->addCard(card(b, u"b-bio"_s, u"Bio"_s), at(0, 12, 0));
        store->addCard(card(0, u"loose"_s, QString()), at(0, 13, 0));

        QCOMPARE(fronts(store->cards()), (QStringList{u"loose"_s, u"b-bio"_s, u"a-chem"_s, u"a-bio"_s}));
        QCOMPARE(fronts(store->cards(a)), (QStringList{u"a-chem"_s, u"a-bio"_s}));
        QCOMPARE(fronts(store->cards(0, u"Bio"_s)), (QStringList{u"b-bio"_s, u"a-bio"_s}));
        QCOMPARE(fronts(store->cards(a, u"Bio"_s)), QStringList{u"a-bio"_s});
        QVERIFY(store->cards(0, u"Physics"_s).isEmpty());
        QVERIFY(store->cards(777).isEmpty());

        QCOMPARE(store->decks(), (QStringList{u"Bio"_s, u"Chem"_s}));
    }

    void dueCardsAreMostOverdueFirst()
    {
        const DocId a = store->touchDocument(doc(u"a"_s), at(0, 9, 0));
        const DocId b = store->touchDocument(doc(u"b"_s), at(0, 9, 0));
        store->addCard(card(a, u"second"_s, u"Bio"_s), at(0, 10, 0));
        const CardId first = store->addCard(card(b, u"first"_s, u"Bio"_s), at(0, 9, 0));
        store->addCard(card(a, u"third"_s, u"Bio"_s), at(0, 11, 0));
        store->addCard(card(a, u"later"_s, u"Bio"_s), at(0, 12, 0));

        const QDateTime now = at(0, 11, 0);
        QCOMPARE(fronts(store->dueCards(now)), (QStringList{u"first"_s, u"second"_s, u"third"_s}));
        QCOMPARE(fronts(store->dueCards(now, 2)), (QStringList{u"first"_s, u"second"_s}));
        QCOMPARE(fronts(store->dueCards(now, 0, a)), (QStringList{u"second"_s, u"third"_s}));
        QCOMPARE(store->dueCount(now), 3);
        QCOMPARE(store->dueCount(now, a), 2);
        QCOMPARE(store->dueCount(at(0, 8, 0)), 0);
        QVERIFY(store->dueCards(at(0, 8, 0)).isEmpty());

        // Graded Good, a new card comes back in ten minutes.
        QVERIFY(store->reviewCard(first, Rating::Good, now));
        QCOMPARE(fronts(store->dueCards(now)), (QStringList{u"second"_s, u"third"_s}));
        QCOMPARE(fronts(store->dueCards(now.addSecs(600))), (QStringList{u"second"_s, u"third"_s, u"first"_s}));
    }

    void reviewCardPersistsTheNextSchedule()
    {
        const CardId id = store->addCard(card(0, u"front"_s, u"Bio"_s), at(0, 9, 0));
        const std::optional<Card> before = store->card(id);

        const std::optional<Card> reviewed = store->reviewCard(id, Rating::Good, at(0, 9, 5));
        QVERIFY(reviewed);
        compareSchedules(reviewed->schedule, nextSchedule(before->schedule, Rating::Good, at(0, 9, 5)));
        compareSchedules(store->card(id)->schedule, reviewed->schedule);
        QCOMPARE(reviewed->front, u"front"_s);

        const std::optional<Card> graduated = store->reviewCard(id, Rating::Good, reviewed->schedule.due);
        compareSchedules(graduated->schedule, nextSchedule(reviewed->schedule, Rating::Good, reviewed->schedule.due));
        QCOMPARE(store->card(id)->schedule.state, CardState::Review);

        QVERIFY(!store->reviewCard(9999, Rating::Good, at(0, 9, 30)));
        QVERIFY(!store->reviewCard(id, Rating(9), at(0, 9, 30)));
        compareSchedules(store->card(id)->schedule, graduated->schedule);
    }

    void reviewCountCountsReviewsByLocalDay()
    {
        const CardId id = store->addCard(card(0, u"front"_s, u"Bio"_s), at(0, 7, 0));
        QCOMPARE(store->reviewCount(kDay), 0);
        store->reviewCard(id, Rating::Again, at(0, 7, 30)); // 21:30 UTC the day before
        store->reviewCard(id, Rating::Good, at(0, 7, 31));
        store->reviewCard(9999, Rating::Good, at(0, 7, 32));
        QCOMPARE(store->reviewCount(kDay), 2);
        QCOMPARE(store->reviewCount(kDay.addDays(-1)), 0);
        QCOMPARE(store->reviewCount(kDay.addDays(1)), 0);

        // Past reviews keep counting after their card is gone.
        store->removeCard(id);
        QCOMPARE(store->reviewCount(kDay), 2);
    }

    void decksIsEmptyWithoutCards()
    {
        QVERIFY(store->decks().isEmpty());
        QVERIFY(store->cards().isEmpty());
        QVERIFY(store->dueCards(at(0, 9, 0)).isEmpty());
        QCOMPARE(store->dueCount(at(0, 9, 0)), 0);
    }

    // --- Export ----------------------------------------------------------------------------

    void ankiTsvEscapesFields()
    {
        const QVector<Card> cards = {
            card(0, u"What is\tATP?"_s, u"Bio"_s),
            Card{.front = u"Line one\nline two\r\nline three\rfour"_s, .back = u"a < b & \"c\""_s, .deck = u"Deck\tName"_s},
            Card{.front = u"#1 rule"_s, .back = u"back"_s},
        };
        const QString expected = u"#separator:tab\n#html:true\n#deck column:3\n"
                                 "What is ATP?\tWhat is ATP? (answer)\tBio\n"
                                 "Line one<br>line two<br>line three<br>four\ta &lt; b &amp; &quot;c&quot;\tDeck Name\n"
                                 "&#35;1 rule\tback\t\n"_s;
        QCOMPARE(toAnkiTsv(cards), expected);
        QCOMPARE(toAnkiTsv({}), u"#separator:tab\n#html:true\n#deck column:3\n"_s);
    }

    // --- Files -----------------------------------------------------------------------------

    void everythingSurvivesReopening()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(u"lectern.db"_s);
        DocId a = 0;
        CardId c = 0;
        Schedule schedule;
        {
            auto opened = Store::open(path);
            QVERIFY2(opened, qPrintable(opened.error_or(QString())));
            Store &s = **opened;
            a = s.touchDocument(doc(u"a"_s), at(0, 9, 0));
            s.setValue(u"tabs"_s, QByteArray("\x01\x00\x02", 3));
            s.setDocumentValue(a, u"zoom"_s, "1.25");
            s.addReadingTime(a, 0, at(0, 9, 0), 60'000, 300);
            s.addReadingTime(a, 1, at(0, 9, 1), 60'000, 300);
            c = s.addCard(card(a, u"front"_s, u"Bio"_s), at(0, 9, 2));
            schedule = s.reviewCard(c, Rating::Easy, at(0, 9, 3))->schedule;
        }
        auto reopened = Store::open(path);
        QVERIFY2(reopened, qPrintable(reopened.error_or(QString())));
        Store &s = **reopened;
        QCOMPARE(paths(s.documents()), QStringList{u"/books/a.pdf"_s});
        QCOMPARE(s.document(a)->lastOpened, at(0, 9, 0));
        QCOMPARE(s.value(u"tabs"_s), QByteArray("\x01\x00\x02", 3));
        QCOMPARE(s.documentValue(a, u"zoom"_s), QByteArray("1.25"));
        QCOMPARE(s.totals(a).seconds, 120);
        QCOMPARE(s.totals(a).pagesRead, 2);
        QCOMPARE(s.sessions(0).size(), 1);
        QCOMPARE(s.card(c)->front, u"front"_s);
        compareSchedules(s.card(c)->schedule, schedule);
        QCOMPARE(s.reviewCount(kDay), 1);
        QCOMPARE(s.decks(), QStringList{u"Bio"_s});

        // History recorded after reopening continues the same session.
        s.addReadingTime(a, 2, at(0, 9, 4), 60'000, 300);
        QCOMPARE(s.sessions(0).size(), 1);
        QCOMPARE(s.sessions(0).first().seconds, 180);
    }

    void twoStoresCoexist()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"shared.db"_s);
        auto first = Store::open(path);
        auto second = Store::open(path);
        auto other = Store::open(u":memory:"_s);
        QVERIFY(first && second && other);

        const DocId a = (*first)->touchDocument(doc(u"a"_s), at(0, 9, 0));
        (*first)->addReadingTime(a, 0, at(0, 9, 0), 60'000, 300);
        QCOMPARE((*second)->totals().seconds, 60);
        QCOMPARE((*second)->document(a)->path, u"/books/a.pdf"_s);
        QVERIFY((*other)->documents().isEmpty());

        // Closing one leaves the others working.
        first->reset();
        (*second)->setValue(u"k"_s, "v");
        QCOMPARE((*second)->value(u"k"_s), QByteArray("v"));
        QVERIFY((*other)->value(u"k"_s).isEmpty());
    }

    void openFailsInAMissingDirectory()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"no/such/dir/lectern.db"_s);
        const auto opened = Store::open(path);
        QVERIFY(!opened);
        QVERIFY(!opened.error().isEmpty());
        QVERIFY(!QFile::exists(dir.filePath(u"no"_s)));
    }

    void openRefusesAFileThatIsNotADatabase()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"notes.db"_s);
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray(4096, 'x'));
        }
        const QByteArray before = fileHash(path);
        const auto opened = Store::open(path);
        QVERIFY(!opened);
        QVERIFY(!opened.error().isEmpty());
        QCOMPARE(fileHash(path), before);
    }

    void openRefusesANewerSchemaWithoutChangingIt()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"future.db"_s);
        {
            RawDb raw(path);
            QVERIFY(raw.exec(u"CREATE TABLE from_the_future (x)"_s));
            QVERIFY(raw.exec(u"PRAGMA user_version = 1000"_s));
        }
        const QByteArray before = fileHash(path);
        const auto opened = Store::open(path);
        QVERIFY(!opened);
        QVERIFY(opened.error().contains(u"newer"_s));
        QCOMPARE(fileHash(path), before);
        QVERIFY(!QFile::exists(path + u"-wal"_s));
    }

    void reopeningACurrentDatabaseChangesNothing()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"lectern.db"_s);
        {
            auto opened = Store::open(path);
            QVERIFY(opened);
            const DocId a = (*opened)->touchDocument(doc(u"a"_s), at(0, 9, 0));
            (*opened)->addReadingTime(a, 0, at(0, 9, 0), 60'000, 300);
        }
        const QByteArray before = fileHash(path);
        for (int i = 0; i < 3; ++i) {
            auto opened = Store::open(path);
            QVERIFY2(opened, qPrintable(opened.error_or(QString())));
            QCOMPARE((*opened)->documents().size(), 1);
            QCOMPARE((*opened)->totals().seconds, 60);
        }
        QCOMPARE(fileHash(path), before);
    }

    void aFailedUpgradeLeavesTheFileAsItWas()
    {
        // A version-0 file that already has a table the schema needs: the upgrade cannot
        // complete, and none of it may stick.
        QTemporaryDir dir;
        const QString path = dir.filePath(u"foreign.db"_s);
        {
            RawDb raw(path);
            QVERIFY(raw.exec(u"CREATE TABLE cards (anything)"_s));
        }
        const auto opened = Store::open(path);
        QVERIFY(!opened);
        QVERIFY(!opened.error().isEmpty());
        RawDb raw(path);
        QCOMPARE(raw.scalar(u"PRAGMA user_version"_s).toInt(), 0);
        QCOMPARE(raw.scalar(u"SELECT COUNT(*) FROM sqlite_schema WHERE name = 'documents'"_s).toInt(), 0);
    }
};

int main(int argc, char *argv[])
{
    // A fixed zone ten hours east of UTC with no daylight saving: each local morning is still
    // the previous day in UTC, so the tests can tell local days from UTC days.
    qputenv("TZ", "LCT-10");
    QCoreApplication app(argc, argv);
    TestStore test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_store.moc"
