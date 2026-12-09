// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/reading_tracker.h"

#include "core/app.h"
#include "core/pdf_view.h"
#include "core/text_index.h"

namespace lectern {

namespace {
// A reader who has not scrolled, clicked or typed for this long has probably walked away.
constexpr qint64 kIdleAfter = 3 * 60 * 1000;
// Time is written out at least this often, so a crash loses little.
constexpr qint64 kFlushEvery = 15 * 1000;
} // namespace

ReadingTracker::ReadingTracker(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &ReadingTracker::tick);
}

ReadingTracker::~ReadingTracker()
{
    flush();
}

void ReadingTracker::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    flush();
    m_session = session;
    emit sessionChanged();
}

void ReadingTracker::setView(PdfView *view)
{
    if (m_view == view)
        return;
    if (m_view)
        m_view->disconnect(this);
    m_view = view;
    if (view) {
        connect(view, &PdfView::userActive, this, &ReadingTracker::touched);
        connect(view, &PdfView::scrollChanged, this, &ReadingTracker::touched);
    }
    emit viewChanged();
}

void ReadingTracker::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    if (active) {
        // Coming to the front is itself a sign of attention.
        m_lastInput = m_lastTick = QDateTime::currentMSecsSinceEpoch();
        m_timer.start();
    } else {
        tick();
        m_timer.stop();
        flush();
        if (m_reading) {
            m_reading = false;
            emit readingChanged();
        }
    }
    emit activeChanged();
}

void ReadingTracker::setListening(bool listening)
{
    if (m_listening == listening)
        return;
    m_listening = listening;
    touched();
    emit listeningChanged();
}

void ReadingTracker::touched()
{
    m_lastInput = QDateTime::currentMSecsSinceEpoch();
}

void ReadingTracker::tick()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // A long gap between ticks means the computer slept. That time was not reading.
    const qint64 elapsed = std::min<qint64>(now - m_lastTick, 2000);
    m_lastTick = now;
    if (m_listening)
        m_lastInput = now;

    const bool ready = m_active && m_view && m_session && m_session->status() == DocumentSession::Status::Ready;
    const bool reading = ready && now - m_lastInput < kIdleAfter;
    if (reading != m_reading) {
        m_reading = reading;
        emit readingChanged();
    }
    if (!reading) {
        flush();
        return;
    }

    const int page = m_view->currentPage();
    if (page != m_page) {
        flush();
        m_page = page;
        m_pendingStart = QDateTime::currentDateTime().addMSecs(-elapsed);
    }
    m_pending += elapsed;
    const int before = seconds();
    m_total += elapsed;
    if (seconds() != before)
        emit secondsChanged();
    if (m_pending >= kFlushEvery)
        flush();
}

void ReadingTracker::flush()
{
    if (m_pending <= 0 || m_page < 0) {
        m_pending = 0;
        return;
    }
    App *app = App::instance();
    const qint64 doc = m_session ? app->docId(m_session) : 0;
    if (app->store() && doc) {
        const int words = m_session->text() ? m_session->text()->wordCount(m_page) : 0;
        app->store()->addReadingTime(doc, m_page, m_pendingStart, int(m_pending), words);
        app->noteReadingRecorded();
    }
    m_pendingStart = m_pendingStart.addMSecs(m_pending);
    m_pending = 0;
}

} // namespace lectern
