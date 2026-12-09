// SPDX-License-Identifier: GPL-3.0-or-later
// The only code that talks to the PDF engine (Poppler). Everything it returns is a base type.
//
// A PDF is opened twice over: one `Document` holds the edits and saves them, and any number
// of `View`s render and extract text on worker threads. A `View` never draws the annotation
// kinds the app paints itself (text markup, ink, notes), so an edit shows up instantly
// without re-rendering a page.
//
// Each object must be used from one thread at a time. Different objects may run in parallel.
#pragma once

#include "base/types.h"

#include <QImage>
#include <QRect>

#include <expected>
#include <functional>
#include <memory>

namespace lectern::pdf {

struct LoadError {
    enum class Kind { Unreadable, Damaged, NeedsPassword };
    Kind kind = Kind::Damaged;
    QString message;
};

/// Read-only access to a PDF for rendering and text extraction.
class View {
public:
    static std::expected<std::unique_ptr<View>, LoadError> open(const QString &path,
                                                                const QByteArray &password = {});
    ~View();

    int pageCount() const;
    QSizeF pageSize(PageIndex page) const;

    /// Renders a page at `scale` device pixels per point. `clip` is in device pixels relative
    /// to the page's top-left corner; an empty clip means the whole page. Returns a null
    /// image when `shouldAbort` returned true or the page does not exist.
    QImage render(PageIndex page, double scale, QRect clip = {},
                  const std::function<bool()> &shouldAbort = {}) const;

    /// The words of a page in the engine's order. Use text::buildPageText to order them.
    QVector<RawWord> words(PageIndex page) const;
    QVector<Link> links(PageIndex page) const;

private:
    View();
    struct Impl;
    std::unique_ptr<Impl> d;
};

/// The editable instance of a PDF: metadata, structure, annotations and saving.
class Document {
public:
    static std::expected<std::unique_ptr<Document>, LoadError> open(const QString &path,
                                                                    const QByteArray &password = {});
    ~Document();

    QString path() const;
    DocInfo info() const;
    int pageCount() const;
    QSizeF pageSize(PageIndex page) const;
    QString pageLabel(PageIndex page) const;
    QVector<OutlineNode> outline() const;

    QVector<Attachment> attachments() const;
    QByteArray attachmentData(int index) const;

    /// The annotations of the kinds in AnnotationKind. One made by another program gets an id
    /// on first read so it can be edited.
    QVector<Annotation> annotations(PageIndex page) const;
    void addAnnotation(const Annotation &annotation);
    /// False when no annotation with that id is on that page.
    bool updateAnnotation(const Annotation &annotation);
    bool removeAnnotation(PageIndex page, const QString &id);

    /// True after an add, update or remove that has not been saved.
    bool hasUnsavedChanges() const;
    /// Writes the document with its changes to `path`, which may be the file it was opened
    /// from. The write is atomic: on failure the existing file is untouched.
    std::expected<void, QString> save(const QString &path);

private:
    Document();
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace lectern::pdf
