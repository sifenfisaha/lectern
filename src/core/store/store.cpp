// SPDX-License-Identifier: GPL-3.0-or-later
#include "store/store.h"

#include <QLoggingCategory>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include <atomic>
#include <limits>
#include <span>
#include <unordered_map>

using namespace Qt::StringLiterals;

Q_STATIC_LOGGING_CATEGORY(lcStore, "lectern.store")

namespace lectern::store {
namespace {

// Times are UTC milliseconds since the epoch. Day columns hold the local calendar day as a
// Julian day number, fixed when the row is written.
//
// `readings` keeps every interval as recorded. The stats read two summaries of it that
// addReadingTime keeps current in the same transaction, so no query scans the intervals:
// `sessions`, one document's runs of readings less than kSessionGapMs apart, and `page_days`,
// the reading time of each page on each local day.
constexpr const char *kSchemaV1[] = {
    R"(CREATE TABLE documents (
        id INTEGER PRIMARY KEY,
        path TEXT NOT NULL,
        fingerprint TEXT NOT NULL,
        title TEXT NOT NULL,
        author TEXT NOT NULL,
        page_count INTEGER NOT NULL,
        added_ms INTEGER NOT NULL,
        last_opened_ms INTEGER NOT NULL))",
    "CREATE INDEX documents_fingerprint ON documents(fingerprint)",
    "CREATE INDEX documents_path ON documents(path)",

    R"(CREATE TABLE app_values (
        key TEXT PRIMARY KEY,
        value BLOB NOT NULL) WITHOUT ROWID)",
    R"(CREATE TABLE document_values (
        doc INTEGER NOT NULL REFERENCES documents(id) ON DELETE CASCADE,
        key TEXT NOT NULL,
        value BLOB NOT NULL,
        PRIMARY KEY (doc, key)) WITHOUT ROWID)",

    R"(CREATE TABLE sessions (
        id INTEGER PRIMARY KEY,
        doc INTEGER NOT NULL REFERENCES documents(id) ON DELETE CASCADE,
        start_ms INTEGER NOT NULL,
        end_ms INTEGER NOT NULL,
        ms INTEGER NOT NULL))",
    "CREATE INDEX sessions_doc_end ON sessions(doc, end_ms)",
    "CREATE INDEX sessions_start ON sessions(start_ms)",

    R"(CREATE TABLE readings (
        id INTEGER PRIMARY KEY,
        session INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
        page INTEGER NOT NULL,
        start_ms INTEGER NOT NULL,
        ms INTEGER NOT NULL,
        words INTEGER NOT NULL))",
    "CREATE INDEX readings_session ON readings(session, page, ms)",

    R"(CREATE TABLE page_days (
        doc INTEGER NOT NULL REFERENCES documents(id) ON DELETE CASCADE,
        page INTEGER NOT NULL,
        day INTEGER NOT NULL,
        ms INTEGER NOT NULL,
        words INTEGER NOT NULL,
        PRIMARY KEY (doc, page, day)) WITHOUT ROWID)",
    "CREATE INDEX page_days_day ON page_days(day, ms, words)",

    R"(CREATE TABLE cards (
        id INTEGER PRIMARY KEY,
        doc INTEGER REFERENCES documents(id) ON DELETE SET NULL,
        page INTEGER NOT NULL,
        front TEXT NOT NULL,
        back TEXT NOT NULL,
        quote TEXT NOT NULL,
        deck TEXT NOT NULL,
        created_ms INTEGER NOT NULL,
        state INTEGER NOT NULL,
        due_ms INTEGER NOT NULL,
        stability REAL NOT NULL,
        difficulty REAL NOT NULL,
        reps INTEGER NOT NULL,
        lapses INTEGER NOT NULL,
        last_review_ms INTEGER))",
    "CREATE INDEX cards_doc ON cards(doc)",
    "CREATE INDEX cards_due ON cards(due_ms)",

    // Reviews outlive their card so that past days keep their counts.
    R"(CREATE TABLE reviews (
        id INTEGER PRIMARY KEY,
        card INTEGER REFERENCES cards(id) ON DELETE SET NULL,
        rating INTEGER NOT NULL,
        reviewed_ms INTEGER NOT NULL,
        day INTEGER NOT NULL))",
    "CREATE INDEX reviews_card ON reviews(card)",
    "CREATE INDEX reviews_day ON reviews(day)",
};

// kMigrations[v] takes a database from schema version v to v + 1. Append steps; never edit one
// that has shipped.
constexpr std::span<const char *const> kMigrations[] = {kSchemaV1};
constexpr int kSchemaVersion = int(std::size(kMigrations));

constexpr qint64 kSessionGapMs = 5 * 60 * 1000;
// A page counts as read in a span (all time, a day, a session) once it has this much reading.
constexpr qint64 kPageReadMs = 3000;
// Speed counts only pages read between these rates; faster was skimmed, slower was left open.
constexpr int kMinWordsPerMinute = 40;
constexpr int kMaxWordsPerMinute = 1000;

constexpr auto kDocColumns = "id, path, fingerprint, title, author, page_count, added_ms, last_opened_ms"_L1;
constexpr auto kCardColumns = "id, doc, page, front, back, quote, deck, created_ms, state, due_ms, "
                              "stability, difficulty, reps, lapses, last_review_ms"_L1;

// doc 0 means every document. Filtering on `doc BETWEEN doc AND lastDoc(doc)` serves both
// meanings with one statement that still uses the index on doc.
qint64 lastDoc(DocId doc)
{
    return doc ? doc : std::numeric_limits<qint64>::max();
}

QDateTime timeFrom(const QVariant &ms)
{
    return ms.isNull() ? QDateTime() : QDateTime::fromMSecsSinceEpoch(ms.toLongLong());
}

QVariant msOrNull(const QDateTime &time)
{
    return time.isValid() ? QVariant(time.toMSecsSinceEpoch()) : QVariant();
}

qint64 localDay(const QDateTime &time)
{
    return time.toLocalTime().date().toJulianDay();
}

// QSQLITE binds a null QString or QByteArray as SQL NULL; the caller meant an empty value.
QVariant bindable(const QVariant &value)
{
    if (value.typeId() == QMetaType::QString && value.toString().isNull())
        return QString(u""_s);
    if (value.typeId() == QMetaType::QByteArray && value.toByteArray().isNull())
        return QByteArray("");
    return value;
}

DocRecord docFrom(const QSqlQuery &q)
{
    return {.id = q.value(0).toLongLong(),
            .path = q.value(1).toString(),
            .fingerprint = q.value(2).toString(),
            .title = clipped(q.value(3).toString(), kLabelChars),
            .author = clipped(q.value(4).toString(), kLabelChars),
            .pageCount = q.value(5).toInt(),
            .added = timeFrom(q.value(6)),
            .lastOpened = timeFrom(q.value(7))};
}

Card cardFrom(const QSqlQuery &q)
{
    const int state = q.value(8).toInt();
    return {.id = q.value(0).toLongLong(),
            .doc = q.value(1).toLongLong(),
            .page = q.value(2).toInt(),
            .front = q.value(3).toString(),
            .back = q.value(4).toString(),
            .quote = q.value(5).toString(),
            .deck = q.value(6).toString(),
            .created = timeFrom(q.value(7)),
            .schedule = {.state = state >= 0 && state <= 3 ? CardState(state) : CardState::New,
                         .due = timeFrom(q.value(9)),
                         .stability = q.value(10).toDouble(),
                         .difficulty = q.value(11).toDouble(),
                         .reps = q.value(12).toInt(),
                         .lapses = q.value(13).toInt(),
                         .lastReview = timeFrom(q.value(14))}};
}

int seconds(const QVariant &ms)
{
    return int(ms.toLongLong() / 1000);
}

} // namespace

struct Store::Impl {
    QString connection;
    QSqlDatabase db;
    // Prepared once per connection. Node-based so a pointer from run() survives later inserts.
    std::unordered_map<QString, QSqlQuery> statements;

    ~Impl()
    {
        statements.clear();
        db.close();
        db = QSqlDatabase();
        if (!connection.isEmpty())
            QSqlDatabase::removeDatabase(connection);
    }

    // Binds `args` in order and runs `sql`. Returns nullptr after logging the error. A caller
    // that reads rows must finish() the query, or the connection keeps reading an old snapshot.
    QSqlQuery *run(const QString &sql, std::initializer_list<QVariant> args)
    {
        auto it = statements.find(sql);
        if (it == statements.end()) {
            QSqlQuery q(db);
            q.setForwardOnly(true);
            if (!q.prepare(sql)) {
                qCWarning(lcStore) << "prepare failed:" << q.lastError().text() << sql;
                return nullptr;
            }
            it = statements.emplace(sql, std::move(q)).first;
        }
        QSqlQuery &q = it->second;
        int i = 0;
        for (const QVariant &arg : args)
            q.bindValue(i++, bindable(arg));
        if (!q.exec()) {
            qCWarning(lcStore) << "query failed:" << q.lastError().text() << sql;
            q.finish();
            return nullptr;
        }
        return &q;
    }

    bool exec(const QString &sql, std::initializer_list<QVariant> args = {})
    {
        QSqlQuery *q = run(sql, args);
        if (q)
            q->finish();
        return q;
    }

    template <class Row>
    void select(const QString &sql, std::initializer_list<QVariant> args, Row &&row)
    {
        if (QSqlQuery *q = run(sql, args)) {
            while (q->next())
                row(*q);
            q->finish();
        }
    }

    // One transaction per write call. `body` returns false to roll back.
    template <class Body>
    bool write(Body &&body)
    {
        if (!exec(u"BEGIN IMMEDIATE"_s))
            return false;
        if (body() && exec(u"COMMIT"_s))
            return true;
        exec(u"ROLLBACK"_s);
        return false;
    }

    std::optional<QString> openSchema();
    DocId findDocument(const DocRecord &seen);
};

std::optional<QString> Store::Impl::openSchema()
{
    const auto userVersion = [this]() -> std::expected<int, QString> {
        QSqlQuery q(db);
        if (!q.exec(u"PRAGMA user_version"_s) || !q.next())
            return std::unexpected(QStringLiteral("Cannot read the schema version: %1").arg(q.lastError().text()));
        return q.value(0).toInt();
    };
    const auto newer = [](int version) {
        return QStringLiteral("The database was written by a newer version of Lectern (schema %1; this version "
                              "reads up to %2). Update Lectern to open it.")
            .arg(version)
            .arg(kSchemaVersion);
    };

    // Read the version before anything writes, so that a newer file is refused untouched.
    std::expected<int, QString> version = userVersion();
    if (!version)
        return version.error();
    if (*version > kSchemaVersion)
        return newer(*version);

    QSqlQuery pragmas(db);
    for (const QString &sql : {u"PRAGMA journal_mode = WAL"_s, u"PRAGMA synchronous = NORMAL"_s, u"PRAGMA foreign_keys = ON"_s}) {
        if (!pragmas.exec(sql))
            return QStringLiteral("Cannot configure the database: %1").arg(pragmas.lastError().text());
    }

    // All pending steps run in one transaction, re-reading the version inside it, so a crash or
    // a second process opening the same file at the same moment leaves a consistent schema.
    QSqlQuery q(db);
    if (!q.exec(u"BEGIN IMMEDIATE"_s))
        return QStringLiteral("Cannot lock the database: %1").arg(q.lastError().text());
    const auto fail = [&](const QString &message) {
        q.exec(u"ROLLBACK"_s);
        return message;
    };
    version = userVersion();
    if (!version)
        return fail(version.error());
    if (*version > kSchemaVersion)
        return fail(newer(*version));
    for (int v = *version; v < kSchemaVersion; ++v) {
        for (const char *sql : kMigrations[v]) {
            if (!q.exec(QString::fromLatin1(sql)))
                return fail(QStringLiteral("Cannot upgrade the database to schema %1: %2").arg(v + 1).arg(q.lastError().text()));
        }
    }
    if (*version < kSchemaVersion && !q.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion)))
        return fail(QStringLiteral("Cannot record the schema version: %1").arg(q.lastError().text()));
    if (!q.exec(u"COMMIT"_s))
        return fail(QStringLiteral("Cannot commit the schema: %1").arg(q.lastError().text()));
    return std::nullopt;
}

Store::Store() : d(std::make_unique<Impl>()) {}

Store::~Store() = default;

std::expected<std::unique_ptr<Store>, QString> Store::open(const QString &path)
{
    static std::atomic<quint64> connections;
    std::unique_ptr<Store> store(new Store);
    Impl &d = *store->d;
    d.connection = QStringLiteral("lectern.store.%1").arg(++connections);
    d.db = QSqlDatabase::addDatabase(u"QSQLITE"_s, d.connection);
    d.db.setDatabaseName(path);
    if (!d.db.open())
        return std::unexpected(QStringLiteral("Cannot open %1: %2").arg(path, d.db.lastError().text()));
    if (std::optional<QString> error = d.openSchema())
        return std::unexpected(QStringLiteral("%1: %2").arg(path, *error));
    return store;
}

// --- Library ---------------------------------------------------------------------------------

DocId Store::Impl::findDocument(const DocRecord &seen)
{
    DocId found = 0;
    const auto take = [&](const QSqlQuery &q) { found = q.value(0).toLongLong(); };
    if (!seen.fingerprint.isEmpty())
        select(u"SELECT id FROM documents WHERE fingerprint = ? ORDER BY last_opened_ms DESC, id DESC LIMIT 1"_s,
               {seen.fingerprint}, take);
    if (!found && !seen.path.isEmpty())
        select(u"SELECT id FROM documents WHERE path = ? ORDER BY last_opened_ms DESC, id DESC LIMIT 1"_s,
               {seen.path}, take);
    return found;
}

DocId Store::touchDocument(const DocRecord &seen, const QDateTime &now)
{
    if ((seen.path.isEmpty() && seen.fingerprint.isEmpty()) || !now.isValid()) {
        qCWarning(lcStore) << "touchDocument needs a path or a fingerprint, and a valid time";
        return 0;
    }
    DocId id = 0;
    const bool ok = d->write([&] {
        id = d->findDocument(seen);
        if (id) {
            return d->exec(u"UPDATE documents SET path = ?, fingerprint = ?, title = ?, author = ?, page_count = ?, "
                           "last_opened_ms = ? WHERE id = ?"_s,
                           {seen.path, seen.fingerprint, seen.title, seen.author, seen.pageCount,
                            now.toMSecsSinceEpoch(), id});
        }
        QSqlQuery *q = d->run(u"INSERT INTO documents (path, fingerprint, title, author, page_count, added_ms, "
                              "last_opened_ms) VALUES (?, ?, ?, ?, ?, ?, ?)"_s,
                              {seen.path, seen.fingerprint, seen.title, seen.author, seen.pageCount,
                               now.toMSecsSinceEpoch(), now.toMSecsSinceEpoch()});
        if (q)
            id = q->lastInsertId().toLongLong();
        return q != nullptr;
    });
    return ok ? id : 0;
}

void Store::setFingerprint(DocId doc, const QString &fingerprint)
{
    d->write([&] { return d->exec(u"UPDATE documents SET fingerprint = ? WHERE id = ?"_s, {fingerprint, doc}); });
}

std::optional<DocRecord> Store::document(DocId doc) const
{
    std::optional<DocRecord> found;
    d->select(u"SELECT %1 FROM documents WHERE id = ?"_s.arg(kDocColumns), {doc},
              [&](const QSqlQuery &q) { found = docFrom(q); });
    return found;
}

QVector<DocRecord> Store::documents() const
{
    QVector<DocRecord> docs;
    d->select(u"SELECT %1 FROM documents ORDER BY last_opened_ms DESC, id DESC"_s.arg(kDocColumns), {},
              [&](const QSqlQuery &q) { docs.append(docFrom(q)); });
    return docs;
}

void Store::removeDocument(DocId doc)
{
    // Foreign keys cascade to the history and values and detach the cards.
    d->write([&] { return d->exec(u"DELETE FROM documents WHERE id = ?"_s, {doc}); });
}

// --- Saved state -----------------------------------------------------------------------------

QByteArray Store::value(const QString &key) const
{
    QByteArray found;
    d->select(u"SELECT value FROM app_values WHERE key = ?"_s, {key},
              [&](const QSqlQuery &q) { found = q.value(0).toByteArray(); });
    return found;
}

void Store::setValue(const QString &key, const QByteArray &value)
{
    d->write([&] {
        return d->exec(u"INSERT INTO app_values (key, value) VALUES (?, ?) "
                       "ON CONFLICT (key) DO UPDATE SET value = excluded.value"_s,
                       {key, value});
    });
}

QByteArray Store::documentValue(DocId doc, const QString &key) const
{
    QByteArray found;
    d->select(u"SELECT value FROM document_values WHERE doc = ? AND key = ?"_s, {doc, key},
              [&](const QSqlQuery &q) { found = q.value(0).toByteArray(); });
    return found;
}

void Store::setDocumentValue(DocId doc, const QString &key, const QByteArray &value)
{
    d->write([&] {
        return d->exec(u"INSERT INTO document_values (doc, key, value) VALUES (?, ?, ?) "
                       "ON CONFLICT (doc, key) DO UPDATE SET value = excluded.value"_s,
                       {doc, key, value});
    });
}

// --- Reading history -------------------------------------------------------------------------

void Store::addReadingTime(DocId doc, PageIndex page, const QDateTime &start, int milliseconds, int words)
{
    if (doc <= 0 || page < 0 || !start.isValid() || milliseconds <= 0 || words < 0) {
        qCWarning(lcStore) << "addReadingTime ignored invalid reading" << doc << page << start << milliseconds << words;
        return;
    }
    const qint64 begin = start.toMSecsSinceEpoch();
    const qint64 end = begin + milliseconds;
    d->write([&] {
        // The sessions within reach of this reading. It can bridge two of them, so all merge
        // into the earliest.
        struct Touched {
            qint64 id, start, end, ms;
        };
        QVector<Touched> touched;
        d->select(u"SELECT id, start_ms, end_ms, ms FROM sessions "
                  "WHERE doc = ? AND end_ms > ? AND start_ms < ? ORDER BY start_ms"_s,
                  {doc, begin - kSessionGapMs, end + kSessionGapMs}, [&](const QSqlQuery &q) {
                      touched.append({q.value(0).toLongLong(), q.value(1).toLongLong(), q.value(2).toLongLong(),
                                      q.value(3).toLongLong()});
                  });

        qint64 session = 0;
        if (touched.isEmpty()) {
            QSqlQuery *q = d->run(u"INSERT INTO sessions (doc, start_ms, end_ms, ms) VALUES (?, ?, ?, ?)"_s,
                                  {doc, begin, end, milliseconds});
            if (!q)
                return false;
            session = q->lastInsertId().toLongLong();
        } else {
            session = touched.first().id;
            qint64 sessionStart = begin, sessionEnd = end, sessionMs = milliseconds;
            for (const Touched &t : touched) {
                sessionStart = std::min(sessionStart, t.start);
                sessionEnd = std::max(sessionEnd, t.end);
                sessionMs += t.ms;
                if (t.id != session
                    && (!d->exec(u"UPDATE readings SET session = ? WHERE session = ?"_s, {session, t.id})
                        || !d->exec(u"DELETE FROM sessions WHERE id = ?"_s, {t.id}))) {
                    return false;
                }
            }
            if (!d->exec(u"UPDATE sessions SET start_ms = ?, end_ms = ?, ms = ? WHERE id = ?"_s,
                         {sessionStart, sessionEnd, sessionMs, session})) {
                return false;
            }
        }
        return d->exec(u"INSERT INTO readings (session, page, start_ms, ms, words) VALUES (?, ?, ?, ?, ?)"_s,
                       {session, page, begin, milliseconds, words})
            && d->exec(u"INSERT INTO page_days (doc, page, day, ms, words) VALUES (?, ?, ?, ?, ?) "
                       "ON CONFLICT (doc, page, day) DO UPDATE "
                       "SET ms = ms + excluded.ms, words = MAX(words, excluded.words)"_s,
                       {doc, page, localDay(start), milliseconds, words});
    });
}

Totals Store::totals(DocId doc) const
{
    Totals totals;
    d->select(u"SELECT SUM(ms), MIN(start_ms), MAX(end_ms), COUNT(*) FROM sessions WHERE doc BETWEEN ? AND ?"_s,
              {doc, lastDoc(doc)}, [&](const QSqlQuery &q) {
                  totals.seconds = seconds(q.value(0));
                  totals.firstRead = timeFrom(q.value(1));
                  totals.lastRead = timeFrom(q.value(2));
                  totals.sessions = q.value(3).toInt();
              });
    d->select(u"SELECT COUNT(*) FROM (SELECT 1 FROM page_days WHERE doc BETWEEN ? AND ? "
              "GROUP BY doc, page HAVING SUM(ms) >= ?)"_s,
              {doc, lastDoc(doc), kPageReadMs}, [&](const QSqlQuery &q) { totals.pagesRead = q.value(0).toInt(); });
    return totals;
}

QVector<PageTime> Store::pageTimes(DocId doc) const
{
    QVector<PageTime> pages;
    d->select(u"SELECT page, SUM(ms) FROM page_days WHERE doc BETWEEN ? AND ? GROUP BY page ORDER BY page"_s,
              {doc, lastDoc(doc)},
              [&](const QSqlQuery &q) { pages.append({q.value(0).toInt(), seconds(q.value(1))}); });
    return pages;
}

QVector<DayTotal> Store::dailyTotals(const QDate &from, const QDate &to, DocId doc) const
{
    if (!from.isValid() || !to.isValid() || from > to)
        return {};
    QVector<DayTotal> days(from.daysTo(to) + 1);
    for (qsizetype i = 0; i < days.size(); ++i)
        days[i].day = from.addDays(i);
    d->select(u"SELECT day, SUM(ms), SUM(ms >= ?), SUM(CASE WHEN ms >= ? THEN words ELSE 0 END) FROM page_days "
              "WHERE day BETWEEN ? AND ? AND doc BETWEEN ? AND ? GROUP BY day"_s,
              {kPageReadMs, kPageReadMs, from.toJulianDay(), to.toJulianDay(), doc, lastDoc(doc)},
              [&](const QSqlQuery &q) {
                  DayTotal &day = days[q.value(0).toLongLong() - from.toJulianDay()];
                  day.seconds = seconds(q.value(1));
                  day.pages = q.value(2).toInt();
                  day.words = q.value(3).toInt();
              });
    return days;
}

QVector<Session> Store::sessions(int limit, DocId doc) const
{
    QVector<Session> found;
    // Limit before counting pages, or SQLite counts them for every session before sorting.
    d->select(u"SELECT s.doc, s.start_ms, s.end_ms, s.ms, "
              "       (SELECT COUNT(*) FROM (SELECT 1 FROM readings r WHERE r.session = s.id "
              "                              GROUP BY r.page HAVING SUM(r.ms) >= ?)) "
              "FROM (SELECT * FROM sessions WHERE doc BETWEEN ? AND ? ORDER BY start_ms DESC, id DESC LIMIT ?) s "
              "ORDER BY s.start_ms DESC, s.id DESC"_s,
              {kPageReadMs, doc, lastDoc(doc), limit > 0 ? limit : -1}, [&](const QSqlQuery &q) {
                  found.append({.doc = q.value(0).toLongLong(),
                                .start = timeFrom(q.value(1)),
                                .end = timeFrom(q.value(2)),
                                .seconds = seconds(q.value(3)),
                                .pages = q.value(4).toInt()});
              });
    return found;
}

Speed Store::speed(DocId doc) const
{
    Speed speed;
    d->select(u"SELECT SUM(w), SUM(t), COUNT(*) "
              "FROM (SELECT MAX(words) AS w, SUM(ms) AS t FROM page_days WHERE doc BETWEEN ? AND ? GROUP BY doc, page) "
              "WHERE w * 60000 BETWEEN ? * t AND ? * t"_s,
              {doc, lastDoc(doc), kMinWordsPerMinute, kMaxWordsPerMinute}, [&](const QSqlQuery &q) {
                  const double ms = q.value(1).toDouble();
                  if (ms > 0) {
                      speed.wordsPerMinute = q.value(0).toDouble() / (ms / 60'000.0);
                      speed.pagesPerHour = q.value(2).toDouble() / (ms / 3'600'000.0);
                  }
              });
    return speed;
}

Streak Store::streak(const QDate &today) const
{
    Streak streak;
    if (!today.isValid())
        return streak;
    qint64 previous = 0;
    int run = 0;
    d->select(u"SELECT DISTINCT day FROM page_days WHERE day <= ? ORDER BY day"_s, {today.toJulianDay()},
              [&](const QSqlQuery &q) {
                  const qint64 day = q.value(0).toLongLong();
                  run = day == previous + 1 ? run + 1 : 1;
                  previous = day;
                  streak.longest = std::max(streak.longest, run);
              });
    if (run > 0 && previous >= today.toJulianDay() - 1)
        streak.current = run;
    return streak;
}

// --- Flashcards ------------------------------------------------------------------------------

CardId Store::addCard(const Card &card, const QDateTime &now)
{
    if (!now.isValid()) {
        qCWarning(lcStore) << "addCard needs a valid time";
        return 0;
    }
    const Schedule fresh{.state = CardState::New, .due = now};
    CardId id = 0;
    const bool ok = d->write([&] {
        QSqlQuery *q = d->run(u"INSERT INTO cards (doc, page, front, back, quote, deck, created_ms, state, due_ms, "
                              "stability, difficulty, reps, lapses, last_review_ms) "
                              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"_s,
                              {card.doc ? QVariant(card.doc) : QVariant(), card.page, card.front, card.back,
                               card.quote, card.deck,
                               (card.created.isValid() ? card.created : now).toMSecsSinceEpoch(),
                               int(fresh.state), fresh.due.toMSecsSinceEpoch(), fresh.stability, fresh.difficulty,
                               fresh.reps, fresh.lapses, msOrNull(fresh.lastReview)});
        if (q)
            id = q->lastInsertId().toLongLong();
        return q != nullptr;
    });
    return ok ? id : 0;
}

bool Store::updateCard(const Card &card)
{
    bool changed = false;
    d->write([&] {
        QSqlQuery *q = d->run(u"UPDATE cards SET front = ?, back = ?, quote = ?, deck = ? WHERE id = ?"_s,
                              {card.front, card.back, card.quote, card.deck, card.id});
        changed = q && q->numRowsAffected() > 0;
        return q != nullptr;
    });
    return changed;
}

bool Store::removeCard(CardId card)
{
    bool removed = false;
    d->write([&] {
        QSqlQuery *q = d->run(u"DELETE FROM cards WHERE id = ?"_s, {card});
        removed = q && q->numRowsAffected() > 0;
        return q != nullptr;
    });
    return removed;
}

std::optional<Card> Store::card(CardId card) const
{
    std::optional<Card> found;
    d->select(u"SELECT %1 FROM cards WHERE id = ?"_s.arg(kCardColumns), {card},
              [&](const QSqlQuery &q) { found = cardFrom(q); });
    return found;
}

QVector<Card> Store::cards(DocId doc, const QString &deck) const
{
    QVector<Card> found;
    d->select(u"SELECT %1 FROM cards WHERE IFNULL(doc, 0) BETWEEN ? AND ? AND (? = '' OR deck = ?) "
              "ORDER BY created_ms DESC, id DESC"_s.arg(kCardColumns),
              {doc, lastDoc(doc), deck, deck}, [&](const QSqlQuery &q) { found.append(cardFrom(q)); });
    return found;
}

QVector<Card> Store::dueCards(const QDateTime &now, int limit, DocId doc) const
{
    QVector<Card> found;
    if (!now.isValid())
        return found;
    d->select(u"SELECT %1 FROM cards WHERE due_ms <= ? AND IFNULL(doc, 0) BETWEEN ? AND ? "
              "ORDER BY due_ms, id LIMIT ?"_s.arg(kCardColumns),
              {now.toMSecsSinceEpoch(), doc, lastDoc(doc), limit > 0 ? limit : -1},
              [&](const QSqlQuery &q) { found.append(cardFrom(q)); });
    return found;
}

int Store::dueCount(const QDateTime &now, DocId doc) const
{
    int count = 0;
    if (!now.isValid())
        return count;
    d->select(u"SELECT COUNT(*) FROM cards WHERE due_ms <= ? AND IFNULL(doc, 0) BETWEEN ? AND ?"_s,
              {now.toMSecsSinceEpoch(), doc, lastDoc(doc)}, [&](const QSqlQuery &q) { count = q.value(0).toInt(); });
    return count;
}

QStringList Store::decks() const
{
    QStringList found;
    d->select(u"SELECT DISTINCT deck FROM cards WHERE deck <> '' ORDER BY deck"_s, {},
              [&](const QSqlQuery &q) { found.append(q.value(0).toString()); });
    return found;
}

std::optional<Card> Store::reviewCard(CardId id, Rating rating, const QDateTime &now)
{
    if (rating < Rating::Again || rating > Rating::Easy || !now.isValid())
        return std::nullopt;
    std::optional<Card> reviewed;
    const bool ok = d->write([&] {
        reviewed = card(id);
        if (!reviewed)
            return false;
        reviewed->schedule = nextSchedule(reviewed->schedule, rating, now);
        const Schedule &s = reviewed->schedule;
        return d->exec(u"UPDATE cards SET state = ?, due_ms = ?, stability = ?, difficulty = ?, reps = ?, lapses = ?, "
                       "last_review_ms = ? WHERE id = ?"_s,
                       {int(s.state), s.due.toMSecsSinceEpoch(), s.stability, s.difficulty, s.reps, s.lapses,
                        msOrNull(s.lastReview), id})
            && d->exec(u"INSERT INTO reviews (card, rating, reviewed_ms, day) VALUES (?, ?, ?, ?)"_s,
                       {id, int(rating), now.toMSecsSinceEpoch(), localDay(now)});
    });
    return ok ? reviewed : std::nullopt;
}

int Store::reviewCount(const QDate &day) const
{
    int count = 0;
    d->select(u"SELECT COUNT(*) FROM reviews WHERE day = ?"_s, {day.toJulianDay()},
              [&](const QSqlQuery &q) { count = q.value(0).toInt(); });
    return count;
}

// --- Export ----------------------------------------------------------------------------------

QString toAnkiTsv(const QVector<Card> &cards)
{
    // Fields are HTML, which is what makes <br> a line break in Anki; the headers tell Anki
    // so and route the third column to the deck.
    const auto field = [](const QString &text) {
        QString html = text.toHtmlEscaped();
        html.replace(u"\r\n"_s, u"<br>"_s).replace(u'\r', u"<br>"_s).replace(u'\n', u"<br>"_s);
        return html.replace(u'\t', u' ');
    };
    QString tsv = u"#separator:tab\n#html:true\n#deck column:3\n"_s;
    for (const Card &card : cards) {
        QString line = field(card.front) + u'\t' + field(card.back) + u'\t' + field(card.deck);
        // Anki skips lines that start with '#' as comments.
        if (line.startsWith(u'#'))
            line.replace(0, 1, u"&#35;"_s);
        tsv += line + u'\n';
    }
    return tsv;
}

} // namespace lectern::store
