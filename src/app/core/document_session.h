// SPDX-License-Identifier: GPL-3.0-or-later
// One open PDF, as the UI thread sees it. The session owns the editable pdf::Document on a
// private single-thread queue, keeps the annotation list with undo, and autosaves edits back
// into the file.
#pragma once

#include "base/types.h"
#include "core/render_service.h"

#include <QHash>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace lectern {

class TextIndex;

class DocumentSession : public QObject {
    Q_OBJECT
    Q_MOC_INCLUDE("core/text_index.h")
    QML_ELEMENT
    QML_UNCREATABLE("Sessions are created by the application")
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString path READ path CONSTANT)
    Q_PROPERTY(QString fileName READ fileName CONSTANT)
    Q_PROPERTY(QString title READ title NOTIFY statusChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY statusChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY statusChanged)
    Q_PROPERTY(bool unsaved READ unsaved NOTIFY unsavedChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(int annotationCount READ annotationCount NOTIFY annotationsReset)
    Q_PROPERTY(lectern::TextIndex *text READ text NOTIFY statusChanged)

public:
    enum class Status { Loading, Ready, NeedsPassword, Failed };
    Q_ENUM(Status)

    explicit DocumentSession(const QString &path, QObject *parent = nullptr);
    ~DocumentSession() override;

    Status status() const { return m_status; }
    QString path() const { return m_ref.path; }
    QString fileName() const;
    QString title() const;
    QString errorText() const { return m_errorText; }
    int pageCount() const { return int(m_pageSizes.size()); }
    bool unsaved() const { return m_unsaved; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    int annotationCount() const { return int(m_annotations.size()); }

    const DocRef &ref() const { return m_ref; }
    const DocInfo &info() const { return m_info; }
    const QString &fingerprint() const { return m_fingerprint; }
    /// The document's text. Null until the document is ready.
    TextIndex *text() const { return m_text; }
    const QVector<QSizeF> &pageSizes() const { return m_pageSizes; }
    const QVector<OutlineNode> &outline() const { return m_outline; }
    const QVector<Attachment> &attachments() const { return m_attachments; }
    const QVector<Annotation> &annotations() const { return m_annotations; }
    QVector<Annotation> annotationsOn(PageIndex page) const;
    const Annotation *annotation(const QString &id) const;

    Q_INVOKABLE void unlock(const QString &password);

    /// The words under a text markup annotation. Empty until the page's text has been read.
    Q_INVOKABLE QString quote(const QString &annotationId) const { return m_quotes.value(annotationId); }
    /// Reads the text behind every markup annotation that has no quote yet. quotesChanged()
    /// follows as the pages come in.
    Q_INVOKABLE void resolveQuotes();
    /// True when every markup annotation has its quote.
    bool quotesResolved() const;

    /// The author written into new annotations. Empty by default.
    static void setAnnotationAuthor(const QString &name) { s_annotationAuthor = name; }

    /// Adds an annotation and returns its id. Fills in the id, author and dates.
    QString addAnnotation(Annotation annotation);
    void updateAnnotation(const Annotation &annotation);
    Q_INVOKABLE void removeAnnotation(const QString &id);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    /// Writes pending edits into the file now. Edits are also saved a moment after each change.
    Q_INVOKABLE void save();
    /// Runs `done` with the attachment's bytes once they are read.
    void readAttachment(int index, std::function<void(QByteArray)> done);

signals:
    void statusChanged();
    void unsavedChanged();
    void undoChanged();
    /// The annotations of one page changed.
    void annotationsChanged(int page);
    /// The whole list was replaced (after loading).
    void annotationsReset();
    void quotesChanged();
    void saved();
    void saveFailed(const QString &message);

private:
    static QString s_annotationAuthor;
    struct Edit {
        enum Kind { Add, Remove, Update } kind;
        Annotation before;
        Annotation after;
    };
    void load(const QByteArray &password);
    void apply(const Edit &edit, bool forward);
    void record(const Edit &edit);
    void markUnsaved();
    void quotePage(int page);

    DocRef m_ref;
    Status m_status = Status::Loading;
    QString m_errorText;
    DocInfo m_info;
    QString m_fingerprint;
    QVector<QSizeF> m_pageSizes;
    QVector<OutlineNode> m_outline;
    QVector<Attachment> m_attachments;
    TextIndex *m_text = nullptr;
    QVector<Annotation> m_annotations;
    QHash<QString, QString> m_quotes;
    QVector<Edit> m_undo;
    QVector<Edit> m_redo;
    bool m_unsaved = false;
    bool m_saving = false;
    bool m_backedUp = false;
    QTimer m_autosave;

    std::shared_ptr<pdf::Document> m_document; ///< Touched only by jobs on m_editor.
    QThreadPool m_editor;
};

} // namespace lectern
