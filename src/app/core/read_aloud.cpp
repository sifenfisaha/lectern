// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/read_aloud.h"

#include "core/app.h"
#include "core/pdf_view.h"
#include "core/text_index.h"
#include "text/page_text.h"

namespace lectern {

namespace {

const QString kSentenceLayer = QStringLiteral("speech-sentence");
const QString kWordLayer = QStringLiteral("speech-word");

// One engine for the whole app: a computer has one voice at a time.
speech::Engine *engine()
{
    // LECTERN_SPEECH_BACKEND names a Qt TextToSpeech backend. The tests use "mock".
    // LECTERN_SPEECH_WORDS=estimate has Lectern time the words itself, as it does for an engine
    // that does not report them.
    const bool estimate = qEnvironmentVariable("LECTERN_SPEECH_WORDS") == u"estimate";
    static speech::Engine *shared = speech::createSystemEngine(qEnvironmentVariable("LECTERN_SPEECH_BACKEND"), qApp,
                                                               estimate ? speech::WordTiming::Estimated : speech::WordTiming::FromEngine)
                                        .release();
    return shared;
}

// The reader that is speaking. Starting another one stops it.
QPointer<ReadAloud> &speaker()
{
    static QPointer<ReadAloud> current;
    return current;
}

} // namespace

ReadAloud::ReadAloud(QObject *parent) : QObject(parent)
{
    speech::Engine *voice = engine();
    m_reader = std::make_unique<speech::ReadAlong>(voice);
    if (App *app = App::instance()) {
        const double rate = app->setting(QStringLiteral("speech/rate"), 1.0).toDouble();
        m_reader->setRate(std::clamp(rate, 0.5, 3.0));
        const QString saved = app->setting(QStringLiteral("speech/voice")).toString();
        if (!saved.isEmpty() && voice->voice() != saved)
            voice->setVoice(saved);
    }

    connect(m_reader.get(), &speech::ReadAlong::stateChanged, this, [this](speech::ReadAlong::State state) {
        const State mapped = state == speech::ReadAlong::State::Playing  ? Playing
                             : state == speech::ReadAlong::State::Paused ? Paused
                                                                         : Stopped;
        if (m_state == mapped)
            return;
        m_state = mapped;
        if (mapped == Stopped)
            clearMarks();
        emit stateChanged();
    });
    connect(m_reader.get(), &speech::ReadAlong::sentenceChanged, this, [this](int index, const TextRange &range) {
        m_page = range.page;
        m_sentence = index >= 0 && index < m_queue.size() ? m_queue.at(index).text : QString();
        m_word.clear();
        emit positionChanged();
        emit wordChanged();
        if (!m_view)
            return;
        m_sentenceRange = range;
        m_view->clearMarks(kWordLayer);
        m_view->setMarks(kSentenceLayer, {range}, m_sentenceColor);
        m_view->reveal(range);
    });
    connect(m_reader.get(), &speech::ReadAlong::wordChanged, this, [this](const TextRange &range) {
        if (m_view) {
            // Two marks on the same words would mix into a third colour. The sentence mark
            // steps aside for the word being spoken.
            QVector<TextRange> rest;
            if (m_sentenceRange.page == range.page && !m_sentenceRange.isEmpty()) {
                if (range.begin > m_sentenceRange.begin)
                    rest.append({range.page, m_sentenceRange.begin, std::min(range.begin, m_sentenceRange.end)});
                if (range.end < m_sentenceRange.end)
                    rest.append({range.page, std::max(range.end, m_sentenceRange.begin), m_sentenceRange.end});
                m_view->setMarks(kSentenceLayer, rest, m_sentenceColor);
            }
            m_view->setMarks(kWordLayer, {range}, m_wordColor);
        }
        const PageTextPtr text = m_session && m_session->text() ? m_session->text()->slim(range.page) : nullptr;
        m_word = text ? text->text.mid(range.begin, range.length()) : QString();
        emit wordChanged();
    });
    connect(m_reader.get(), &speech::ReadAlong::nearlyDone, this, &ReadAloud::appendNextPage);
    connect(m_reader.get(), &speech::ReadAlong::queueFinished, this, [this] {
        // The text of the next page may have arrived since the reader last asked.
        if (appendNextPage())
            m_reader->play();
        else
            stop();
    });
    connect(m_reader.get(), &speech::ReadAlong::failed, this, [this](const QString &message) {
        setProblem(message);
        stop();
    });
}

ReadAloud::~ReadAloud()
{
    m_reader->stop();
    clearMarks();
}

void ReadAloud::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    stop();
    m_session = session;
    emit sessionChanged();
}

void ReadAloud::setView(PdfView *view)
{
    if (m_view == view)
        return;
    clearMarks();
    m_view = view;
    emit viewChanged();
}

bool ReadAloud::available() const
{
    return engine()->isAvailable();
}

QString ReadAloud::engineName() const
{
    return engine()->name();
}

double ReadAloud::rate() const
{
    return m_reader->rate();
}

void ReadAloud::setRate(double rate)
{
    rate = std::clamp(rate, 0.5, 3.0);
    if (qFuzzyCompare(rate, m_reader->rate()))
        return;
    m_reader->setRate(rate);
    App::instance()->setSetting(QStringLiteral("speech/rate"), rate);
    emit rateChanged();
}

QVariantList ReadAloud::voices() const
{
    QVariantList list;
    for (const speech::Voice &voice : engine()->voices())
        list.append(QVariantMap{{QStringLiteral("id"), voice.id},
                                {QStringLiteral("name"), voice.name},
                                {QStringLiteral("language"), voice.language}});
    return list;
}

QString ReadAloud::voice() const
{
    return engine()->voice();
}

void ReadAloud::setVoice(const QString &voiceId)
{
    if (engine()->voice() == voiceId)
        return;
    engine()->setVoice(voiceId);
    App::instance()->setSetting(QStringLiteral("speech/voice"), voiceId);
    emit voiceChanged();
}

void ReadAloud::setProblem(const QString &problem)
{
    if (m_problem == problem)
        return;
    m_problem = problem;
    emit problemChanged();
}

void ReadAloud::clearMarks()
{
    if (!m_view)
        return;
    m_view->clearMarks(kSentenceLayer);
    m_view->clearMarks(kWordLayer);
}

QVector<speech::Sentence> ReadAloud::sentencesOf(PageIndex page, int fromCharacter) const
{
    QVector<speech::Sentence> out;
    TextIndex *index = m_session ? m_session->text() : nullptr;
    if (!index)
        return out;
    PageTextPtr text = index->slim(page);
    if (!text)
        text = index->page(page);
    if (!text)
        return out;
    for (const TextRange &range : text::sentences(*text)) {
        // The sentence that holds the starting character is read from its beginning.
        if (range.end <= fromCharacter)
            continue;
        const text::MappedText spoken = text::readableText(*text, range.begin, range.end);
        if (spoken.text.trimmed().isEmpty())
            continue;
        out.append({page, spoken.text, spoken.source});
    }
    return out;
}

bool ReadAloud::appendNextPage()
{
    TextIndex *index = m_session ? m_session->text() : nullptr;
    if (!index)
        return false;
    while (m_nextPage < index->pageCount()) {
        const PageIndex page = m_nextPage;
        if (!index->slim(page) && !index->page(page)) {
            // Not read yet. queueFinished() tries again if the reader gets there first.
            index->request(page);
            return false;
        }
        ++m_nextPage;
        const QVector<speech::Sentence> sentences = sentencesOf(page, 0);
        if (sentences.isEmpty())
            continue;
        m_queue += sentences;
        m_reader->append(sentences);
        return true;
    }
    return false;
}

void ReadAloud::awaitedPageReady(int page)
{
    if (page != m_awaiting)
        return;
    const int from = m_awaitingCharacter;
    m_awaiting = -1;
    start(page, from);
}

void ReadAloud::start(PageIndex page, int character)
{
    TextIndex *index = m_session ? m_session->text() : nullptr;
    if (!index || page < 0 || page >= index->pageCount())
        return;
    if (!index->slim(page) && !index->page(page)) {
        // Wait for the page's text, then start.
        m_awaiting = page;
        m_awaitingCharacter = character;
        connect(index, &TextIndex::pageReady, this, &ReadAloud::awaitedPageReady, Qt::UniqueConnection);
        index->request(page);
        return;
    }

    if (speaker() && speaker() != this)
        speaker()->stop();
    speaker() = this;
    setProblem({});

    m_queue = sentencesOf(page, character);
    m_nextPage = page + 1;
    m_reader->setQueue(m_queue, 0);
    // A page of pictures, or the blank end of a chapter: go on to the next text.
    if (m_queue.isEmpty() && !appendNextPage()) {
        setProblem(tr("There is no text to read from here on."));
        return;
    }
    m_reader->play();
}

void ReadAloud::play()
{
    if (m_state == Paused) {
        m_reader->play();
        return;
    }
    if (!m_view || !m_session)
        return;
    if (!available()) {
        // Speaking makes the engine report what is missing, in words meant for the reader.
        setProblem(tr("Reading aloud needs a speech engine, and none works on this computer. "
                      "Install speech-dispatcher with a voice such as espeak-ng, or install flite, then restart Lectern."));
        return;
    }
    const TextRange from = m_view->readingStart();
    start(from.page >= 0 ? from.page : m_view->currentPage(), from.page >= 0 ? from.begin : 0);
}

void ReadAloud::playFrom(int page, int character)
{
    m_reader->stop();
    start(page, character);
}

void ReadAloud::pause()
{
    m_reader->pause();
}

void ReadAloud::toggle()
{
    if (m_state == Playing)
        pause();
    else
        play();
}

void ReadAloud::stop()
{
    m_awaiting = -1;
    m_reader->stop();
    m_queue.clear();
    clearMarks();
    if (m_page != -1 || !m_sentence.isEmpty()) {
        m_page = -1;
        m_sentence.clear();
        m_word.clear();
        emit positionChanged();
        emit wordChanged();
    }
}

void ReadAloud::nextSentence()
{
    m_reader->next();
}

void ReadAloud::previousSentence()
{
    m_reader->previous();
}

} // namespace lectern
