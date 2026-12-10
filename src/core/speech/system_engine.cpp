// SPDX-License-Identifier: GPL-3.0-or-later
#include "speech/speech.h"

#include <QTextToSpeech>

#include <algorithm>
#include <cmath>

namespace lectern::speech {

namespace {

QString languageTag(const QVoice &voice)
{
    return voice.locale().name(QLocale::TagSeparator::Dash);
}

// QVoice has no identifier. A name is unique only within one language.
QString voiceId(const QVoice &voice)
{
    return languageTag(voice) + u'/' + voice.name();
}

// Each half of 0.5..3.0 maps linearly, so 0.5, 1.0 and 3.0 land on Qt's -1, 0 and 1.
double toQtRate(double rate)
{
    rate = std::clamp(rate, 0.5, 3.0);
    return rate < 1.0 ? (rate - 1.0) / 0.5 : (rate - 1.0) / 2.0;
}

class SystemEngine final : public Engine {
public:
    SystemEngine(std::unique_ptr<QTextToSpeech> tts, WordTiming words, QObject *parent)
        : Engine(parent)
        , m_tts(std::move(tts))
        , m_words(words)
    {
        connect(m_tts.get(), &QTextToSpeech::stateChanged, this, [this](QTextToSpeech::State state) {
            if (state == QTextToSpeech::Speaking && m_utterance == Utterance::Requested) {
                m_utterance = Utterance::Speaking;
                emit started();
            } else if (state == QTextToSpeech::Ready && m_utterance == Utterance::Speaking) {
                m_utterance = Utterance::None;
                emit finished();
            }
        });
        connect(m_tts.get(), &QTextToSpeech::sayingWord, this,
                [this](const QString &, qsizetype, qsizetype start, qsizetype length) {
                    if (m_utterance == Utterance::Speaking && reportsWords())
                        emit wordStarted(int(start), int(length));
                });
        connect(m_tts.get(), &QTextToSpeech::errorOccurred, this,
                [this](QTextToSpeech::ErrorReason, const QString &message) {
                    m_utterance = Utterance::None;
                    emit failed(message);
                });
    }

    QString name() const override { return m_tts->engine(); }
    bool isAvailable() const override { return true; }

    QVector<Voice> voices() const override
    {
        QVector<Voice> voices;
        for (const QVoice &voice : m_tts->findVoices())
            voices.append({voiceId(voice), voice.name(), languageTag(voice)});
        return voices;
    }

    QString voice() const override { return voiceId(m_tts->voice()); }

    void setVoice(const QString &id) override
    {
        const QList<QVoice> all = m_tts->findVoices();
        const auto found = std::ranges::find(all, id, voiceId);
        if (found != all.end())
            m_tts->setVoice(*found);
    }

    void setRate(double rate) override
    {
        if (std::isfinite(rate))
            m_tts->setRate(toQtRate(rate));
    }

    void setVolume(double volume) override
    {
        if (std::isfinite(volume))
            m_tts->setVolume(std::clamp(volume, 0.0, 1.0));
    }

    bool reportsWords() const override
    {
        return m_words == WordTiming::FromEngine
               && m_tts->engineCapabilities().testFlag(QTextToSpeech::Capability::WordByWordProgress);
    }

    void speak(const QString &text) override
    {
        stop();
        // Some backends ignore blank text and would never report an end.
        if (text.trimmed().isEmpty()) {
            emit started();
            emit finished();
            return;
        }
        m_utterance = Utterance::Requested;
        m_tts->say(text);
    }

    void pause() override { m_tts->pause(QTextToSpeech::BoundaryHint::Immediate); }
    void resume() override { m_tts->resume(); }

    void stop() override
    {
        m_utterance = Utterance::None;
        m_tts->stop(QTextToSpeech::BoundaryHint::Immediate);
    }

private:
    // Backends report state changes without naming the utterance. This tells the Ready that ends
    // a stopped utterance, which must not count as finished, from the end of the current one.
    enum class Utterance { None, Requested, Speaking };

    std::unique_ptr<QTextToSpeech> m_tts;
    WordTiming m_words;
    Utterance m_utterance = Utterance::None;
};

class UnavailableEngine final : public Engine {
public:
    UnavailableEngine(QString backend, QObject *parent)
        : Engine(parent)
        , m_backend(std::move(backend))
    {
    }

    QString name() const override { return m_backend; }
    bool isAvailable() const override { return false; }
    QVector<Voice> voices() const override { return {}; }
    QString voice() const override { return {}; }
    void setVoice(const QString &) override {}
    void setRate(double) override {}
    void setVolume(double) override {}
    bool reportsWords() const override { return false; }

    void speak(const QString &) override
    {
        const QString remedy = tr("Install speech-dispatcher with a voice such as espeak-ng, or install "
                                  "flite, then restart Lectern.");
        emit failed(m_backend.isEmpty()
                        ? tr("Reading aloud needs a speech engine, and none works on this computer. %1").arg(remedy)
                        : tr("The speech engine \"%1\" does not work on this computer. %2").arg(m_backend, remedy));
    }

    void pause() override {}
    void resume() override {}
    void stop() override {}

private:
    QString m_backend;
};

} // namespace

QStringList systemBackends()
{
    return QTextToSpeech::availableEngines();
}

std::unique_ptr<Engine> createSystemEngine(const QString &backend, QObject *parent, WordTiming words)
{
    // The empty name is Qt's own pick, the platform's native backend. The rest follow.
    const QStringList candidates = backend.isEmpty() ? QStringList{QString()} + systemBackends() : QStringList{backend};
    for (const QString &candidate : candidates) {
        auto tts = std::make_unique<QTextToSpeech>(candidate);
        const bool works = tts->state() != QTextToSpeech::Error && !tts->findVoices().isEmpty();
        // Only an explicit request gets the silent test backend.
        if (works && (!backend.isEmpty() || tts->engine() != u"mock"))
            return std::make_unique<SystemEngine>(std::move(tts), words, parent);
    }
    return std::make_unique<UnavailableEngine>(backend, parent);
}

} // namespace lectern::speech
