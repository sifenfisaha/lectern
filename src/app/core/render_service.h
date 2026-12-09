// SPDX-License-Identifier: GPL-3.0-or-later
// Runs PDF work off the UI thread. Each worker thread keeps its own pdf::View per document,
// because a view may only be used from one thread at a time.
#pragma once

#include "pdf/document.h"

#include <QObject>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

namespace lectern {

/// Names an open PDF to the workers. `generation` changes when the file was reloaded, so
/// workers drop views of the old content.
struct DocRef {
    quint64 key = 0;
    int generation = 0;
    QString path;
    QByteArray password;
};

/// Refers to a queued or running job. cancel() stops it; dropping the handle does not.
class JobHandle {
public:
    JobHandle() = default;
    explicit JobHandle(std::shared_ptr<std::atomic<bool>> flag) : m_cancelled(std::move(flag)) {}

    void cancel()
    {
        if (m_cancelled)
            m_cancelled->store(true);
        m_cancelled.reset();
    }
    bool isActive() const { return m_cancelled && !m_cancelled->load(); }

private:
    std::shared_ptr<std::atomic<bool>> m_cancelled;
};

/// Lets a worker job hand its result to an object of the UI thread that may be destroyed
/// before the job ends. Declare the mailbox as the owner's last member, so it closes first.
template <typename Owner>
class Mailbox {
    struct State {
        std::mutex mutex;
        Owner *owner = nullptr;
    };

public:
    class Address {
    public:
        /// Queues `deliver(owner)` on the owner's thread. Does nothing once the owner is gone.
        template <typename Deliver>
        void post(Deliver &&deliver) const
        {
            std::lock_guard lock(m_state->mutex);
            if (Owner *owner = m_state->owner) {
                QMetaObject::invokeMethod(
                    owner, [owner, deliver = std::forward<Deliver>(deliver)]() mutable { deliver(*owner); },
                    Qt::QueuedConnection);
            }
        }

    private:
        friend class Mailbox;
        std::shared_ptr<State> m_state;
    };

    explicit Mailbox(Owner *owner) { m_state->owner = owner; }
    ~Mailbox()
    {
        std::lock_guard lock(m_state->mutex);
        m_state->owner = nullptr;
    }
    Mailbox(const Mailbox &) = delete;
    Mailbox &operator=(const Mailbox &) = delete;

    Address address() const
    {
        Address address;
        address.m_state = m_state;
        return address;
    }

private:
    std::shared_ptr<State> m_state = std::make_shared<State>();
};

class RenderService : public QObject {
    Q_OBJECT

public:
    /// Lower runs sooner. A preview is a few milliseconds of work that gives the reader
    /// something to look at, so it goes before the sharp render of the same page.
    enum Priority { Preview = 0, Visible = 1, Ahead = 2, Background = 3 };

    /// A job gets the worker's view of the document and a function that says whether the job
    /// was cancelled. It runs on a worker thread and hands results back through a Mailbox.
    using Job = std::function<void(pdf::View &view, const std::function<bool()> &cancelled)>;

    static RenderService *instance();
    ~RenderService() override;

    JobHandle post(const DocRef &document, Priority priority, Job job);
    /// Makes every worker close its view of the document.
    void forget(quint64 documentKey);
    /// Stops the workers. Jobs posted afterwards are dropped.
    void shutdown();
    int threadCount() const;

private:
    RenderService();
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace lectern
