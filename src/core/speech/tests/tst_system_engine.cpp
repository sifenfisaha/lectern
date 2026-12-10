// SPDX-License-Identifier: GPL-3.0-or-later
#include "speech/speech.h"

#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

#include <cmath>

using namespace lectern;
using namespace lectern::speech;

namespace {

/// Logs an engine's signals in order, with the time each word began.
class EngineLog : public QObject {
public:
    explicit EngineLog(Engine &engine)
    {
        clock.start();
        connect(&engine, &Engine::started, this, [this] { events.append(QStringLiteral("started")); });
        connect(&engine, &Engine::wordStarted, this, [this](int start, int length) {
            events.append(QStringLiteral("word %1 %2").arg(start).arg(length));
            wordTimes.append(clock.elapsed());
        });
        connect(&engine, &Engine::finished, this, [this] { events.append(QStringLiteral("finished")); });
        connect(&engine, &Engine::failed, this, [this](const QString &message) {
            events.append(QStringLiteral("failed"));
            failures.append(message);
        });
    }

    int count(const QString &event) const { return int(events.count(event)); }

    QStringList events;
    QStringList failures;
    QVector<qint64> wordTimes;
    QElapsedTimer clock;
};

/// Milliseconds between consecutive words of a four-word utterance at `rate`.
double msPerWord(Engine &engine, double rate)
{
    EngineLog log(engine);
    engine.setRate(rate);
    engine.speak(QStringLiteral("one two three four"));
    if (!QTest::qWaitFor([&] { return log.count(QStringLiteral("finished")) == 1; }, 3000) || log.wordTimes.size() != 4)
        return -1;
    return double(log.wordTimes.last() - log.wordTimes.first()) / 3.0;
}

void checkPoliteFailure(Engine &engine)
{
    QVERIFY(!engine.isAvailable());
    QVERIFY(engine.voices().isEmpty());
    QVERIFY(engine.voice().isEmpty());
    QVERIFY(!engine.reportsWords());

    EngineLog log(engine);
    engine.setVoice(QStringLiteral("en-US/Anyone"));
    engine.setRate(2.0);
    engine.setVolume(0.5);
    engine.pause();
    engine.resume();
    engine.stop();
    QVERIFY(log.events.isEmpty());

    engine.speak(QStringLiteral("Hello there."));
    QCOMPARE(log.events, QStringList{QStringLiteral("failed")});
    const QString message = log.failures.first();
    qInfo() << "failure message:" << message;
    // The message names packages that provide voices.
    QVERIFY2(message.contains(QStringLiteral("speech-dispatcher")), qPrintable(message));
    QVERIFY2(message.contains(QStringLiteral("espeak-ng")), qPrintable(message));
    QVERIFY2(message.contains(QStringLiteral("flite")), qPrintable(message));

    // Nothing else follows: no start, no end, no second failure.
    QTest::qWait(200);
    QCOMPARE(log.events, QStringList{QStringLiteral("failed")});
}

} // namespace

class TestSystemEngine : public QObject {
    Q_OBJECT

private slots:
    void listsMockBackend();
    void mockEngineIsAvailable();
    void setVoiceSelectsById();
    void speakReportsStartWordsAndEnd();
    void blankTextStillFinishes();
    void stopSuppressesFinished();
    void speakingAgainReplacesUtterance();
    void pauseAndResume();
    void rateCoversWholeRange();
    void unknownBackendFailsPolitely();
    void defaultEngineNeverPicksMock();
    void readAlongOnMockEngine();
    void estimatedTimingLeavesOutEngineWords();
    void readAlongEstimatesWordsWhenAsked();
};

void TestSystemEngine::listsMockBackend()
{
    QVERIFY2(systemBackends().contains(QStringLiteral("mock")), qPrintable(systemBackends().join(u',')));
}

void TestSystemEngine::mockEngineIsAvailable()
{
    QObject parent;
    const auto engine = createSystemEngine(QStringLiteral("mock"), &parent);
    QCOMPARE(engine->parent(), &parent);
    QVERIFY(engine->isAvailable());
    QCOMPARE(engine->name(), QStringLiteral("mock"));
    QVERIFY(engine->reportsWords());

    const QVector<Voice> voices = engine->voices();
    QVERIFY(!voices.isEmpty());
    QSet<QString> ids;
    const QRegularExpression bcp47(QStringLiteral("^[a-z]{2,3}(-[A-Za-z0-9]{2,8})*$"));
    for (const Voice &voice : voices) {
        QVERIFY(!voice.name.isEmpty());
        QVERIFY2(bcp47.match(voice.language).hasMatch(), qPrintable(voice.language));
        ids.insert(voice.id);
    }
    QCOMPARE(ids.size(), voices.size());
    QVERIFY(ids.contains(engine->voice()));
}

void TestSystemEngine::setVoiceSelectsById()
{
    const auto engine = createSystemEngine(QStringLiteral("mock"));
    const QVector<Voice> voices = engine->voices();
    QVERIFY(voices.size() >= 2);
    const QString other = voices.last().id;
    QVERIFY(other != engine->voice());

    engine->setVoice(other);
    QCOMPARE(engine->voice(), other);

    engine->setVoice(QStringLiteral("xx/No such voice"));
    QCOMPARE(engine->voice(), other);
}

void TestSystemEngine::speakReportsStartWordsAndEnd()
{
    const auto engine = createSystemEngine(QStringLiteral("mock"));
    EngineLog log(*engine);
    engine->setVolume(0.8);
    engine->speak(QStringLiteral("Lectern reads aloud"));
    QTRY_COMPARE_WITH_TIMEOUT(log.count(QStringLiteral("finished")), 1, 3000);
    QCOMPARE(log.events, (QStringList{QStringLiteral("started"), QStringLiteral("word 0 7"), QStringLiteral("word 8 5"),
                                      QStringLiteral("word 14 5"), QStringLiteral("finished")}));

    QTest::qWait(150);
    QCOMPARE(log.events.size(), 5);
}

void TestSystemEngine::blankTextStillFinishes()
{
    const auto engine = createSystemEngine(QStringLiteral("mock"));
    EngineLog log(*engine);
    engine->speak(QStringLiteral("  \n"));
    QTRY_COMPARE_WITH_TIMEOUT(log.count(QStringLiteral("finished")), 1, 1000);
    QCOMPARE(log.events, (QStringList{QStringLiteral("started"), QStringLiteral("finished")}));
}

void TestSystemEngine::stopSuppressesFinished()
{
    const auto engine = createSystemEngine(QStringLiteral("mock"));
    EngineLog log(*engine);
    engine->speak(QStringLiteral("one two three four"));
    QTRY_VERIFY_WITH_TIMEOUT(!log.wordTimes.isEmpty(), 1000);
    engine->stop();
    const int events = int(log.events.size());

    // The rest of the utterance would take about 300 ms at the normal pace.
    QTest::qWait(500);
    QCOMPARE(log.events.size(), events);
    QCOMPARE(log.count(QStringLiteral("finished")), 0);

    engine->stop();
    QCOMPARE(log.events.size(), events);
}

void TestSystemEngine::speakingAgainReplacesUtterance()
{
    const auto engine = createSystemEngine(QStringLiteral("mock"));
    EngineLog log(*engine);
    engine->speak(QStringLiteral("alpha beta gamma delta"));
    QTRY_VERIFY_WITH_TIMEOUT(!log.wordTimes.isEmpty(), 1000);
    log.events.clear();

    engine->speak(QStringLiteral("one two"));
    QTRY_COMPARE_WITH_TIMEOUT(log.count(QStringLiteral("finished")), 1, 2000);
    QCOMPARE(log.events, (QStringList{QStringLiteral("started"), QStringLiteral("word 0 3"), QStringLiteral("word 4 3"),
                                      QStringLiteral("finished")}));
    QTest::qWait(300);
    QCOMPARE(log.count(QStringLiteral("finished")), 1);
}

void TestSystemEngine::pauseAndResume()
{
    const auto engine = createSystemEngine(QStringLiteral("mock"));
    EngineLog log(*engine);
    engine->speak(QStringLiteral("one two three four five"));
    QTRY_VERIFY_WITH_TIMEOUT(!log.wordTimes.isEmpty(), 1000);
    engine->pause();

    // A backend may finish the word it is in before it pauses.
    QTest::qWait(150);
    const int heard = int(log.wordTimes.size());
    QTest::qWait(400);
    QCOMPARE(log.wordTimes.size(), heard);
    QCOMPARE(log.count(QStringLiteral("finished")), 0);

    engine->resume();
    QTRY_COMPARE_WITH_TIMEOUT(log.count(QStringLiteral("finished")), 1, 2000);
    QCOMPARE(log.wordTimes.size(), 5);
    QCOMPARE(log.count(QStringLiteral("started")), 1);
}

void TestSystemEngine::rateCoversWholeRange()
{
    // The mock backend speaks a word every 100 - 50 * r ms for its rate r in -1..1 (measured on
    // Qt 6.12). Rates 0.5, 1.0 and 3.0 must reach -1, 0 and 1, so 150, 100 and 50 ms.
    const auto engine = createSystemEngine(QStringLiteral("mock"));
    const double slowest = msPerWord(*engine, 0.5);
    const double normal = msPerWord(*engine, 1.0);
    const double faster = msPerWord(*engine, 2.0);
    const double fastest = msPerWord(*engine, 3.0);
    const double belowRange = msPerWord(*engine, 0.1);
    const double aboveRange = msPerWord(*engine, 9.0);
    engine->setRate(std::nan(""));
    const double afterNan = msPerWord(*engine, 1.0);
    qInfo() << "ms per word at 0.5, 1, 2, 3:" << slowest << normal << faster << fastest
            << "| at 0.1 and 9:" << belowRange << aboveRange;

    QVERIFY(slowest > normal && normal > faster && faster > fastest);
    QVERIFY2(std::abs(slowest - 150) < 25, qPrintable(QString::number(slowest)));
    QVERIFY2(std::abs(normal - 100) < 25, qPrintable(QString::number(normal)));
    QVERIFY2(std::abs(faster - 75) < 25, qPrintable(QString::number(faster)));
    QVERIFY2(std::abs(fastest - 50) < 25, qPrintable(QString::number(fastest)));
    QVERIFY2(std::abs(belowRange - slowest) < 20, qPrintable(QString::number(belowRange)));
    QVERIFY2(std::abs(aboveRange - fastest) < 20, qPrintable(QString::number(aboveRange)));
    QVERIFY2(std::abs(afterNan - 100) < 25, qPrintable(QString::number(afterNan)));
}

void TestSystemEngine::unknownBackendFailsPolitely()
{
    const auto engine = createSystemEngine(QStringLiteral("no-such-backend"));
    QCOMPARE(engine->name(), QStringLiteral("no-such-backend"));
    checkPoliteFailure(*engine);
}

void TestSystemEngine::defaultEngineNeverPicksMock()
{
    QElapsedTimer timer;
    timer.start();
    const auto engine = createSystemEngine();
    qInfo() << "default engine:" << engine->name() << "available:" << engine->isAvailable() << "in"
            << timer.elapsed() << "ms";
    QVERIFY(engine->name() != QStringLiteral("mock"));
    if (engine->isAvailable()) {
        QVERIFY(!engine->voices().isEmpty());
        QVERIFY(!engine->name().isEmpty());
    } else {
        checkPoliteFailure(*engine);
    }
}

void TestSystemEngine::readAlongOnMockEngine()
{
    const QString page = QStringLiteral("First one here. Then the second. Last.");
    QVector<Sentence> sentences;
    for (const QString &text : {QStringLiteral("First one here."), QStringLiteral("Then the second."), QStringLiteral("Last.")}) {
        const int begin = int(page.indexOf(text));
        QVector<int> source;
        for (int i = 0; i < text.size(); ++i)
            source.append(begin + i);
        sentences.append({0, text, source});
    }

    const auto engine = createSystemEngine(QStringLiteral("mock"));
    ReadAlong reader(engine.get());
    reader.setRate(3.0);
    reader.setQueue(sentences);
    QStringList log;
    auto onPage = [&](const TextRange &range) { return page.mid(range.begin, range.length()); };
    connect(&reader, &ReadAlong::sentenceChanged, this,
            [&](int index, const TextRange &range) { log.append(QStringLiteral("sentence %1 %2").arg(index).arg(onPage(range))); });
    connect(&reader, &ReadAlong::wordChanged, this, [&](const TextRange &range) { log.append(onPage(range)); });
    connect(&reader, &ReadAlong::queueFinished, this, [&] { log.append(QStringLiteral("queueFinished")); });

    // Each word highlight covers the word on the page. Qt's word boundaries leave out punctuation.
    reader.play();
    QTRY_COMPARE_WITH_TIMEOUT(reader.state(), ReadAlong::State::Stopped, 5000);
    QCOMPARE(log, (QStringList{QStringLiteral("sentence 0 First one here."), QStringLiteral("First"), QStringLiteral("one"),
                               QStringLiteral("here"), QStringLiteral("sentence 1 Then the second."), QStringLiteral("Then"),
                               QStringLiteral("the"), QStringLiteral("second"), QStringLiteral("sentence 2 Last."),
                               QStringLiteral("Last"), QStringLiteral("queueFinished")}));
}

void TestSystemEngine::estimatedTimingLeavesOutEngineWords()
{
    const auto engine = createSystemEngine(QStringLiteral("mock"), nullptr, WordTiming::Estimated);
    QVERIFY(engine->isAvailable());
    QVERIFY(!engine->reportsWords());
    EngineLog log(*engine);
    engine->speak(QStringLiteral("Lectern reads aloud"));
    QTRY_COMPARE_WITH_TIMEOUT(log.count(QStringLiteral("finished")), 1, 3000);
    QCOMPARE(log.events, (QStringList{QStringLiteral("started"), QStringLiteral("finished")}));
}

void TestSystemEngine::readAlongEstimatesWordsWhenAsked()
{
    const QString text = QStringLiteral("One sentence of seven words to read.");
    QVector<int> source;
    for (int i = 0; i < text.size(); ++i)
        source.append(i);

    const auto engine = createSystemEngine(QStringLiteral("mock"), nullptr, WordTiming::Estimated);
    ReadAlong reader(engine.get());
    reader.setQueue({{0, text, source}});
    QStringList words;
    connect(&reader, &ReadAlong::wordChanged, this, [&](const TextRange &range) { words.append(text.mid(range.begin, range.length())); });

    // The mock voice is done with a sentence sooner than a person would be, so the estimate has
    // not reached the last word when the sentence ends. What it marked is in reading order.
    reader.play();
    QTRY_COMPARE_WITH_TIMEOUT(reader.state(), ReadAlong::State::Stopped, 5000);
    QVERIFY2(!words.isEmpty(), "no word was marked");
    QCOMPARE(words.first(), QStringLiteral("One"));
    const QStringList all = {QStringLiteral("One"), QStringLiteral("sentence"), QStringLiteral("of"), QStringLiteral("seven"),
                             QStringLiteral("words"), QStringLiteral("to"), QStringLiteral("read")};
    QCOMPARE(words, all.first(words.size()));
}

QTEST_GUILESS_MAIN(TestSystemEngine)
#include "tst_system_engine.moc"
