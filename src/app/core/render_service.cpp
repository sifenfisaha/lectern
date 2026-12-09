// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/render_service.h"

#include <QCoreApplication>
#include <QSet>
#include <QThread>

#include <condition_variable>
#include <map>
#include <thread>
#include <unordered_map>
#include <vector>

namespace lectern {

namespace {

struct QueuedJob {
    DocRef document;
    RenderService::Job job;
    std::shared_ptr<std::atomic<bool>> cancelled;
};

} // namespace

struct RenderService::Impl {
    std::mutex mutex;
    std::condition_variable wake;
    // Keyed by (priority, sequence): the lowest priority value runs first, oldest first within it.
    std::map<std::pair<int, quint64>, QueuedJob> queue;
    quint64 sequence = 0;
    QSet<quint64> forgotten; ///< Document keys whose views the workers must drop.
    quint64 forgetEpoch = 0;
    bool stopping = false;
    // Background jobs can run for seconds (OCR). They may hold at most this many workers, so
    // the pages on screen never wait behind them.
    int backgroundLimit = 1;
    int backgroundRunning = 0;
    std::vector<std::thread> threads;

    bool canTakeNext() const
    {
        if (queue.empty())
            return false;
        return queue.begin()->first.first < Background || backgroundRunning < backgroundLimit;
    }

    void run()
    {
        struct OpenView {
            int generation = 0;
            std::unique_ptr<pdf::View> view;
        };
        std::unordered_map<quint64, OpenView> views; // QHash would need a copyable value.
        quint64 seenForgetEpoch = 0;

        for (;;) {
            QueuedJob next;
            bool background = false;
            {
                std::unique_lock lock(mutex);
                wake.wait(lock, [this] { return stopping || canTakeNext(); });
                if (stopping)
                    return;
                if (seenForgetEpoch != forgetEpoch) {
                    for (quint64 key : std::as_const(forgotten))
                        views.erase(key);
                    seenForgetEpoch = forgetEpoch;
                }
                background = queue.begin()->first.first >= Background;
                next = std::move(queue.begin()->second);
                queue.erase(queue.begin());
                if (background)
                    ++backgroundRunning;
            }

            if (!next.cancelled->load()) {
                OpenView &open = views[next.document.key];
                if (!open.view || open.generation != next.document.generation) {
                    auto opened = pdf::View::open(next.document.path, next.document.password);
                    open.view = opened ? std::move(*opened) : nullptr;
                    open.generation = next.document.generation;
                }
                if (open.view) {
                    const auto cancelled = next.cancelled;
                    next.job(*open.view, [cancelled] { return cancelled->load(); });
                } else {
                    views.erase(next.document.key);
                }
            }

            if (background) {
                {
                    std::lock_guard lock(mutex);
                    --backgroundRunning;
                }
                wake.notify_one();
            }
        }
    }
};

RenderService *RenderService::instance()
{
    // The workers stop before the application object goes away. The service itself stays, so
    // objects destroyed later can still call it and get nothing done.
    static RenderService *service = [] {
        auto *created = new RenderService;
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, created, [created] { created->shutdown(); });
        return created;
    }();
    return service;
}

RenderService::RenderService() : d(std::make_unique<Impl>())
{
    const int count = std::clamp(QThread::idealThreadCount() / 2, 2, 6);
    d->backgroundLimit = std::max(1, count / 2);
    for (int i = 0; i < count; ++i)
        d->threads.emplace_back([this] { d->run(); });
}

RenderService::~RenderService()
{
    shutdown();
}

void RenderService::shutdown()
{
    {
        std::lock_guard lock(d->mutex);
        if (d->stopping)
            return;
        d->stopping = true;
        for (auto &[key, job] : d->queue)
            job.cancelled->store(true);
        d->queue.clear();
    }
    d->wake.notify_all();
    for (std::thread &thread : d->threads)
        thread.join();
}

JobHandle RenderService::post(const DocRef &document, Priority priority, Job job)
{
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    {
        std::lock_guard lock(d->mutex);
        if (d->stopping)
            return {};
        d->queue.emplace(std::pair(int(priority), d->sequence++), QueuedJob{document, std::move(job), cancelled});
    }
    // Every worker re-checks the queue: the one that wakes may be barred from background work.
    d->wake.notify_all();
    return JobHandle(cancelled);
}

void RenderService::forget(quint64 documentKey)
{
    std::lock_guard lock(d->mutex);
    d->forgotten.insert(documentKey);
    ++d->forgetEpoch;
}

int RenderService::threadCount() const
{
    return int(d->threads.size());
}

} // namespace lectern
