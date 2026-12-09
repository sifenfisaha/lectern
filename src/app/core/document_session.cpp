// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/document_session.h"

#include "core/text_index.h"
#include "text/page_text.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

namespace lectern {

QString DocumentSession::s_annotationAuthor;

namespace {

std::atomic<quint64> nextDocumentKey{1};

struct Loaded {
    std::shared_ptr<pdf::Document> document;
    pdf::LoadError error;
    DocInfo info;
    QString fingerprint;
    QVector<QSizeF> pageSizes;
    QVector<OutlineNode> outline;
    QVector<Attachment> attachments;
    QVector<Annotation> annotations;
};

// Identifies the document across sessions: the PDF's permanent id and its first 64 KiB.
// Saving annotations only appends to the file, so the reader's own saves leave it unchanged.
QString fingerprintOf(const QString &path, const QByteArray &permanentId)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(permanentId);
    hash.addData(file.read(64 * 1024));
    return QString::fromLatin1(hash.result().toHex());
}

Loaded loadDocument(const QString &path, const QByteArray &password)
{
    Loaded loaded;
    auto opened = pdf::Document::open(path, password);
    if (!opened) {
        loaded.error = opened.error();
        return loaded;
    }
    loaded.document = std::move(*opened);
    loaded.info = loaded.document->info();
    loaded.fingerprint = fingerprintOf(path, loaded.info.permanentId);
    loaded.outline = loaded.document->outline();
    loaded.attachments = loaded.document->attachments();

    const int pages = loaded.document->pageCount();
    loaded.pageSizes.reserve(pages);
    for (PageIndex page = 0; page < pages; ++page) {
        loaded.pageSizes.append(loaded.document->pageSize(page));
        loaded.annotations.append(loaded.document->annotations(page));
    }
    return loaded;
}

// The words a markup annotation covers: its rects run line by line, so the text between the
// start of the first and the end of the last is the quote.
QString quoteFor(const PageText &text, const Annotation &annotation)
{
    int begin = int(text.text.size());
    int end = 0;
    for (const QRectF &rect : annotation.rects) {
        const double y = rect.center().y();
        begin = std::min(begin, text::caretAt(text, QPointF(rect.left() + 0.5, y)));
        end = std::max(end, text::caretAt(text, QPointF(rect.right() - 0.5, y)));
    }
    return end > begin ? text::readableText(text, begin, end).text : QString();
}

// Keeps one copy of the file as it was before the reader first wrote to it.
void backUpOriginal(const QString &path, const QString &fingerprint)
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/backups");
    if (!QDir().mkpath(directory))
        return;
    const QFileInfo info(path);
    const QString target = QStringLiteral("%1/%2.%3.pdf").arg(directory, info.completeBaseName(), fingerprint.left(10));
    if (!QFile::exists(target))
        QFile::copy(path, target);
}

} // namespace

DocumentSession::DocumentSession(const QString &path, QObject *parent) : QObject(parent)
{
    m_ref.key = nextDocumentKey++;
    m_ref.path = QFileInfo(path).absoluteFilePath();
    m_editor.setMaxThreadCount(1);

    m_autosave.setSingleShot(true);
    m_autosave.setInterval(1200);
    connect(&m_autosave, &QTimer::timeout, this, &DocumentSession::save);

    load({});
}

DocumentSession::~DocumentSession()
{
    RenderService::instance()->forget(m_ref.key);
    if (m_unsaved && m_document) {
        // Last chance to keep the reader's edits: save on the editor queue and wait for it.
        const auto document = m_document;
        const QString path = m_ref.path;
        QtConcurrent::run(&m_editor, [document, path] { (void)document->save(path); }).waitForFinished();
    }
    m_editor.waitForDone();
}

QString DocumentSession::fileName() const
{
    return QFileInfo(m_ref.path).fileName();
}

QString DocumentSession::title() const
{
    return m_info.title.isEmpty() ? QFileInfo(m_ref.path).completeBaseName() : m_info.title;
}

void DocumentSession::load(const QByteArray &password)
{
    m_ref.password = password;
    m_status = Status::Loading;
    emit statusChanged();

    const QString path = m_ref.path;
    QtConcurrent::run(&m_editor, [path, password] { return loadDocument(path, password); })
        .then(this, [this](Loaded loaded) {
            if (!loaded.document) {
                m_status = loaded.error.kind == pdf::LoadError::Kind::NeedsPassword ? Status::NeedsPassword : Status::Failed;
                m_errorText = loaded.error.message;
                emit statusChanged();
                return;
            }
            m_document = std::move(loaded.document);
            m_info = std::move(loaded.info);
            m_fingerprint = std::move(loaded.fingerprint);
            m_pageSizes = std::move(loaded.pageSizes);
            m_outline = std::move(loaded.outline);
            m_attachments = std::move(loaded.attachments);
            m_annotations = std::move(loaded.annotations);
            m_text = new TextIndex(m_ref, m_fingerprint, pageCount(), this);
            connect(m_text, &TextIndex::pageReady, this, &DocumentSession::quotePage);
            m_status = Status::Ready;
            emit statusChanged();
            emit annotationsReset();
        });
}

void DocumentSession::unlock(const QString &password)
{
    if (m_status == Status::NeedsPassword)
        load(password.toUtf8());
}

void DocumentSession::resolveQuotes()
{
    if (!m_text)
        return;
    for (const Annotation &annotation : std::as_const(m_annotations)) {
        if (!annotation.isTextMarkup() || m_quotes.contains(annotation.id))
            continue;
        if (m_text->page(annotation.page))
            quotePage(annotation.page);
        else
            m_text->request(annotation.page);
    }
}

bool DocumentSession::quotesResolved() const
{
    return std::all_of(m_annotations.cbegin(), m_annotations.cend(), [this](const Annotation &annotation) {
        return !annotation.isTextMarkup() || m_quotes.contains(annotation.id);
    });
}

void DocumentSession::quotePage(int page)
{
    const PageTextPtr text = m_text ? m_text->page(page) : nullptr;
    if (!text)
        return;
    bool changed = false;
    for (const Annotation &annotation : std::as_const(m_annotations)) {
        if (annotation.page == page && annotation.isTextMarkup() && !m_quotes.contains(annotation.id)) {
            m_quotes.insert(annotation.id, quoteFor(*text, annotation));
            changed = true;
        }
    }
    if (changed)
        emit quotesChanged();
}

QVector<Annotation> DocumentSession::annotationsOn(PageIndex page) const
{
    QVector<Annotation> onPage;
    for (const Annotation &annotation : m_annotations) {
        if (annotation.page == page)
            onPage.append(annotation);
    }
    return onPage;
}

const Annotation *DocumentSession::annotation(const QString &id) const
{
    for (const Annotation &annotation : m_annotations) {
        if (annotation.id == id)
            return &annotation;
    }
    return nullptr;
}

QString DocumentSession::addAnnotation(Annotation annotation)
{
    annotation.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    annotation.created = QDateTime::currentDateTime();
    annotation.modified = annotation.created;
    // The name comes from Settings and is empty unless the reader chose one: a login name
    // written into a file travels with it.
    if (annotation.author.isEmpty())
        annotation.author = s_annotationAuthor;
    record(Edit{Edit::Add, {}, annotation});
    return annotation.id;
}

void DocumentSession::updateAnnotation(const Annotation &annotation)
{
    const Annotation *current = this->annotation(annotation.id);
    if (!current)
        return;
    Annotation after = annotation;
    after.modified = QDateTime::currentDateTime();
    record(Edit{Edit::Update, *current, after});
}

void DocumentSession::removeAnnotation(const QString &id)
{
    if (const Annotation *current = annotation(id))
        record(Edit{Edit::Remove, *current, {}});
}

void DocumentSession::record(const Edit &edit)
{
    apply(edit, true);
    m_undo.append(edit);
    m_redo.clear();
    emit undoChanged();
}

void DocumentSession::undo()
{
    if (m_undo.isEmpty())
        return;
    const Edit edit = m_undo.takeLast();
    apply(edit, false);
    m_redo.append(edit);
    emit undoChanged();
}

void DocumentSession::redo()
{
    if (m_redo.isEmpty())
        return;
    const Edit edit = m_redo.takeLast();
    apply(edit, true);
    m_undo.append(edit);
    emit undoChanged();
}

// Applies an edit to the list on this thread and to the PDF on the editor queue. Undoing an
// edit is applying its inverse: an Add becomes a Remove and an Update swaps its two sides.
void DocumentSession::apply(const Edit &edit, bool forward)
{
    const bool adds = (edit.kind == Edit::Add) == forward && edit.kind != Edit::Update;
    const bool removes = edit.kind != Edit::Update && !adds;
    const Annotation &target = edit.kind == Edit::Update ? (forward ? edit.after : edit.before)
                                                          : (edit.kind == Edit::Add ? edit.after : edit.before);

    auto existing = std::find_if(m_annotations.begin(), m_annotations.end(),
                                 [&](const Annotation &a) { return a.id == target.id; });
    if (adds) {
        if (existing == m_annotations.end())
            m_annotations.append(target);
    } else if (existing != m_annotations.end()) {
        if (removes)
            m_annotations.erase(existing);
        else
            *existing = target;
    }

    const auto document = m_document;
    m_editor.start([document, target, adds, removes] {
        if (adds)
            document->addAnnotation(target);
        else if (removes)
            document->removeAnnotation(target.page, target.id);
        else
            document->updateAnnotation(target);
    });

    if (removes) {
        m_quotes.remove(target.id);
    } else if (target.isTextMarkup()) {
        m_quotes.remove(target.id);
        if (m_text && m_text->page(target.page))
            quotePage(target.page);
        else if (m_text)
            m_text->request(target.page);
    }
    emit annotationsChanged(target.page);
    markUnsaved();
}

void DocumentSession::markUnsaved()
{
    if (!m_unsaved) {
        m_unsaved = true;
        emit unsavedChanged();
    }
    m_autosave.start();
}

void DocumentSession::save()
{
    if (!m_document || !m_unsaved)
        return;
    if (m_saving) {
        m_autosave.start();
        return;
    }
    m_saving = true;
    m_autosave.stop();

    const auto document = m_document;
    const QString path = m_ref.path;
    const QString fingerprintBefore = m_backedUp ? QString() : m_fingerprint;
    m_backedUp = true;
    m_unsaved = false; // Edits made while the save runs set it again.

    QtConcurrent::run(&m_editor, [document, path, fingerprintBefore] {
        if (!fingerprintBefore.isEmpty())
            backUpOriginal(path, fingerprintBefore);
        auto result = document->save(path);
        return result.has_value() ? QString() : result.error();
    }).then(this, [this](const QString &error) {
        m_saving = false;
        if (error.isEmpty()) {
            // The workers keep reading the file as it was. That is the same picture, because
            // they never draw the annotation kinds this session edits.
            emit saved();
        } else {
            m_unsaved = true;
            emit saveFailed(error);
        }
        emit unsavedChanged();
    });
}

void DocumentSession::readAttachment(int index, std::function<void(QByteArray)> done)
{
    const auto document = m_document;
    if (!document)
        return;
    QtConcurrent::run(&m_editor, [document, index] { return document->attachmentData(index); })
        .then(this, [done = std::move(done)](QByteArray data) { done(std::move(data)); });
}

} // namespace lectern
