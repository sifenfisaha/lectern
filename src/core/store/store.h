// SPDX-License-Identifier: GPL-3.0-or-later
// The reader's own database: the library, reading history, flashcards and saved state.
// One SQLite file. Use a Store from the thread that opened it.
#pragma once

#include "base/types.h"
#include "store/scheduler.h"

#include <QDate>

#include <expected>
#include <memory>
#include <optional>

namespace lectern::store {

using DocId = qint64;  ///< 0 means "no document" or "the whole library", as each function says.
using CardId = qint64;

struct DocRecord {
    DocId id = 0;
    QString path;
    QString fingerprint; ///< Hash of the file's content, chosen by the caller.
    QString title;
    QString author;
    int pageCount = 0;
    QDateTime added;
    QDateTime lastOpened;
};

struct DayTotal {
    QDate day;
    int seconds = 0;
    int pages = 0; ///< Distinct pages read that day.
    int words = 0;
};

struct Totals {
    int seconds = 0;
    int pagesRead = 0; ///< Distinct pages with at least 3 seconds of reading.
    int sessions = 0;
    QDateTime firstRead;
    QDateTime lastRead;
};

struct PageTime {
    PageIndex page = 0;
    int seconds = 0;
};

/// A stretch of reading one document. Readings less than 5 minutes apart belong to one session.
struct Session {
    DocId doc = 0;
    QDateTime start;
    QDateTime end;
    int seconds = 0; ///< Time actually spent reading, without the gaps.
    int pages = 0;
};

struct Speed {
    double wordsPerMinute = 0.0;
    double pagesPerHour = 0.0;
};

struct Streak {
    int current = 0; ///< Consecutive days with reading, ending today or yesterday.
    int longest = 0;
};

struct Card {
    CardId id = 0;
    DocId doc = 0; ///< 0 when the card is not tied to a document.
    PageIndex page = -1;
    QString front;
    QString back;
    QString quote; ///< The selected text the card was made from.
    QString deck;
    QDateTime created;
    Schedule schedule;
};

class Store {
public:
    /// Opens or creates the database and brings its schema up to date. ":memory:" keeps it in RAM.
    static std::expected<std::unique_ptr<Store>, QString> open(const QString &path);
    ~Store();

    // --- Library ---------------------------------------------------------------------------

    /// Records that a document was opened. Finds it by fingerprint, then by path, else adds it.
    /// Stores the path, fingerprint, title, author and page count from `seen` and sets
    /// lastOpened to `now`. Returns its id.
    DocId touchDocument(const DocRecord &seen, const QDateTime &now);
    /// Call after the app rewrites the file, so the document is still found by fingerprint.
    void setFingerprint(DocId doc, const QString &fingerprint);
    std::optional<DocRecord> document(DocId doc) const;
    /// Most recently opened first.
    QVector<DocRecord> documents() const;
    /// Forgets the document with its history and saved values. Its cards stay, detached.
    void removeDocument(DocId doc);

    // --- Saved state: opaque values the app encodes itself ----------------------------------

    QByteArray value(const QString &key) const;
    void setValue(const QString &key, const QByteArray &value);
    QByteArray documentValue(DocId doc, const QString &key) const;
    void setDocumentValue(DocId doc, const QString &key, const QByteArray &value);

    // --- Reading history --------------------------------------------------------------------

    /// Records that `page` was being read from `start` for `milliseconds`. `words` is the
    /// number of words on that page.
    void addReadingTime(DocId doc, PageIndex page, const QDateTime &start, int milliseconds, int words);

    /// For these queries doc 0 means the whole library.
    Totals totals(DocId doc = 0) const;
    QVector<PageTime> pageTimes(DocId doc) const; ///< Ascending by page; pages never read are absent.
    /// One entry per day from `from` to `to` inclusive, including days without reading.
    QVector<DayTotal> dailyTotals(const QDate &from, const QDate &to, DocId doc = 0) const;
    QVector<Session> sessions(int limit, DocId doc = 0) const; ///< Newest first.
    /// Reading speed over pages that were actually read: a page skimmed faster than 1000 words
    /// per minute or left open slower than 40 is not counted.
    Speed speed(DocId doc = 0) const;
    Streak streak(const QDate &today) const;

    // --- Flashcards -------------------------------------------------------------------------

    /// Adds a card. A card without `created` gets `now`; its schedule starts as New, due now.
    CardId addCard(const Card &card, const QDateTime &now);
    /// Changes front, back, quote and deck. The schedule only changes through reviewCard.
    bool updateCard(const Card &card);
    bool removeCard(CardId card);
    std::optional<Card> card(CardId card) const;
    /// Newest first. doc 0 means every document; an empty deck means every deck.
    QVector<Card> cards(DocId doc = 0, const QString &deck = {}) const;
    /// Cards to study now: those due at or before `now`, most overdue first. limit 0 = no limit.
    QVector<Card> dueCards(const QDateTime &now, int limit = 0, DocId doc = 0) const;
    int dueCount(const QDateTime &now, DocId doc = 0) const;
    QStringList decks() const;
    /// Grades a card: reschedules it with nextSchedule and logs the review. Returns the card as
    /// stored, or nothing when it does not exist.
    std::optional<Card> reviewCard(CardId card, Rating rating, const QDateTime &now);
    int reviewCount(const QDate &day) const;

private:
    Store();
    struct Impl;
    std::unique_ptr<Impl> d;
};

/// Cards as tab-separated text that Anki imports: front, back, deck. Tabs and line breaks
/// inside a field become spaces and <br>.
QString toAnkiTsv(const QVector<Card> &cards);

} // namespace lectern::store
