// SPDX-License-Identifier: GPL-3.0-or-later
// Reading aloud: speaks the document from the selection or the top of the view onwards, and
// marks the sentence and the word being spoken on the page.
#pragma once

#include "core/document_session.h"
#include "speech/speech.h"

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

Q_MOC_INCLUDE("core/pdf_view.h")

namespace lectern {

class PdfView;

class ReadAloud : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(lectern::PdfView *view READ view WRITE setView NOTIFY viewChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    /// False when this computer has no working speech engine. `problem` says what to install.
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(QString engineName READ engineName CONSTANT)
    /// 1.0 is the voice's normal pace. 0.5 to 3.0.
    Q_PROPERTY(double rate READ rate WRITE setRate NOTIFY rateChanged)
    /// The voices of the engine: a list of maps with id, name and language.
    Q_PROPERTY(QVariantList voices READ voices CONSTANT)
    Q_PROPERTY(QString voice READ voice WRITE setVoice NOTIFY voiceChanged)
    /// The page being read, or -1.
    Q_PROPERTY(int page READ page NOTIFY positionChanged)
    /// The sentence being read.
    Q_PROPERTY(QString sentence READ sentence NOTIFY positionChanged)
    /// The word being read. Empty between words.
    Q_PROPERTY(QString word READ word NOTIFY wordChanged)
    Q_PROPERTY(QColor sentenceColor MEMBER m_sentenceColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor wordColor MEMBER m_wordColor NOTIFY colorsChanged)

public:
    enum State { Stopped, Playing, Paused };
    Q_ENUM(State)

    explicit ReadAloud(QObject *parent = nullptr);
    ~ReadAloud() override;

    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    PdfView *view() const { return m_view; }
    void setView(PdfView *view);
    State state() const { return m_state; }
    bool available() const;
    QString problem() const { return m_problem; }
    QString engineName() const;
    double rate() const;
    void setRate(double rate);
    QVariantList voices() const;
    QString voice() const;
    void setVoice(const QString &voiceId);
    int page() const { return m_page; }
    QString sentence() const { return m_sentence; }
    QString word() const { return m_word; }

    /// Starts from the selection, or from the first text in view. Resumes when paused.
    Q_INVOKABLE void play();
    /// Starts at the sentence that holds a character of a page's text.
    Q_INVOKABLE void playFrom(int page, int character);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void nextSentence();
    Q_INVOKABLE void previousSentence();

signals:
    void sessionChanged();
    void viewChanged();
    void stateChanged();
    void problemChanged();
    void rateChanged();
    void voiceChanged();
    void positionChanged();
    void wordChanged();
    void colorsChanged();

private:
    QVector<speech::Sentence> sentencesOf(PageIndex page, int fromCharacter) const;
    /// Queues the next page that has text. Returns false at the end of the document.
    bool appendNextPage();
    void start(PageIndex page, int character);
    void clearMarks();
    void setProblem(const QString &problem);

    QPointer<DocumentSession> m_session;
    QPointer<PdfView> m_view;
    std::unique_ptr<speech::ReadAlong> m_reader;
    QVector<speech::Sentence> m_queue; ///< Mirrors the reader's queue, to name the sentence in focus.
    State m_state = Stopped;
    PageIndex m_nextPage = 0;   ///< The page to queue when the reader runs low.
    void awaitedPageReady(int page);
    TextRange m_sentenceRange; ///< The sentence being read, to keep its mark off the spoken word.
    PageIndex m_awaiting = -1;  ///< The page whose text is being loaded before starting.
    int m_awaitingCharacter = 0;
    int m_page = -1;
    QString m_sentence;
    QString m_word;
    QString m_problem;
    QColor m_sentenceColor = QColor(0x74, 0xc0, 0xfc);
    QColor m_wordColor = QColor(0xff, 0xa9, 0x4d);
};

} // namespace lectern
