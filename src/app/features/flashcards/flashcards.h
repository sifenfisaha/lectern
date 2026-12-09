// SPDX-License-Identifier: GPL-3.0-or-later
// The flashcard feature's link to the library store. Every screen reads cards through it and
// every change goes through it, so one signal tells them all to refresh.
#pragma once

#include "store/store.h"

#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

namespace lectern {

class Flashcards : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    /// False when the library database could not be opened.
    Q_PROPERTY(bool available READ available CONSTANT)
    /// What stands for the hidden words on the front of a fill-in-the-blank card.
    Q_PROPERTY(QString blankMark READ blankMark CONSTANT)

public:
    static Flashcards *instance();
    static Flashcards *create(QQmlEngine *, QJSEngine *);

    bool available() const { return store() != nullptr; }
    static QString blankMark() { return QStringLiteral("_____"); }
    store::Store *store() const;
    /// A card as QML reads it: id, doc, page, front, back, quote, deck, isNew, docTitle, docPath.
    QVariantMap toMap(const store::Card &card) const;

    /// Deck names, sorted.
    Q_INVOKABLE QStringList decks() const;
    /// What the overview shows: total, due, fresh (cards never studied), reviewedToday,
    /// nextDue (seconds until the next card is due, -1 when none waits) and decks, one map per
    /// deck with name, total, due and fresh.
    Q_INVOKABLE QVariantMap overview() const;
    /// One card, or an empty map when it is gone.
    Q_INVOKABLE QVariantMap card(qint64 id) const;

    /// Adds a card and remembers its deck for the next card. Returns its id, or 0 on failure.
    Q_INVOKABLE qint64 addCard(qint64 doc, int page, const QString &front, const QString &back,
                               const QString &quote, const QString &deck);
    Q_INVOKABLE bool updateCard(qint64 id, const QString &front, const QString &back, const QString &deck);
    Q_INVOKABLE bool removeCard(qint64 id);
    /// The deck offered for a new card from `doc`: the last deck used with that document, else
    /// `title`, else the last deck used at all, else "General".
    Q_INVOKABLE QString defaultDeck(qint64 doc, const QString &title) const;
    /// The cards of a deck, or of every deck when `deck` is empty, as text Anki imports.
    Q_INVOKABLE QString ankiText(const QString &deck) const;

    /// Text selected in a PDF made fit for a card: words broken across lines joined again,
    /// ligatures spelled out, runs of white space made one space.
    Q_INVOKABLE QString tidyQuote(const QString &text) const;
    /// A wait as a reader says it: "1 min", "10 min", "5 h", "3 days", "2 months", "1.5 years".
    Q_INVOKABLE QString formatInterval(qint64 seconds) const;

    /// Opens the card editor on a card.
    Q_INVOKABLE void edit(qint64 id) { emit editRequested(id); }
    /// Tells every screen that cards changed.
    void notifyChanged() { emit changed(); }

signals:
    void changed();
    void editRequested(qint64 id);

private:
    // Private, so QML takes the one instance from create() and cannot build its own.
    explicit Flashcards(QObject *parent = nullptr) : QObject(parent) {}
};

} // namespace lectern
