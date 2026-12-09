// SPDX-License-Identifier: GPL-3.0-or-later
#include "stats_model.h"

#include "core/app.h"

#include <QLocale>

#include <algorithm>
#include <functional>

namespace lectern {

using namespace Qt::StringLiterals;

namespace {

// Each range as the chart draws it: this many bars, of a day or of a week each.
struct RangeSpec {
    int bars;
    bool weekly;
};
constexpr RangeSpec kRanges[] = {{7, false}, {30, false}, {12, true}, {52, true}};

// Recorded reading refreshes the screen at most this often.
constexpr int kThrottleMs = 750;

QDate weekStart(const QDate &day)
{
    const int first = int(QLocale().firstDayOfWeek());
    return day.addDays(-((day.dayOfWeek() - first + 7) % 7));
}

QString dayTitle(const QDate &day, const QDate &today)
{
    if (day == today)
        return StatsModel::tr("Today");
    if (day == today.addDays(-1))
        return StatsModel::tr("Yesterday");
    return QLocale().toString(day, day.year() == today.year() ? u"dddd d MMMM"_s : u"dddd d MMMM yyyy"_s);
}

} // namespace

int StatsRows::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant StatsRows::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Row &row = m_rows.at(index.row());
    return role == RowRole ? QVariant(row.values) : role == SectionRole ? QVariant(row.section) : QVariant();
}

QHash<int, QByteArray> StatsRows::roleNames() const
{
    return {{RowRole, "row"}, {SectionRole, "section"}};
}

void StatsRows::replace(QVector<Row> rows)
{
    const int before = count();
    const int after = int(rows.size());
    if (after < before) {
        beginRemoveRows({}, after, before - 1);
        m_rows.resize(after);
        endRemoveRows();
    }
    const int common = std::min(before, after);
    for (int i = 0; i < common; ++i)
        m_rows[i] = std::move(rows[i]);
    if (common > 0)
        emit dataChanged(index(0), index(common - 1));
    if (after > before) {
        beginInsertRows({}, before, after - 1);
        for (int i = before; i < after; ++i)
            m_rows.append(std::move(rows[i]));
        endInsertRows();
    }
    if (before != after)
        emit countChanged();
}

StatsModel::StatsModel(QObject *parent) : QObject(parent)
{
    m_throttle.setSingleShot(true);
    m_throttle.setInterval(kThrottleMs);
    connect(&m_throttle, &QTimer::timeout, this, &StatsModel::refresh);
    App *app = App::instance();
    connect(app, &App::readingRecorded, this, &StatsModel::dataChanged);
    connect(app, &App::libraryChanged, this, &StatsModel::dataChanged);
}

void StatsModel::setRange(Range range)
{
    if (m_range == range)
        return;
    m_range = range;
    emit rangeChanged();
    m_stale = true;
    if (m_active)
        refresh();
}

void StatsModel::setDocument(qint64 document)
{
    if (m_document == document)
        return;
    m_document = document;
    emit documentChanged();
    m_stale = true;
    if (m_active)
        refresh();
}

void StatsModel::setHistory(History history)
{
    if (m_history == history)
        return;
    m_history = history;
    emit historyChanged();
    m_stale = true;
    if (m_active)
        refresh();
}

void StatsModel::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    emit activeChanged();
    // Another process may have written to the library meanwhile, so coming to the front always
    // reads it again.
    if (active)
        refresh();
}

void StatsModel::dataChanged()
{
    m_stale = true;
    if (m_active && !m_throttle.isActive())
        m_throttle.start();
}

void StatsModel::refresh()
{
    m_throttle.stop();
    m_stale = false;
    App *app = App::instance();
    store::Store *store = app->store();
    m_available = store != nullptr;
    if (!store) {
        m_hasReading = false;
        m_documents.clear();
        m_rows.replace({});
        emit refreshed();
        return;
    }

    const QLocale locale;
    const QDate today = QDate::currentDate();

    // Documents: the library's own view of each (title, progress, whether the file is there)
    // with the store's totals added.
    QVariantList documents;
    QHash<qint64, QVariantMap> byId;
    for (const QVariant &entry : app->library()) {
        QVariantMap doc = entry.toMap();
        const qint64 id = doc.value(u"id"_s).toLongLong();
        const store::Totals totals = store->totals(id);
        if (totals.seconds <= 0)
            continue;
        // Where the reader is: on the last page counts as all the way, so a one-page document
        // that was opened is done rather than at 0%.
        const int pageCount = doc.value(u"pageCount"_s).toInt();
        doc.insert(u"progress"_s, pageCount > 0 ? (doc.value(u"page"_s).toInt() + 1) / double(pageCount) : 0.0);
        doc.insert(u"seconds"_s, totals.seconds);
        doc.insert(u"pagesRead"_s, totals.pagesRead);
        doc.insert(u"sessions"_s, totals.sessions);
        doc.insert(u"lastRead"_s, app->formatWhen(totals.lastRead));
        doc.insert(u"lastReadMs"_s, totals.lastRead.toMSecsSinceEpoch());
        byId.insert(id, doc);
        documents.append(doc);
    }
    std::ranges::stable_sort(documents, std::greater{}, [](const QVariant &doc) {
        return doc.toMap().value(u"lastReadMs"_s).toLongLong();
    });
    m_documents = documents;
    m_hasReading = !documents.isEmpty();
    if (m_document && !byId.contains(m_document)) {
        // The chosen document left the library.
        m_document = 0;
        emit documentChanged();
    }

    // The range, and the period of the same length just before it.
    const RangeSpec spec = kRanges[int(m_range)];
    m_weekly = spec.weekly;
    const QDate from = spec.weekly ? weekStart(today).addDays(-7 * (spec.bars - 1)) : today.addDays(-(spec.bars - 1));
    const int span = int(from.daysTo(today)) + 1;
    const QVector<store::DayTotal> days = store->dailyTotals(from.addDays(-span), today, m_document);

    int seconds = 0, pages = 0, previousSeconds = 0, readingDays = 0;
    for (int i = 0; i < span; ++i) {
        previousSeconds += days[i].seconds;
        const store::DayTotal &day = days[span + i];
        seconds += day.seconds;
        pages += day.pages;
        readingDays += day.seconds > 0;
    }

    QVariantList buckets;
    for (int bar = 0; bar < spec.bars; ++bar) {
        const int first = spec.weekly ? bar * 7 : bar;
        const int last = spec.weekly ? std::min(first + 6, span - 1) : first;
        const QDate start = from.addDays(first);
        int barSeconds = 0, barPages = 0, barDays = 0;
        for (int i = first; i <= last; ++i) {
            barSeconds += days[span + i].seconds;
            barPages += days[span + i].pages;
            barDays += days[span + i].seconds > 0;
        }
        const bool current = last == span - 1;
        QString label, title;
        if (spec.weekly) {
            title = current ? tr("This week") : tr("Week of %1").arg(locale.toString(start, u"d MMMM"_s));
            // A year marks the first week of each month; twelve weeks label every week.
            if (spec.bars <= 12)
                label = current ? tr("This week") : locale.toString(start, u"d MMM"_s);
            else if (start.day() == 1 || start.addDays(6).month() != start.month())
                label = locale.toString(start.addDays(6), u"MMM"_s);
        } else {
            title = dayTitle(start, today);
            if (spec.bars <= 7)
                label = current ? tr("Today") : locale.toString(start, u"ddd"_s);
            else if ((spec.bars - 1 - bar) % 7 == 0)
                label = current ? tr("Today") : locale.toString(start, u"d MMM"_s);
        }
        buckets.append(QVariantMap{
            {u"label"_s, label},
            {u"title"_s, title},
            {u"seconds"_s, barSeconds},
            {u"pages"_s, barPages},
            {u"days"_s, barDays},
            {u"current"_s, current},
        });
    }
    m_buckets = buckets;

    // Sessions newest first, fetched in growing batches until one reaches past the range.
    QVector<store::Session> sessions;
    for (int limit = 64;; limit *= 4) {
        sessions = store->sessions(limit, m_document);
        if (sessions.size() < limit || sessions.last().start.date() < from)
            break;
    }
    while (!sessions.isEmpty() && sessions.last().start.date() < from)
        sessions.removeLast();
    int sessionSeconds = 0;
    for (const store::Session &session : std::as_const(sessions))
        sessionSeconds += session.seconds;

    const store::Speed speed = store->speed(m_document);
    const store::Streak streak = store->streak(today);
    m_summary = {
        {u"seconds"_s, seconds},
        {u"pages"_s, pages},
        {u"previousSeconds"_s, previousSeconds},
        {u"days"_s, span},
        {u"readingDays"_s, readingDays},
        {u"dailyAverage"_s, seconds / span},
        {u"sessions"_s, int(sessions.size())},
        {u"averageSession"_s, sessions.isEmpty() ? 0 : sessionSeconds / int(sessions.size())},
        {u"wordsPerMinute"_s, qRound(speed.wordsPerMinute)},
        {u"pagesPerHour"_s, qRound(speed.pagesPerHour)},
        {u"streak"_s, streak.current},
        {u"longestStreak"_s, streak.longest},
    };

    // The charted document: the chosen one, else the one read last.
    qint64 focusId = m_document;
    if (!focusId) {
        const QVector<store::Session> latest = store->sessions(1);
        focusId = latest.isEmpty() ? 0 : latest.first().doc;
    }
    m_focus.clear();
    if (byId.contains(focusId)) {
        const QVariantMap &doc = byId[focusId];
        const QVector<store::PageTime> times = store->pageTimes(focusId);
        int pageCount = doc.value(u"pageCount"_s).toInt();
        if (!times.isEmpty())
            pageCount = std::max(pageCount, times.last().page + 1);
        QVariantList perPage(pageCount, QVariant(0));
        for (const store::PageTime &time : times)
            perPage[time.page] = time.seconds;
        m_focus = doc;
        m_focus.insert(u"inferred"_s, m_document == 0);
        m_focus.insert(u"pageCount"_s, pageCount);
        m_focus.insert(u"pages"_s, perPage);
    }

    // History rows.
    QVector<StatsRows::Row> rows;
    if (m_history == History::Sessions) {
        rows.reserve(sessions.size());
        for (const store::Session &session : std::as_const(sessions)) {
            const QVariantMap doc = byId.value(session.doc);
            const QDateTime start = session.start.toLocalTime();
            const QDateTime end = session.end.toLocalTime();
            rows.append({QVariantMap{
                             {u"doc"_s, session.doc},
                             {u"title"_s, doc.value(u"title"_s)},
                             {u"path"_s, doc.value(u"path"_s)},
                             {u"exists"_s, doc.value(u"exists"_s, false)},
                             {u"span"_s, tr("%1 – %2").arg(locale.toString(start.time(), QLocale::ShortFormat),
                                                             locale.toString(end.time(), QLocale::ShortFormat))},
                             {u"seconds"_s, session.seconds},
                             {u"pages"_s, session.pages},
                         },
                         dayTitle(start.date(), today)});
        }
    } else {
        rows.reserve(documents.size());
        for (const QVariant &doc : std::as_const(documents))
            rows.append({doc.toMap(), {}});
    }
    m_rows.replace(std::move(rows));
    emit refreshed();
}

} // namespace lectern
