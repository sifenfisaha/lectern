// SPDX-License-Identifier: GPL-3.0-or-later
#include "flashcards.h"

#include "core/app.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <QQmlEngine>
#include <QRegularExpression>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace lectern {

namespace {

constexpr auto kLastDeck = "flashcards/lastDeck";

QString valueText(const QByteArray &bytes)
{
    return QString::fromUtf8(bytes).trimmed();
}

} // namespace

Flashcards *Flashcards::instance()
{
    static Flashcards *flashcards = new Flashcards(qApp);
    return flashcards;
}

Flashcards *Flashcards::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

store::Store *Flashcards::store() const
{
    return App::instance()->store();
}

QVariantMap Flashcards::toMap(const store::Card &card) const
{
    QVariantMap map{{u"id"_s, card.id},
                    {u"doc"_s, card.doc},
                    {u"page"_s, card.page},
                    {u"front"_s, card.front},
                    {u"back"_s, card.back},
                    {u"quote"_s, card.quote},
                    {u"deck"_s, card.deck},
                    {u"isNew"_s, card.schedule.state == store::CardState::New},
                    {u"docTitle"_s, QString()},
                    {u"docPath"_s, QString()}};
    if (card.doc) {
        if (const auto doc = store()->document(card.doc)) {
            map[u"docTitle"_s] = doc->title.isEmpty() ? QFileInfo(doc->path).completeBaseName() : doc->title;
            map[u"docPath"_s] = doc->path;
        }
    }
    return map;
}

QStringList Flashcards::decks() const
{
    if (!store())
        return {};
    QStringList names = store()->decks();
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.localeAwareCompare(b) < 0; });
    return names;
}

QVariantMap Flashcards::overview() const
{
    store::Store *s = store();
    if (!s)
        return {};
    struct Tally {
        int total = 0;
        int due = 0;
        int fresh = 0;
    };
    const QDateTime now = QDateTime::currentDateTime();
    QMap<QString, Tally> perDeck;
    Tally all;
    qint64 nextDue = -1;
    for (const store::Card &card : s->cards()) {
        Tally &deck = perDeck[card.deck];
        ++deck.total;
        ++all.total;
        if (card.schedule.state == store::CardState::New) {
            ++deck.fresh;
            ++all.fresh;
        }
        if (card.schedule.due <= now) {
            ++deck.due;
            ++all.due;
        } else {
            const qint64 wait = now.secsTo(card.schedule.due);
            nextDue = nextDue < 0 ? wait : std::min(nextDue, wait);
        }
    }
    QStringList names = perDeck.keys();
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.localeAwareCompare(b) < 0; });
    QVariantList decks;
    for (const QString &name : names) {
        const Tally &deck = perDeck[name];
        decks.append(QVariantMap{{u"name"_s, name}, {u"total"_s, deck.total}, {u"due"_s, deck.due}, {u"fresh"_s, deck.fresh}});
    }
    return {{u"total"_s, all.total},
            {u"due"_s, all.due},
            {u"fresh"_s, all.fresh},
            {u"reviewedToday"_s, s->reviewCount(QDate::currentDate())},
            {u"nextDue"_s, nextDue},
            {u"decks"_s, decks}};
}

QVariantMap Flashcards::card(qint64 id) const
{
    if (!store())
        return {};
    const auto found = store()->card(id);
    return found ? toMap(*found) : QVariantMap();
}

qint64 Flashcards::addCard(qint64 doc, int page, const QString &front, const QString &back, const QString &quote,
                           const QString &deck)
{
    store::Store *s = store();
    if (!s)
        return 0;
    const store::Card card{.doc = doc,
                           .page = page,
                           .front = front.trimmed(),
                           .back = back.trimmed(),
                           .quote = quote,
                           .deck = deck.trimmed()};
    const store::CardId id = s->addCard(card, QDateTime::currentDateTime());
    if (!id)
        return 0;
    s->setValue(QString::fromLatin1(kLastDeck), card.deck.toUtf8());
    if (doc)
        s->setDocumentValue(doc, QString::fromLatin1(kLastDeck), card.deck.toUtf8());
    emit changed();
    return id;
}

bool Flashcards::updateCard(qint64 id, const QString &front, const QString &back, const QString &deck)
{
    store::Store *s = store();
    if (!s)
        return false;
    auto card = s->card(id);
    if (!card)
        return false;
    card->front = front.trimmed();
    card->back = back.trimmed();
    card->deck = deck.trimmed();
    if (!s->updateCard(*card))
        return false;
    emit changed();
    return true;
}

bool Flashcards::removeCard(qint64 id)
{
    if (!store() || !store()->removeCard(id))
        return false;
    emit changed();
    return true;
}

QString Flashcards::defaultDeck(qint64 doc, const QString &title) const
{
    if (store::Store *s = store()) {
        if (doc) {
            const QString used = valueText(s->documentValue(doc, QString::fromLatin1(kLastDeck)));
            if (!used.isEmpty())
                return used;
        }
        if (!title.trimmed().isEmpty())
            return title.trimmed();
        const QString used = valueText(s->value(QString::fromLatin1(kLastDeck)));
        if (!used.isEmpty())
            return used;
    }
    return tr("General");
}

QString Flashcards::ankiText(const QString &deck) const
{
    if (!store())
        return {};
    QVector<store::Card> cards = store()->cards(0, deck);
    // Oldest first, so Anki introduces the new cards in the order they were written.
    std::reverse(cards.begin(), cards.end());
    return store::toAnkiTsv(cards);
}

QString Flashcards::tidyQuote(const QString &text) const
{
    static const QRegularExpression brokenWord(u"(\\w)[-­]\\s*\\n\\s*(\\p{Ll})"_s);
    static const std::pair<QChar, const char *> ligatures[] = {
        {QChar(0xfb00), "ff"}, {QChar(0xfb01), "fi"},  {QChar(0xfb02), "fl"}, {QChar(0xfb03), "ffi"},
        {QChar(0xfb04), "ffl"}, {QChar(0xfb05), "st"}, {QChar(0xfb06), "st"},
    };
    QString tidy = text;
    tidy.replace(brokenWord, u"\\1\\2"_s);
    tidy.remove(QChar(0x00ad));
    for (const auto &[ligature, letters] : ligatures)
        tidy.replace(ligature, QLatin1String(letters));
    return tidy.simplified();
}

QString Flashcards::formatInterval(qint64 seconds) const
{
    const qint64 minutes = std::max<qint64>(1, (seconds + 30) / 60);
    if (minutes < 60)
        return tr("%1 min").arg(minutes);
    const qint64 hours = (minutes + 30) / 60;
    if (hours < 24)
        return tr("%1 h").arg(hours);
    const double days = seconds / 86400.0;
    if (days < 30.5) {
        const int whole = std::max(1, qRound(days));
        return whole == 1 ? tr("1 day") : tr("%1 days").arg(whole);
    }
    const double months = days / 30.44;
    if (months < 11.5) {
        const int whole = qRound(months);
        return whole == 1 ? tr("1 month") : tr("%1 months").arg(whole);
    }
    const double years = days / 365.25;
    const double rounded = std::round(years * 10.0) / 10.0;
    if (rounded == 1.0)
        return tr("1 year");
    return tr("%1 years").arg(QLocale().toString(rounded, 'g', 3));
}

} // namespace lectern
