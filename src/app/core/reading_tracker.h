// SPDX-License-Identifier: GPL-3.0-or-later
// Measures reading: how long each page of a document is in front of an attentive reader.
#pragma once

#include "core/document_session.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

Q_MOC_INCLUDE("core/pdf_view.h")

namespace lectern {

class PdfView;

class ReadingTracker : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(lectern::PdfView *view READ view WRITE setView NOTIFY viewChanged)
    /// True while the document is the tab in front of an active window.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    /// True while the reader is being listened to, which counts as reading without any input.
    Q_PROPERTY(bool listening READ listening WRITE setListening NOTIFY listeningChanged)
    /// Seconds read since this document was opened.
    Q_PROPERTY(int seconds READ seconds NOTIFY secondsChanged)
    /// True while time is being counted: active, and the reader touched something lately.
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)

public:
    explicit ReadingTracker(QObject *parent = nullptr);
    ~ReadingTracker() override;

    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    PdfView *view() const { return m_view; }
    void setView(PdfView *view);
    bool active() const { return m_active; }
    void setActive(bool active);
    bool listening() const { return m_listening; }
    void setListening(bool listening);
    int seconds() const { return int(m_total / 1000); }
    bool reading() const { return m_reading; }

    /// Writes the time counted so far to the library.
    Q_INVOKABLE void flush();

signals:
    void sessionChanged();
    void viewChanged();
    void activeChanged();
    void listeningChanged();
    void secondsChanged();
    void readingChanged();

private:
    void tick();
    void touched();

    QPointer<DocumentSession> m_session;
    QPointer<PdfView> m_view;
    QTimer m_timer;
    bool m_active = false;
    bool m_listening = false;
    bool m_reading = false;
    qint64 m_lastInput = 0;  ///< Milliseconds since the epoch.
    qint64 m_lastTick = 0;
    qint64 m_total = 0;      ///< Milliseconds read since opening.
    // The time waiting to be written: one page, from one moment.
    int m_page = -1;
    qint64 m_pending = 0;
    QDateTime m_pendingStart;
};

} // namespace lectern
