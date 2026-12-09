// SPDX-License-Identifier: GPL-3.0-or-later
// The numbers behind the reading stats screen. Every store query runs in refresh(), which runs
// when the page comes to the front, when a filter changes, and shortly after reading is
// recorded. Bindings only read the snapshots it leaves behind.
#pragma once

#include <QAbstractListModel>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace lectern {

/// The rows of the history table. Each row is a map; `section` groups sessions by day.
/// Rows are replaced in place, so a view keeps its scroll position across a refresh.
class StatsRows : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    struct Row {
        QVariantMap values;
        QString section;
    };
    enum Roles { RowRole = Qt::UserRole + 1, SectionRole };

    using QAbstractListModel::QAbstractListModel;
    int count() const { return int(m_rows.size()); }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Row> rows);

signals:
    void countChanged();

private:
    QVector<Row> m_rows;
};

class StatsModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Range range READ range WRITE setRange NOTIFY rangeChanged)
    /// The document the screen is about, or 0 for every document.
    Q_PROPERTY(qint64 document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(History history READ history WRITE setHistory NOTIFY historyChanged)
    /// While false, recorded reading only marks the numbers stale; they refresh on activation.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

    /// False when the library database could not be opened.
    Q_PROPERTY(bool available READ available NOTIFY refreshed)
    /// True once anything has been read at all.
    Q_PROPERTY(bool hasReading READ hasReading NOTIFY refreshed)
    /// Every document with reading time, most recently read first: id, title, author, path,
    /// exists, pageCount, seconds, pagesRead, progress (0 to 1), lastRead (text).
    Q_PROPERTY(QVariantList documents READ documents NOTIFY refreshed)
    /// The range in numbers: seconds, pages, sessions, averageSession, previousSeconds (the
    /// period of the same length before), days, readingDays, dailyAverage, wordsPerMinute,
    /// pagesPerHour (all time), streak and longestStreak (every document).
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY refreshed)
    /// One bar of the chart per day or per week: label (empty when the axis skips it), title,
    /// seconds, pages, days (with reading), current (holds today).
    Q_PROPERTY(QVariantList buckets READ buckets NOTIFY refreshed)
    Q_PROPERTY(bool weekly READ weekly NOTIFY refreshed)
    /// The document whose pages are charted: id, title, path, exists, pageCount, seconds,
    /// pagesRead, inferred (true when no document is chosen and this is the latest read), and
    /// pages, the seconds of each page in order.
    Q_PROPERTY(QVariantMap focus READ focus NOTIFY refreshed)
    Q_PROPERTY(lectern::StatsRows *rows READ rows CONSTANT)

public:
    enum class Range { Week, Month, Quarter, Year };
    Q_ENUM(Range)
    enum class History { Sessions, Documents };
    Q_ENUM(History)

    explicit StatsModel(QObject *parent = nullptr);

    Range range() const { return m_range; }
    void setRange(Range range);
    qint64 document() const { return m_document; }
    void setDocument(qint64 document);
    History history() const { return m_history; }
    void setHistory(History history);
    bool active() const { return m_active; }
    void setActive(bool active);

    bool available() const { return m_available; }
    bool hasReading() const { return m_hasReading; }
    QVariantList documents() const { return m_documents; }
    QVariantMap summary() const { return m_summary; }
    QVariantList buckets() const { return m_buckets; }
    bool weekly() const { return m_weekly; }
    QVariantMap focus() const { return m_focus; }
    StatsRows *rows() { return &m_rows; }

    /// Reads everything from the store again.
    Q_INVOKABLE void refresh();

signals:
    void rangeChanged();
    void documentChanged();
    void historyChanged();
    void activeChanged();
    void refreshed();

private:
    void dataChanged();

    Range m_range = Range::Week;
    qint64 m_document = 0;
    History m_history = History::Sessions;
    bool m_active = false;
    bool m_stale = true;
    QTimer m_throttle;

    bool m_available = false;
    bool m_hasReading = false;
    bool m_weekly = false;
    QVariantList m_documents;
    QVariantMap m_summary;
    QVariantList m_buckets;
    QVariantMap m_focus;
    StatsRows m_rows;
};

} // namespace lectern
