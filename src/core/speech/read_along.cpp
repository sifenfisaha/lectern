// SPDX-License-Identifier: GPL-3.0-or-later
#include "speech/speech.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace lectern::speech {

TextRange Sentence::rangeOf(int start, int length) const
{
    // A malformed sentence may carry fewer source entries than characters. Map only those.
    const qint64 size = std::min(text.size(), source.size());
    const qint64 begin = std::clamp<qint64>(start, 0, size);
    const qint64 end = std::clamp<qint64>(qint64(start) + length, begin, size);
    if (begin == end)
        return {page, 0, 0};
    // Inserted characters share a neighbour's index, so the indexes are not strictly increasing.
    const auto [lowest, highest] = std::minmax_element(source.cbegin() + begin, source.cbegin() + end);
    return {page, *lowest, *highest + 1};
}

namespace {

constexpr double kMinRate = 0.5;
constexpr double kMaxRate = 3.0;
constexpr double kWordsPerMinute = 165.0;

struct PlannedWord {
    int start = 0;
    int length = 0;
    qint64 at = 0; ///< Milliseconds of speech before the word begins.
};

QVector<PlannedWord> planWords(const QString &text, double rate)
{
    QVector<PlannedWord> words;
    qint64 letters = 0;
    for (qsizetype i = 0; i < text.size();) {
        qsizetype end = i;
        while (end < text.size() && !text[end].isSpace())
            ++end;
        if (end == i) {
            ++i;
            continue;
        }
        words.append({int(i), int(end - i), 0});
        letters += end - i;
        i = end;
    }
    const double sentenceMs = words.size() * 60000.0 / (kWordsPerMinute * rate);
    qint64 before = 0;
    for (PlannedWord &word : words) {
        word.at = qint64(sentenceMs * double(before) / double(letters));
        before += word.length;
    }
    return words;
}

} // namespace

struct ReadAlong::Impl {
    // Stopped: the engine is idle and `current` is where play() begins.
    // Playing: the engine speaks queue[current].
    // Paused:  the engine holds queue[current] paused, and play() resumes it.
    // Cued:    paused with nothing held in the engine, and play() speaks queue[current] from its
    //          start. Seeking or changing the rate while paused leads here, because an engine
    //          can neither resume a different sentence nor change the pace of a held one.
    enum class Phase { Stopped, Playing, Paused, Cued };

    Impl(ReadAlong *owner, Engine *engine) : q(owner), engine(engine) {}

    ReadAlong *const q;
    QPointer<Engine> engine;
    QVector<Sentence> queue;
    int start = 0;
    int current = -1;
    Phase phase = Phase::Stopped;
    double rate = 1.0;
    // Bumped by every transition. A transition that emits several signals stops as soon as a
    // handler has started another one.
    quint64 epoch = 0;

    // Word progress estimated for an engine that does not report words. The clock runs while
    // Playing, from the moment the engine starts the sentence.
    QVector<PlannedWord> plan;
    int nextWord = 0;
    qint64 spokenMs = 0;
    QElapsedTimer runningSince;
    QTimer wordTimer;

    static State shown(Phase phase)
    {
        switch (phase) {
        case Phase::Stopped:
            return State::Stopped;
        case Phase::Playing:
            return State::Playing;
        case Phase::Paused:
        case Phase::Cued:
            return State::Paused;
        }
        Q_UNREACHABLE_RETURN(State::Stopped);
    }

    int home() const { return queue.isEmpty() ? -1 : start; }
    bool engineBusy() const { return phase == Phase::Playing || phase == Phase::Paused; }

    quint64 enter(Phase to, int index)
    {
        const State before = shown(phase);
        phase = to;
        current = index;
        const quint64 mine = ++epoch;
        if (shown(to) != before)
            emit q->stateChanged(shown(to));
        return mine;
    }

    void speak(int index)
    {
        resetEstimate(engine->reportsWords() ? QVector<PlannedWord>{} : planWords(queue[index].text, rate));
        const quint64 mine = enter(Phase::Playing, index);
        if (epoch != mine)
            return;
        emit q->sentenceChanged(index, queue[index].range());
        if (epoch != mine)
            return;
        if (queue.size() - index - 1 < 2)
            emit q->nearlyDone();
        if (epoch != mine)
            return;
        engine->setRate(rate);
        engine->speak(queue[index].text);
    }

    /// Moves to Stopped or Cued, where the engine holds nothing.
    quint64 silence(Phase to, int index)
    {
        if (engineBusy() && engine)
            engine->stop();
        resetEstimate({});
        return enter(to, index);
    }

    void cue(int index)
    {
        const quint64 mine = silence(Phase::Cued, index);
        if (epoch == mine)
            emit q->sentenceChanged(index, queue[index].range());
    }

    void onFinished()
    {
        if (!engineBusy())
            return;
        const int following = current + 1;
        const bool more = following < queue.size();
        if (more && phase == Phase::Playing) {
            speak(following);
            return;
        }
        resetEstimate({});
        const quint64 mine = enter(more ? Phase::Cued : Phase::Stopped, more ? following : start);
        if (epoch != mine)
            return;
        if (more)
            emit q->sentenceChanged(following, queue[following].range());
        else
            emit q->queueFinished();
    }

    void onFailed(const QString &message)
    {
        const quint64 mine = silence(Phase::Stopped, current);
        if (epoch == mine)
            emit q->failed(message);
    }

    void onWord(int wordStart, int length)
    {
        if (!engineBusy() || !engine->reportsWords())
            return;
        const TextRange range = queue[current].rangeOf(wordStart, length);
        if (!range.isEmpty())
            emit q->wordChanged(range);
    }

    void resetEstimate(QVector<PlannedWord> words)
    {
        plan = std::move(words);
        nextWord = 0;
        spokenMs = 0;
        runningSince.invalidate();
        wordTimer.stop();
    }

    qint64 spoken() const { return spokenMs + (runningSince.isValid() ? runningSince.elapsed() : 0); }

    void runClock()
    {
        if (runningSince.isValid())
            return;
        runningSince.start();
        scheduleNextWord();
    }

    void holdClock()
    {
        if (!runningSince.isValid())
            return;
        spokenMs += runningSince.elapsed();
        runningSince.invalidate();
        wordTimer.stop();
    }

    void scheduleNextWord()
    {
        if (runningSince.isValid() && nextWord < plan.size())
            wordTimer.start(std::chrono::milliseconds(std::max<qint64>(0, plan[nextWord].at - spoken())));
    }

    void announceWord()
    {
        const PlannedWord word = plan[nextWord++];
        const TextRange range = queue[current].rangeOf(word.start, word.length);
        scheduleNextWord();
        emit q->wordChanged(range);
    }
};

ReadAlong::ReadAlong(Engine *engine, QObject *parent)
    : QObject(parent)
    , d(std::make_unique<Impl>(this, engine))
{
    d->wordTimer.setSingleShot(true);
    d->wordTimer.setTimerType(Qt::PreciseTimer);
    connect(&d->wordTimer, &QTimer::timeout, this, [this] { d->announceWord(); });
    if (!engine)
        return;
    connect(engine, &Engine::started, this, [this] {
        if (d->phase == Impl::Phase::Playing)
            d->runClock();
    });
    connect(engine, &Engine::wordStarted, this, [this](int start, int length) { d->onWord(start, length); });
    connect(engine, &Engine::finished, this, [this] { d->onFinished(); });
    connect(engine, &Engine::failed, this, [this](const QString &message) { d->onFailed(message); });
    connect(engine, &QObject::destroyed, this, [this] { d->silence(Impl::Phase::Stopped, d->current); });
}

ReadAlong::~ReadAlong()
{
    if (d->engineBusy() && d->engine)
        d->engine->stop();
}

void ReadAlong::setQueue(const QVector<Sentence> &sentences, int startAt)
{
    d->queue = sentences;
    d->start = sentences.isEmpty() ? 0 : std::clamp(startAt, 0, int(sentences.size()) - 1);
    d->silence(Impl::Phase::Stopped, d->home());
}

void ReadAlong::append(const QVector<Sentence> &sentences)
{
    d->queue += sentences;
    if (d->current < 0 && !d->queue.isEmpty())
        d->current = d->start;
}

ReadAlong::State ReadAlong::state() const
{
    return Impl::shown(d->phase);
}

int ReadAlong::currentIndex() const
{
    return d->current;
}

int ReadAlong::queueSize() const
{
    return int(d->queue.size());
}

double ReadAlong::rate() const
{
    return d->rate;
}

void ReadAlong::setRate(double rate)
{
    if (!std::isfinite(rate))
        return;
    rate = std::clamp(rate, kMinRate, kMaxRate);
    if (rate == d->rate)
        return;
    d->rate = rate;
    if (d->phase == Impl::Phase::Paused)
        d->silence(Impl::Phase::Cued, d->current);
}

void ReadAlong::play()
{
    switch (d->phase) {
    case Impl::Phase::Stopped:
    case Impl::Phase::Cued:
        if (d->engine && !d->queue.isEmpty())
            d->speak(d->current);
        return;
    case Impl::Phase::Paused: {
        const quint64 mine = d->enter(Impl::Phase::Playing, d->current);
        if (d->epoch != mine)
            return;
        d->engine->resume();
        d->runClock();
        return;
    }
    case Impl::Phase::Playing:
        return;
    }
}

void ReadAlong::pause()
{
    if (d->phase != Impl::Phase::Playing)
        return;
    d->holdClock();
    d->engine->pause();
    d->enter(Impl::Phase::Paused, d->current);
}

void ReadAlong::stop()
{
    d->silence(Impl::Phase::Stopped, d->home());
}

void ReadAlong::next()
{
    if (d->current + 1 < d->queue.size())
        seek(d->current + 1);
}

void ReadAlong::previous()
{
    if (d->current > 0)
        seek(d->current - 1);
}

void ReadAlong::seek(int index)
{
    if (d->queue.isEmpty())
        return;
    index = std::clamp(index, 0, int(d->queue.size()) - 1);
    switch (d->phase) {
    case Impl::Phase::Stopped:
        d->current = index;
        return;
    case Impl::Phase::Playing:
        d->speak(index);
        return;
    case Impl::Phase::Paused:
    case Impl::Phase::Cued:
        d->cue(index);
        return;
    }
}

} // namespace lectern::speech
