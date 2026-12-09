// SPDX-License-Identifier: GPL-3.0-or-later
// Writes about ten weeks of believable reading into a Lectern library, ending now, so that
// interface scenarios can look at a full stats screen. The documents are test fixtures.
//
//   lectern-stats-seed <database> <fixtures folder>
//
// The library may be open in a running Lectern: the store uses WAL, so this is a second writer.
#include "store/store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

#include <random>

using namespace lectern::store;

namespace {

struct Book {
    const char *file;
    const char *title;
    int pages;
    int words; ///< Words on a typical page.
    int weight; ///< How often a session picks it.
};

// The long book is the one being read; the short pieces come back now and then.
constexpr Book kBooks[] = {
    {"big.pdf", "Collected Lectures on Reading", 3008, 226, 10},
    {"book.pdf", "The Lectern Handbook", 16, 245, 3},
    {"library/Spaced-Repetition.pdf", "Spaced Repetition", 2, 300, 2},
    {"library/Memory-Models.pdf", "Memory Models", 1, 300, 1},
    {"library/Typography-Basics.pdf", "Typography Basics", 1, 280, 1},
    {"library/Reading-Speed.pdf", "Reading Speed", 1, 280, 1},
    {"library/Color-And-Contrast.pdf", "Color And Contrast", 1, 260, 1},
};

constexpr int kDays = 72;

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    QTextStream err(stderr), out(stdout);
    if (args.size() != 3) {
        err << "usage: lectern-stats-seed <database> <fixtures folder>\n";
        return 2;
    }
    auto opened = Store::open(args[1]);
    if (!opened) {
        err << opened.error() << '\n';
        return 1;
    }
    Store &store = **opened;
    const QDir fixtures(args[2]);
    const QDateTime now = QDateTime::currentDateTime();

    // Reuse a document the library already has, so a running app keeps its record.
    QHash<QString, DocId> known;
    for (const DocRecord &doc : store.documents())
        known.insert(doc.path, doc.id);
    QVector<DocId> ids;
    QVector<int> weights;
    for (const Book &book : kBooks) {
        const QString path = QFileInfo(fixtures.filePath(QString::fromLatin1(book.file))).canonicalFilePath();
        if (path.isEmpty()) {
            err << "missing fixture " << book.file << '\n';
            return 1;
        }
        DocId id = known.value(path);
        if (!id)
            id = store.touchDocument({.path = path, .title = QString::fromLatin1(book.title), .pageCount = book.pages},
                                     now.addDays(-kDays));
        ids.append(id);
        weights.append(book.weight);
    }

    std::mt19937 rng(7);
    const auto chance = [&](double p) { return std::bernoulli_distribution(p)(rng); };
    const auto uniform = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
    std::discrete_distribution<int> pickBook(weights.begin(), weights.end());

    QVector<int> place(std::size(kBooks), 0); // The page each book was left at.
    int readings = 0, sessions = 0;
    const QDate today = now.date();
    for (int ago = kDays - 1; ago >= 0; --ago) {
        const QDate day = today.addDays(-ago);
        // A habit that firms up: patchy two months ago, nearly daily in the last weeks, with a
        // break that ends the longest streak and a current one that runs through today.
        const double odds = ago > 40 ? 0.45 : ago > 12 ? 0.85 : 1.0;
        if ((ago >= 10 && ago <= 12) || !chance(odds))
            continue;
        const int dayOfWeek = day.dayOfWeek();
        const int count = dayOfWeek >= 6 ? 3 : chance(0.4) ? 2 : 1;
        const int startHours[] = {7, 12, 20};
        for (int s = 0; s < count; ++s) {
            const int b = pickBook(rng);
            const Book &book = kBooks[b];
            const double wordsPerMinute = uniform(205, 285);
            const int minutes = book.pages > 20 ? int(uniform(14, dayOfWeek >= 6 ? 75 : 45)) : int(uniform(3, 9));
            QDateTime at(day, QTime(startHours[(s + (dayOfWeek % 2)) % 3], int(uniform(0, 50))));
            const QDateTime stop = at.addSecs(minutes * 60);
            // Today's reading ends well before now, so the scenario's own session stays separate.
            if (ago == 0 && stop > now.addSecs(-20 * 60))
                continue;
            ++sessions;
            int page = place[b] % book.pages;
            while (at < stop) {
                // Hard pages hold the reader; some are only glanced at.
                double factor = uniform(0.7, 1.35);
                if (chance(0.06))
                    factor *= uniform(2.0, 3.2);
                if (chance(0.04))
                    factor = 0.05;
                const int words = int(book.words * uniform(0.85, 1.1));
                const int ms = std::max(1500, int(words / wordsPerMinute * 60000 * factor));
                store.addReadingTime(ids[b], page, at, ms, words);
                ++readings;
                at = at.addMSecs(ms + 400);
                if (chance(0.03) && page > 0)
                    --page; // Back to check something.
                else
                    page = (page + 1) % book.pages;
            }
            place[b] = page;
        }
    }
    for (int b = 0; b < int(std::size(kBooks)); ++b) {
        if (place[b] > 0)
            store.setDocumentValue(ids[b], QStringLiteral("view"), QByteArray("{\"page\":") + QByteArray::number(place[b]) + '}');
    }
    out << "seeded " << readings << " readings in " << sessions << " sessions\n";
    return 0;
}
