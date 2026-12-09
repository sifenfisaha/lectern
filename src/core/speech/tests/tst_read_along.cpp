// SPDX-License-Identifier: GPL-3.0-or-later
#include "speech/speech.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QRegularExpression>
#include <QTest>

#include <cmath>
#include <limits>

using namespace lectern;
using namespace lectern::speech;

namespace {

constexpr PageIndex kPage = 3;
const QString kPageText = QStringLiteral(
    "Reading is fun. Words light up as they are spoken. The end is near. Nothing else follows.");

QVector<int> indexesFrom(int begin, int count)
{
    QVector<int> indexes;
    for (int i = 0; i < count; ++i)
        indexes.append(begin + i);
    return indexes;
}

/// The sentence of kPageText that reads `text`, spoken exactly as printed.
Sentence printed(const QString &text, const QString &pageText = kPageText)
{
    const int begin = int(pageText.indexOf(text));
    Q_ASSERT(begin >= 0);
    return {kPage, text, indexesFrom(begin, int(text.size()))};
}

const Sentence s0 = printed(QStringLiteral("Reading is fun."));
const Sentence s1 = printed(QStringLiteral("Words light up as they are spoken."));
const Sentence s2 = printed(QStringLiteral("The end is near."));
const Sentence s3 = printed(QStringLiteral("Nothing else follows."));

/// Where `word` sits on kPageText, searching from `from`.
TextRange onPage(const QString &word, int from = 0)
{
    const int begin = int(kPageText.indexOf(word, from));
    Q_ASSERT(begin >= 0);
    return {kPage, begin, begin + int(word.size())};
}

QString str(const TextRange &range)
{
    return QStringLiteral("p%1[%2,%3)").arg(range.page).arg(range.begin).arg(range.end);
}

} // namespace

namespace lectern {
char *toString(const TextRange &range)
{
    return QTest::toString(str(range));
}
} // namespace lectern

namespace {

QString str(ReadAlong::State state)
{
    switch (state) {
    case ReadAlong::State::Stopped:
        return QStringLiteral("Stopped");
    case ReadAlong::State::Playing:
        return QStringLiteral("Playing");
    case ReadAlong::State::Paused:
        return QStringLiteral("Paused");
    }
    return {};
}

/// Plays the engine's part: records what ReadAlong asks of it and emits what the test tells it to.
class FakeEngine final : public Engine {
public:
    explicit FakeEngine(bool reportsWords) : m_reportsWords(reportsWords) {}

    QString name() const override { return QStringLiteral("fake"); }
    bool isAvailable() const override { return true; }
    QVector<Voice> voices() const override { return {{QStringLiteral("fake"), QStringLiteral("Fake"), QStringLiteral("en-US")}}; }
    QString voice() const override { return QStringLiteral("fake"); }
    void setVoice(const QString &) override {}
    void setRate(double rate) override { m_rate = rate; }
    void setVolume(double) override {}
    bool reportsWords() const override { return m_reportsWords; }

    void speak(const QString &text) override
    {
        calls.append(QStringLiteral("speak ") + text);
        rates.append(m_rate);
        if (!failure.isEmpty())
            emit failed(failure);
        else if (startsAtOnce)
            emit started();
    }
    void pause() override { calls.append(QStringLiteral("pause")); }
    void resume() override { calls.append(QStringLiteral("resume")); }
    void stop() override { calls.append(QStringLiteral("stop")); }

    void begin() { emit started(); }
    void say(int start, int length) { emit wordStarted(start, length); }
    void end() { emit finished(); }
    void fail(const QString &message) { emit failed(message); }

    QStringList spoken() const
    {
        QStringList texts;
        for (const QString &call : calls)
            if (call.startsWith(QStringLiteral("speak ")))
                texts.append(call.mid(6));
        return texts;
    }

    QStringList calls;
    QVector<double> rates; ///< The rate in effect at each speak().
    QString failure;       ///< When set, speak() fails at once.
    bool startsAtOnce = false;

private:
    bool m_reportsWords;
    double m_rate = 1.0;
};

/// Logs every signal of a ReadAlong in order.
class Recorder : public QObject {
public:
    explicit Recorder(ReadAlong &readAlong)
    {
        clock.start();
        connect(&readAlong, &ReadAlong::stateChanged, this,
                [this](ReadAlong::State state) { log.append(QStringLiteral("state ") + str(state)); });
        connect(&readAlong, &ReadAlong::sentenceChanged, this, [this](int index, const TextRange &range) {
            log.append(QStringLiteral("sentence %1 %2").arg(index).arg(str(range)));
        });
        connect(&readAlong, &ReadAlong::wordChanged, this, [this](const TextRange &range) {
            log.append(QStringLiteral("word ") + str(range));
            words.append(range);
            wordTimes.append(clock.elapsed());
        });
        connect(&readAlong, &ReadAlong::nearlyDone, this, [this] { log.append(QStringLiteral("nearlyDone")); });
        connect(&readAlong, &ReadAlong::queueFinished, this, [this] { log.append(QStringLiteral("queueFinished")); });
        connect(&readAlong, &ReadAlong::failed, this,
                [this](const QString &message) { log.append(QStringLiteral("failed ") + message); });
    }

    QStringList take() { return std::exchange(log, {}); }

    QStringList log;
    QVector<TextRange> words;
    QVector<qint64> wordTimes;
    QElapsedTimer clock;
};

QString sentenceLine(int index, const Sentence &sentence)
{
    return QStringLiteral("sentence %1 %2").arg(index).arg(str(sentence.range()));
}

QString wordLine(const TextRange &range)
{
    return QStringLiteral("word ") + str(range);
}

/// Page ranges of the words of `sentence`, in order, found by the test itself.
QVector<TextRange> wordsOf(const Sentence &sentence)
{
    QVector<TextRange> words;
    const int base = sentence.source.first();
    for (const auto &match : QRegularExpression(QStringLiteral("\\S+")).globalMatch(sentence.text))
        words.append({kPage, base + int(match.capturedStart()), base + int(match.capturedEnd())});
    return words;
}

} // namespace

class TestReadAlong : public QObject {
    Q_OBJECT

private slots:
    void rangeOf_data();
    void rangeOf();
    void rangeCoversWholeSentence();

    void playsQueueWithEngineWords();
    void pauseResumesSameSentence();
    void navigationWhilePlaying();
    void navigationWhilePaused();
    void navigationWhileStopped();
    void stopResets();
    void setQueueWhilePlayingStops();
    void emptyQueueIsHarmless();
    void nearlyDoneWhenFewerThanTwoLeft();
    void appendFromNearlyDoneContinuesWithoutGap();
    void appendDuringLastSentenceContinues();
    void appendToEmptyQueue();
    void rateIsClampedAndAppliesFromNextSentence();
    void rateChangeWhilePausedRestartsSentence();
    void engineFailureStops();
    void engineFailingInsideSpeakStops();
    void engineDestroyedWhilePlaying();
    void destructorStopsEngine();

    void estimateWalksEveryWordAtRatePace();
    void estimateHoldsWhilePaused();
    void estimateRestartsEverySentence();
};

void TestReadAlong::rangeOf_data()
{
    QTest::addColumn<Sentence>("sentence");
    QTest::addColumn<int>("start");
    QTest::addColumn<int>("length");
    QTest::addColumn<TextRange>("expected");

    // Page "Words light up" read as printed, from page index 16.
    const Sentence plain{kPage, QStringLiteral("Words light up"), indexesFrom(16, 14)};
    QTest::newRow("first word") << plain << 0 << 5 << TextRange{kPage, 16, 21};
    QTest::newRow("middle word") << plain << 6 << 5 << TextRange{kPage, 22, 27};
    QTest::newRow("whole") << plain << 0 << 14 << TextRange{kPage, 16, 30};
    QTest::newRow("runs past end") << plain << 12 << 50 << TextRange{kPage, 28, 30};
    QTest::newRow("starts before start") << plain << -3 << 8 << TextRange{kPage, 16, 21};
    QTest::newRow("starts past end") << plain << 14 << 3 << TextRange{kPage, 0, 0};
    QTest::newRow("far past end") << plain << 1000 << 1000 << TextRange{kPage, 0, 0};
    QTest::newRow("zero length") << plain << 3 << 0 << TextRange{kPage, 0, 0};
    QTest::newRow("negative length") << plain << 3 << -2 << TextRange{kPage, 0, 0};
    QTest::newRow("int overflow") << plain << std::numeric_limits<int>::max()
                                  << std::numeric_limits<int>::max() << TextRange{kPage, 0, 0};
    QTest::newRow("negative overflow") << plain << std::numeric_limits<int>::min() << -1 << TextRange{kPage, 0, 0};

    // Page "exam-\nple text": the hyphenated word is joined, so spoken "example text" skips page
    // indexes 4 and 5.
    const Sentence joined{kPage, QStringLiteral("example text"), {0, 1, 2, 3, 6, 7, 8, 9, 10, 11, 12, 13}};
    QTest::newRow("joined word") << joined << 0 << 7 << TextRange{kPage, 0, 9};
    QTest::newRow("after join") << joined << 4 << 3 << TextRange{kPage, 6, 9};
    QTest::newRow("word after joined") << joined << 8 << 4 << TextRange{kPage, 10, 14};

    // Page "Title\nBody" with one '\n' at index 5: spoken "Title\n\nBody" inserts a second '\n',
    // which maps to its nearest source index.
    const Sentence inserted{kPage, QStringLiteral("Title\n\nBody"), {0, 1, 2, 3, 4, 5, 5, 6, 7, 8, 9}};
    QTest::newRow("inserted char alone") << inserted << 6 << 1 << TextRange{kPage, 5, 6};
    QTest::newRow("both breaks") << inserted << 5 << 2 << TextRange{kPage, 5, 6};
    QTest::newRow("word after insert") << inserted << 7 << 4 << TextRange{kPage, 6, 10};
    QTest::newRow("all with insert") << inserted << 0 << 11 << TextRange{kPage, 0, 10};
    QTest::newRow("insert past end") << inserted << 7 << 99 << TextRange{kPage, 6, 10};

    QTest::newRow("empty sentence") << Sentence{kPage, {}, {}} << 0 << 5 << TextRange{kPage, 0, 0};
    // A sentence with fewer source entries than characters maps only what it can.
    const Sentence shortSource{kPage, QStringLiteral("abcdef"), {10, 11, 12}};
    QTest::newRow("short source") << shortSource << 1 << 5 << TextRange{kPage, 11, 13};
    QTest::newRow("beyond short source") << shortSource << 4 << 2 << TextRange{kPage, 0, 0};
}

void TestReadAlong::rangeOf()
{
    QFETCH(Sentence, sentence);
    QFETCH(int, start);
    QFETCH(int, length);
    QFETCH(TextRange, expected);

    const TextRange range = sentence.rangeOf(start, length);
    QCOMPARE(range.page, expected.page);
    QCOMPARE(range.isEmpty(), expected.isEmpty());
    if (!expected.isEmpty())
        QCOMPARE(range, expected);
}

void TestReadAlong::rangeCoversWholeSentence()
{
    QCOMPARE(s1.range(), onPage(QStringLiteral("Words light up as they are spoken.")));
    const Sentence joined{kPage, QStringLiteral("example"), {0, 1, 2, 3, 6, 7, 8}};
    QCOMPARE(joined.range(), (TextRange{kPage, 0, 9}));
    QVERIFY(Sentence{}.range().isEmpty());
}

void TestReadAlong::playsQueueWithEngineWords()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    Recorder rec(reader);
    reader.setQueue({s0, s1, s2});
    QVERIFY(rec.take().isEmpty());
    QCOMPARE(reader.currentIndex(), 0);

    reader.play();
    QCOMPARE(engine.spoken(), QStringList{s0.text});
    QCOMPARE(reader.state(), ReadAlong::State::Playing);
    QCOMPARE(rec.take(), (QStringList{QStringLiteral("state Playing"), sentenceLine(0, s0)}));

    engine.begin();
    engine.say(0, 7);  // Reading
    engine.say(8, 2);  // is
    engine.say(11, 4); // fun.
    QCOMPARE(rec.take(), (QStringList{wordLine(onPage(QStringLiteral("Reading"))), wordLine(onPage(QStringLiteral("is"))),
                                      wordLine(onPage(QStringLiteral("fun.")))}));

    engine.end();
    QCOMPARE(engine.spoken(), (QStringList{s0.text, s1.text}));
    QCOMPARE(reader.currentIndex(), 1);
    QCOMPARE(rec.take(), (QStringList{sentenceLine(1, s1), QStringLiteral("nearlyDone")}));

    engine.begin();
    engine.say(6, 5); // light
    QCOMPARE(rec.take(), QStringList{wordLine(onPage(QStringLiteral("light")))});

    engine.end();
    QCOMPARE(rec.take(), (QStringList{sentenceLine(2, s2), QStringLiteral("nearlyDone")}));
    engine.begin();
    engine.end();
    QCOMPARE(rec.take(), (QStringList{QStringLiteral("state Stopped"), QStringLiteral("queueFinished")}));
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(engine.spoken(), (QStringList{s0.text, s1.text, s2.text}));

    // A late word or end from the engine changes nothing once the queue is done.
    engine.say(0, 3);
    engine.end();
    QVERIFY(rec.take().isEmpty());
    QCOMPARE(engine.spoken().size(), 3);
}

void TestReadAlong::pauseResumesSameSentence()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2});
    Recorder rec(reader);
    reader.play();
    engine.begin();
    engine.say(0, 7);
    rec.take();

    reader.pause();
    QCOMPARE(reader.state(), ReadAlong::State::Paused);
    QCOMPARE(engine.calls.last(), QStringLiteral("pause"));
    QCOMPARE(rec.take(), QStringList{QStringLiteral("state Paused")});

    reader.pause();
    QVERIFY(rec.take().isEmpty());

    reader.play();
    QCOMPARE(reader.state(), ReadAlong::State::Playing);
    QCOMPARE(engine.calls.last(), QStringLiteral("resume"));
    QCOMPARE(engine.spoken(), QStringList{s0.text});
    QCOMPARE(reader.currentIndex(), 0);
    QCOMPARE(rec.take(), QStringList{QStringLiteral("state Playing")});

    engine.say(8, 2);
    QCOMPARE(rec.take(), QStringList{wordLine(onPage(QStringLiteral("is")))});

    reader.play();
    QVERIFY(rec.take().isEmpty());
    QCOMPARE(engine.spoken(), QStringList{s0.text});
}

void TestReadAlong::navigationWhilePlaying()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2, s3});
    Recorder rec(reader);
    reader.play();
    rec.take();

    reader.previous(); // already at the first sentence
    QCOMPARE(reader.currentIndex(), 0);
    QCOMPARE(engine.spoken(), QStringList{s0.text});
    QVERIFY(rec.take().isEmpty());

    reader.next();
    QCOMPARE(reader.currentIndex(), 1);
    QCOMPARE(reader.state(), ReadAlong::State::Playing);
    QCOMPARE(engine.spoken().last(), s1.text);
    QCOMPARE(rec.take(), QStringList{sentenceLine(1, s1)});

    reader.seek(3);
    reader.next(); // already at the last sentence
    QCOMPARE(reader.currentIndex(), 3);
    QCOMPARE(engine.spoken(), (QStringList{s0.text, s1.text, s3.text}));
    QCOMPARE(rec.take(), (QStringList{sentenceLine(3, s3), QStringLiteral("nearlyDone")}));

    reader.previous();
    QCOMPARE(reader.currentIndex(), 2);
    QCOMPARE(engine.spoken().last(), s2.text);

    reader.seek(2); // the current sentence starts again
    QCOMPARE(engine.spoken().mid(3), (QStringList{s2.text, s2.text}));

    reader.seek(-5);
    QCOMPARE(reader.currentIndex(), 0);
    QCOMPARE(engine.spoken().last(), s0.text);
    reader.seek(99);
    QCOMPARE(reader.currentIndex(), 3);
    QCOMPARE(engine.spoken().last(), s3.text);
    QCOMPARE(reader.state(), ReadAlong::State::Playing);

    // Words now belong to the sentence that was sought.
    rec.take();
    engine.say(0, 7);
    QCOMPARE(rec.take(), QStringList{wordLine(onPage(QStringLiteral("Nothing")))});
}

void TestReadAlong::navigationWhilePaused()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2});
    Recorder rec(reader);
    reader.play();
    reader.pause();
    rec.take();
    engine.calls.clear();

    reader.next();
    QCOMPARE(reader.state(), ReadAlong::State::Paused);
    QCOMPARE(reader.currentIndex(), 1);
    QCOMPARE(engine.calls, QStringList{QStringLiteral("stop")});
    QCOMPARE(rec.take(), QStringList{sentenceLine(1, s1)});

    reader.next();
    reader.next(); // already at the last sentence
    QCOMPARE(reader.currentIndex(), 2);
    QCOMPARE(reader.state(), ReadAlong::State::Paused);
    QCOMPARE(rec.take(), QStringList{sentenceLine(2, s2)});
    QVERIFY(engine.spoken().isEmpty());

    reader.seek(0);
    reader.previous(); // already at the first sentence
    QCOMPARE(reader.currentIndex(), 0);
    QCOMPARE(reader.state(), ReadAlong::State::Paused);
    QCOMPARE(rec.take(), QStringList{sentenceLine(0, s0)});

    // The engine no longer holds the paused sentence, so play() speaks the new one from its start.
    reader.next();
    rec.take();
    reader.play();
    QCOMPARE(reader.state(), ReadAlong::State::Playing);
    QCOMPARE(engine.spoken(), QStringList{s1.text});
    QVERIFY(!engine.calls.contains(QStringLiteral("resume")));
    QCOMPARE(rec.take(), (QStringList{QStringLiteral("state Playing"), sentenceLine(1, s1), QStringLiteral("nearlyDone")}));
}

void TestReadAlong::navigationWhileStopped()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2});
    Recorder rec(reader);

    reader.next();
    reader.next();
    reader.next();
    QCOMPARE(reader.currentIndex(), 2);
    reader.previous();
    QCOMPARE(reader.currentIndex(), 1);
    reader.seek(7);
    QCOMPARE(reader.currentIndex(), 2);
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QVERIFY(engine.calls.isEmpty());
    QVERIFY(rec.take().isEmpty());

    reader.play();
    QCOMPARE(engine.spoken(), QStringList{s2.text});
}

void TestReadAlong::stopResets()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2, s3}, 1);
    QCOMPARE(reader.currentIndex(), 1);
    Recorder rec(reader);
    reader.play();
    engine.begin();
    reader.next();
    QCOMPARE(reader.currentIndex(), 2);
    rec.take();

    reader.stop();
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(reader.currentIndex(), 1);
    QCOMPARE(engine.calls.last(), QStringLiteral("stop"));
    QCOMPARE(rec.take(), QStringList{QStringLiteral("state Stopped")});

    engine.say(0, 3);
    engine.end();
    QVERIFY(rec.take().isEmpty());

    reader.stop();
    QVERIFY(rec.take().isEmpty());

    reader.play();
    QCOMPARE(engine.spoken().last(), s1.text);

    // Stopping from pause resets too.
    reader.pause();
    reader.stop();
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(reader.currentIndex(), 1);
}

void TestReadAlong::setQueueWhilePlayingStops()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1});
    Recorder rec(reader);
    reader.play();
    engine.begin();
    rec.take();

    reader.setQueue({s2, s3}, 1);
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(engine.calls.last(), QStringLiteral("stop"));
    QCOMPARE(reader.queueSize(), 2);
    QCOMPARE(reader.currentIndex(), 1);
    QCOMPARE(rec.take(), QStringList{QStringLiteral("state Stopped")});

    engine.say(0, 3);
    engine.end();
    QVERIFY(rec.take().isEmpty());

    reader.play();
    QCOMPARE(engine.spoken().last(), s3.text);

    reader.setQueue({}, 4);
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(reader.currentIndex(), -1);
    QCOMPARE(reader.queueSize(), 0);
}

void TestReadAlong::emptyQueueIsHarmless()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    Recorder rec(reader);
    QCOMPARE(reader.currentIndex(), -1);

    reader.play();
    reader.pause();
    reader.next();
    reader.previous();
    reader.seek(0);
    reader.seek(-1);
    reader.seek(3);
    reader.setRate(2.0);
    reader.append({});
    reader.stop();
    reader.setQueue({});
    reader.play();
    engine.begin();
    engine.say(0, 4);
    engine.end();

    QVERIFY(rec.take().isEmpty());
    QVERIFY(engine.calls.isEmpty());
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(reader.currentIndex(), -1);
    QCOMPARE(reader.queueSize(), 0);
}

void TestReadAlong::nearlyDoneWhenFewerThanTwoLeft()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2, s3});
    int nearlyDone = 0;
    connect(&reader, &ReadAlong::nearlyDone, this, [&] { ++nearlyDone; });

    QVector<int> afterStart;
    reader.play();
    afterStart.append(nearlyDone);
    for (int i = 1; i < 4; ++i) {
        engine.end();
        afterStart.append(nearlyDone);
    }
    // Three and then two sentences are left after the first two; one and then none after the rest.
    QCOMPARE(afterStart, (QVector<int>{0, 0, 1, 2}));
}

void TestReadAlong::appendFromNearlyDoneContinuesWithoutGap()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1});
    Recorder rec(reader);
    bool appended = false;
    connect(&reader, &ReadAlong::nearlyDone, this, [&] {
        if (!std::exchange(appended, true))
            reader.append({s2, s3});
    });

    reader.play();
    QVERIFY(appended);
    QCOMPARE(reader.queueSize(), 4);
    for (const Sentence &following : {s1, s2, s3}) {
        engine.end();
        // The next sentence is already being spoken when the engine's end returns: no gap.
        QCOMPARE(engine.spoken().last(), following.text);
        QCOMPARE(reader.state(), ReadAlong::State::Playing);
    }
    QVERIFY(!rec.log.contains(QStringLiteral("queueFinished")));
    engine.end();
    QCOMPARE(engine.spoken(), (QStringList{s0.text, s1.text, s2.text, s3.text}));
    QCOMPARE(rec.log.count(QStringLiteral("queueFinished")), 1);
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
}

void TestReadAlong::appendDuringLastSentenceContinues()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1});
    Recorder rec(reader);
    reader.play();
    engine.end();
    engine.begin();
    QCOMPARE(reader.currentIndex(), 1);

    reader.append({s2});
    QCOMPARE(engine.spoken(), (QStringList{s0.text, s1.text}));
    QCOMPARE(reader.currentIndex(), 1);

    engine.end();
    QCOMPARE(engine.spoken(), (QStringList{s0.text, s1.text, s2.text}));
    QCOMPARE(reader.currentIndex(), 2);
    engine.end();
    QCOMPARE(rec.log.count(QStringLiteral("queueFinished")), 1);
    QCOMPARE(rec.log.filter(QStringLiteral("sentence ")),
             (QStringList{sentenceLine(0, s0), sentenceLine(1, s1), sentenceLine(2, s2)}));
}

void TestReadAlong::appendToEmptyQueue()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.append({s1, s2});
    QCOMPARE(reader.queueSize(), 2);
    QCOMPARE(reader.currentIndex(), 0);
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    reader.play();
    QCOMPARE(engine.spoken(), QStringList{s1.text});
}

void TestReadAlong::rateIsClampedAndAppliesFromNextSentence()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    QCOMPARE(reader.rate(), 1.0);
    reader.setRate(0.1);
    QCOMPARE(reader.rate(), 0.5);
    reader.setRate(7.0);
    QCOMPARE(reader.rate(), 3.0);
    reader.setRate(std::nan(""));
    QCOMPARE(reader.rate(), 3.0);
    reader.setRate(1.0);

    reader.setQueue({s0, s1});
    reader.play();
    engine.begin();
    reader.setRate(2.0);
    QCOMPARE(reader.rate(), 2.0);
    QCOMPARE(engine.calls, QStringList{QStringLiteral("speak ") + s0.text});
    QCOMPARE(reader.state(), ReadAlong::State::Playing);

    engine.end();
    QCOMPARE(engine.rates, (QVector<double>{1.0, 2.0}));
}

void TestReadAlong::rateChangeWhilePausedRestartsSentence()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1});
    Recorder rec(reader);
    reader.play();
    engine.begin();
    reader.pause();
    rec.take();
    engine.calls.clear();

    reader.setRate(1.0); // unchanged: the engine keeps the paused sentence
    QVERIFY(engine.calls.isEmpty());

    reader.setRate(1.5);
    QCOMPARE(reader.state(), ReadAlong::State::Paused);
    QCOMPARE(engine.calls, QStringList{QStringLiteral("stop")});

    reader.play();
    QCOMPARE(engine.calls, (QStringList{QStringLiteral("stop"), QStringLiteral("speak ") + s0.text}));
    QCOMPARE(engine.rates.last(), 1.5);
    QCOMPARE(reader.currentIndex(), 0);
    QCOMPARE(rec.take(), (QStringList{QStringLiteral("state Playing"), sentenceLine(0, s0), QStringLiteral("nearlyDone")}));
}

void TestReadAlong::engineFailureStops()
{
    FakeEngine engine(true);
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2});
    Recorder rec(reader);
    reader.play();
    engine.begin();
    reader.next();
    rec.take();

    engine.fail(QStringLiteral("audio device lost"));
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(rec.take(), (QStringList{QStringLiteral("state Stopped"), QStringLiteral("failed audio device lost")}));

    engine.say(0, 5);
    engine.end();
    QVERIFY(rec.take().isEmpty());

    // play() tries the sentence that failed again.
    QCOMPARE(reader.currentIndex(), 1);
    reader.play();
    QCOMPARE(engine.spoken().last(), s1.text);

    // A failure while paused stops too.
    reader.pause();
    rec.take();
    engine.fail(QStringLiteral("gone"));
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(rec.take(), (QStringList{QStringLiteral("state Stopped"), QStringLiteral("failed gone")}));
}

void TestReadAlong::engineFailingInsideSpeakStops()
{
    FakeEngine engine(true);
    engine.failure = QStringLiteral("no voice");
    ReadAlong reader(&engine);
    reader.setQueue({s0, s1, s2});
    Recorder rec(reader);

    reader.play();
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(rec.take(), (QStringList{QStringLiteral("state Playing"), sentenceLine(0, s0), QStringLiteral("state Stopped"),
                                      QStringLiteral("failed no voice")}));
    QCOMPARE(engine.spoken(), QStringList{s0.text});
}

void TestReadAlong::engineDestroyedWhilePlaying()
{
    auto *engine = new FakeEngine(true);
    ReadAlong reader(engine);
    reader.setQueue({s0, s1});
    Recorder rec(reader);
    reader.play();
    rec.take();

    delete engine;
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QCOMPARE(rec.take(), QStringList{QStringLiteral("state Stopped")});

    reader.play();
    reader.next();
    reader.stop();
    QCOMPARE(reader.state(), ReadAlong::State::Stopped);
    QVERIFY(rec.take().isEmpty());
}

void TestReadAlong::destructorStopsEngine()
{
    FakeEngine engine(true);
    {
        ReadAlong reader(&engine);
        reader.setQueue({s0});
        reader.play();
    }
    QCOMPARE(engine.calls.last(), QStringLiteral("stop"));

    engine.calls.clear();
    {
        ReadAlong reader(&engine);
        reader.setQueue({s0});
    }
    QVERIFY(engine.calls.isEmpty());
}

void TestReadAlong::estimateWalksEveryWordAtRatePace()
{
    // Ten words: 3.6 s at 165 words per minute. The last word begins after the first nine.
    const QString page = QStringLiteral("The quick brown fox jumps over the lazy dog today.");
    const Sentence sentence = printed(page, page);
    const QVector<TextRange> expected = wordsOf(sentence);
    QCOMPARE(expected.size(), 10);

    // Both rates run at once so the test waits for the slower one only.
    FakeEngine normalEngine(false), fastEngine(false);
    normalEngine.startsAtOnce = fastEngine.startsAtOnce = true;
    ReadAlong normal(&normalEngine), fast(&fastEngine);
    fast.setRate(2.0);
    normal.setQueue({sentence});
    fast.setQueue({sentence});
    Recorder normalRec(normal), fastRec(fast);
    normal.play();
    fast.play();

    QTRY_COMPARE_WITH_TIMEOUT(normalRec.words.size(), 10, 8000);
    QTRY_COMPARE_WITH_TIMEOUT(fastRec.words.size(), 10, 1000);
    QCOMPARE(normalRec.words, expected);
    QCOMPARE(fastRec.words, expected);
    for (const Recorder *rec : {&normalRec, &fastRec})
        QVERIFY(std::ranges::is_sorted(rec->wordTimes));

    const qint64 normalSpan = normalRec.wordTimes.last() - normalRec.wordTimes.first();
    const qint64 fastSpan = fastRec.wordTimes.last() - fastRec.wordTimes.first();
    qInfo() << "first to last word:" << normalSpan << "ms at rate 1.0," << fastSpan << "ms at rate 2.0";
    QVERIFY2(normalSpan >= 3000 && normalSpan <= 4500, qPrintable(QString::number(normalSpan)));
    QVERIFY2(fastSpan >= 1500 && fastSpan <= 2250, qPrintable(QString::number(fastSpan)));
    const double ratio = double(fastSpan) / double(normalSpan);
    QVERIFY2(ratio > 0.45 && ratio < 0.55, qPrintable(QString::number(ratio)));

    // Nothing more arrives until the engine ends the sentence.
    QTest::qWait(100);
    QCOMPARE(normalRec.words.size(), 10);
}

void TestReadAlong::estimateHoldsWhilePaused()
{
    // Four words at rate 3.0 take about 485 ms.
    const QString page = QStringLiteral("one two three four");
    const Sentence sentence = printed(page, page);
    FakeEngine engine(false);
    engine.startsAtOnce = true;
    ReadAlong reader(&engine);
    reader.setRate(3.0);
    reader.setQueue({sentence});
    Recorder rec(reader);
    int seen = 0;
    connect(&reader, &ReadAlong::wordChanged, this, [&] {
        if (++seen == 1)
            reader.pause();
    });
    reader.play();
    QTRY_COMPARE_WITH_TIMEOUT(rec.words.size(), 1, 1000);
    QCOMPARE(reader.state(), ReadAlong::State::Paused);

    QTest::qWait(700);
    QCOMPARE(rec.words.size(), 1);

    QElapsedTimer resumed;
    resumed.start();
    reader.play();
    QTRY_COMPARE_WITH_TIMEOUT(rec.words.size(), 4, 2000);
    // The last word is due 355 ms into the sentence. Had the estimate run during the pause, every
    // word would have been due at once.
    QVERIFY2(resumed.elapsed() >= 300, qPrintable(QString::number(resumed.elapsed())));
    QCOMPARE(rec.words, wordsOf(sentence));
}

void TestReadAlong::estimateRestartsEverySentence()
{
    FakeEngine engine(false);
    ReadAlong reader(&engine);
    reader.setRate(3.0);
    reader.setQueue({s0, s1});
    Recorder rec(reader);
    reader.play();

    // No word before the engine starts speaking.
    QTest::qWait(150);
    QVERIFY(rec.words.isEmpty());

    engine.begin();
    QTRY_VERIFY_WITH_TIMEOUT(!rec.words.isEmpty(), 1000);
    QCOMPARE(rec.words.first(), onPage(QStringLiteral("Reading")));
    // The engine ends the first sentence early, before the estimate reaches its last word.
    engine.end();
    QCOMPARE(reader.currentIndex(), 1);
    rec.words.clear();
    QTest::qWait(150);
    QVERIFY(rec.words.isEmpty());

    engine.begin();
    QTRY_COMPARE_WITH_TIMEOUT(rec.words.size(), 7, 3000);
    QCOMPARE(rec.words, wordsOf(s1));
}

QTEST_GUILESS_MAIN(TestReadAlong)
#include "tst_read_along.moc"
