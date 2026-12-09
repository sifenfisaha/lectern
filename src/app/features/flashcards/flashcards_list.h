// SPDX-License-Identifier: GPL-3.0-or-later
// The cards the browser lists: every card or one deck's, narrowed by a search, newest first.
// It follows changes row by row, so an edit or a delete keeps the list where the reader was.
#pragma once

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

namespace lectern {

class FlashcardList : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    /// Only this deck's cards. Empty for every deck.
    Q_PROPERTY(QString deck READ deck WRITE setDeck NOTIFY deckChanged)
    /// Words that each listed card contains somewhere: its sides, quote, deck or document title.
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        CardIdRole = Qt::UserRole + 1,
        FrontRole,
        BackRole,
        QuoteRole,
        DeckRole,
        PageRole,
        DocTitleRole,
        DocPathRole,
        DueTextRole,
        DueNowRole,
    };

    explicit FlashcardList(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString deck() const { return m_deck; }
    void setDeck(const QString &deck);
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    int count() const { return int(m_rows.size()); }

    /// Reads the cards again. Due times move with the clock, so the page calls it on showing.
    Q_INVOKABLE void reload();

signals:
    void deckChanged();
    void searchChanged();
    void countChanged();

private:
    struct Row {
        qint64 id = 0;
        QString front;
        QString back;
        QString quote;
        QString deck;
        int page = -1;
        QString docTitle;
        QString docPath;
        QString dueText;
        bool dueNow = false;
        bool operator==(const Row &) const = default;
    };
    void apply(const QVector<Row> &next);

    QVector<Row> m_rows;
    QString m_deck;
    QString m_search;
};

} // namespace lectern
