// SPDX-License-Identifier: GPL-3.0-or-later
// Text to speech with read-along: which sentence and which word is being spoken right now.
#pragma once

#include "base/types.h"

#include <QObject>

#include <memory>

namespace lectern::speech {

struct Voice {
    QString id;
    QString name;
    QString language; ///< BCP 47 tag such as "en-US".
};

/// One way of turning text into sound. An engine speaks one utterance at a time.
class Engine : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    virtual QString name() const = 0;
    /// False when the engine has no working voice on this machine.
    virtual bool isAvailable() const = 0;
    virtual QVector<Voice> voices() const = 0;
    virtual QString voice() const = 0;
    virtual void setVoice(const QString &voiceId) = 0;
    /// 1.0 is the voice's normal pace. Accepts 0.5 to 3.0.
    virtual void setRate(double rate) = 0;
    virtual void setVolume(double volume) = 0;
    /// True when wordStarted comes from the engine's own timing.
    virtual bool reportsWords() const = 0;

    /// Stops whatever is being spoken, then speaks `text`. Emits started, then wordStarted for
    /// each word when reportsWords() is true, then finished.
    virtual void speak(const QString &text) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    /// Stops without emitting finished.
    virtual void stop() = 0;

signals:
    void started();
    /// The word at `text.mid(start, length)` of the current utterance has begun.
    void wordStarted(int start, int length);
    void finished();
    void failed(const QString &message);
};

/// The names of the Qt TextToSpeech backends installed on this machine, such as "speechd",
/// "flite", "sapi", "darwin". The "mock" backend makes no sound and is for tests.
QStringList systemBackends();

/// Where the position of the word being spoken comes from.
enum class WordTiming {
    FromEngine, ///< The engine's own reports when it makes them, an estimate otherwise.
    Estimated,  ///< Always an estimate, for an engine whose reports are wrong.
};

/// The system's voices through Qt TextToSpeech. An empty `backend` picks the first backend
/// that has a voice, never "mock". Returns an engine whose isAvailable() is false when no
/// backend works.
std::unique_ptr<Engine> createSystemEngine(const QString &backend = {}, QObject *parent = nullptr,
                                           WordTiming words = WordTiming::FromEngine);

/// One sentence to read, with the map from its spoken text back to the page.
struct Sentence {
    PageIndex page = -1;
    QString text;        ///< What is spoken.
    QVector<int> source; ///< source[i] is the index in the page's text that text[i] came from.

    /// The page range of spoken characters [start, start + length).
    TextRange rangeOf(int start, int length) const;
    TextRange range() const { return rangeOf(0, int(text.size())); }
};

/// Reads a queue of sentences and reports progress. It does not own the engine.
///
/// When the engine does not report words, word progress is estimated: the words of the sentence
/// share its expected duration in proportion to their length, at about 165 words per minute
/// times the rate, and the estimate restarts at every sentence so it cannot drift far.
class ReadAlong : public QObject {
    Q_OBJECT

public:
    enum class State { Stopped, Playing, Paused };

    explicit ReadAlong(Engine *engine, QObject *parent = nullptr);
    ~ReadAlong() override;

    /// Replaces the queue and stops. `startAt` is the sentence play() begins with.
    void setQueue(const QVector<Sentence> &sentences, int startAt = 0);
    /// Adds sentences to the end without interrupting, so reading continues onto the next page.
    void append(const QVector<Sentence> &sentences);

    State state() const;
    int currentIndex() const; ///< -1 when the queue is empty.
    int queueSize() const;
    double rate() const;
    void setRate(double rate); ///< Applies from the next sentence, or at once when paused.

    void play();
    void pause();
    void stop();
    void next();
    void previous();
    /// Jumps to a sentence and keeps the current state: speaks it at once when playing.
    void seek(int index);

signals:
    void stateChanged(lectern::speech::ReadAlong::State state);
    void sentenceChanged(int index, const lectern::TextRange &range);
    void wordChanged(const lectern::TextRange &range);
    /// Fewer than two sentences are left: append more to keep reading without a gap.
    void nearlyDone();
    /// The last sentence has been spoken and nothing was appended.
    void queueFinished();
    void failed(const QString &message);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace lectern::speech
